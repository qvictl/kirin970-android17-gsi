#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""
Offline EXT4 GSI image patcher for Honor/Huawei Kirin 970 (Linux 4.9.148)
running Android 17 (LineageOS 24.0 arm64_buN4 EXT4 builds).

Applies Patches #1-#14 without requiring loop-mounting the outer system.img
directly on host (manipulates EXT4 entries via debugfs -w), except optionally
when extracting inner EROFS apex_payload.img containers (tries extract.erofs,
fsck.erofs, or read-only loop mount automatically).
"""

import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from typing import List, Optional, Tuple

from binary_patches import patch_app_process64, process_target

REPO_ROOT = Path(__file__).resolve().parent.parent

MODE_FILE_600 = "0100600"
MODE_FILE_644 = "0100644"
MODE_FILE_755 = "0100755"
MODE_DIR_755 = "040755"


class DebugFsExt4:
    """Thin wrapper around e2fsprogs debugfs for offline EXT4 manipulation."""

    def __init__(self, image: Path, tmpdir: Path, dry_run: bool = False) -> None:
        self.image = image
        self.tmpdir = tmpdir
        self.dry_run = dry_run
        self._debugfs = shutil.which("debugfs")
        if not self._debugfs:
            raise SystemExit("ERROR: 'debugfs' (e2fsprogs) is required in PATH")

    def _run(self, script_lines: List[str], write: bool = False) -> str:
        cmd_file = self.tmpdir / "debugfs_cmds.txt"
        cmd_file.write_text("\n".join(script_lines) + "\n")
        cmd = [self._debugfs]
        if write:
            cmd.append("-w")
        cmd.extend(["-f", str(cmd_file), str(self.image)])
        proc = subprocess.run(cmd, capture_output=True, text=True)
        if proc.returncode != 0:
            raise RuntimeError(
                f"debugfs failed (rc={proc.returncode}): {proc.stderr.strip()}"
            )
        return proc.stdout + proc.stderr

    def exists(self, remote_path: str) -> bool:
        out = self._run([f"stat {remote_path}"], write=False)
        return "File not found by ext2_lookup" not in out and "Inode:" in out

    def dump(self, remote_path: str, local_path: Path) -> None:
        if not self.exists(remote_path):
            raise FileNotFoundError(f"Missing in GSI image: {remote_path}")
        self._run([f"dump {remote_path} {local_path}"], write=False)

    def ensure_dir(self, remote_dir: str, selinux: str = "u:object_r:system_file:s0") -> None:
        if self.dry_run:
            return
        parts = [p for p in remote_dir.strip("/").split("/") if p]
        cur = ""
        for p in parts:
            cur = f"{cur}/{p}"
            if not self.exists(cur):
                xattr_file = self.tmpdir / "xattr_dir.bin"
                xattr_file.write_bytes(selinux.encode() + b"\x00")
                self._run(
                    [
                        f"mkdir {cur}",
                        f"sif {cur} mode {MODE_DIR_755}",
                        f"ea_set -f {xattr_file} {cur} security.selinux",
                    ],
                    write=True,
                )

    def write_file(
        self,
        local_path: Path,
        remote_path: str,
        mode: str = MODE_FILE_644,
        selinux: str = "u:object_r:system_file:s0",
        gid: int = 0,
    ) -> None:
        print(f"  -> install {remote_path} (mode={mode}, gid={gid}, context={selinux})")
        if self.dry_run:
            return
        parent = str(Path(remote_path).parent)
        self.ensure_dir(parent)
        cmds: List[str] = []
        if self.exists(remote_path):
            cmds.append(f"rm {remote_path}")
        xattr_file = self.tmpdir / "xattr_file.bin"
        xattr_file.write_bytes(selinux.encode() + b"\x00")
        cmds.extend(
            [
                f"write {local_path} {remote_path}",
                f"sif {remote_path} mode {mode}",
                "sif {0} uid 0".format(remote_path),
                f"sif {remote_path} gid {gid}",
                f"ea_set -f {xattr_file} {remote_path} security.selinux",
            ]
        )
        self._run(cmds, write=True)

    def remove_if_exists(self, remote_path: str) -> None:
        if not self.exists(remote_path):
            return
        print(f"  -> remove {remote_path}")
        if not self.dry_run:
            self._run([f"rm {remote_path}"], write=True)

    def remove_dir_recursive_if_empty(self, remote_dir: str) -> None:
        if self.exists(remote_dir) and not self.dry_run:
            self._run([f"rmdir {remote_dir}"], write=True)


def extract_erofs_files(
    payload_img: Path, out_dir: Path, targets: List[str]
) -> Optional[Path]:
    """
    Extract an EROFS apex_payload.img into out_dir using extract.erofs,
    fsck.erofs --extract, or fallback sudo mount -o loop,ro.
    Returns root path containing extracted files, or None if unavailable.
    """
    out_dir.mkdir(parents=True, exist_ok=True)
    for tool_args in (
        ["extract.erofs", "-i", str(payload_img), "-o", str(out_dir), "-x"],
        ["fsck.erofs", f"--extract={out_dir}", str(payload_img)],
    ):
        exe = shutil.which(tool_args[0])
        if exe:
            res = subprocess.run([exe, *tool_args[1:]], capture_output=True, text=True)
            if res.returncode == 0:
                return out_dir

    mount_exe = shutil.which("mount")
    umount_exe = shutil.which("umount")
    if mount_exe and umount_exe:
        mnt = out_dir / "_mnt"
        mnt.mkdir(exist_ok=True)
        cmd = [mount_exe, "-o", "loop,ro", str(payload_img), str(mnt)]
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.returncode != 0 and shutil.which("sudo"):
            res = subprocess.run(["sudo", "-n", *cmd], capture_output=True, text=True)
        if res.returncode == 0:
            try:
                copied = out_dir / "files"
                copied.mkdir(exist_ok=True)
                for rel in targets:
                    src = mnt / rel
                    if src.is_file():
                        dst = copied / rel
                        dst.parent.mkdir(parents=True, exist_ok=True)
                        shutil.copyfile(src, dst)
                return copied
            finally:
                subprocess.run([umount_exe, str(mnt)], capture_output=True)
                if (mnt / "etc").exists() or (mnt / "lib64").exists():
                    subprocess.run(["sudo", "-n", umount_exe, str(mnt)], capture_output=True)
    return None


def extract_from_apex_or_capex(
    container_path: Path, work_dir: Path, inner_paths: List[str]
) -> Optional[Path]:
    """Unpack .apex or .capex (zip -> optional original_apex -> apex_payload.img)."""
    seven_z = shutil.which("7z")
    if not seven_z:
        print("  WARNING: '7z' not installed; skipping APEX container extraction", file=sys.stderr)
        return None

    unpack = work_dir / container_path.stem
    unpack.mkdir(parents=True, exist_ok=True)
    subprocess.check_call(
        [seven_z, "x", "-y", f"-o{unpack}", str(container_path)],
        stdout=subprocess.DEVNULL,
    )
    orig_apex = unpack / "original_apex"
    if orig_apex.is_file():
        apex_dir = unpack / "orig"
        apex_dir.mkdir(exist_ok=True)
        subprocess.check_call(
            [seven_z, "x", "-y", f"-o{apex_dir}", str(orig_apex)],
            stdout=subprocess.DEVNULL,
        )
        payload = apex_dir / "apex_payload.img"
    else:
        payload = unpack / "apex_payload.img"

    if not payload.is_file():
        return None

    head = payload.read_bytes()[:4096]
    erofs_magic = int.from_bytes(head[0x400:0x404], "little")
    ext4_magic = int.from_bytes(head[0x438:0x43A], "little")
    extracted_root = unpack / "payload"
    extracted_root.mkdir(exist_ok=True)

    if ext4_magic == 0xEF53:
        ext4 = DebugFsExt4(payload, work_dir, dry_run=False)
        for rel in inner_paths:
            dst = extracted_root / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            ext4.dump("/" + rel.lstrip("/"), dst)
        return extracted_root
    if erofs_magic == 0xE0F5E1E2:
        return extract_erofs_files(payload, extracted_root, inner_paths)
    return None


def apply_unified_patch_fallback(target_file: Path, patch_file: Path, tmp_file: Path) -> bool:
    """Apply a unified diff using 'patch'; returns True if applied or False if already applied."""
    patch_exe = shutil.which("patch")
    if not patch_exe:
        raise RuntimeError("'patch' binary is required in PATH")
    shutil.copyfile(target_file, tmp_file)
    check_rev = subprocess.run(
        [patch_exe, "--dry-run", "-R", "-i", str(patch_file), str(tmp_file)],
        capture_output=True,
        text=True,
    )
    if check_rev.returncode == 0:
        return False  # Already applied
    subprocess.check_call(
        [patch_exe, "-N", "-i", str(patch_file), str(tmp_file)],
        stdout=subprocess.DEVNULL,
    )
    shutil.copyfile(tmp_file, target_file)
    return True


def append_if_missing(target_file: Path, snippet: str, marker: str) -> bool:
    """Append snippet to text file unless marker line is already present."""
    text = target_file.read_text()
    if marker in text:
        return False
    if text and not text.endswith("\n"):
        text += "\n"
    target_file.write_text(text + snippet)
    return True


def patch_virt_protobuf(orig_pb: Path, apex_pb: Path, out_pb: Path) -> None:
    """Append com.android.virt classpath entry rewritten from APEX path to /system/framework."""
    orig = orig_pb.read_bytes()
    ext = apex_pb.read_bytes()
    old_prefix = b"/apex/com.android.virt/javalib/"
    new_prefix = b"/system/framework/"
    if orig.find(new_prefix) != -1 and orig.find(b"virtualization.jar") != -1:
        out_pb.write_bytes(orig)
        return
    delta = len(old_prefix) - len(new_prefix)
    # Protobuf repeated Entry { string path = 1; ... } with single-byte varint lengths (< 128)
    assert ext[0] == 0x0A and ext[2] == 0x0A and old_prefix in ext
    rewritten = bytearray(ext.replace(old_prefix, new_prefix))
    rewritten[1] -= delta
    rewritten[3] -= delta
    out_pb.write_bytes(orig + bytes(rewritten))


def resolve_built_artifact(
    explicit: Optional[Path], default_path: Path, name: str
) -> Path:
    path = explicit or default_path
    if not path.is_file():
        raise SystemExit(
            f"ERROR: Built artifact '{name}' not found at {path}.\n"
            f"Build all C components under src/ first (see README.md)."
        )
    return path


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Apply Patches #1-#14 to an Android 17 EXT4 GSI system.img for Kirin 970"
    )
    parser.add_argument("--image", required=True, type=Path, help="Input LineageOS 24.0 EXT4 system.img")
    parser.add_argument("--out", type=Path, help="Optional output path (copies --image first)")
    parser.add_argument("--scs-restore", type=Path, help="Path to built libscs_restore.so")
    parser.add_argument("--libdexfile", type=Path, help="Path to built 32-bit libdexfile.so stub")
    parser.add_argument("--audio-bridge", type=Path, help="Path to built android.hardware.audio@5.0-bridge")
    parser.add_argument("--radio-bridge", type=Path, help="Path to built android.hardware.radio@1.4-bridge")
    parser.add_argument("--netd-resolv", type=Path, help="Optional pre-extracted libnetd_resolv.so from tethering APEX")
    parser.add_argument("--skip-virt", action="store_true", help="Skip Patch #7 com.android.virt flattening")
    parser.add_argument("--skip-gms", action="store_true", help="Skip Patch #9 GMS APEX unpacking")
    parser.add_argument(
        "--trim-unused-vndk",
        action="store_true",
        help="Remove unused VNDK v29..v34 APEXes to fit within 2.765 GiB /system",
    )
    parser.add_argument(
        "--enable-adb-root",
        action="store_true",
        help="Set ro.debuggable=1 and ro.adb.secure=0 in build.prop files",
    )
    parser.add_argument("--dry-run", action="store_true", help="Validate image & patches without writing")
    args = parser.parse_args()

    if not args.image.is_file():
        print(f"ERROR: Image not found: {args.image}", file=sys.stderr)
        return 1

    scs_restore = resolve_built_artifact(
        args.scs_restore,
        REPO_ROOT / "src/scs-restore/libscs_restore.so",
        "libscs_restore.so",
    )
    libdexfile = resolve_built_artifact(
        args.libdexfile,
        REPO_ROOT / "src/widevine-libdexfile-stub/libdexfile.so",
        "libdexfile.so",
    )
    audio_bridge = resolve_built_artifact(
        args.audio_bridge,
        REPO_ROOT / "src/audio-hidl5-to-4-bridge/android.hardware.audio@5.0-bridge",
        "android.hardware.audio@5.0-bridge",
    )
    radio_bridge = resolve_built_artifact(
        args.radio_bridge,
        REPO_ROOT / "src/radio-hidl14-to-11-bridge/android.hardware.radio@1.4-bridge",
        "android.hardware.radio@1.4-bridge",
    )

    work_img = args.image
    if args.out and not args.dry_run:
        print(f"Copying {args.image} -> {args.out} ...")
        shutil.copyfile(args.image, args.out)
        work_img = args.out

    with tempfile.TemporaryDirectory(prefix="kirin970_a17_") as td:
        tmp = Path(td)
        ext4 = DebugFsExt4(work_img, tmp, dry_run=args.dry_run)

        def replace_exact_line(remote_path: str, old_str: str, new_str: str, mode: str) -> None:
            local = tmp / Path(remote_path).name
            ext4.dump(remote_path, local)
            content = local.read_text()
            if old_str in content:
                local.write_text(content.replace(old_str, new_str, 1))
                ext4.write_file(local, remote_path, mode)
            elif new_str in content:
                print(f"  -> {remote_path} already updated")
            else:
                print(f"  WARNING: '{old_str}' not found in {remote_path}", file=sys.stderr)

        if args.trim_unused_vndk:
            print("=== [Pre-step] Trimming unused VNDK v29..v34 APEXes ===")
            for ver in (29, 30, 31, 32, 33, 34):
                ext4.remove_if_exists(f"/system/system_ext/apex/com.android.vndk.v{ver}.apex")

        print("=== [Patches #1-#3, #10] Core system binaries & app_process64 ===")
        bin_map: List[Tuple[str, str, str]] = [
            ("init", "/system/bin/init", "u:object_r:init_exec:s0"),
            ("vold", "/system/bin/vold", "u:object_r:vold_exec:s0"),
            ("apexd", "/system/bin/apexd", "u:object_r:apexd_exec:s0"),
            ("app_process64", "/system/bin/app_process64", "u:object_r:zygote_exec:s0"),
        ]
        for key, remote, ctx in bin_map:
            local = tmp / key
            ext4.dump(remote, local)
            ok = (
                patch_app_process64(local, apply=not args.dry_run)
                if key == "app_process64"
                else process_target(key, local, apply=not args.dry_run)
            )
            if not ok:
                raise SystemExit(f"Binary patch check failed on {remote}")
            ext4.write_file(local, remote, MODE_FILE_755, ctx, gid=2000)

        print("=== [Patch #3b] /system/etc/init/hw/init.rc apexd encryption=None ===")
        if ext4.exists("/system/etc/init/hw/init.rc"):
            replace_exact_line(
                "/system/etc/init/hw/init.rc",
                "mkdir /data/apex/decompressed 0755 root system encryption=Require",
                "mkdir /data/apex/decompressed 0755 root system encryption=None",
                MODE_FILE_644,
            )

        print("=== [Patch #10] ShadowCallStack x18 guard ===")
        ext4.write_file(scs_restore, "/system/lib64/libscs_restore.so", MODE_FILE_644, "u:object_r:system_lib_file:s0")

        print("=== [Patch #4] libnetd_resolv.so BPF bypass ===")
        resolv_local = tmp / "libnetd_resolv.so"
        if args.netd_resolv:
            shutil.copyfile(args.netd_resolv, resolv_local)
        elif ext4.exists("/system/apex/com.android.tethering.capex"):
            capex = tmp / "com.android.tethering.capex"
            ext4.dump("/system/apex/com.android.tethering.capex", capex)
            root = extract_from_apex_or_capex(capex, tmp / "teth", ["lib64/libnetd_resolv.so"])
            if root and (root / "lib64/libnetd_resolv.so").is_file():
                shutil.copyfile(root / "lib64/libnetd_resolv.so", resolv_local)
        if resolv_local.is_file():
            if not process_target("libnetd_resolv", resolv_local, apply=not args.dry_run):
                raise SystemExit("Binary patch check failed on libnetd_resolv.so")
            ext4.write_file(resolv_local, "/system/phh/libnetd_resolv.so", MODE_FILE_644, "u:object_r:system_lib_file:s0")
        else:
            print(
                "  WARNING: Could not extract libnetd_resolv.so from tethering APEX "
                "(install erofs-utils or pass --netd-resolv); skipping Patch #4.",
                file=sys.stderr,
            )

        print("=== [Patches #5, #11-#14] Rootfs mountpoints, Init RC, VINTF manifests, Widevine stub, Audio & Radio bridges ===")
        for mnt_dir in ("/modem_log", "/preavs", "/splash2"):
            ext4.ensure_dir(mnt_dir, "u:object_r:rootfs:s0")
        ext4.ensure_dir("/sec_storage", "u:object_r:teecd_data_file:s0")
        ext4.write_file(
            REPO_ROOT / "patches/init/init.huawei.kirin970.rc",
            "/system/etc/init/init.huawei.kirin970.rc",
            MODE_FILE_644,
        )
        ext4.write_file(
            REPO_ROOT / "patches/init/kirin970-post-boot.sh",
            "/system/bin/kirin970-post-boot.sh",
            MODE_FILE_755,
            "u:object_r:phhsu_exec:s0",
            gid=2000,
        )
        ext4.write_file(
            REPO_ROOT / "patches/vintf/audio_hidl5_bridge.xml",
            "/system/etc/vintf/manifest/audio_hidl5_bridge.xml",
            MODE_FILE_644,
        )
        ext4.write_file(
            REPO_ROOT / "patches/vintf/radio_hidl14_bridge.xml",
            "/system/etc/vintf/manifest/radio_hidl14_bridge.xml",
            MODE_FILE_644,
        )
        ext4.ensure_dir("/system/phh/widevine_lib", "u:object_r:system_lib_file:s0")
        ext4.write_file(
            libdexfile,
            "/system/phh/widevine_lib/libdexfile.so",
            MODE_FILE_644,
            "u:object_r:system_lib_file:s0",
        )
        ext4.write_file(
            audio_bridge,
            "/system/bin/hw/android.hardware.audio@5.0-bridge",
            MODE_FILE_755,
            "u:object_r:hal_audio_sysbta_exec:s0",
            gid=2000,
        )
        ext4.write_file(
            radio_bridge,
            "/system/bin/hw/android.hardware.radio@1.4-bridge",
            MODE_FILE_755,
            "u:object_r:hal_radio_bridge_exec:s0",
            gid=2000,
        )
        # Ensure deprecated Patch #8 null audio HAL artifact is absent
        ext4.remove_if_exists("/system/lib64/hw/audio.null.default.so")

        print("=== [Patches #5, #12, #13] SELinux CIL & file_contexts ===")
        cil_local = tmp / "system_ext_sepolicy.cil"
        ext4.dump("/system/system_ext/etc/selinux/system_ext_sepolicy.cil", cil_local)
        cil_patch = (REPO_ROOT / "patches/selinux/kirin970_a17.cil").read_text()
        radio_marker = ";; Kirin 970 Android 17 radio HIDL 1.4->1.1 bridge"
        hisi_ims_rule = "(allow hal_radio_bridge default_hisi_hwservice (hwservice_manager (find)))"
        cil_changed = False
        if append_if_missing(cil_local, cil_patch, "(allow phhsu_daemon logcat_exec"):
            cil_changed = True
        else:
            if radio_marker in cil_patch and append_if_missing(
                cil_local,
                cil_patch[cil_patch.index(radio_marker):],
                "(type hal_radio_bridge)",
            ):
                cil_changed = True
            if append_if_missing(cil_local, hisi_ims_rule + "\n", hisi_ims_rule):
                cil_changed = True
        if cil_changed:
            ext4.write_file(
                cil_local,
                "/system/system_ext/etc/selinux/system_ext_sepolicy.cil",
                MODE_FILE_644,
            )
        else:
            print("  -> system_ext_sepolicy.cil already contains Kirin 970 rules")

        fc_local = tmp / "system_ext_file_contexts"
        ext4.dump("/system/system_ext/etc/selinux/system_ext_file_contexts", fc_local)
        fc_lines = [ln for ln in (REPO_ROOT / "patches/selinux/kirin970_file_contexts.append").read_text().splitlines() if ln.strip()]
        fc_changed = False
        for ln in fc_lines:
            key = ln.split()[0]
            if append_if_missing(fc_local, ln + "\n", key):
                fc_changed = True
        if fc_changed:
            ext4.write_file(
                fc_local,
                "/system/system_ext/etc/selinux/system_ext_file_contexts",
                MODE_FILE_644,
                "u:object_r:file_contexts_file:s0",
            )
        else:
            print("  -> system_ext_file_contexts already contains Kirin 970 contexts")

        print("=== [Patches #5, #6, #14] mediacodec.policy, rw-system.sh, vndk-detect, power-mode-monitor & build.prop ===")
        mc_local = tmp / "mediacodec.policy"
        ext4.dump("/system/etc/seccomp_policy/mediacodec.policy", mc_local)
        if apply_unified_patch_fallback(
            mc_local,
            REPO_ROOT / "patches/seccomp/mediacodec.policy.patch",
            tmp / "mc_work.policy",
        ):
            ext4.write_file(
                mc_local,
                "/system/etc/seccomp_policy/mediacodec.policy",
                MODE_FILE_644,
                "u:object_r:system_seccomp_policy_file:s0",
            )

        rw_local = tmp / "rw-system.sh"
        ext4.dump("/system/bin/rw-system.sh", rw_local)
        if apply_unified_patch_fallback(
            rw_local,
            REPO_ROOT / "patches/rw-system/rw-system-kirin970.patch",
            tmp / "rw_work.sh",
        ):
            ext4.write_file(rw_local, "/system/bin/rw-system.sh", MODE_FILE_755, "u:object_r:phhsu_exec:s0", gid=2000)

        vd_local = tmp / "vndk-detect"
        ext4.dump("/system/bin/vndk-detect", vd_local)
        if apply_unified_patch_fallback(
            vd_local,
            REPO_ROOT / "patches/rw-system/vndk-detect-kirin970.patch",
            tmp / "vd_work.sh",
        ):
            ext4.write_file(vd_local, "/system/bin/vndk-detect", MODE_FILE_755, "u:object_r:vndk_detect_exec:s0", gid=2000)

        if ext4.exists("/system/bin/power-mode-monitor.sh"):
            pm_local = tmp / "power-mode-monitor.sh"
            ext4.dump("/system/bin/power-mode-monitor.sh", pm_local)
            if apply_unified_patch_fallback(
                pm_local,
                REPO_ROOT / "patches/rw-system/power-mode-monitor-kirin970.patch",
                tmp / "pm_work.sh",
            ):
                ext4.write_file(pm_local, "/system/bin/power-mode-monitor.sh", MODE_FILE_755, "u:object_r:system_file:s0", gid=2000)

        if ext4.exists("/system/etc/init/hw/init.usb.configfs.rc"):
            usb_local = tmp / "init.usb.configfs.rc"
            ext4.dump("/system/etc/init/hw/init.usb.configfs.rc", usb_local)
            if apply_unified_patch_fallback(
                usb_local,
                REPO_ROOT / "patches/usb/init.usb.configfs.patch",
                tmp / "usb_work.rc",
            ):
                ext4.write_file(
                    usb_local,
                    "/system/etc/init/hw/init.usb.configfs.rc",
                    MODE_FILE_644,
                    "u:object_r:system_file:s0",
                )

        if ext4.exists("/system/product/etc/build.prop"):
            replace_exact_line(
                "/system/product/etc/build.prop",
                "ro.dalvik.vm.enable_uffd_gc=true",
                "ro.dalvik.vm.enable_uffd_gc=false",
                MODE_FILE_600,
            )

        if args.enable_adb_root:
            replace_exact_line(
                "/system/build.prop",
                "ro.debuggable=0",
                "ro.debuggable=1",
                MODE_FILE_600,
            )
            if ext4.exists("/system/system_ext/etc/build.prop"):
                replace_exact_line(
                    "/system/system_ext/etc/build.prop",
                    "ro.adb.secure=1",
                    "ro.adb.secure=0",
                    MODE_FILE_600,
                )

        if not args.skip_virt and ext4.exists("/system/apex/com.android.virt.apex"):
            print("=== [Patch #7] Unpack com.android.virt classpath JARs & remove APEX ===")
            virt_apex = tmp / "com.android.virt.apex"
            ext4.dump("/system/apex/com.android.virt.apex", virt_apex)
            vroot = extract_from_apex_or_capex(
                virt_apex,
                tmp / "virt",
                [
                    "etc/classpaths/bootclasspath.pb",
                    "etc/classpaths/systemserverclasspath.pb",
                    "javalib/framework-virtualization.jar",
                    "javalib/service-virtualization.jar",
                ],
            )
            if vroot and (vroot / "javalib/framework-virtualization.jar").is_file():
                ext4.write_file(
                    vroot / "javalib/framework-virtualization.jar",
                    "/system/framework/framework-virtualization.jar",
                    MODE_FILE_644,
                )
                ext4.write_file(
                    vroot / "javalib/service-virtualization.jar",
                    "/system/framework/service-virtualization.jar",
                    MODE_FILE_644,
                )
                for pb in ("bootclasspath.pb", "systemserverclasspath.pb"):
                    cur_pb = tmp / f"cur_{pb}"
                    new_pb = tmp / f"new_{pb}"
                    ext4.dump(f"/system/etc/classpaths/{pb}", cur_pb)
                    patch_virt_protobuf(cur_pb, vroot / f"etc/classpaths/{pb}", new_pb)
                    ext4.write_file(new_pb, f"/system/etc/classpaths/{pb}", MODE_FILE_644)
                ext4.remove_if_exists("/system/apex/com.android.virt.apex")
            else:
                print("  WARNING: Could not extract EROFS payload from com.android.virt.apex; skipping #7.", file=sys.stderr)

        if not args.skip_gms and ext4.exists("/system/product/apex/com.google.android.gmssystem.prodvic.apex"):
            print("=== [Patch #9] Unpack com.google.android.gmssystem.prodvic.apex ===")
            gms_apex = tmp / "com.google.android.gmssystem.prodvic.apex"
            ext4.dump("/system/product/apex/com.google.android.gmssystem.prodvic.apex", gms_apex)
            groot = extract_from_apex_or_capex(
                gms_apex,
                tmp / "gms",
                [
                    "priv-app/PrebuiltGmsCoreVic@361800000/PrebuiltGmsCoreVic.apk",
                    "etc/permissions/privapp_allowlist_com.google.android.gmssystem.xml",
                    "etc/sysconfig/preinstalled_packages_com.google.android.gmssystem.xml",
                ],
            )
            apk = groot / "priv-app/PrebuiltGmsCoreVic@361800000/PrebuiltGmsCoreVic.apk" if groot else None
            if apk and apk.is_file():
                ext4.ensure_dir("/system/product/priv-app/PrebuiltGmsCoreVic")
                ext4.write_file(
                    apk,
                    "/system/product/priv-app/PrebuiltGmsCoreVic/PrebuiltGmsCoreVic.apk",
                    MODE_FILE_644,
                )
                ext4.write_file(
                    groot / "etc/permissions/privapp_allowlist_com.google.android.gmssystem.xml",
                    "/system/product/etc/permissions/privapp_allowlist_com.google.android.gmssystem.xml",
                    MODE_FILE_644,
                )
                ext4.write_file(
                    groot / "etc/sysconfig/preinstalled_packages_com.google.android.gmssystem.xml",
                    "/system/product/etc/sysconfig/preinstalled_packages_com.google.android.gmssystem.xml",
                    MODE_FILE_644,
                )
                ext4.remove_if_exists("/system/product/apex/com.google.android.gmssystem.prodvic.apex")
                ext4.remove_if_exists("/system/product/etc/sysconfig/allowed_apex_com.google.android.gmssystem.xml")
            else:
                print("  WARNING: Could not extract EROFS payload from gmssystem APEX; skipping #9.", file=sys.stderr)

    print("Done. Recommend running: e2fsck -fy <patched_system.img>")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

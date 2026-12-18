#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""
Deterministic byte-pattern checker and patcher for Android 17 (LineageOS 24.0
arm64_buN4) system binaries targeting Kirin 970 / Linux 4.9.148 kernels.

Each hunk matches a unique surrounding AArch64 instruction context window
(count == 1) and preserves exact file lengths without shifting offsets.
Also provides an idempotent patchelf wrapper for /system/bin/app_process64 to
inject libscs_restore.so (ShadowCallStack x18 guard).
"""

from dataclasses import dataclass
from pathlib import Path
import argparse
import shutil
import subprocess
import sys
from typing import Dict, List


@dataclass(frozen=True)
class BinaryHunk:
    name: str
    offset_hint: int
    orig_ctx: bytes
    patched_ctx: bytes
    description: str


PATCH_SPECS: Dict[str, List[BinaryHunk]] = {
    "init": [
        BinaryHunk(
            name="init_dev_verity_guard",
            offset_hint=0x83818,
            orig_ctx=bytes.fromhex("fae740a9fb0340f9580f003668a647a91f0109eb"),
            patched_ctx=bytes.fromhex("fae740a9fb0340f97a00001468a647a91f0109eb"),
            description="Skip verity/dev-boot guard branch incompatible with stock EMUI 9.1 layout",
        ),
        BinaryHunk(
            name="init_avb_verity_skip",
            offset_hint=0x848F4,
            orig_ctx=bytes.fromhex("e8ea41b9e80278370804703740008052e1031faa"),
            patched_ctx=bytes.fromhex("e8ea41b9e80278371f2003d540008052e1031faa"),
            description="NOP AVB dm-verity enforcement branch before second-stage transition",
        ),
    ],
    "vold": [
        BinaryHunk(
            name="vold_metadata_setup_bypass",
            offset_hint=0x339C0,
            orig_ctx=bytes.fromhex("000440f9fd2c0014ff0301d1fd7b02a9f44f03a9fd830091"),
            patched_ctx=bytes.fromhex("000440f9fd2c001400008052c0035fd6f44f03a9fd830091"),
            description="Return 0 cleanly on /metadata initialization helper absent on Kirin 970",
        ),
        BinaryHunk(
            name="vold_checkpoint_bypass",
            offset_hint=0x3425C,
            orig_ctx=bytes.fromhex("088145b91f050071e102005409ffffd029890591"),
            patched_ctx=bytes.fromhex("088145b91f0500711700001409ffffd029890591"),
            description="Skip userdata/metadata checkpoint abort branch",
        ),
    ],
    "apexd": [
        BinaryHunk(
            name="apexd_root_digest_bypass",
            offset_hint=0x61770,
            orig_ctx=bytes.fromhex("e00308ade03f803da8140036e8f341b968370035"),
            patched_ctx=bytes.fromhex("e00308ade03f803da5000014e8f341b968370035"),
            description="Bypass APEX dm-verity root digest mismatch on Linux 4.9.148",
        ),
    ],
    "libnetd_resolv": [
        BinaryHunk(
            name="resolv_bpf_check_1",
            offset_hint=0x1E0BAC,
            orig_ctx=bytes.fromhex("bf2303d5c0035fd63f2303d5ff8301d1fd7b04a9f44f05a9"),
            patched_ctx=bytes.fromhex("bf2303d5c0035fd600008052c0035fd6fd7b04a9f44f05a9"),
            description="Stub legacy-incompatible eBPF socket/cgroup helper #1 to return 0",
        ),
        BinaryHunk(
            name="resolv_bpf_check_2",
            offset_hint=0x1E0C8C,
            orig_ctx=bytes.fromhex("3b120194b0f8fe973f2303d5ff8301d1fd7b04a9f44f05a9"),
            patched_ctx=bytes.fromhex("3b120194b0f8fe9700008052c0035fd6fd7b04a9f44f05a9"),
            description="Stub legacy-incompatible eBPF socket/cgroup helper #2 to return 0",
        ),
    ],
}


def process_target(target: str, file_path: Path, apply: bool) -> bool:
    """Check or apply byte patches for a single target binary. Returns True if valid/patched."""
    if target not in PATCH_SPECS:
        raise ValueError(f"Unknown target '{target}'. Choices: {', '.join(PATCH_SPECS)}")

    data = bytearray(file_path.read_bytes())
    hunks = PATCH_SPECS[target]
    changed = False

    for hunk in hunks:
        if len(hunk.orig_ctx) != len(hunk.patched_ctx):
            raise RuntimeError(f"Internal spec length mismatch on {hunk.name}")

        orig_cnt = data.count(hunk.orig_ctx)
        pat_cnt = data.count(hunk.patched_ctx)

        if orig_cnt == 1 and pat_cnt == 0:
            idx = data.index(hunk.orig_ctx)
            if apply:
                data[idx : idx + len(hunk.orig_ctx)] = hunk.patched_ctx
                changed = True
                status = "PATCHED"
            else:
                status = "READY (unpatched)"
            print(f"  [{target}] {hunk.name}: {status} at ctx 0x{idx:x} (hint 0x{hunk.offset_hint:x})")
        elif pat_cnt == 1 and orig_cnt == 0:
            idx = data.index(hunk.patched_ctx)
            print(f"  [{target}] {hunk.name}: ALREADY_PATCHED at ctx 0x{idx:x}")
        else:
            print(
                f"  [{target}] {hunk.name}: MISMATCH (orig_cnt={orig_cnt}, pat_cnt={pat_cnt})",
                file=sys.stderr,
            )
            return False

    if apply and changed:
        file_path.write_bytes(data)
    return True


def patch_app_process64(file_path: Path, apply: bool, scs_lib: str = "libscs_restore.so") -> bool:
    """Check or inject libscs_restore.so into app_process64 DT_NEEDED entries."""
    patchelf = shutil.which("patchelf")
    if not patchelf:
        print("  [app_process64] ERROR: 'patchelf' not found in PATH", file=sys.stderr)
        return False

    needed = subprocess.check_output([patchelf, "--print-needed", str(file_path)], text=True).splitlines()
    if scs_lib in needed:
        print(f"  [app_process64] ALREADY_PATCHED (DT_NEEDED includes {scs_lib})")
        return True

    if not apply:
        print(f"  [app_process64] READY (would prepend {scs_lib} with --page-size 16384)")
        return True

    subprocess.check_call(
        [patchelf, "--page-size", "16384", "--add-needed", scs_lib, str(file_path)]
    )
    print(f"  [app_process64] PATCHED (added DT_NEEDED {scs_lib})")
    return True


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Check or apply Kirin 970 Android 17 binary compatibility patches"
    )
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check", action="store_true", help="Verify contexts without modifying files")
    mode.add_argument("--apply", action="store_true", help="Apply byte patches in place")
    parser.add_argument(
        "--target",
        choices=[*PATCH_SPECS.keys(), "app_process64"],
        required=True,
        help="Target binary kind",
    )
    parser.add_argument("file", type=Path, help="Path to extracted binary")
    args = parser.parse_args()

    if not args.file.is_file():
        print(f"ERROR: file not found: {args.file}", file=sys.stderr)
        return 1

    if args.target == "app_process64":
        ok = patch_app_process64(args.file, apply=args.apply)
    else:
        ok = process_target(args.target, args.file, apply=args.apply)
    return 0 if ok else 2


if __name__ == "__main__":
    raise SystemExit(main())

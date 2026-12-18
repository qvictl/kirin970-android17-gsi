# Kirin 970 Android 17 (LineageOS 24.0) GSI Compatibility & HAL Bridge

[English](README.md) | [简体中文](README_zh.md) | [Technical Deep Dive](docs/TECHNICAL_DEEP_DIVE.md)

Open-source C compatibility shims, out-of-process `/dev/hwbinder` HIDL bridges (Audio `5.0 → 4.0` & Radio/Telephony `1.4 → 1.1`), SELinux/seccomp/init configuration patches, and an offline EXT4 GSI image patcher to boot and daily-drive **Android 17 (`LineageOS 24.0`)** on **Huawei/Honor Kirin 970** devices keeping their stock **Linux `4.9.148`** kernel and EMUI 9.1 vendor partition.

> **Important Legal & Repository Policy**: This repository contains **zero proprietary vendor blobs, APKs, APEX images, or prebuilt binaries**. You build the small C helpers locally from source (linking only against your own device's extracted `libc.so` / `liblog.so`) and patch your own GSI image locally.

---

## Verified Hardware & Software Baseline

| Item | Details |
| :--- | :--- |
| **Tested Device** | Honor Play (`COR-AL00` / `COR-AL10`, HiSilicon Kirin 970 / `hi3670`, UFS storage) |
| **Stock Base** | EMUI 9.1 vendor/kernel (`Linux 4.9.148`, untouched `boot`/`kernel`/`vbmeta`) |
| **Target GSI** | `lineage-24.0-20261210-UNOFFICIAL-EXT4-arm64_buN4.img` (Android 17, TrebleDroid + RestlessOS 4.9 patches) |
| **Recovery** | SHRP / TWRP for Kirin 970 UFS (`system` partition ~2.765 GiB) |
| **Cold Boot Time** | ~21 seconds (`sys.boot_completed=1`) |

### Verified Subsystem Status

| Subsystem | Status | Mechanism / Notes |
| :--- | :---: | :--- |
| **Boot / `init` / `vold` / `apexd`** | ✅ Working | Verified binary patches (#1–#3) + Kirin `/sec_storage` init & `rw-system.sh` (#5) |
| **Wi-Fi / Mobile / DNS / VPN** | ✅ Working | `libnetd_resolv.so` eBPF stub (#4) bind-mounted on `load-bpf-programs` |
| **Local Audio (Speaker, Mic, Effects)** | ✅ Working | Custom zero-CFI C `/dev/hwbinder` HIDL `5.0 <-> 4.0` daemon bridge (#12) |
| **Telephony / RIL (`IRadio` & `IRadioIms`)** | ✅ Working | Custom zero-CFI C `/dev/hwbinder` HIDL `1.4 <-> 1.1` bridge (#13) + vendor `IRadioIms` VoLTE call bridging & IMS SMS `RadioTechnologyFamily` remap |
| **CPU Idle & Thermals** | ✅ Working | MTK `power-mode-monitor.sh` guard (#14) + RIL bridge (#13) eliminate ~330% idle spin (`~98%` idle) |
| **Bluetooth** | ✅ Working | `libscs_restore.so` `x18` ShadowCallStack restoration in `app_process64` (#10) |
| **Hardware Widevine DRM 1.1** | ✅ Working | Isolated 32-bit `libdexfile.so` ABI stub (#11) + Bionic-first `LD_LIBRARY_PATH` + VNDK v28 |
| **Google Mobile Services (GMS)** | ✅ Working | Unpacked `gmssystem` APEX into `/system/product/priv-app` without loop mount (#9) |
| **Hardware Video Codecs (`mediacodec`)** | ✅ Working | Flattened `crash_dump.arm.policy` & removed unsupported `getrandom: 1` (#6) |
| **Camera / Sensors / Fingerprint** | ✅ Working | Camera HAL (`2` IDs), `19` sensors, Fingerprint HAL (`0` crashes) |
| **USB ADB / MTP** | ✅ Working | ConfigFS clean teardown (`UDC "none"` + `rm f1/f2/f3`), `stop adbd` race recovery, `persist.sys.usb.config=none` guard, & `sdd19` `misc_block_device` context fix (#5) |
| **Passkeys / Credential Manager** | ✅ Working | Default GMS CredMan / Autofill initialization via `kirin970-post-boot.sh` (#5) without overwriting user choices |

---

## Complete Patch Inventory (Patches #1 – #14)

| # | Area | What It Fixes | Implementation |
| :---: | :--- | :--- | :--- |
| **1** | `/system/bin/init` | Bypasses AVB/dev-boot checks incompatible with stock EMUI 9.1 `kernel` + `vbmeta` | `scripts/binary_patches.py` (`--target init`) |
| **2** | `/system/bin/vold` | Bypasses `/metadata` & storage checkpoint aborts (no `/metadata` partition on Kirin 970) | `scripts/binary_patches.py` (`--target vold`) |
| **3** | `/system/bin/apexd` | Skips APEX dm-verity root digest mismatch on Linux 4.9.148 | `scripts/binary_patches.py` (`--target apexd`) |
| **4** | `libnetd_resolv.so` | Stubs two eBPF cgroup/socket checks unsupported on Linux 4.9.148; bind-mounted over `/apex/com.android.tethering/lib64/libnetd_resolv.so` | `scripts/binary_patches.py` (`--target libnetd_resolv`) |
| **5** | `init.huawei.kirin970.rc`, SELinux, `rw-system.sh`, `vndk-detect`, `init.usb.configfs.rc` | Creates `/modem_log`, `/preavs`, `/splash2` mountpoints, mounts `/sec_storage`, creates Huawei `/data` dirs, disables FUSE-BPF on 4.9, fixes `vndk-detect` & `sdd19` label (with optional `/system/phh/libSmartAE.so` hook), adds USB ConfigFS teardown (`UDC "none"` + `rm f1/f2/f3`) + `adbd` race recovery + `persist.sys.usb.config=none` guard, initializes default GMS CredMan/Autofill providers via `kirin970-post-boot.sh`, and appends Kirin + bridge CIL rules (incl. `default_hisi_hwservice`) | `patches/init/`, `patches/selinux/`, `patches/rw-system/`, `patches/usb/` |
| **6** | `mediacodec.policy` | Flattens `@include crash_dump.arm.policy` and removes `getrandom: 1` for minijail on 4.9 | `patches/seccomp/mediacodec.policy.patch` |
| **7** | `com.android.virt.apex` | Extracts `framework-virtualization.jar` & `service-virtualization.jar` to `/system/framework/` and updates protobuf classpaths | `scripts/patch_gsi.py` |
| **8** | ~~Null Audio HAL~~ | **Superseded and removed by Patch #12** (no dummy audio shim needed) | — |
| **9** | `com.google.android.gmssystem.prodvic.apex` | Unpacks `PrebuiltGmsCoreVic.apk` + allowlist/sysconfig XMLs so GMS runs natively without APEX loop mount | `scripts/patch_gsi.py` |
| **10** | Bluetooth (`app_process64` + `libscs_restore.so`) | Restores AArch64 ShadowCallStack pointer `x18` across `fork()` after legacy pre-A10 `libGLES_mali.so` preload clobbers `x18` | `src/scs-restore/` + `patchelf` |
| **11** | Widevine DRM 1.1 (`libdexfile.so` stub) | Supplies isolated 32-bit `art::` ABI symbols for legacy `/vendor/preavs/lib/libunwindstack.so` and orders `LD_LIBRARY_PATH` so ART & `libdl.so` are never shadowed | `src/widevine-libdexfile-stub/` + `patches/init/` |
| **12** | Local Audio (`android.hardware.audio@5.0-bridge`) | Standalone zero-CFI C `/dev/hwbinder` bridge translating Android 17 `@5.0` Audio & Effect calls to stock vendor `@4.0` HALs (including 64B→8B `SinkMetadata` translation) | `src/audio-hidl5-to-4-bridge/`, `patches/vintf/`, `patches/selinux/` |
| **13** | Telephony / RIL (`android.hardware.radio@1.4-bridge`) | Standalone zero-CFI C `/dev/hwbinder` bridge translating Android 17 `@1.4` `IRadio`/`IRadioResponse`/`IRadioIndication` calls to stock vendor `@1.1` HALs (`slot1`/`slot2`), bridging VoLTE calls via vendor `IRadioIms` (`rildi`/`rildi2`), and remapping IMS SMS `RadioTechnologyFamily` (`1/2 <-> 0/1`) | `src/radio-hidl14-to-11-bridge/`, `patches/vintf/`, `patches/selinux/`, `patches/init/` |
| **14** | `/system/bin/power-mode-monitor.sh` | Early-exits on `kirin970`/`hi3670` so the MTK-only monitor cannot spin a core running `logcat -b all -d -e setMode` | `patches/rw-system/power-mode-monitor-kirin970.patch` |

---

## Building from Source

### Prerequisites (Host Linux x86_64)

- `clang` (14+, supporting `--target=aarch64-linux-android35` and `--target=armv7a-linux-androideabi28`)
- Cross linker for AArch64 ELF (`aarch64-linux-gnu-ld` from Linaro / Debian `binutils-aarch64-linux-gnu`, or `ld.lld`)
- Python 3.8+, `make`, `e2fsprogs` (`debugfs`, `e2fsck`, `resize2fs`), `patchelf`, `patch`, `7z`
- Optional for automatic EROFS CAPEX/APEX unpacking in `patch_gsi.py`: `erofs-utils` (`extract.erofs` / `fsck.erofs`) or root `mount -o loop,ro`
- Two shared libraries pulled from **your own** Android 17 GSI / device (used solely as link-time symbol tables; never copied into your output or this repo):
  - `libc.so` from `/apex/com.android.runtime/lib64/bionic/libc.so`
  - `liblog.so` from `/system/lib64/liblog.so`

### Compile All Four Native Targets

```bash
export LIBC=/path/to/pulled/libc.so
export LIBLOG=/path/to/pulled/liblog.so

make -C src/scs-restore LIBC="$LIBC"
make -C src/widevine-libdexfile-stub
make -C src/audio-hidl5-to-4-bridge LIBC="$LIBC" LIBLOG="$LIBLOG"
make -C src/radio-hidl14-to-11-bridge LIBC="$LIBC" LIBLOG="$LIBLOG"
```

Outputs produced locally:
- `src/scs-restore/libscs_restore.so`
- `src/widevine-libdexfile-stub/libdexfile.so`
- `src/audio-hidl5-to-4-bridge/android.hardware.audio@5.0-bridge`
- `src/radio-hidl14-to-11-bridge/android.hardware.radio@1.4-bridge`

---

## Patching an Android 17 EXT4 GSI Image

1. Obtain an uncompressed Android 17 `EXT4` GSI image (e.g., `lineage-24.0-20261210-UNOFFICIAL-EXT4-arm64_buN4.img`).
2. Ensure enough free blocks exist in the image (add ~250 MiB headroom if unpacking GMS):
   ```bash
   cp lineage-24.0-*.img system_patched.img
   e2fsck -fy system_patched.img
   resize2fs system_patched.img 2950M
   ```
3. Run the offline patcher:
   ```bash
   python3 scripts/patch_gsi.py --image system_patched.img
   e2fsck -fy system_patched.img
   ```
   *(Optional flags: `--dry-run`, `--scs-restore`, `--libdexfile`, `--audio-bridge`, `--radio-bridge`, `--netd-resolv`, `--skip-gms`, `--skip-virt`, `--trim-unused-vndk`, `--enable-adb-root`.)*

---

## Flashing via SHRP Recovery

> Always back up `nvme`, `oeminfo`, and stock `kernel`/`vbmeta` before flashing any custom ROM. Never flash stock images with `fastboot` on locked EMUI 10+/HarmonyOS 2.0 bootloaders; downgrade to EMUI 9.1 first if your bootloader blocks `fastboot flash`.

Boot your Kirin 970 device into SHRP recovery (unplug USB, hold **Vol-Up + Power**), plug in USB, and run:

```bash
./scripts/flash_shrp.sh system_patched.img
```

This script touches **only** `/dev/block/by-name/system`, streams in 256 MiB chunks so recovery `tmpfs` never runs out of memory, and runs `e2fsck` + `resize2fs` to expand the filesystem to the full partition size.

If coming from EMUI/HarmonyOS or Android 14, format `userdata` (clean F2FS wipe in SHRP) before rebooting:

```bash
adb reboot
```

---

## Live Hot-Patch & Verification (Already on Android 17)

If a Kirin 970 device is already running this Android 17 GSI with **Rooted debugging** enabled, you can deploy the VoLTE `IRadioIms`, IMS SMS enum, CredMan post-boot, and USB ConfigFS fixes without reflashing the full `system` image:

```bash
make -C src/radio-hidl14-to-11-bridge LIBC="$LIBC" LIBLOG="$LIBLOG"
./scripts/deploy_live.sh --dry-run    # Pull live files, show diffs, validate SELinux with secilc
./scripts/deploy_live.sh              # Atomic install + reboot (use --no-reboot to defer)
./scripts/verify_device.sh            # Read-only check of SELinux, USB, CredMan, and IMS/RIL logs
```

`deploy_live.sh` always compiles the candidate `system_ext_sepolicy.cil` with `secilc` on-device and aborts before remounting `/` if policy compilation fails.

---

## Known Notes & Limitations

- **Android 17 Linux Terminal / AVF / KVM Hardware Limitation**: Kirin 970's bootloader loads Huawei's signed closed-source **HHEE** hypervisor at EL2 (`load_hhee: new psci_method is hvc`), running Linux `4.9.148` at EL1. In addition, `/proc/config.gz` has `# CONFIG_KVM is not set`, `# CONFIG_VSOCKETS is not set`, `# CONFIG_VHOST_NET is not set`, and `# CONFIG_NAMESPACES is not set`. Native Android 17 Linux Terminal (AVF/`crosvm`) cannot run on stock Kirin 970; use a root Debian `chroot` (native speed) or software `QEMU` TCG if a Linux environment is needed.
- **SHRP vs Huawei eRecovery**: Holding **Vol-Up + Power** while USB is attached boots Huawei's stock **eRecovery** (`erecovery_ramdisk`). Always unplug USB first, hold **Vol-Up + Power** until entering SHRP (`recovery_ramdisk`), and plug USB back in afterwards.
- **SIM Card Hot-Plug**: Like other Treble GSIs on Kirin 970 EMUI 9.1 RIL blobs, inserting a SIM card while powered on may require a reboot to initialize baseband state cleanly.
- **Byte-Pattern Matching Scope**: `scripts/binary_patches.py` uses unique AArch64 context signatures verified against `lineage-24.0-20261210-UNOFFICIAL-EXT4-arm64_buN4.img`. Newer GSI snapshots that recompile `init`, `vold`, `apexd`, or `libnetd_resolv.so` with different compiler output will trigger an explicit `MISMATCH` error rather than corrupting binaries.

## License

All original source code, scripts, patches, and documentation in this repository are licensed under the **Apache License 2.0**. See [LICENSE](LICENSE).

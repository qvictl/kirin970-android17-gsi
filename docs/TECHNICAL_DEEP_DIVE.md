# Technical Deep Dive: Kirin 970 on Android 17 (LineageOS 24.0)

This document explains the root causes and binary/system design behind the most non-obvious bring-up failures when pairing an Android 17 (API 37 / LineageOS 24.0) userspace with a stock **Linux `4.9.148`** kernel and **EMUI 9.1** Kirin 970 vendor HALs.

---

## 1. Bluetooth Crash: Pre-Android 10 `libGLES_mali.so` vs ARM64 ShadowCallStack (`x18`)

### Symptom
`com.android.bluetooth` (and potentially other system processes forked from `zygote64`) crashed immediately on startup with a `SIGSEGV` inside `android::hardware::bluetooth::...` / ART prologue code touching register `x18` while `x18` held invalid garbage (`0x0` or corrupted pointer) or pointed outside any mapped ShadowCallStack page.

### Root Cause
- Android 17 AArch64 platform binaries and APEX modules are compiled with Clang's **ShadowCallStack (`-fsanitize=shadow-call-stack`)**, which treats **`x18`** as a platform-reserved pointer (`stp x30, [x18], #8` on function entry; `ldr x30, [x18, #-8]!` on return).
- Kirin 970's stock EMUI 9.1 GPU driver (`/vendor/lib64/egl/libGLES_mali.so`, compiled years before Android 10 standardized `x18` reservation on AArch64) uses **`x18` as an ordinary scratch register**.
- During early `zygote64` preload (`OpenGL` initialization), `libGLES_mali.so` clobbers `x18`. Because Zygote forks child app/system processes while keeping `x18` polluted, child processes such as `com.android.bluetooth` either dereference garbage through `[x18]` or fail as soon as SCS return addresses are popped.

### Solution (`src/scs-restore/libscs_restore.c`)
1. Compiled with `-fno-sanitize=shadow-call-stack` and `-ffreestanding` so the constructor itself never emits `str x30, [x18], #8`!
2. On `.init_array`, records the 16 KiB-aligned base page of `x18` (`g_saved_scs = cur & ~0x3fff`), or allocates a fallback anonymous `mmap` guard page if `x18 == 0`.
3. Registers `pthread_atfork(NULL, scs_restore_handler, scs_restore_handler)`: before/after `fork()`, if `x18` wandered outside `[g_saved_scs, g_saved_scs + 16384)`, it immediately resets `x18 = g_saved_scs`.
4. Preloaded via `patchelf --page-size 16384 --add-needed libscs_restore.so` directly on `/system/bin/app_process64` (avoiding `LD_PRELOAD` restrictions on privileged processes).

---

## 2. Hardware Widevine DRM 1.1 (`libdexfile.so` Stub + Linker Namespace Ordering)

### Symptom
`android.hardware.drm@1.1-service.widevine` (stored in `/vendor/preavs/bin/hw/`, 32-bit ARM) refused to execute with Bionic dynamic linker errors across three cascading layers:
1. Missing DT_NEEDED `libdexfile.so` required by `/vendor/preavs/lib/libunwindstack.so` (legacy EMUI 9.1 stack-unwinder bundled with vendor DRM).
2. Missing VNDK v28 C++ / HIDL libraries (`android.hardware.drm@1.0.so`, `android.hardware.drm@1.1.so`, `android.hidl.memory@1.0.so`, `libc++.so`).
3. `CANNOT LINK EXECUTABLE`: `library "libdl.so" ("/vendor/preavs/lib/libdl.so") needed or dlopened by "/system/bin/linker" is not accessible for the namespace "(default)"` / missing `android_get_application_target_sdk_version@LIBC_N` because placing `/vendor/preavs/lib` at the head of `LD_LIBRARY_PATH` let an obsolete EMUI `libdl.so` shadow `/apex/com.android.runtime/lib/bionic/libdl.so`!

### Solution (`src/widevine-libdexfile-stub/` + `patches/init/init.huawei.kirin970.rc`)
- **Minimal 32-bit ELF32 ABI stub**: `libdexfile_stub.c` exports the exact 8 `art::*` C++ mangled symbols imported (`UND`) by `/vendor/preavs/lib/libunwindstack.so`, including proper ARM32 AAPCS `sret` return handling for `DexFileLoader::Open` and `DexFile::PrettyMethod`.
- **Direct ELF32 `ET_DYN` emission (`link_elf32_so.py`)**: Builds a 4,540-byte zero-dependency (`0 DT_NEEDED`) shared object with classic SysV `DT_HASH`, `e_flags = 0x05000200` (`EF_ARM_EABI_VER5 | EF_ARM_SOFT_FLOAT`), and `DT_SONAME = libdexfile.so` — requiring no ARM32 Bionic sysroot on the build host.
- **Directory isolation + Bionic-first `LD_LIBRARY_PATH`**: Installed into `/system/phh/widevine_lib/libdexfile.so` so Zygote/ART 32-bit apps never load the stub instead of ART's real `libdexfile.so`. In `init.huawei.kirin970.rc`:
  ```rc
  setenv LD_LIBRARY_PATH /apex/com.android.runtime/lib/bionic:/vendor/preavs/lib:/vendor/wv_lib:/apex/com.android.vndk.v28/lib:/system/phh/widevine_lib
  ```
- **Zero VINTF edits required**: The vendor `/vendor/etc/vintf/manifest.xml` already declares `android.hardware.drm@1.0` & `@1.1` `ICryptoFactory/widevine` and `IDrmFactory/widevine`.

---

## 3. Local Audio (`android.hardware.audio@5.0-bridge`): Why Out-of-Process `/dev/hwbinder` Beats In-Process Shims

### Why Standard HIDL 5.0 Fails on EMUI 9.1 Kirin 970
Android 17 dropped support for Audio HIDL `4.0` (`libaudiohal@4.0.so` is absent; the minimum supported HIDL audio client in Android 17 `audioserver` is `5.0`). Meanwhile, EMUI 9.1 Kirin 970 ships `vendor.huawei.hardware.audio@4.0-service` serving `android.hardware.audio@4.0::IDevicesFactory/default` and `android.hardware.audio.effect@4.0::IEffectsFactory/default`.

### Why In-Process `.so` Shimming Failed on Android 17
Attempting an in-process C/C++ wrapper inside `/system/lib64/hw/` or modifying `libaudiohal@5.0.so` hits **Clang Control Flow Integrity (CFI)** indirect virtual-call checks (`brk #1` traps when vtables or function pointers cross compilation units outside Android 17's LTO DSO graph) and symbol version mismatches against `libhidlbase.so` / `android.hardware.audio.common@5.0.so`.

### Out-of-Process Pure C `/dev/hwbinder` Translator (`src/audio-hidl5-to-4-bridge/audio_hidl5_to_4_bridge.c`)
Instead of fighting CFI or C++ HIDL templates, we implement a **standalone AArch64 PIE daemon (`24.9 KB`)** linking **only** against `libc.so` and `liblog.so`, speaking Linux 4.9 Binder protocol v8 directly over `/dev/hwbinder`:

1. **Dual Factory Registration**: Acquires `hwservicemanager` (handle `0`) and registers `@5.0::IDevicesFactory/default` and `@5.0::IEffectsFactory/default`, while lazily holding proxy handles to the vendor `@4.0` `IDevicesFactory` and `IEffectsFactory`.
2. **Thread Pool Bootstrap (`BC_ENTER_LOOPER`)**: Spawns worker threads via `pthread_create` + `BC_ENTER_LOOPER`, and processes `BR_SPAWN_LOOPER` via `BC_REGISTER_LOOPER` so concurrent playback, capture, and effect queries never deadlock. (Critical detail fixed during development: main thread calls `BC_ENTER_LOOPER`, while `step_one_br_cmd` loops carefully through multi-command `binder_write_read` read buffers without losing trailing `BR_TRANSACTION` messages.)
3. **Wire-Compatible Pass-Through with Surgical Interface Rewriting**:
   - All returned `@4.0` binder handles (`IDevice`, `IPrimaryDevice`, `IStreamOut`, `IStreamIn`, `IEffect`, etc.) are wrapped in stateful local `proxy_obj_t` cookies with known `@5.0` target descriptors.
   - Generic `IBase` transactions (`interfaceChain`, `interfaceDescriptor`, `getHashChain`, `ping`, `getDebugInfo`, `debug`, `setHALInstrumentation`, `notifySyspropsChanged`) are answered cleanly as the expected `@5.0` interface.
   - **Targeted Struct Translation**:
     - `IStreamOut::updateSourceMetadata` / `IStreamIn::updateSinkMetadata`: Android HIDL `5.0` expanded `RecordTrackMetadata` in `SinkMetadata` from **8 bytes/element** (`@4.0`) to **64 bytes/element** (`@5.0`, adding a `DeviceAddress` + optional `hidl_string` parent/child buffer). The bridge repacks the vector scatter-gather buffers down to `@4.0` wire layout cleanly.
     - `IStreamIn::setMicrophoneDirection` & `IStreamIn::setMicrophoneFieldDimension` (`tx = 34 / 35`, introduced in `@5.0`): Cleanly returns `Status::OK` + `Result::NOT_SUPPORTED (4)` locally so `AudioFlinger` gracefully skips 5.0-only mic direction hints instead of crashing `@4.0`.
   - `FD`s (`BINDER_TYPE_FD`, e.g., FastMixer FMQ event flags & ashmem shared buffers) and nested `BINDER_TYPE_PTR` `hidl_vec` / `hidl_memory` scatter-gather objects are rewritten (`parent` index remapped where needed) and forwarded verbatim between `audioserver` and `vendor.huawei.hardware.audio@4.0-service`.
4. **SELinux Domain Integration**:
   - Runs as `u:r:hal_audio_sysbta:s0` via `/system/bin/hw/android.hardware.audio@5.0-bridge` (`hal_audio_sysbta_exec`) with minimal `binder`, `fd`, `fifo_file`, and `ashmem`/`tmpfs` allow rules between `hal_audio_sysbta` and `hal_audio_default` in `patches/selinux/kirin970_a17.cil`.

---

## 4. Storage, APEX, & Seccomp Fixes on Linux 4.9.148

- **`init` / `vold` / `apexd` (`scripts/binary_patches.py`)**: Stock Kirin 970 EMUI 9.1 partition layout has no `/metadata` partition and boots via legacy Huawei `kernel` + `vbmeta`. Four minimal AArch64 branch/return patches prevent `init`, `vold`, and `apexd` from aborting boot on missing `avb`/`dm-verity`/`/metadata` ioctls unavailable in Linux `4.9.148`.
- **APEX Flattening (`Patch #7` & `Patch #9`)**: Android 17 `com.android.virt.apex` and `com.google.android.gmssystem.prodvic.apex` ship EROFS payloads whose loop/dm-verity activation fails on `4.9.148`. Extracting virtualization JARs into `/system/framework/` (with updated protobuf classpaths) and `PrebuiltGmsCoreVic` into `/system/product/priv-app/` eliminates loop device pressure and lets GMS run out of the box.
- **`libnetd_resolv.so` eBPF Stubs (`Patch #4`)**: Android 17 DNS resolver probes modern eBPF cgroup/socket helpers that return `-ENOSYS`/`-EPERM` on Linux 4.9. Returning `0` in those two check helpers (bind-mounted at `on load-bpf-programs`) keeps DNS resolution and VPN apps (WireGuard, etc.) stable.
- **`mediacodec.policy` (`Patch #6`)**: Minijail on 4.9.148 rejects `@include` combinations or `getrandom: 1` inside Android 17's stock `mediacodec.policy`; flattening `crash_dump.arm.policy` syscalls restores hardware codec processes cleanly.

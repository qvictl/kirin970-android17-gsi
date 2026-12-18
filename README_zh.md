# Kirin 970 Android 17 (LineageOS 24.0) GSI 适配补丁与 HAL 桥接套件

[English](README.md) | [简体中文](README_zh.md) | [技术深度解析](docs/TECHNICAL_DEEP_DIVE.md)

本项目提供一套完整的开源 C 兼容垫片、进程外 `/dev/hwbinder` HIDL 桥接守护进程（音频 `5.0 → 4.0` 与基带通信 `1.4 → 1.1`）、SELinux/seccomp/init 配置补丁以及离线 EXT4 GSI 修补脚本，让 **华为/荣耀 麒麟 970（Kirin 970）** 机型在不替换原厂 **Linux `4.9.148`** 内核与 EMUI 9.1 vendor 分区的前提下，稳定点亮并日常运行 **Android 17 (`LineageOS 24.0`) GSI**。

> **开源合规说明**：本仓库**不包含任何闭源厂商二进制文件、APK、APEX 镜像或预编译产物**。所有 C 语言组件均需你在本地从源码编译（仅在链接阶段引用从你自己的设备/镜像提取的 `libc.so` 与 `liblog.so` 作为符号表），再在本地离线修补你自己的 GSI 镜像。

---

## 已验证硬件与系统基线

| 项目 | 实测详情 |
| :--- | :--- |
| **验证机型** | 荣耀 Play（`COR-AL00` / `COR-AL10`，海思麒麟 970 / `hi3670`，UFS 闪存） |
| **底层环境** | EMUI 9.1 原厂 vendor 与内核（`Linux 4.9.148`，原厂 `boot`/`kernel`/`vbmeta` 保持不动） |
| **目标系统** | `lineage-24.0-20261210-UNOFFICIAL-EXT4-arm64_buN4.img`（Android 17，含 TrebleDroid + RestlessOS 4.9 补丁） |
| **Recovery** | 麒麟 970 UFS 版 SHRP / TWRP（`system` 分区约 2.765 GiB） |
| **冷启动耗时** | 约 21 秒完成 `BOOT_COMPLETED`（`sys.boot_completed=1`） |

### 实机各子系统状态

| 子系统 | 状态 | 方案说明 |
| :--- | :---: | :--- |
| **启动链（`init` / `vold` / `apexd`）** | ✅ 正常 | 二进制绕过补丁（#1–#3）+ 华为 `/sec_storage` init 与 `rw-system.sh`（#5） |
| **Wi-Fi / 蜂窝网络 / DNS / VPN** | ✅ 正常 | `libnetd_resolv.so` eBPF 桩补丁（#4），在 `load-bpf-programs` 阶段 bind-mount 覆盖 |
| **本地音频（扬声器、麦克风、音效）** | ✅ 正常 | 零 CFI 进程外 C 语言 `/dev/hwbinder` HIDL `5.0 <-> 4.0` 桥接服务（#12） |
| **基带通信 / RIL（`IRadio` 与 `IRadioIms`）** | ✅ 正常 | 零 CFI 进程外 C 语言 `/dev/hwbinder` HIDL `1.4 <-> 1.1` 桥接服务（#13），含厂商 `IRadioIms` VoLTE 通话桥接与 IMS 短信 `RadioTechnologyFamily` 枚举重映射 |
| **CPU 空闲功耗与温控** | ✅ 正常 | 禁用 MTK 专用 `power-mode-monitor.sh`（#14）并消除 `PhoneSwitcher` 死循环，整机空闲率恢复至 `~98%` |
| **蓝牙（Bluetooth）** | ✅ 正常 | 向 `app_process64` 注入 `libscs_restore.so`，在 `fork()` 前后恢复被旧 Mali 驱动破坏的 `x18` ShadowCallStack 指针（#10） |
| **硬件 Widevine DRM 1.1** | ✅ 正常 | 隔离 32 位 `libdexfile.so` ABI 桩库（#11）+ Bionic 优先 `LD_LIBRARY_PATH` 排序 + VNDK v28 |
| **Google 基础服务（GMS）** | ✅ 正常 | 将 `gmssystem` APEX 解包平铺至 `/system/product/priv-app`，绕过 4.9 内核 loop 挂载限制（#9） |
| **硬件媒体编解码（`mediacodec`）** | ✅ 正常 | 展开 `@include crash_dump.arm.policy` 并移除 4.9 seccomp 不兼容的 `getrandom: 1`（#6） |
| **相机 / 传感器 / 指纹** | ✅ 正常 | 后置/前置双摄（`2` 个摄像头 ID）、`19` 个硬件传感器、指纹识别 HAL（零崩溃） |
| **USB ADB / MTP** | ✅ 正常 | `init.usb.configfs.rc` 切换前解绑 `UDC "none"` 并清理 `f1/f2/f3`，`init.huawei.kirin970.rc` 恢复 `stop adbd` 竞态，`rw-system.sh` 兜底 `none` 状态并修复 `/dev/block/sdd19` `misc_block_device` 标签（#5） |
| **Passkey / 凭据管理器** | ✅ 正常 | 通过 `kirin970-post-boot.sh` 初始化默认 GMS CredMan / Autofill 提供商（不覆盖用户自定义配置）（#5） |

---

## 全部 14 项补丁清单（Patches #1 – #14）

| 编号 | 模块/位置 | 解决的核心问题 | 对应文件 |
| :---: | :--- | :--- | :--- |
| **#1** | `/system/bin/init` | 跳过与 EMUI 9.1 原厂 `kernel` + `vbmeta` 冲突的二级阶段 AVB/dm-verity 校验拦截 | `scripts/binary_patches.py`（`init`） |
| **#2** | `/system/bin/vold` | 绕过缺少 `/metadata` 分区及 storage checkpoint 导致的启动崩溃 | `scripts/binary_patches.py`（`vold`） |
| **#3** | `/system/bin/apexd` | 跳过 Linux 4.9.148 下 APEX dm-verity 根摘要校验失败 | `scripts/binary_patches.py`（`apexd`） |
| **#4** | `libnetd_resolv.so` | 将依赖高版本内核 eBPF 的两个 cgroup/socket 校验直接返回 0 并于启动期 bind-mount | `scripts/binary_patches.py`（`libnetd_resolv`） |
| **#5** | `init.huawei.kirin970.rc`、SELinux、`rw-system.sh`、`vndk-detect`、`init.usb.configfs.rc` | 创建 `/modem_log`、`/preavs`、`/splash2` 挂载点，挂载 `/sec_storage`、建全华为 `/data` 目录、在 4.9 上关闭 FUSE-BPF、增强 `vndk-detect` 与 `sdd19` 标签（预留可选 `/system/phh/libSmartAE.so` 挂钩）、补全 USB ConfigFS 清理（`UDC "none"` + `rm f1/f2/f3`）与 `adbd` 竞态恢复及 `persist.sys.usb.config=none` 兜底、通过 `kirin970-post-boot.sh` 初始化默认 GMS CredMan/Autofill 提供商，并追加麒麟 + 桥接 CIL 策略（含 `default_hisi_hwservice`） | `patches/init/`、`patches/selinux/`、`patches/rw-system/`、`patches/usb/` |
| **#6** | `mediacodec.policy` | 内联 `crash_dump.arm.policy` 的 17 条系统调用并移除 `getrandom: 1` | `patches/seccomp/mediacodec.policy.patch` |
| **#7** | `com.android.virt.apex` | 解包 `framework-virtualization.jar` 与 `service-virtualization.jar` 到 `/system/framework/` 并改写 protobuf 类路径 | `scripts/patch_gsi.py` |
| **#8** | ~~空音频占位~~ | **已被 #12 彻底取代并移除**，无需任何静音伪 HAL | — |
| **#9** | `com.google.android.gmssystem.prodvic.apex` | 将 `PrebuiltGmsCoreVic.apk` 及权限/系统配置 XML 直接解包到 `/system/product/`，避免 APEX 挂载失败 | `scripts/patch_gsi.py` |
| **#10** | 蓝牙（`app_process64` + `libscs_restore.so`） | 在 Android 10 之前的闭源 `libGLES_mali.so` 污染 `x18` 后，于每次 `fork()` 自动恢复 `app_process64` 的 16 KiB ShadowCallStack | `src/scs-restore/` + `patchelf` |
| **#11** | Widevine DRM 1.1（`libdexfile.so` 桩） | 为 `/vendor/preavs/lib/libunwindstack.so` 在隔离目录提供 8 个 32 位 `art::` ABI 导出符号，并按 Bionic → preavs → VNDK v28 → stub 排序 `LD_LIBRARY_PATH` | `src/widevine-libdexfile-stub/`、`patches/init/` |
| **#12** | 本地真音频（`android.hardware.audio@5.0-bridge`） | 自研零 CFI 依赖纯 C 进程外 `/dev/hwbinder` 桥接器，将 Android 17 Audio/Effect `@5.0` 调用实时翻译为原厂 `@4.0` HAL（含 `SinkMetadata` 64B→8B 重打包） | `src/audio-hidl5-to-4-bridge/`、`patches/vintf/`、`patches/selinux/` |
| **#13** | 基带 RIL 桥接（`android.hardware.radio@1.4-bridge`） | 自研零 CFI 依赖纯 C 进程外 `/dev/hwbinder` 桥接器，将 Android 17 `@1.4` `IRadio`/`IRadioResponse`/`IRadioIndication` 实时翻译为原厂 `@1.1` HAL（`slot1`/`slot2`），桥接厂商 `IRadioIms`（`rildi`/`rildi2`）解决 VoLTE 通话，并重映射 IMS 短信 `RadioTechnologyFamily`（`1/2 <-> 0/1`） | `src/radio-hidl14-to-11-bridge/`、`patches/vintf/`、`patches/selinux/`、`patches/init/` |
| **#14** | `/system/bin/power-mode-monitor.sh` | 在 `kirin970`/`hi3670` 上提前退出，防止该 MTK 专用脚本反复全量拉取 `logcat -b all -d -e setMode` 吃满单核并拖慢 `logd` | `patches/rw-system/power-mode-monitor-kirin970.patch` |

---

## 本地从源码编译

### 宿主机依赖（Linux x86_64）

- `clang`（14+，需支持 `--target=aarch64-linux-android35` 与 `--target=armv7a-linux-androideabi28`）
- AArch64 ELF 链接器（Linaro `aarch64-linux-gnu-ld`、系统 `binutils-aarch64-linux-gnu` 或 `ld.lld`）
- Python 3.8+、`make`、`e2fsprogs`（`debugfs`、`e2fsck`、`resize2fs`）、`patchelf`、`patch`、`7z`
- 可选（用于在 `patch_gsi.py` 中自动解包 EROFS 格式 `.apex`/`.capex`）：`erofs-utils`（`extract.erofs` / `fsck.erofs`）或具备 `sudo mount -o loop,ro` 权限
- 从你自己的 Android 17 GSI / 手机中提取以下两个共享库（仅用于动态链接解析，不会被打包进仓库）：
  - `/apex/com.android.runtime/lib64/bionic/libc.so`
  - `/system/lib64/liblog.so`

### 编译命令

```bash
export LIBC=/path/to/pulled/libc.so
export LIBLOG=/path/to/pulled/liblog.so

make -C src/scs-restore LIBC="$LIBC"
make -C src/widevine-libdexfile-stub
make -C src/audio-hidl5-to-4-bridge LIBC="$LIBC" LIBLOG="$LIBLOG"
make -C src/radio-hidl14-to-11-bridge LIBC="$LIBC" LIBLOG="$LIBLOG"
```

---

## 离线修补 Android 17 EXT4 GSI 镜像

1. 准备解压后的 Android 17 `EXT4` 格式 GSI（如 `lineage-24.0-20261210-UNOFFICIAL-EXT4-arm64_buN4.img`）。
2. 为镜像扩容预留约 250 MiB 空间（用于平铺 GMS 与新加系统文件）：
   ```bash
   cp lineage-24.0-*.img system_patched.img
   e2fsck -fy system_patched.img
   resize2fs system_patched.img 2950M
   ```
3. 执行离线补丁工具：
   ```bash
   python3 scripts/patch_gsi.py --image system_patched.img
   e2fsck -fy system_patched.img
   ```
   *（可选参数：`--dry-run`、`--scs-restore`、`--libdexfile`、`--audio-bridge`、`--radio-bridge`、`--netd-resolv`、`--skip-gms`、`--skip-virt`、`--trim-unused-vndk`、`--enable-adb-root`。）*

---

## 通过 SHRP Recovery 刷入

> 刷机前请务必备份好 `nvme`、`oeminfo` 以及原厂 `kernel`/`vbmeta`。鸿蒙 2.0 / EMUI 10+ 机型若未降级 EMUI 9.1 且原生 Fastboot 拦截 `flash`，请先降级或确认已在可刷写环境后再使用 SHRP。

拔掉 USB 数据线，长按 **音量上 + 电源键** 进入 SHRP Recovery 后插上 USB，运行：

```bash
./scripts/flash_shrp.sh system_patched.img
```

该脚本**仅刷写 `/dev/block/by-name/system` 分区**，采用 256 MiB 分片传输避免 Recovery 内存盘溢满，刷完自动执行 `e2fsck` 与 `resize2fs` 扩展分区。如果是跨大版本升级，首次启动前请先在 SHRP 中完整格式化 `userdata`（Iceows F2FS）。

---

## 已在 Android 17 上在线热部署与自检

若设备已运行本套 Android 17 GSI 且开启了 **Root 调试（Rooted debugging）**，无需整包重刷 `system`，可直接安全热更新 VoLTE `IRadioIms`、IMS 短信枚举、CredMan 默认值与 USB ConfigFS 修复：

```bash
make -C src/radio-hidl14-to-11-bridge LIBC="$LIBC" LIBLOG="$LIBLOG"
./scripts/deploy_live.sh --dry-run    # 拉取实机文件、展示 diff 并执行设备端 secilc 校验
./scripts/deploy_live.sh              # 原子部署并重启（加 --no-reboot 可延后重启）
./scripts/verify_device.sh            # 只读检查 SELinux、USB、CredMan 与 IMS/RIL 状态
```

`deploy_live.sh` 会先在设备端用 `secilc` 编译校验合并后的 `system_ext_sepolicy.cil`，失败则不会挂载读写 `/` 或覆盖任何文件。

---

## 已知限制与注意事项

- **Android 17 原生 Linux 终端（AVF / KVM）硬件限制**：麒麟 970 启动链加载了华为签名的闭源 Hypervisor **HHEE** 占据 EL2（`load_hhee: new psci_method is hvc`），Linux `4.9.148` 内核只能运行在 EL1；同时 `/proc/config.gz` 中 `# CONFIG_KVM is not set`、`# CONFIG_VSOCKETS is not set`、`# CONFIG_VHOST_NET is not set`、`# CONFIG_NAMESPACES is not set`。因此原生 AVF 虚拟机无法运行；如需 Linux 环境可使用 Root Debian `chroot`（原速）或软件 `QEMU` TCG。
- **SHRP 与华为 eRecovery 区分**：插着 USB 线按 **音量上 + 电源键** 会进入原厂中文「系统恢复（eRecovery）」；必须**先拔掉 USB 线**再按 **音量上 + 电源键** 才会进入 SHRP（`recovery_ramdisk`）。
- **SIM 卡热插拔**：与其它 EMUI 9.1 麒麟 970 Treble GSI 一致，开机状态下插入 SIM 卡通常需要重启一次才能完整初始化基带。

## 开源许可

本仓库中的所有自研 C 源码、脚本、补丁与文档均采用 **Apache License 2.0** 协议开源，详见 [LICENSE](LICENSE)。

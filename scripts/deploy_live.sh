#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Safe, secilc-validated atomic live hot-patcher for an already-booted rooted
# Kirin 970 device running Android 17 (LineageOS 24.0 GSI).

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ADB_BIN="${ADB:-adb}"
SERIAL="${ANDROID_SERIAL:-}"
RADIO_BRIDGE="${REPO_ROOT}/src/radio-hidl14-to-11-bridge/android.hardware.radio@1.4-bridge"
DRY_RUN=0
DO_REBOOT=1

usage() {
    cat <<'EOF'
Usage: deploy_live.sh [options]

Options:
  --serial <sn>           Target ADB device serial (or set ANDROID_SERIAL)
  --adb <path>            Path to adb binary (default: adb)
  --radio-bridge <path>   Path to compiled android.hardware.radio@1.4-bridge
  --dry-run               Pull, patch, diff, and run secilc without modifying /
  --no-reboot             Do not reboot after deploying files
  -h, --help              Show this help
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --serial) SERIAL="$2"; shift 2 ;;
        --adb) ADB_BIN="$2"; shift 2 ;;
        --radio-bridge) RADIO_BRIDGE="$2"; shift 2 ;;
        --dry-run) DRY_RUN=1; shift ;;
        --no-reboot) DO_REBOOT=0; shift ;;
        -h|--help) usage; exit 0 ;;
        *) echo "ERROR: Unknown argument: $1" >&2; usage >&2; exit 1 ;;
    esac
done

ADB=("$ADB_BIN")
if [[ -n "$SERIAL" ]]; then
    ADB+=(-s "$SERIAL")
fi

if [[ ! -f "$RADIO_BRIDGE" ]]; then
    echo "ERROR: Built radio bridge not found: $RADIO_BRIDGE" >&2
    echo "Build it first: make -C src/radio-hidl14-to-11-bridge LIBC=/path/to/libc.so LIBLOG=/path/to/liblog.so" >&2
    exit 1
fi

echo "[1/5] Checking ADB root access..."
ROOT_OUT="$("${ADB[@]}" root 2>&1 || true)"
if echo "$ROOT_OUT" | grep -qi "disabled by system setting"; then
    echo "ERROR: $ROOT_OUT" >&2
    echo "Enable Settings -> System -> Developer options -> Rooted debugging and retry." >&2
    exit 1
fi
sleep 1
"${ADB[@]}" wait-for-device
UID_OUT="$("${ADB[@]}" shell id -u | tr -d '\r')"
if [[ "$UID_OUT" != "0" ]]; then
    echo "ERROR: Expected uid=0 after adb root, got uid=${UID_OUT:-unknown}" >&2
    exit 1
fi

TMP_DIR="$(mktemp -d)"
REMOTE_STAGE="/data/local/tmp/k970_deploy_$$"
trap 'rm -rf "$TMP_DIR"; "${ADB[@]}" shell "rm -rf $REMOTE_STAGE /data/local/tmp/test_policy_$$" >/dev/null 2>&1 || true' EXIT

mkdir -p "$TMP_DIR/live" "$TMP_DIR/out"

echo "[2/5] Pulling live system files..."
for pair in \
    "/system/system_ext/etc/selinux/system_ext_sepolicy.cil:system_ext_sepolicy.cil" \
    "/system/system_ext/etc/selinux/system_ext_file_contexts:system_ext_file_contexts" \
    "/system/bin/rw-system.sh:rw-system.sh" \
    "/system/etc/init/hw/init.usb.configfs.rc:init.usb.configfs.rc"; do
    remote="${pair%%:*}"
    localf="${pair##*:}"
    "${ADB[@]}" exec-out cat "$remote" > "$TMP_DIR/live/$localf"
    cp "$TMP_DIR/live/$localf" "$TMP_DIR/out/$localf"
done

echo "[3/5] Applying idempotent patches locally..."
# SELinux CIL rule for vendor IRadioIms (default_hisi_hwservice)
CIL_RULE='(allow hal_radio_bridge default_hisi_hwservice (hwservice_manager (find)))'
if ! grep -qF "$CIL_RULE" "$TMP_DIR/out/system_ext_sepolicy.cil"; then
    printf '\n%s\n' "$CIL_RULE" >> "$TMP_DIR/out/system_ext_sepolicy.cil"
fi

# file_contexts entry for kirin970-post-boot.sh
FC_LINE='/system/bin/kirin970-post-boot\.sh u:object_r:phhsu_exec:s0'
if ! grep -qF "$FC_LINE" "$TMP_DIR/out/system_ext_file_contexts"; then
    printf '%s\n' "$FC_LINE" >> "$TMP_DIR/out/system_ext_file_contexts"
fi

# rw-system.sh persist.sys.usb.config=none guard
python3 - "$TMP_DIR/out/rw-system.sh" <<'PY'
import sys
from pathlib import Path

p = Path(sys.argv[1])
txt = p.read_text()
old = 'if [ -z "$usb_cfg" ] || [ "$usb_cfg" = "manufacture,adb" ]; then'
new = 'if [ -z "$usb_cfg" ] || [ "$usb_cfg" = "manufacture,adb" ] || [ "$usb_cfg" = "none" ]; then'
if new in txt:
    pass
elif old in txt:
    p.write_text(txt.replace(old, new, 1))
else:
    print("WARNING: persist.sys.usb.config guard not found in rw-system.sh; leaving unchanged", file=sys.stderr)
PY

# init.usb.configfs.rc teardown patch
USB_PATCH="${REPO_ROOT}/patches/usb/init.usb.configfs.patch"
if grep -qF 'write /config/usb_gadget/g1/UDC "none"' "$TMP_DIR/out/init.usb.configfs.rc"; then
    echo "  -> init.usb.configfs.rc already contains UDC teardown"
elif patch --dry-run -s -u "$TMP_DIR/out/init.usb.configfs.rc" "$USB_PATCH" >/dev/null 2>&1; then
    patch -s -u "$TMP_DIR/out/init.usb.configfs.rc" "$USB_PATCH"
else
    echo "ERROR: $USB_PATCH does not apply cleanly to live init.usb.configfs.rc" >&2
    exit 1
fi

cp "$RADIO_BRIDGE" "$TMP_DIR/out/android.hardware.radio@1.4-bridge"
cp "${REPO_ROOT}/patches/init/init.huawei.kirin970.rc" "$TMP_DIR/out/init.huawei.kirin970.rc"
cp "${REPO_ROOT}/patches/init/kirin970-post-boot.sh" "$TMP_DIR/out/kirin970-post-boot.sh"

echo "=== Planned text diffs ==="
for f in system_ext_sepolicy.cil system_ext_file_contexts rw-system.sh init.usb.configfs.rc; do
    diff -u "$TMP_DIR/live/$f" "$TMP_DIR/out/$f" || true
done

echo "[4/5] Validating candidate system_ext_sepolicy.cil with secilc on device..."
"${ADB[@]}" shell "mkdir -p $REMOTE_STAGE"
"${ADB[@]}" push "$TMP_DIR/out/system_ext_sepolicy.cil" "$REMOTE_STAGE/system_ext_sepolicy.cil" >/dev/null
"${ADB[@]}" shell "
set -eu
VERS=\$(cat /vendor/etc/selinux/plat_sepolicy_vers.txt)
CILS=\"\"
for f in \
  /system/etc/selinux/plat_sepolicy.cil \
  /system/etc/selinux/mapping/\$VERS.cil \
  /system/etc/selinux/mapping/\$VERS.compat.cil \
  $REMOTE_STAGE/system_ext_sepolicy.cil \
  /system/system_ext/etc/selinux/mapping/\$VERS.cil \
  /system/system_ext/etc/selinux/mapping/\$VERS.compat.cil \
  /system/product/etc/selinux/product_sepolicy.cil \
  /system/product/etc/selinux/mapping/\$VERS.cil \
  /vendor/etc/selinux/plat_pub_versioned.cil \
  /vendor/etc/selinux/vendor_sepolicy.cil \
  /odm/etc/selinux/odm_sepolicy.cil; do
  if [ -f \"\$f\" ]; then CILS=\"\$CILS \$f\"; fi
done
secilc -M true -G -N -c 30 -m -O -o /data/local/tmp/test_policy_$$ -f /dev/null \$CILS
rm -f /data/local/tmp/test_policy_$$
echo 'secilc validation passed (RC=0)'
"

if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "[5/5] Dry-run requested; / was NOT modified."
    exit 0
fi

echo "[5/5] Remounting / rw and installing 7 files atomically..."
for f in android.hardware.radio@1.4-bridge system_ext_file_contexts init.huawei.kirin970.rc kirin970-post-boot.sh init.usb.configfs.rc rw-system.sh; do
    "${ADB[@]}" push "$TMP_DIR/out/$f" "$REMOTE_STAGE/$f" >/dev/null
done

"${ADB[@]}" shell "
set -eu
mount -o remount,rw /
install_one() {
    src=\$1
    dst=\$2
    mode=\$3
    owner=\$4
    ctx=\$5
    tmp=\"\${dst}.k970tmp\"
    cp -f \"\$src\" \"\$tmp\"
    chown \"\$owner\" \"\$tmp\"
    chmod \"\$mode\" \"\$tmp\"
    chcon \"\$ctx\" \"\$tmp\"
    mv -f \"\$tmp\" \"\$dst\"
}
D=$REMOTE_STAGE
install_one \"\$D/android.hardware.radio@1.4-bridge\" /system/bin/hw/android.hardware.radio@1.4-bridge 0755 root:shell u:object_r:hal_radio_bridge_exec:s0
install_one \"\$D/system_ext_sepolicy.cil\" /system/system_ext/etc/selinux/system_ext_sepolicy.cil 0644 root:root u:object_r:system_file:s0
install_one \"\$D/system_ext_file_contexts\" /system/system_ext/etc/selinux/system_ext_file_contexts 0644 root:root u:object_r:file_contexts_file:s0
install_one \"\$D/init.huawei.kirin970.rc\" /system/etc/init/init.huawei.kirin970.rc 0644 root:root u:object_r:system_file:s0
install_one \"\$D/kirin970-post-boot.sh\" /system/bin/kirin970-post-boot.sh 0755 root:shell u:object_r:phhsu_exec:s0
install_one \"\$D/init.usb.configfs.rc\" /system/etc/init/hw/init.usb.configfs.rc 0644 root:root u:object_r:system_file:s0
install_one \"\$D/rw-system.sh\" /system/bin/rw-system.sh 0755 root:shell u:object_r:phhsu_exec:s0
sync
ls -laZ \
  /system/bin/hw/android.hardware.radio@1.4-bridge \
  /system/system_ext/etc/selinux/system_ext_sepolicy.cil \
  /system/system_ext/etc/selinux/system_ext_file_contexts \
  /system/etc/init/init.huawei.kirin970.rc \
  /system/bin/kirin970-post-boot.sh \
  /system/etc/init/hw/init.usb.configfs.rc \
  /system/bin/rw-system.sh
mount -o remount,ro / || true
"

if [[ "$DO_REBOOT" -eq 1 ]]; then
    echo "Rebooting device..."
    "${ADB[@]}" reboot
else
    echo "Deploy complete (--no-reboot). Reboot manually to activate all patches."
fi

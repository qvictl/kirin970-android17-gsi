#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Read-only post-boot verification script for Kirin 970 Android 17 GSI devices.

set -euo pipefail

ADB_BIN="${ADB:-adb}"
SERIAL="${ANDROID_SERIAL:-}"

usage() {
    cat <<'EOF'
Usage: verify_device.sh [options]

Options:
  --serial <sn>    Target ADB device serial (or set ANDROID_SERIAL)
  --adb <path>     Path to adb binary (default: adb)
  -h, --help       Show this help
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --serial) SERIAL="$2"; shift 2 ;;
        --adb) ADB_BIN="$2"; shift 2 ;;
        -h|--help) usage; exit 0 ;;
        *) echo "ERROR: Unknown argument: $1" >&2; usage >&2; exit 1 ;;
    esac
done

ADB=("$ADB_BIN")
if [[ -n "$SERIAL" ]]; then
    ADB+=(-s "$SERIAL")
fi

"${ADB[@]}" shell '
echo "=== SYSTEM ==="
printf "boot_completed=%s\n" "$(getprop sys.boot_completed)"
printf "selinux=%s\n" "$(getenforce)"
printf "radio_bridge=%s\n" "$(getprop init.svc.system.radio-hal-bridge)"
printf "adbd=%s\n" "$(getprop init.svc.adbd)"
printf "sim_state=%s\n" "$(getprop gsm.sim.state)"
printf "network_type=%s\n" "$(getprop gsm.network.type)"

echo "=== USB ==="
printf "sys.usb.config=%s\n" "$(getprop sys.usb.config)"
printf "sys.usb.state=%s\n" "$(getprop sys.usb.state)"
printf "persist.sys.usb.config=%s\n" "$(getprop persist.sys.usb.config)"
printf "UDC=%s\n" "$(cat /config/usb_gadget/g1/UDC 2>/dev/null || echo unreadable)"

echo "=== CREDMAN ==="
printf "credential_service_primary=%s\n" "$(settings get secure credential_service_primary 2>/dev/null)"
printf "credential_service=%s\n" "$(settings get secure credential_service 2>/dev/null)"
printf "autofill_service=%s\n" "$(settings get secure autofill_service 2>/dev/null)"

echo "=== RADIO_BRIDGE_LOG ==="
logcat -b all -d -s RadioHidlBridge:* 2>/dev/null | tail -n 20 || true

echo "=== SMS_IMS_FORMAT ==="
logcat -b radio -d 2>/dev/null | grep -iE "IMS registration state|SmsDispatchersController.*format" | tail -n 10 || echo NONE

echo "=== AVC_DENIED ==="
logcat -b all -d 2>/dev/null | grep "avc: denied" | grep -v "I adbd" | grep -E "hal_radio_bridge|kirin970-post-boot" | tail -n 10 || echo NONE

echo "=== DMESG_USB_ERRORS ==="
dmesg 2>/dev/null | grep -iE "symlink\(\) failed|Device or resource busy|UDC.*fail" | tail -n 10 || echo NONE
'

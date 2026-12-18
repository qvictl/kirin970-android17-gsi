#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Safe SHRP recovery flasher for Kirin 970 Android 17 GSI.
# Touches ONLY /dev/block/by-name/system (never boot, kernel, vbmeta, oeminfo, nvme, or userdata).

set -euo pipefail

IMG="${1:-}"
DEVICE_FLAG=""
if [[ -n "${ANDROID_SERIAL:-}" ]]; then
    DEVICE_FLAG="-s ${ANDROID_SERIAL}"
fi

if [[ -z "$IMG" || ! -f "$IMG" ]]; then
    echo "Usage: $0 <patched_system.img>" >&2
    exit 1
fi

echo "[1/5] Checking SHRP recovery ADB connection..."
STATE="$(adb ${DEVICE_FLAG} get-state 2>/dev/null || true)"
if [[ "$STATE" != "recovery" ]]; then
    echo "ERROR: Expected device in recovery mode (SHRP), got: '${STATE:-none}'" >&2
    echo "Boot to SHRP (unplug USB, hold Vol-Up + Power) and retry." >&2
    exit 1
fi

echo "[2/5] Checking /system block device size..."
SYS_DEV="$(adb ${DEVICE_FLAG} shell 'readlink -f /dev/block/by-name/system' | tr -d '\r')"
IMG_BYTES="$(stat -c %s "$IMG")"
BLK_BYTES="$(adb ${DEVICE_FLAG} shell "blockdev --getsize64 $SYS_DEV" | tr -d '\r')"
echo "  Target partition : $SYS_DEV ($BLK_BYTES bytes)"
echo "  Patched GSI image: $IMG ($IMG_BYTES bytes)"

if (( IMG_BYTES > BLK_BYTES )); then
    echo "ERROR: Image ($IMG_BYTES B) exceeds partition ($BLK_BYTES B)." >&2
    echo "Hint: shrink image offline first with 'e2fsck -fy' + 'resize2fs -M'." >&2
    exit 1
fi

echo "[3/5] Unmounting /system if currently mounted..."
adb ${DEVICE_FLAG} shell 'umount /system /system_root 2>/dev/null || true'

echo "[4/5] Streaming patched image to $SYS_DEV in 256 MiB chunks..."
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"; adb ${DEVICE_FLAG} shell "rm -f /tmp/a17_chunk.bin" >/dev/null 2>&1 || true' EXIT

# 64 * 4 MiB = 256 MiB chunks fit safely in recovery tmpfs regardless of /data state
split -b $((256 * 1024 * 1024)) -d -a 3 "$IMG" "$TMP_DIR/chunk_"
SEEK_BLOCKS=0
BS=$((4 * 1024 * 1024))

for CHUNK in "$TMP_DIR"/chunk_*; do
    CHUNK_BYTES="$(stat -c %s "$CHUNK")"
    echo "  Writing chunk $(basename "$CHUNK") ($CHUNK_BYTES bytes at block offset $SEEK_BLOCKS)..."
    adb ${DEVICE_FLAG} push "$CHUNK" /tmp/a17_chunk.bin >/dev/null
    adb ${DEVICE_FLAG} shell "dd if=/tmp/a17_chunk.bin of=$SYS_DEV bs=$BS seek=$SEEK_BLOCKS conv=notrunc,fsync && rm -f /tmp/a17_chunk.bin"
    SEEK_BLOCKS=$((SEEK_BLOCKS + (CHUNK_BYTES + BS - 1) / BS))
done

echo "[5/5] Verifying and expanding EXT4 filesystem to full partition capacity..."
adb ${DEVICE_FLAG} shell "e2fsck -fy $SYS_DEV || true"
adb ${DEVICE_FLAG} shell "resize2fs $SYS_DEV"
adb ${DEVICE_FLAG} shell "e2fsck -n -f $SYS_DEV"

echo "Flash complete!"
echo "If migrating from EMUI/HarmonyOS/Android 14, format /data cleanly (e.g., Iceows F2FS or Wipe -> Format Data in SHRP) before first boot."
echo "When ready, run: adb reboot"

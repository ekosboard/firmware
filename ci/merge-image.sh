#!/usr/bin/env bash
# Builds the full flash image of one variant from its ESP-IDF build directory.
#
#   ci/merge-image.sh <build-dir> <output.bin>
#
# The offsets are read from the partition table of the build (nothing is written by hand, so the image
# cannot go out of step with src/partitions.csv). The image starts at 0x0 and ends with the littlefs
# partition (16 MB): writing it replaces EVERYTHING in the flash, including nvs (Wi-Fi, API token,
# serial number). It is for a blank board; to update a board, use the ekos_ota_*.bin file instead.
set -euo pipefail

BUILD_DIR=${1:?usage: merge-image.sh <build-dir> <output.bin>}
OUT=${2:?usage: merge-image.sh <build-dir> <output.bin>}
FLASH_SIZE=16MB

# The output path is relative to where the script is called from: resolve it before changing directory.
OUT=$(realpath -m "$OUT")
cd "$BUILD_DIR"

TABLE=$(python3 "${IDF_PATH:?IDF_PATH is not set (source export.sh)}/components/partition_table/gen_esp32part.py" \
        partition_table/partition-table.bin)

offset_of() {   # offset_of <partition name>
    local value
    value=$(printf '%s\n' "$TABLE" | awk -F, -v name="$1" '$1 == name { print $4 }')
    if [[ ! $value =~ ^0x[0-9a-fA-F]+$ ]]; then
        echo "merge-image: partition '$1' not found in the partition table" >&2
        exit 1
    fi
    printf '%s' "$value"
}

OTADATA=$(offset_of otadata)
OTA_0=$(offset_of ota_0)
LITTLEFS=$(offset_of littlefs)

for f in bootloader/bootloader.bin partition_table/partition-table.bin ota_data_initial.bin ekos.bin littlefs.bin; do
    [[ -f $f ]] || { echo "merge-image: $BUILD_DIR/$f is missing" >&2; exit 1; }
done

esptool --chip esp32s3 merge-bin -o "$OUT" \
    --flash-mode dio --flash-freq 80m --flash-size "$FLASH_SIZE" \
    0x0         bootloader/bootloader.bin \
    0x8000      partition_table/partition-table.bin \
    "$OTADATA"  ota_data_initial.bin \
    "$OTA_0"    ekos.bin \
    "$LITTLEFS" littlefs.bin

echo "merge-image: $OUT ($(stat -c %s "$OUT") bytes) otadata=$OTADATA ota_0=$OTA_0 littlefs=$LITTLEFS"

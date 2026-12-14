#!/bin/bash
# The local spiral-dizzy line's build (build-spiral): force the line's
# overlay into the build directory's own sdkconfig, build, then fail if a
# resolved flag is not what the line ships (audit M-03). Optional $1: a
# directory to stage the flash set in (bootloader, partition table, OTA
# data, app, and flash_args).
set -e
here=$(cd "$(dirname "$0")/../.." && pwd)
cd "$here"
# shellcheck disable=SC1091
source "${IDF_EXPORT:-/root/esp-idf-v6/export.sh}" > /dev/null
python3 tools/muse/spiral_config.py apply build-spiral/sdkconfig devices/sdkconfig.muse-waveshare-s3-175c-spiral
idf.py -B build-spiral build
python3 tools/muse/spiral_config.py check build-spiral/config/sdkconfig.json
ls -l build-spiral/muse-gadget.bin
if [ -n "$1" ]; then
    mkdir -p "$1"
    cp build-spiral/muse-gadget.bin build-spiral/bootloader/bootloader.bin \
       build-spiral/partition_table/partition-table.bin build-spiral/ota_data_initial.bin \
       build-spiral/flash_args "$1"/
    md5sum "$1"/*.bin
fi

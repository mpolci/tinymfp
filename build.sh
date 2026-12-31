#!/bin/bash
# Keep ESP-IDF and Ninja paths free of spaces. Never stage backup files.
set -eu
cd "$(dirname "$0")"
: "${IDF_PATH:?Activate ESP-IDF first}"
out="$(mktemp -d /tmp/tinymfp.XXXXXXXX)"
trap 'python3 -c "import shutil, sys; shutil.rmtree(sys.argv[1])" "$out"' EXIT
echo "Working directory: $out"
cp -R main CMakeLists.txt sdkconfig.defaults partitions.csv "$out/"
python3 tools/samsung_status.py --header "$out/main/samsung_rows.inc"
cmp main/samsung_rows.inc "$out/main/samsung_rows.inc" || {
    echo "Regenerate the table with python3 tools/samsung_status.py --header main/samsung_rows.inc"
    exit 1
}
python3 tools/sample_key.py --header "$out/main/sample_digest.h"
python3 tools/ota.py --header "$out/main/ota_digest.h"
if test -f dependencies.lock; then cp dependencies.lock "$out/"; fi
(cd "$out" && idf.py build)
cp "$out/dependencies.lock" .
mkdir -p build/partition_table
cp "$out"/build/{tinymfp.bin,tinymfp.elf} build/
cp "$out"/build/partition_table/partition-table.bin build/partition_table/

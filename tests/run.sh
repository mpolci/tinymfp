#!/bin/bash
# Host tests only. Never contacts a board or opens a print queue.
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'python3 -c "import shutil, sys; shutil.rmtree(sys.argv[1])" "$out"' EXIT
run_test() {
    local name=$1
    shift
    echo "Testing $name"
    clang -Imain -Wall -Werror -O2 -fsanitize=address,undefined "tests/$name.c" "$@" -lz -o "$out/$name"
    UBSAN_OPTIONS=halt_on_error=1 "$out/$name"
}
python3 tools/samsung_status.py --header "$out/status.inc"
cmp main/samsung_rows.inc "$out/status.inc"
node tests/dashboard.js
node tests/language.js
node tests/certificate_ui.js
run_test preferences
run_test gestures
run_test engine main/engine.c
run_test toner main/toner.c
run_test samsung_probe main/samsung_probe.c
run_test wake main/output.c main/wake.c
run_test usb_trace main/usb_trace.c
run_test recovery main/output.c main/qpdl.c main/band.c
run_test bands main/band.c main/jbig/jbig.c
run_test separation_e main/band.c
run_test spill -DTEST_SPILL main/output.c
python3 tests/usb_pipe.py

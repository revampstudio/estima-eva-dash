#!/bin/sh
# Build and run the unit tests: the warning state machine, the ELM327 reply parser and
# init / poll sequence, and the trip log. Needs only cmake, a C compiler and python3.
set -e
cd "$(dirname "$0")"
cmake -S . -B build/tests -DDASH_TESTS_ONLY=ON -DCMAKE_BUILD_TYPE=Debug > /dev/null
cmake --build build/tests --target dash_tests dash_elm_tests dash_triplog_tests > /dev/null
build/tests/dash_tests
build/tests/dash_elm_tests

# Trip log: the C tests write a sample image and the CSVs the C decoder makes of it; the Python
# decoder (tools/triplog_decode.py) must make the very same CSVs, warning names included.
rm -rf build/tests/triplog-c build/tests/triplog-py build/tests/triplog-erased
build/tests/dash_triplog_tests build/tests
python3 tools/triplog_decode.py build/tests/triplog-sample.bin build/tests/triplog-py > /dev/null
n=0
for f in build/tests/triplog-c/*.csv; do
  diff -q "$f" "build/tests/triplog-py/$(basename "$f")" > /dev/null || { echo "  FAIL triplog: Python and C disagree on $(basename "$f")"; exit 1; }
  n=$((n + 1))
done
[ "$n" -ge 2 ] || { echo "  FAIL triplog: no sample sessions"; exit 1; }
python3 -c "import sys; sys.stdout.buffer.write(b'\xff' * 65536)" > build/tests/triplog-erased.bin
python3 tools/triplog_decode.py build/tests/triplog-erased.bin build/tests/triplog-erased | grep -q "No trip-log data" \
  || { echo "  FAIL triplog: the Python decoder on an erased partition"; exit 1; }
echo "triplog: Python decoder agrees with the C encoder on $n sessions ($(cat build/tests/triplog-c/*.csv | wc -l | tr -d ' ') CSV lines); erased partition OK"

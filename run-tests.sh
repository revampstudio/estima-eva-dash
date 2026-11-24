#!/bin/sh
# Build and run the warning state machine unit tests. Needs only cmake and a C compiler.
set -e
cd "$(dirname "$0")"
cmake -S . -B build/tests -DDASH_TESTS_ONLY=ON -DCMAKE_BUILD_TYPE=Debug > /dev/null
cmake --build build/tests --target dash_tests > /dev/null
exec build/tests/dash_tests

#!/bin/sh
# Build and run the unit tests: the warning state machine, and the ELM327 reply parser and
# init / poll sequence. Needs only cmake and a C compiler.
set -e
cd "$(dirname "$0")"
cmake -S . -B build/tests -DDASH_TESTS_ONLY=ON -DCMAKE_BUILD_TYPE=Debug > /dev/null
cmake --build build/tests --target dash_tests dash_elm_tests > /dev/null
build/tests/dash_tests
build/tests/dash_elm_tests

#!/usr/bin/env bash
# Use a separate build so QtTest and test-only command-line switches never ship.
set -euo pipefail
test "$(id -u)" != 0
src=$1
build=$2
cmake -S "$src" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DQT_QML_NO_CACHEGEN=ON -DBUILD_TESTING=ON \
  -DNKMONITOR_READER_TESTS="${NKMONITOR_READER_TESTS:-OFF}"
cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
ctest --test-dir "$build" --no-tests=error --output-on-failure
if grep -E 'SKIP[[:space:]]*:' "$build/Testing/Temporary/LastTest.log"; then
  echo 'A required safety or compatibility check was skipped.' >&2
  exit 1
fi

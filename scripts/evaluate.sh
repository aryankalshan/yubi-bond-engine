#!/usr/bin/env sh
# One command from a fresh checkout: configure, build and run every sample workflow.
# Needs CMake >= 3.22 and a C++20 compiler (verified with GCC 13.3). No network access.
set -eu
cd "$(dirname "$0")/.."
generator=""
command -v ninja >/dev/null 2>&1 && generator="-G Ninja"
# shellcheck disable=SC2086
cmake -S . -B build $generator -DBUILD_TESTING=OFF >/dev/null
cmake --build build --parallel >/dev/null
./build/bondengine demo --data examples --out out

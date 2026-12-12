#!/usr/bin/env sh
# One command from a fresh checkout: configure, build and run every sample workflow.
# Needs CMake >= 3.22 and a C++20 compiler (verified with GCC 13.3). No network access.
set -eu
cd "$(dirname "$0")/.."
# Choose a generator only for a new build folder; an existing one keeps its own.
generator=""
if [ ! -f build/CMakeCache.txt ] && command -v ninja >/dev/null 2>&1; then generator="-G Ninja"; fi
# shellcheck disable=SC2086
cmake -S . -B build $generator -DBUILD_TESTING=OFF >/dev/null
cmake --build build --parallel >/dev/null
./build/bondengine demo --data examples --out out

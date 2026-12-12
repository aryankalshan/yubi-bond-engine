#!/usr/bin/env sh
# Unit, CLI and QuantLib oracle tests. Needs: pip install -r tests/requirements.txt
set -eu
cd "$(dirname "$0")/.."
# Choose a generator only for a new build folder; an existing one keeps its own.
generator=""
if [ ! -f build/CMakeCache.txt ] && command -v ninja >/dev/null 2>&1; then generator="-G Ninja"; fi
# shellcheck disable=SC2086
cmake -S . -B build $generator -DBUILD_TESTING=ON >/dev/null
cmake --build build --parallel >/dev/null
./build/unit_tests
export BONDENGINE="$PWD/build/bondengine"
python3 -m unittest discover -s tests/cli
python3 -m unittest discover -s tests/oracle
python3 -m unittest discover -s tests/dashboard -p "test_*.py"
python3 -m unittest discover -s tests/scripts

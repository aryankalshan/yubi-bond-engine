#!/usr/bin/env sh
# Unit, CLI and QuantLib oracle tests. Needs: pip install -r tests/requirements.txt
set -eu
cd "$(dirname "$0")/.."
cmake -S . -B build -DBUILD_TESTING=ON >/dev/null
cmake --build build --parallel >/dev/null
./build/unit_tests
export BONDENGINE="$PWD/build/bondengine"
python3 -m unittest discover -s tests/cli
python3 -m unittest discover -s tests/oracle
python3 -m unittest discover -s tests/dashboard -p "test_*.py"
python3 -m unittest discover -s tests/scripts

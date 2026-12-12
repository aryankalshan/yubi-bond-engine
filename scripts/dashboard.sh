#!/usr/bin/env sh
# Build the engine if needed, then serve the dashboard on http://localhost:8050/
# Extra arguments go to the server, e.g. --port 9000 or --data path/to/inputs.
set -eu
cd "$(dirname "$0")/.."
if [ ! -x build/bondengine ]; then
  generator=""
  if [ ! -f build/CMakeCache.txt ] && command -v ninja >/dev/null 2>&1; then generator="-G Ninja"; fi
  # shellcheck disable=SC2086
  cmake -S . -B build $generator -DBUILD_TESTING=OFF >/dev/null
  cmake --build build --parallel >/dev/null
fi
exec python3 dashboard/server.py --engine build/bondengine "$@"

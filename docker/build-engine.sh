#!/bin/sh
# Small production-only driver; CMake remains the source of the two source lists.
# Financial sources use O2 and reporting sources O1, matching BOND_FAST_BUILD.
set -eu
mkdir -p build/direct
sources() {
  awk -v target="$1" '
    { sub(/\r$/, "") }
    $0 ~ "^add_(library|executable)\\(" target "( STATIC)?$" { active=1; next }
    active {
      end = index($0, ")")
      gsub(/[()]/, "")
      if ($1 ~ /^src\/.*\.cpp$/ && NF == 1) print $1
      else { print "Unexpected source-list syntax" > "/dev/stderr"; exit 1 }
      if (end) exit
    }
  ' CMakeLists.txt
}
sources bondcore > build/direct/core.list
sources bondengine > build/direct/cli.list
if [ ! -s build/direct/core.list ] || [ ! -s build/direct/cli.list ]; then
  echo "No production sources found in CMakeLists.txt" >&2
  exit 1
fi
# Preserve the CMake fast-build exclusions: these files have private helper names.
awk '
  { sub(/\r$/, "") }
  /^  set_source_files_properties\(/ { active=1; sub(/^.*\(/, "") }
  active && /PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON/ { exit }
  active { for (i=1; i<=NF; ++i) if ($i ~ /^src\/.*\.cpp$/) print $i }
' CMakeLists.txt > build/direct/separate.list

generate_groups() {
  kind=$1
  count=0
  group=0
  file=""
  while IFS= read -r source; do
    test -f "$source"
    if [ "$kind" = cli ] && grep -Fqx "$source" build/direct/separate.list; then
      printf '%s %s\n' "$kind" "$source" >> build/direct/jobs
      continue
    fi
    if [ "$count" -eq 0 ]; then
      file="build/direct/${kind}_${group}.cpp"
      : > "$file"
      printf '%s %s\n' "$kind" "$file" >> build/direct/jobs
      group=$((group + 1))
    fi
    printf '#include "%s/%s"\n' "$PWD" "$source" >> "$file"
    count=$(((count + 1) % 4))
  done < "build/direct/$kind.list"
}
: > build/direct/jobs
generate_groups core
generate_groups cli
printf 'bond_phase compile_start %s\n' "$(date +%s.%N)"
pids=""
objects=""
running=0
index=0
while read -r kind source; do
  optimization=-O2
  if [ "$kind" = cli ]; then optimization=-O1; fi
  object="build/direct/object_${index}.o"
  g++-13 -std=c++20 -O2 "$optimization" -ffp-contract=off \
    -Wall -Wextra -Wpedantic -Wshadow -pthread -Isrc -c "$source" -o "$object" &
  pids="$pids $!"
  objects="$objects $object"
  running=$((running + 1))
  index=$((index + 1))
  if [ "$running" -eq 6 ]; then
    set -- $pids
    wait "$1"
    shift
    pids="$*"
    running=$((running - 1))
  fi
done < build/direct/jobs
for pid in $pids; do wait "$pid"; done
# All object names above are generated under build/direct and contain no spaces.
g++-13 -O2 -pthread $objects -o build/bondengine
printf 'bond_phase compile_end %s\n' "$(date +%s.%N)"

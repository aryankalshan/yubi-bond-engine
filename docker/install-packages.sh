#!/bin/sh
# Resolve from signed frozen APT indexes, then fetch independent archives in parallel.
set -eu
printf 'bond_phase index_start %s\n' "$(date +%s.%N)"
apt-get update
apt-get --yes --no-install-recommends --download-only --print-uris install "$@" > /tmp/bond-package-uris
apt-cache dumpavail | awk '
  BEGIN { RS=""; FS="\n" }
  {
    path=""; hash=""
    for (i=1; i<=NF; ++i) {
      if ($i ~ /^Filename: /) path=substr($i, 11)
      if ($i ~ /^SHA256: /) hash=substr($i, 9)
    }
    if (path != "" && length(hash) == 64) print path, hash
  }
' > /tmp/bond-package-hashes
awk '
  NR==FNR { hashes[$1]=$2; next }
  /^\047/ {
    url=$1; gsub(/\047/, "", url)
    path=url; sub(/^.*\/pool\//, "pool/", path)
    gsub(/%2[bB]/, "+", path); gsub(/%3[aA]/, ":", path); gsub(/%7[eE]/, "~", path)
    if (!(path in hashes)) { print "Missing SHA256 for " path > "/dev/stderr"; exit 1 }
    if ($2 !~ /^[[:alnum:]_+:.%~-]+\.deb$/) { print "Invalid archive name" > "/dev/stderr"; exit 1 }
    if ($3 !~ /^[0-9]+$/) { print "Invalid archive size" > "/dev/stderr"; exit 1 }
    print $3, url, $2, "SHA256:" hashes[path]
  }
' /tmp/bond-package-hashes /tmp/bond-package-uris > /tmp/bond-package-download-order
# Start large compiler archives first instead of leaving them behind many tiny
# dependencies, which otherwise leave the final download worker idle for longer.
sort -nr -k1,1 /tmp/bond-package-download-order | cut -d ' ' -f2- > /tmp/bond-package-downloads
mkdir -p /var/cache/apt/archives/partial
chown _apt:root /var/cache/apt/archives/partial
chmod 700 /var/cache/apt/archives/partial
if [ -s /tmp/bond-package-downloads ]; then
  printf 'bond_phase download_start %s\n' "$(date +%s.%N)"
  xargs -r -n 3 -P 6 sh -c '
    /usr/lib/apt/apt-helper download-file "$1" "/var/cache/apt/archives/partial/$2" "$3"
  ' download < /tmp/bond-package-downloads
  for archive in /var/cache/apt/archives/partial/*.deb; do
    mv "$archive" /var/cache/apt/archives/
  done
fi
printf 'bond_phase download_end %s\n' "$(date +%s.%N)"
printf 'bond_phase install_start %s\n' "$(date +%s.%N)"
apt-get --yes --no-install-recommends --no-download install "$@"
printf 'bond_phase install_end %s\n' "$(date +%s.%N)"
rm -f /tmp/bond-package-uris /tmp/bond-package-hashes /tmp/bond-package-downloads /tmp/bond-package-download-order
rm -rf /var/lib/apt/lists/*

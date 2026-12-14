#!/bin/sh
# Builds the VPK; prints only errors.
set -e
dir=$(cd "$(dirname "$0")" && pwd)
cmake -S "$dir" -B "$dir/build" > /dev/null
if ! cmake --build "$dir/build" -- -k -j10 > "$dir/build/log.txt" 2>&1; then
  grep -E 'error:|vita-[a-z-]+: |undefined reference|multiple definition' "$dir/build/log.txt" | sort | uniq -c | sort -rn | head -60
  exit 1
fi
ls -l "$dir/build/VitaUAE-HD.vpk"

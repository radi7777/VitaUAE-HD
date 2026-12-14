#!/bin/bash
# Makes a bootable ADF from a boot block source: bootdisk.sh in.s out.adf
set -e
bin=$(mktemp)
"${VASM:-$HOME/opt/m68k-amigaos-gcc-16.2/bin/vasmm68k_mot}" -I"$(dirname "$0")" -Fbin -quiet -m68030 -m68882 -o "$bin" "$1"
python3 - "$bin" "$2" <<'P'
import struct, sys
b = bytearray(open(sys.argv[1], 'rb').read())
assert len(b) <= 1024, len(b)
b = b.ljust(1024, b'\0')
s = 0
for w in struct.unpack('>256I', b):
    s += w
    if s > 0xffffffff: s = (s + 1) & 0xffffffff
struct.pack_into('>I', b, 4, ~s & 0xffffffff)
open(sys.argv[2], 'wb').write(b.ljust(901120, b'\0'))
P
rm "$bin"

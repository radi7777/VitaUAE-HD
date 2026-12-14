#!/bin/sh
# Compiles VitaRun for the Amiga and stores it as a C array, so that building
# the Vita program does not need an Amiga compiler.
set -e
cd "$(dirname "$0")"
CC=${AMIGA_CC:-m68k-amigaos-gcc}
$CC -Os -m68000 -mcrt=nix20 -s -Wall vitarun.c -o /tmp/vitarun
{ echo "// Made by make.sh from vitarun.c."
  echo "static const unsigned char vitarun[] = {"
  od -An -v -tx1 /tmp/vitarun | sed 's/ *\([0-9a-f][0-9a-f]\)/0x\1,/g'
  echo "};"; } > vitarun.inc
ls -l /tmp/vitarun

#!/bin/bash
# Replaces the installed program over SSH: VITA=user@host vita/deploy.sh
set -e
self="$(dirname "$0")/build/uae4arm.self"
app=ux0:/app/UAEA00001
v() { ssh -o BatchMode=yes "${VITA:?user@host}" "$1" 2>/dev/null; }
v "cat > $app/eboot.new" < "$self"
want=$(shasum -a 256 "$self" | cut -d' ' -f1)
have=$(v "sha256sum $app/eboot.new" | cut -d' ' -f1)
[ "$want" = "$have" ] || { echo "upload damaged"; exit 1; }
v "rm $app/eboot.bin; mv $app/eboot.new $app/eboot.bin"
have=$(v "sha256sum $app/eboot.bin" | cut -d' ' -f1)
[ "$want" = "$have" ] || { echo "not replaced, is the emulator still running?"; exit 1; }
echo "installed $want"

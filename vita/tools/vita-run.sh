#!/bin/bash
# Starts a file on the Vita unattended: VITA=user@host vita-run.sh <path> <model> <seconds> <screenshot.png>
v() { ssh -o BatchMode=yes -o ConnectTimeout=10 "${VITA:?user@host}" "$1" 2>/dev/null; }
d=ux0:/data/uae4arm
v "kill UAEA00001" > /dev/null; sleep 2
printf '%s\n%s\n' "$1" "$2" | v "cat > $d/autostart.txt"
v "launch UAEA00001"; sleep "$3"
v "ps; cat $d/speed.txt"
v "screenshot $d/shot.bmp" > /dev/null
v "cat $d/shot.bmp" > "$4.bmp" && sips -s format png "$4.bmp" --out "$4" > /dev/null; rm -f "$4.bmp"
v "ls -la ux0:/data" | grep psp2core | tail -2

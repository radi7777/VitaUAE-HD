#!/bin/sh
# Renders the LiveArea pictures. The Vita only accepts PNG files with a palette.
set -e
cd "$(dirname "$0")"
python3 keyboard.py
rsvg-convert keyboard.svg -o ../keyboard.png
for p in icon0:../sce_sys pic0:../sce_sys bg:../sce_sys/livearea/contents startup:../sce_sys/livearea/contents; do
  n=${p%%:*}; out=${p#*:}/$n.png
  rsvg-convert "$n.svg" -o "/tmp/$n.full.png"
  ffmpeg -v error -y -i "/tmp/$n.full.png" -vf "format=rgb24,split[a][b];[a]palettegen=reserve_transparent=0[p];[b][p]paletteuse=dither=sierra2_4a" -pix_fmt pal8 "$out"
  rm "/tmp/$n.full.png"
done

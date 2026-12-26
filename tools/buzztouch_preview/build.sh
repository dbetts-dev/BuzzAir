#!/usr/bin/env bash
# Draws BuzzTouch's party screens on the desktop, no board needed: the
# real ui.cpp and game.cpp, LovyanGFX drawing into a 480x320 sprite, a
# scripted game (preview.cpp), one PNG per screen in ./out.
# Needs g++, and the libraries once: pio pkg install -e buzztouch_c5
# PNGs need Python with Pillow; without it you get .ppm files.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
libs=$root/.pio/libdeps/buzztouch_c5
L=$libs/LovyanGFX/src
J=$libs/ArduinoJson/src
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
# The shims stand in for board.h and hive_link.h, so they sit beside the
# copied sources (a quoted include looks there first).
cp "$root"/src/buzztouch/{ui.cpp,ui.h,game.cpp,game.h,podium.cpp,podium.h,logo_png.h} "$here"/shim/* "$here"/preview.cpp "$work"/
mkdir -p "$work/obj" "$here/out"
for f in "$L"/lgfx/v1/*.cpp; do
  g++ -std=c++17 -O1 -DLGFX_LINUX_FB -I"$L" -c "$f" -o "$work/obj/$(basename "$f").o"
done
for f in "$L"/lgfx/utility/*.c "$L"/lgfx/Fonts/efont/*.c "$L"/lgfx/Fonts/IPA/*.c; do
  gcc -O0 -I"$L" -c "$f" -o "$work/obj/$(basename "$f").o"
done
g++ -std=c++17 -O1 -DLGFX_LINUX_FB -I"$work" -I"$L" -I"$J" \
  "$work/preview.cpp" "$work/game.cpp" "$work/podium.cpp" "$work"/obj/*.o -o "$work/preview" -lpthread
(cd "$here/out" && "$work/preview" > lines-sent.txt)
mkdir -p "$here/out/portrait"
(cd "$here/out/portrait" && PORTRAIT=1 "$work/preview" > /dev/null)
if python3 -c "import PIL" 2>/dev/null; then
  for f in "$here"/out/*.ppm "$here"/out/portrait/*.ppm; do
    python3 -c "import sys; from PIL import Image; Image.open(sys.argv[1]).save(sys.argv[1][:-4] + '.png')" "$f"
    rm "$f"
  done
fi
echo "screens in $here/out (lines the game sent the Hive: lines-sent.txt)"

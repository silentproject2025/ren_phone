#!/bin/sh
# Menjalankan seluruh uji wallpaper (butuh g++ dan python3 + Pillow). Dari akar repo:  sh tests/wallpaper/run.sh
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
T="${TMPDIR:-/tmp}/wl_test.$$"; mkdir -p "$T"
g++ -std=c++11 -Wall -Wextra -I"$ROOT/firmware/phone" -o "$T/t_wall" "$ROOT/tests/wallpaper/test_wallcore.cpp"
"$T/t_wall" "$T"
python3 "$ROOT/tests/wallpaper/check.py" "$T"
# WP_BLUR_V1: blur wallpaper utk kaca widget (logika murni, ASan + UBSan)
g++ -std=c++11 -Wall -Wextra -O1 -fsanitize=address,undefined -I"$ROOT/firmware/phone" -o "$T/t_wpb" "$ROOT/tests/wallpaper/test_wpblur.cpp"
"$T/t_wpb"
# jalur progresif: butuh firmware/phone/stb_image.h
if [ -f "$ROOT/firmware/phone/stb_image.h" ]; then
  g++ -std=c++11 -O1 -I"$ROOT/firmware/phone" -o "$T/t_prog" "$ROOT/tests/wallpaper/test_prog.cpp"
  python3 "$ROOT/tests/wallpaper/check_prog.py" "$T" "$T/t_prog"
fi
rm -rf "$T"
sh "$ROOT/tests/wallpaper/syntax_theme.sh"

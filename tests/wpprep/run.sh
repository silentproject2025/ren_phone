#!/bin/bash
# Tes wpprep (cache wallpaper Luckfox) di PC. Butuh g++ dan python3 + Pillow (pip install pillow).  Pakai: bash tests/wpprep/run.sh
set -e
R=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
F="-O2 -Wno-unused-function -Wno-format-truncation -I$R/firmware/phone"
g++ $F -I"$R/tests/wpprep" "$R/tests/wpprep/test_wpc.cpp" -o "$T/test_wpc"; "$T/test_wpc"
g++ $F -DWPP_NO_RGA "$R/firmware/spi_link/wpprep/wpprep.cpp" -o "$T/wpprep_cpu"
g++ $F -I"$R/tests/wpprep/mock" "$R/firmware/spi_link/wpprep/wpprep.cpp" -o "$T/wpprep_mock"
python3 "$R/tests/wpprep/test_wpprep.py" "$T/wpprep_cpu" "$T/wpprep_mock"
# salinan buram di berkas nyata
mkdir "$T/root"; python3 - "$T/root/wallpaper.jpg" <<'PY'
import sys; from PIL import Image
im = Image.effect_mandelbrot((640, 480), (-2.2, -1.5, 0.8, 1.5), 40).convert("RGB"); im.save(sys.argv[1], "JPEG", quality=90)
PY
"$T/wpprep_cpu" -r "$T/root" -w 480 -h 320 >/dev/null
"$T/test_wpc" "$T/root/.wpc/wallpaper.jpg_480x320.wp" 480 320
# WPPAL_V1: berkas pendamping .wpx (palet + blur kuat) buatan wpprep
g++ -std=c++11 -O1 -Wno-unused-function -I"$R/firmware/phone" "$R/tests/wppal/test_wppal.cpp" -o "$T/test_wppal" -lm
"$T/test_wppal" "$T/root/.wpc/wallpaper.jpg_480x320.wpx" 480 320
"$T/test_wppal" "$T/root/.wpc/wallpaper.jpg_320x480.wpx" 320 480
# kode di HP (blok WPPIPE_BEGIN..END di phone.ino) terhadap berkas nyata buatan wpprep
sed -n '/WPPIPE_BEGIN/,/WPPIPE_END/p' "$R/firmware/phone/phone.ino" >"$T/s3block.inc"
[ -s "$T/s3block.inc" ] || { echo "GAGAL: blok WPPIPE tidak ada di phone.ino"; exit 1; }
g++ $F -Wno-format-truncation -DS3BLOCK="\"$T/s3block.inc\"" "$R/tests/wpprep/test_s3load.cpp" -o "$T/test_s3load"
"$T/test_s3load" "$T/root"

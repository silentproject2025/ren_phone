#!/bin/bash
# SMARTCROP_V1: tes inti + tes wpprep -g (thumbnail mengikuti subjek). Butuh g++, python3, Pillow.  Pakai: bash tests/smartcrop/run.sh
set -e
R=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
g++ -std=c++11 -O1 -Wall -Wno-unused-function -I"$R/firmware/phone" "$R/tests/smartcrop/test_smartcrop.cpp" -o "$T/t" -lm
"$T/t"
g++ -O2 -Wno-unused-function -Wno-format-truncation -I"$R/firmware/phone" -DWPP_NO_RGA "$R/firmware/spi_link/wpprep/wpprep.cpp" -o "$T/wpprep"
mkdir -p "$T/root/foto"
python3 - "$T/root" <<'PY'
import sys; from PIL import Image, ImageDraw
r = sys.argv[1]
im = Image.new("RGB", (800, 600), (90, 110, 90)); ImageDraw.Draw(im).rectangle((640, 220, 740, 320), fill=(230, 30, 30)); im.save(r + "/foto/kanan.jpg", quality=92)
im = Image.new("RGB", (800, 600), (90, 110, 90)); ImageDraw.Draw(im).rectangle((60, 220, 160, 320), fill=(230, 30, 30)); im.save(r + "/foto/kiri.jpg", quality=92)
Image.new("RGB", (640, 480), (128, 128, 128)).save(r + "/foto/rata.jpg", quality=92)
PY
"$T/wpprep" -r "$T/root" -w 480 -h 320 -g >/dev/null
python3 - "$T/root" <<'PY'
import sys, glob, os, struct
r = sys.argv[1]
ths = glob.glob(r + "/.thumbs/*/*.th"); fcs = glob.glob(r + "/.thumbs/*/*.fc")
assert len(ths) == 3 and len(fcs) == 3, (len(ths), len(fcs))
fx = []
for f in fcs:
    b = open(f, "rb").read(); assert len(b) == 8 and b[:3] == b"FC1"; fx.append(b[4])
    t = open(f[:-3] + ".th", "rb").read(); assert t[:4] == b"NTH1" and len(t) == 4 + 72 * 72 * 2
fx.sort(); print("fx terurut:", fx)
assert fx[0] < 110 and fx[-1] > 150, "fokus kiri dan kanan harus beda"
print("wpprep -g: thumbnail + .fc OK")
PY
# idempoten: jalan kedua tidak menulis ulang
M1=$(stat -c %Y "$T"/root/.thumbs/*/*.th | sort | tr '\n' ' '); sleep 1; "$T/wpprep" -r "$T/root" -w 480 -h 320 -g >/dev/null
M2=$(stat -c %Y "$T"/root/.thumbs/*/*.th | sort | tr '\n' ' '); [ "$M1" = "$M2" ] && echo "idempoten OK" || { echo "GAGAL: thumbnail ditulis ulang"; exit 1; }
# thumbnail lama (tanpa .fc) dibuat ulang
rm -f "$T"/root/.thumbs/*/*.fc; "$T/wpprep" -r "$T/root" -w 480 -h 320 -g >/dev/null
[ "$(ls "$T"/root/.thumbs/*/*.fc | wc -l)" = 3 ] && echo "migrasi thumbnail lama OK"

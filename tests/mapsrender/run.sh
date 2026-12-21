#!/bin/sh
# MAPS_LFX_V1: tes mapsrender di PC. Pakai: sh tests/mapsrender/run.sh
set -e
L=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
make -s -C "$L/firmware/spi_link/mapsrender" CC="${CC:-gcc}" >/dev/null
python3 - "$T" <<'PY'
import sys, os
T = sys.argv[1]
# zoom 3 -> 8x8 tile. Tile (x,y): piksel (c,r) bernilai ((x*8+y)*251 + r*256 + c) & 0xFFFF, byte besar dulu (big-endian)
os.makedirs(T + "/maps/3", exist_ok=True)
for x in range(8):
    os.makedirs("%s/maps/3/%d" % (T, x), exist_ok=True)
    for y in range(8):
        if (x, y) == (4, 4): continue                 # satu tile sengaja hilang
        b = bytearray()
        for r in range(256):
            for c in range(256):
                v = ((x * 8 + y) * 251 + r * 256 + c) & 0xFFFF
                b += bytes((v >> 8, v & 255))
        open("%s/maps/3/%d/%d.565" % (T, x, y), "wb").write(b)
PY
check() {   # cx cy w h  -> bandingkan dgn komposisi independen di python
  "$L/firmware/spi_link/mapsrender/mapsrender" -r "$T" -z 3 -x "$1" -y "$2" -w "$3" -h "$4" -f 2104 -o maps/view.565 >/dev/null
  python3 - "$T" "$1" "$2" "$3" "$4" <<'PY'
import sys
T, cx, cy, w, h = sys.argv[1], *map(int, sys.argv[2:])
d = open(T + "/maps/view.565", "rb").read()
assert len(d) == w * h * 2, "ukuran %d" % len(d)
left, top = cx - w // 2, cy - h // 2
for py in range(h):
    for px in range(w):
        gx, gy = left + px, top + py
        tx, ty = gx // 256, gy // 256
        if 0 <= tx < 8 and 0 <= ty < 8 and (tx, ty) != (4, 4):
            v = ((tx * 8 + ty) * 251 + (gy % 256) * 256 + (gx % 256)) & 0xFFFF
        else:
            v = 0x2104
        o = (py * w + px) * 2
        assert d[o] == v >> 8 and d[o + 1] == (v & 255), "piksel (%d,%d)" % (px, py)
PY
}
check 700 700 480 320          # melintasi beberapa tile + tile hilang (4,4)
check 100 100 320 240          # menjulur ke luar dunia (kiri/atas negatif)
check 1900 1900 480 320        # menjulur ke luar dunia (kanan/bawah)
check 1000 1000 672 512        # MAPS_OVERSCAN_V1: layar 480x320 + margin 96 tiap sisi
check 1000 1000 512 672        # idem, portrait 320x480
set +e
"$L/firmware/spi_link/mapsrender/mapsrender" -r "$T" -z 3 -x 1150 -y 1150 -w 100 -h 100 -o maps/v2.565 >/dev/null; [ $? -eq 3 ] || { echo "GAGAL: harusnya kode 3 (hanya tile hilang)"; exit 1; }
"$L/firmware/spi_link/mapsrender/mapsrender" -r "$T" -z 3 -x 700 -y 700 -w 100 -h 100 -o ../evil >/dev/null 2>&1; [ $? -eq 1 ] || { echo "GAGAL: path .. harus ditolak"; exit 1; }
"$L/firmware/spi_link/mapsrender/mapsrender" -r "$T" -z 3 -x 700 -y 700 -w 4 -h 100 -o a >/dev/null 2>&1; [ $? -eq 1 ] || { echo "GAGAL: ukuran kecil harus ditolak"; exit 1; }
[ ! -e "$T/maps/view.565.tmp" ] || { echo "GAGAL: .tmp tersisa"; exit 1; }
# MAPS_SMOOTH_V1: tile terpotong (ukuran < 128 KB) tetap dianggap hilang walau sekarang dibaca per baris dengan pread
head -c 1000 "$T/maps/3/6/6.565" > "$T/trunc.tmp" && mv "$T/trunc.tmp" "$T/maps/3/6/6.565"
"$L/firmware/spi_link/mapsrender/mapsrender" -r "$T" -z 3 -x 1600 -y 1600 -w 100 -h 100 -o maps/v3.565 >/dev/null; [ $? -eq 3 ] || { echo "GAGAL: tile terpotong harus dianggap hilang"; exit 1; }
echo "mapsrender: LULUS"

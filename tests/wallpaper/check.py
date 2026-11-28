#!/usr/bin/env python3
# Memeriksa JPEG hasil wlJpegEncode565() dengan PIL (libjpeg): harus terbaca, ukurannya benar, mirip gambar sumber.
# Pakai:  python3 check.py <folder keluaran test_wallcore>
import sys, os, io, math, struct
from PIL import Image

d = sys.argv[1] if len(sys.argv) > 1 else "/tmp"
cases = {"e480x320": (480, 320, True), "e320x480": (320, 480, True), "e37x21": (37, 21, True),
         "e8x8": (8, 8, True), "e1x1": (1, 1, True), "e321x241": (321, 241, True),
         "x_black": (64, 64, False), "x_white": (64, 64, False), "x_noise": (64, 64, False)}
bad = 0

def ref_rgb(raw, w, h, big):
    out = bytearray()
    for i in range(w * h):
        a, b = raw[2 * i], raw[2 * i + 1]
        v = (a << 8 | b) if big else (b << 8 | a)          # big-endian: byte tinggi dulu
        r, g, bl = (v >> 11) & 31, (v >> 5) & 63, v & 31
        out += bytes(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (bl << 3) | (bl >> 2)))
    return bytes(out)

for name, (w, h, big) in cases.items():
    jp = open(os.path.join(d, name + ".jpg"), "rb").read()
    raw = open(os.path.join(d, name + ".raw"), "rb").read()
    im = Image.open(io.BytesIO(jp)); im.load()
    prog = im.info.get("progressive") or im.info.get("progression")
    ok = im.size == (w, h) and im.mode == "RGB" and not prog and im.format == "JPEG"
    ref = ref_rgb(raw, w, h, big)
    got = im.tobytes()
    se = sum((a - b) ** 2 for a, b in zip(ref, got)); mse = se / len(ref)
    psnr = 99.0 if mse == 0 else 10 * math.log10(255 * 255 / mse)
    # ukuran pembanding: PIL memakai tabel Huffman standar yang sama; hasil kita harus sama kecil (+-25%)
    base = Image.frombytes("RGB", (w, h), ref); bio = io.BytesIO()
    q = 85 if name == "e480x320" else 80 if name == "e320x480" else 90 if name != "e321x241" else 75
    if name.startswith("x_"): q = 95
    base.save(bio, "JPEG", quality=q, subsampling=0, optimize=False); psz = len(bio.getvalue())
    limit = 26 if name.startswith("x_") or name in ("e1x1", "e8x8") else 30
    if name.startswith("e") and w >= 37:
        ok = ok and psnr > limit and 0.7 * psz < len(jp) < 1.3 * psz
    else:
        ok = ok and (psnr > 12 or name in ("e1x1", "e8x8") and psnr > 20)
    print("%-9s %4dx%-4d %6d B (PIL %6d B)  PSNR %5.1f dB  %s" % (name, w, h, len(jp), psz, psnr, "OK" if ok else "GAGAL"))
    bad += 0 if ok else 1
sys.exit(1 if bad else 0)

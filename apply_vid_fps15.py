#!/usr/bin/env python3
# VID_FPS15_V1: target fps bawaan ("Auto") jadi 15. Jalankan dari akar repo ren_phone.
import re, sys

P = "firmware/spi_link/vid/vid.c"
s = open(P, encoding="utf-8").read()
if "VID_FPS15_V1" in s:
    sys.exit("sudah terpasang")
s, n = re.subn(r"(?m)^(#define\s+VC_FPS\s+)([0-9.]+)(.*)$", r"\g<1>15\3   // VID_FPS15_V1", s)
if n != 1:
    sys.exit("gagal, baris VC_FPS tidak cocok (tidak ada yang diubah)")
open(P, "w", encoding="utf-8").write(s)
print("OK:", P)

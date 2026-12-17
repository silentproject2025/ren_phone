#!/usr/bin/env python3
# Perbaikan CI Release Luckfox: binary mapsrender hasil tes PC (x86) ikut tersalin ke out/ dan membuat strip ARM gagal,
# sehingga seluruh langkah "Publikasikan" berhenti dan rilis luckfox-latest tidak pernah diperbarui.
# Pakai (dari root repo): python3 apply_fix_mapsrender_ci.py
import sys
p = ".github/workflows/release-luckfox.yml"
s = open(p, encoding="utf-8").read()
if "MAPS_CI_FIX_V1" in s:
    print("sudah terpasang"); sys.exit(0)

old1 = "          make -C firmware/spi_link/mapsrender CC=arm-linux-gnueabihf-gcc LDFLAGS=-static\n"
new1 = ("          make -C firmware/spi_link/mapsrender clean   # MAPS_CI_FIX_V1: buang binary x86 dari tes PC, kalau tidak make menganggapnya sudah jadi\n"
        + old1)
old2 = "          [ -f out/mapsrender ] && arm-linux-gnueabihf-strip out/mapsrender\n"
new2 = "          if [ -f out/mapsrender ]; then arm-linux-gnueabihf-strip out/mapsrender || rm -f out/mapsrender; fi   # MAPS_CI_FIX_V1: binary rusak dibuang, tidak menahan rilis lain\n"
for o in (old1, old2):
    if s.count(o) != 1:
        print("pola tidak ditemukan / ganda:", o.strip()); sys.exit(1)
s = s.replace(old1, new1).replace(old2, new2)
open(p, "w", encoding="utf-8").write(s)
print("OK: workflow diperbaiki")

#!/usr/bin/env python3
# WPPAL_HOIST_FIX_V1: ci_hoist_types.py menolak #define di blok yang dipindah ke rp_types.h.
# "#define WPPAL_PHONE 1" dipindah ke header kecil wppal_phone.h; phone.ino cukup #include-nya
# (#include boleh di blok itu). Jalankan dari root repo.
import io, sys
P = "firmware/phone/phone.ino"
OLD = '#define WPPAL_PHONE 1   // HP hanya membaca palet; k-means (4096 sampel, ~80 KB statis) hanya dipakai wpprep\n'
NEW = '#include "wppal_phone.h"   // WPPAL_HOIST_FIX_V1: define WPPAL_PHONE (HP hanya membaca palet; k-means hanya dipakai wpprep)\n'
s = io.open(P, encoding="utf-8", newline="").read()
if NEW in s:
    print("sudah diterapkan"); sys.exit(0)
if OLD not in s:
    sys.exit("GAGAL: baris #define WPPAL_PHONE tidak ketemu di " + P)
io.open(P, "w", encoding="utf-8", newline="").write(s.replace(OLD, NEW, 1))
io.open("firmware/phone/wppal_phone.h", "w", encoding="utf-8", newline="\n").write(
    "#pragma once\n// WPPAL_HOIST_FIX_V1: HP tidak menghitung palet (k-means ~80 KB statis hanya untuk wpprep).\n"
    "// Dipisah dari phone.ino karena blok include phone.ino dipindah ke rp_types.h oleh tools/ci/ci_hoist_types.py,\n"
    "// yang menolak #define di blok itu.\n#define WPPAL_PHONE 1\n")
print("OK")

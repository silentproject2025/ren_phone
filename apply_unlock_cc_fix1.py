#!/usr/bin/env python3
# apply_unlock_cc_fix1.py -- perbaikan build apply_unlock_cc_fast.py
# 'needRedraw' belum dideklarasikan di posisi wifiConnectStep() (dipakai lebih awal di file) -> pakai needRedrawNow() (sudah di-fwd-decl).
# Jalankan dari root repo:  python3 apply_unlock_cc_fix1.py
import os, sys
P = os.path.join("firmware", "phone", "phone.ino")
if not os.path.exists(P): sys.exit("GAGAL: jalankan dari root repo.")
s = open(P, encoding="utf-8", newline="").read()
o = "    else if(a==3) saveTheme();\n    needRedraw=true;\n  }\n"
n = "    else if(a==3) saveTheme();\n    needRedrawNow();   // needRedraw belum dideklarasikan di sini\n  }\n"
if n in s: print("sudah diperbaiki"); sys.exit(0)
if s.count(o) != 1: sys.exit("GAGAL: pola ditemukan %dx (harus 1x). Apakah apply_unlock_cc_fast.py sudah dijalankan?" % s.count(o))
open(P, "w", encoding="utf-8", newline="").write(s.replace(o, n))
print("OK: needRedraw -> needRedrawNow() di wifiConnectStep().")

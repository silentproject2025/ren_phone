#!/usr/bin/env python3
# apply_toast_home_fix.py -- TOAST_HOME_FIX_V1  (target: firmware/phone/phone.ino)
# Masalah: toast (termasuk toast debug "DI S.. F.. X.. L..") tidak terlihat di Home.
# Sebab : drawToast() dipanggil di akhir drawHome(), lalu hpHomeCover() menimpa area itu
#         dengan potongan wallpaper (pada build tanpa dock, toast jatuh di area konten).
# Fix   : di jalur frame penuh Home, toast ditunda dan digambar SETELAH hpHomeCover/hpDrawDots.
# Jalankan dari root repo:  python3 apply_toast_home_fix.py
import os, sys
PH = os.path.join("firmware", "phone", "phone.ino")
if not os.path.exists(PH): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % PH)
s = open(PH, encoding="utf-8", newline="").read()
if "TOAST_HOME_FIX_V1" in s: print("sudah terpasang"); sys.exit(0)
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n")

def rep(src, old, new, name):
    n = src.count(old)
    if n != 1: sys.exit("GAGAL: pola %s ditemukan %dx (harus 1x)." % (name, n))
    return src.replace(old, new)

s = rep(s, "void drawHome(LGFX_Sprite& s,float sc){\n",
        "static bool homeToastLate = false;   // TOAST_HOME_FIX_V1\nvoid drawHome(LGFX_Sprite& s,float sc){\n", "decl")
s = rep(s, "  if(!band && kbVisible && kbTarget==&homeSearchInput) drawKb(s);\n  drawToast(s);\n  // mode pita:",
        "  if(!band && kbVisible && kbTarget==&homeSearchInput) drawKb(s);\n  if(!homeToastLate) drawToast(s);   // TOAST_HOME_FIX_V1: frame penuh Home menggambarnya setelah hpHomeCover\n  // mode pita:", "end")
s = rep(s, "else { drawHome(canvas,homeScrollY); hpHomeCover(canvas); hpDrawDots(canvas); }",
        "else { homeToastLate=true; drawHome(canvas,homeScrollY); homeToastLate=false; hpHomeCover(canvas); hpDrawDots(canvas); drawToast(canvas); }   // TOAST_HOME_FIX_V1\n   ", "frame")
open(PH, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
print("OK: TOAST_HOME_FIX_V1 terpasang")

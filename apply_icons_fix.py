#!/usr/bin/env python3
# apply_icons_fix.py -- NYX_ICONS_FIX_V1  (target: firmware/phone/phone.ino)
# DOOM ('!'), Wallpaper ('W'), Pomodoro ('T') dulu berbagi simbol dgn glyph Dynamic Island / feedback,
# jadi tidak kebagian ikon baru. Pindahkan ke simbol bebas: DOOM 'j', Wallpaper 'f', Pomodoro 'l'.
# Glyph lama '!' 'W' 'T' (notifikasi, jawaban salah, trofi pencapaian) tidak berubah.
# Urutan (dari ROOT repo):  python3 tools/gen_icons.py   lalu   python3 apply_icons_fix.py
import os, sys
P = os.path.join("firmware", "phone", "phone.ino")
if not os.path.exists(P): sys.exit("GAGAL: jalankan dari root repo.")
s = open(P, encoding="utf-8", newline="").read()
if '{ "DOOM",       \'j\'' in s: print("sudah terpasang"); sys.exit(0)
for o, n in [('{ "DOOM",       \'!\',',   '{ "DOOM",       \'j\','),
             ('{ "Wallpaper", \'W\',',    '{ "Wallpaper", \'f\','),
             ('{ "Pomodoro",   \'T\',',   '{ "Pomodoro",   \'l\',')]:
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola %r ditemukan %dx (harus 1x)." % (o, c))
    s = s.replace(o, n)
open(P, "w", encoding="utf-8", newline="").write(s)
print("OK: DOOM->j, Wallpaper->f, Pomodoro->l. Pastikan icons_data.h sudah dibuat ulang (tools/gen_icons.py).")

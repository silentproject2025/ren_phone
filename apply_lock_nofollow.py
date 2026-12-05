#!/usr/bin/env python3
# apply_lock_nofollow.py -- LOCK_NOFOLLOW_V1  (target: firmware/phone/phone.ino)
# Saat kunci PIN/pola aktif, geser-naik di lock screen memakai animasi "Home tumbuh mengikuti jari" (unlockFollowDraw),
# jadi Home terlihat sebelum PIN dimasukkan, lalu menciut lagi dan papan PIN muncul. Itu bocor + membingungkan.
# Sekarang jalur "follow" dimatikan kalau lockcredEnabled(); dipakai jalur lama (isi lock screen terangkat), dan saat
# dilepas langsung membuka papan PIN. Tanpa PIN, perilaku tidak berubah.
# Jalankan dari root repo:  python3 apply_lock_nofollow.py
import os, sys
P = os.path.join("firmware", "phone", "phone.ino")
if not os.path.exists(P): sys.exit("GAGAL: jalankan dari root repo.")
s = open(P, encoding="utf-8", newline="").read()
if "LOCK_NOFOLLOW_V1" in s: print("sudah terpasang"); sys.exit(0)
o = "bool unlockFollowAllowed(){ return !notepadNeedsConfirm(); }"
n = "bool unlockFollowAllowed(){ return !notepadNeedsConfirm() && !lockcredEnabled(); }   // LOCK_NOFOLLOW_V1: ada PIN/pola -> Home jangan terlihat sebelum terbuka"
if s.count(o) != 1: sys.exit("GAGAL: pola ditemukan %dx (harus 1x)." % s.count(o))
open(P, "w", encoding="utf-8", newline="").write(s.replace(o, n))
print("OK: LOCK_NOFOLLOW_V1 terpasang.")

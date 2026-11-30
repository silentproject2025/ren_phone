#!/usr/bin/env python3
# apply_switcher_close_fast.py -- SW_CLOSE_V1   (target: firmware/phone/phone.ino)
# Jalankan dari root repo:  python3 apply_switcher_close_fast.py   (--check = cek anchor saja)
# Animasi TUTUP App Switcher dipersingkat (260 -> 150 ms) dan pegasnya dibuat lebih tajam (w 5,5 -> 7,5).
# Alasan: tiap frame switcher mengirim pita kartu penuh ke LCD (40 MHz) -> ~60-70 ms/frame, jadi animasi 260 ms cuma ~4 frame
# yang terasa patah + kartu "menggantung" turun pelan. 150 ms = 2-3 frame yang langsung terasa sigap. Animasi BUKA tidak berubah.
import os, sys
P = os.path.join("firmware", "phone", "phone.ino")
CHECK = "--check" in sys.argv
def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)
if not os.path.exists(P): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % P)
s = rd(P)
if "SW_CLOSE_V1" in s: print("sudah terpasang"); sys.exit(0)
s = sub(s,
"const float SW_ANIM_MS = 260.0f;   // SW_UX_V2: 220 -> 260 (pegas iOS, melandai di akhir)\n",
"const float SW_ANIM_MS = 260.0f;   // SW_UX_V2: 220 -> 260 (pegas iOS, melandai di akhir)\nconst float SW_CLOSE_MS = 150.0f;  // SW_CLOSE_V1: tutup lebih singkat (2-3 frame di LCD 40 MHz, bukan 4 frame patah)\n", "const")
s = sub(s,
"  float t=(millis()-swAnimStartMs)/SW_ANIM_MS;\n  if(t>1.0f) t=1.0f;\n  float e=navSpringEase(t,NAV_SPRING_W); // SW_UX_V2:",
"  float t=(millis()-swAnimStartMs)/(swClosing ? SW_CLOSE_MS : SW_ANIM_MS);   // SW_CLOSE_V1\n  if(t>1.0f) t=1.0f;\n  float e=navSpringEase(t, swClosing ? NAV_SPRING_W+2.0f : NAV_SPRING_W); // SW_UX_V2:", "tick")
if CHECK: print("OK: anchor ketemu (belum ditulis)."); sys.exit(0)
wr(P, s); print("terpasang SW_CLOSE_V1 -> %s" % P)

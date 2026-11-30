#!/usr/bin/env python3
# apply_glass_skip_home.py -- PERF_MOVE_V2   (target: firmware/phone/phone.ino)
# Jalankan dari root repo:  python3 apply_glass_skip_home.py   (--check = cek anchor saja)
# Butuh apply_perf_smooth.py (PERF_MOVE_V1) sudah terpasang.
# Kaca rata-saat-menggeser TIDAK berlaku di layar Home (scroll Home sudah diurus hwscroll/cache; panel widget jangan berubah rupa
# selagi menggeser). Berlaku utk layar lain (Setting, File Explorer, dll). Landscape non-Home sudah datar dari FLAT_LANDSCAPE_V1.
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
if "PERF_MOVE_V2" in s: print("sudah terpasang"); sys.exit(0)
if "PERF_MOVE_V1" not in s: sys.exit("GAGAL: pasang apply_perf_smooth.py dulu (PERF_MOVE_V1 belum ada).")
s = sub(s, "#define PERF_MOVE_HOLD_MS 220UL\n",
           "#define PERF_MOVE_HOLD_MS 220UL\nScreen curScreen();   // PERF_MOVE_V2: fwd-decl (enum Screen sudah ada di atas)\n", "fwd curScreen")
s = sub(s, "  if((long)(glassMoveUntilMs-millis())>0){   // PERF_MOVE_V1:",
           "  if(curScreen()!=SCR_HOME && (long)(glassMoveUntilMs-millis())>0){   // PERF_MOVE_V2 (Home dikecualikan, diurus hwscroll) / PERF_MOVE_V1:", "cond")
if CHECK: print("OK: anchor ketemu (belum ditulis)."); sys.exit(0)
wr(P, s); print("terpasang PERF_MOVE_V2 -> %s" % P)

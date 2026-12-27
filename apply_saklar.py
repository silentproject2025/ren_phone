#!/usr/bin/env python3
# apply_saklar.py -- sesudah apply_dirty.py. File .update/nodirty = gambar area berubah dimatikan.
import sys
d, m = "firmware/phone/doom_renphone.ino", "firmware/phone/mc_touch.h"
F = {p: open(p, encoding="utf-8", newline="").read() for p in (d, m)}
if "sgDirtyOff" in F[d]: sys.exit("Sudah terpasang.")
def sub(p, old, new):
    if F[p].count(old) != 1: sys.exit("GAGAL %s: %r ketemu %d. Tidak ada yang diubah." % (p, old, F[p].count(old)))
    F[p] = F[p].replace(old, new)
sub(d, "static bool sgpuRun = false;", "static bool sgDirtyOff = false;   // SGPU_AB_V1\nstatic bool sgpuRun = false;")
sub(d, "lfxWebOn = false; sgpuRun = true;", 'sgDirtyOff = lfxSD.exists("/.update/nodirty");\n  lfxWebOn = false; sgpuRun = true;')
sub(m, "if(sgpuRun && (mcView", "if(sgpuRun && !sgDirtyOff && (mcView")
for p, s in F.items(): open(p, "w", encoding="utf-8", newline="").write(s)
print("OK. Lanjut commit + push.")

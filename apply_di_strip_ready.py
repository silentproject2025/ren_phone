#!/usr/bin/env python3
# apply_di_strip_ready.py -- DI_STRIP_READY_V1  (target: firmware/phone/phone.ino)
# Syarat: apply_di_strip.py (DI_STRIP_V1) terpasang.
# Masalah: pil Dynamic Island tersendat di Home. Log debug: S13/11.7ms F69/119ms X69(2)
#          = hanya 13 frame-strip (cepat), 69 frame PENUH (~120 ms = ~8 fps), 69x strip ditolak, alasan 2.
# Sebab  : tiap frame penuh menandai homeBandReady = plainNow, dan plainNow mensyaratkan dasar pil
#          (diCurY+diCurH = 2+26 = 28) < homeGridClipTop() (= 23). Pil expanded selalu melewati batas itu,
#          jadi homeBandReady jadi false -> strip ditolak -> frame penuh lagi -> terkunci (self-reinforcing).
# Fix    : flag terpisah diStripOk. Strip menimpa DI_STRIP_H (44) baris teratas, jadi pil yang masih di dalam
#          44 baris itu AMAN. homeBandReady / jalur pita scroll tidak diubah sama sekali.
# Jalankan dari root repo:  python3 apply_di_strip_ready.py
import os, sys
PH = os.path.join("firmware", "phone", "phone.ino")
if not os.path.exists(PH): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % PH)
s = open(PH, encoding="utf-8", newline="").read()
if "DI_STRIP_V1" not in s: sys.exit("GAGAL: pasang apply_di_strip.py dulu.")
if "DI_STRIP_READY_V1" in s: print("sudah terpasang"); sys.exit(0)
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n")

def rep(src, old, new, name):
    n = src.count(old)
    if n != 1: sys.exit("GAGAL: pola %s ditemukan %dx (harus 1x)." % (name, n))
    return src.replace(old, new)

s = rep(s, "bool diSnapValid = false;\n",
        "bool diSnapValid = false;\nbool diStripOk = false;   // DI_STRIP_READY_V1: frame penuh Home polos (pil boleh menjorok ke pita, asal di dalam strip)\n", "decl")
s = rep(s, "  if(!homeBandReady){ diStripWhy=2; return false; }\n",
        "  if(!homeBandReady && !diStripOk){ diStripWhy=2; return false; }   // DI_STRIP_READY_V1\n", "possible")
s = rep(s, "|| homeAodActive || diMenuOpen) homeBandReady=false;\n",
        "|| homeAodActive || diMenuOpen){ homeBandReady=false; diStripOk=false; }   // DI_STRIP_READY_V1\n", "clear")
s = rep(s, "        homeBandReady = plainNow; // frame penuh Home polos barusan = dasar sah utk pita berikutnya\n",
        "        homeBandReady = plainNow; // frame penuh Home polos barusan = dasar sah utk pita berikutnya\n"
        "        diStripOk = !locked && !appSwitcherOpen && !controlCenterOpen && !notifShadeOpen && !homeAodActive && !diMenuOpen\n"
        "                    && !kbVisible && !searching && !toastVisibleNow() && !homeSearchBar.open && !homeSearchBar.animating\n"
        "                    && curScreen()==SCR_HOME && ((int)(diCurY+diCurH) <= DI_STRIP_H);   // DI_STRIP_READY_V1\n", "full")
open(PH, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
print("OK: DI_STRIP_READY_V1 terpasang")

#!/usr/bin/env python3
# LFX_PIPE_DEF_V1: mode pipeline aktif bawaan. Matikan dengan file .update/nopipe.
# Kalau mau memasang apply_vid_dualcore.py juga, pasang itu DULU.
import sys

P = "firmware/phone/doom_renphone.ino"
s = open(P, encoding="utf-8").read()
old = 'if(lfxSD.exists("/.update/pipe")){'
new = 'if(!lfxSD.exists("/.update/nopipe")){   // LFX_PIPE_DEF_V1: bawaan aktif'
if "LFX_PIPE_DEF_V1" in s:
    sys.exit("sudah terpasang")
if s.count(old) != 1:
    sys.exit("gagal, bagian ini tidak cocok (tidak ada yang diubah)")
s = s.replace(old, new)
s = s.replace("Aktif bila file `.update/pipe` ada di folder data Luckfox (bawaan: mati).",
              "Bawaan aktif; mati bila file `.update/nopipe` ada di folder data Luckfox.")
open(P, "w", encoding="utf-8").write(s)
print("OK:", P)

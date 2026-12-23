#!/usr/bin/env python3
# apply_wake_loose.py -- "Hei Nyx" lebih mudah terpicu dengan ucapan natural (mode Luckfox/NPU).
# 1) Aturan picu: dulu WAJIB 2 langkah (160 ms) BERTURUT-TURUT di atas batas. Sekarang: 2 dari 3 langkah terakhir,
#    ATAU satu langkah yang jelas kuat (batas + 0,20). Ucapan cepat/santai tidak lagi gagal gara-gara satu langkah jatuh.
# 2) Batas skor per Sensitivitas diturunkan: {0.85,0.70,0.55,0.40,0.28} -> {0.80,0.65,0.45,0.33,0.22}.
#    "Sedang" (default) jadi 0,45. Kalau terlalu sering salah picu, naikkan Sensitivitas ke Ketat di app Wake Word.
# Pakai: python3 apply_wake_loose.py [path/ke/repo]
import sys, os
root = sys.argv[1] if len(sys.argv) > 1 else "."
p = os.path.join(root, "firmware", "phone", "wakeword_renphone.ino")
s = open(p, encoding="utf-8").read()
if "WW_LOOSE_V1" in s:
    print("sudah terpasang"); sys.exit(0)

old_thr = "{0.85f,0.70f,0.55f,0.40f,0.28f};"
new_thr = "{0.80f,0.65f,0.45f,0.33f,0.22f};   // WW_LOOSE_V1 (dulu 0.85/0.70/0.55/0.40/0.28) |"

old_trig = (
"          if(sc>=WK_LFX_THR[si]){\n"
"            if(++wkLfxHit>=2 && millis()>wkCooldownUntil){   // 2 langkah (160 ms) berturut-turut di atas batas\n"
"              wkCooldownUntil=millis()+2500; wkLastFireMs=millis(); wkFireCount=wkFireCount+1; wkFired=true; wkLfxHit=0;\n"
"            }\n"
"          } else wkLfxHit=0;\n")
new_trig = (
"          {   // WW_LOOSE_V1: 2 dari 3 langkah terakhir di atas batas, ATAU satu langkah kuat (batas+0,20)\n"
"            static uint8_t wkHist=0;\n"
"            const bool above = sc>=WK_LFX_THR[si];\n"
"            wkHist = (uint8_t)(((wkHist<<1) | (above?1:0)) & 7);\n"
"            const int cnt = (wkHist&1) + ((wkHist>>1)&1) + ((wkHist>>2)&1);\n"
"            const bool strong = sc >= WK_LFX_THR[si] + 0.20f;\n"
"            if(above && (cnt>=2 || strong) && millis()>wkCooldownUntil){\n"
"              wkCooldownUntil=millis()+2500; wkLastFireMs=millis(); wkFireCount=wkFireCount+1; wkFired=true; wkLfxHit=0; wkHist=0;\n"
"            }\n"
"          }\n")

for o in (old_thr, old_trig):
    if s.count(o) != 1:
        print("GAGAL: target tidak unik/tidak ada:", o.strip()[:70]); sys.exit(1)
s = s.replace(old_thr, new_thr).replace(old_trig, new_trig)
open(p, "w", encoding="utf-8").write(s)
print("OK: WW_LOOSE_V1 dipasang di", p)

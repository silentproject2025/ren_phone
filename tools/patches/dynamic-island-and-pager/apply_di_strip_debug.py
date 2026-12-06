#!/usr/bin/env python3
# apply_di_strip_debug.py -- DI_STRIP_DBG  (target: firmware/phone/phone.ino)  -- SEMENTARA, untuk diagnosa
# Syarat: apply_di_strip.py (DI_STRIP_V1) sudah terpasang.
# Setelah pil Dynamic Island selesai menghilang, muncul toast + log serial:
#   DI S<n>/<us> F<n>/<us> X<n>(<kode>) L<n>
#   S = jumlah frame-STRIP dan rata2 waktunya (mikrodetik, render+push)
#   F = jumlah frame PENUH selama pil aktif dan rata2 waktunya
#   X = berapa kali frame-strip ditolak, (<kode>) = alasan terakhir:
#       1 snapshot tak sah | 2 homeBandReady=false | 3 bukan Home | 4 terkunci/CC/shade/switcher
#       5 AOD/menu/panggilan/banner/thumbnail | 6 keyboard/cari/jiggle | 7 toast aktif / pager bergerak | 8 buffer
#   L = alasan redraw lain bareng pil (jam, baterai, widget, dll) -> dipaksa frame penuh
# Hapus nanti dengan: git revert <commit patch ini>
# Jalankan dari root repo:  python3 apply_di_strip_debug.py
import os, sys
PH = os.path.join("firmware", "phone", "phone.ino")
if not os.path.exists(PH): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % PH)
s = open(PH, encoding="utf-8", newline="").read()
if "DI_STRIP_V1" not in s: sys.exit("GAGAL: pasang apply_di_strip.py dulu.")
if "DI_STRIP_DBG" in s: print("sudah terpasang"); sys.exit(0)
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n")

def rep(src, old, new, name):
    n = src.count(old)
    if n != 1: sys.exit("GAGAL: pola %s ditemukan %dx (harus 1x)." % (name, n))
    return src.replace(old, new)

# 1. penghitung global (sebelum diUpdate)
s = rep(s, "bool diStripReq = false;",
        "unsigned long dbgSN=0, dbgSUs=0, dbgFN=0, dbgFUs=0, dbgDeny=0, dbgOth=0; int diStripWhy=0, dbgWhy=0;   // DI_STRIP_DBG\n"
        "bool diStripReq = false;", "decl")

# 2. alasan penolakan di diStripPossible
s = rep(s, "  if(!diSnapValid || !homeBandReady) return false;\n",
        "  if(!diSnapValid){ diStripWhy=1; return false; }\n  if(!homeBandReady){ diStripWhy=2; return false; }\n", "why1")
s = rep(s, "  if(curScreen()!=SCR_HOME) return false;\n  if(locked ||",
        "  if(curScreen()!=SCR_HOME){ diStripWhy=3; return false; }\n  if(locked ||", "why3")
s = rep(s, "panelPullActive || ccAnimating) return false;\n", "panelPullActive || ccAnimating){ diStripWhy=4; return false; }\n", "why4")
s = rep(s, "callBannerActive() || nyxShotThumbActive()) return false;\n", "callBannerActive() || nyxShotThumbActive()){ diStripWhy=5; return false; }\n", "why5")
s = rep(s, "homeJiggle || homeGoneIdx>=0) return false;\n", "homeJiggle || homeGoneIdx>=0){ diStripWhy=6; return false; }\n", "why6")
s = rep(s, "  if(toastVisibleNow() || hpMotionNow()) return false;\n", "  if(toastVisibleNow() || hpMotionNow()){ diStripWhy=7; return false; }\n", "why7")
s = rep(s, "diSnap.width()!=canvas.width()) return false;\n", "diSnap.width()!=canvas.width()){ diStripWhy=8; return false; }\n", "why8")

# 3. diUpdate: hitung penolakan + laporan setelah pil hilang
old = "      } else needRedraw = true;\n      diDeferred = false;\n    }\n  }\n"
new = ("      } else { needRedraw = true; if(diWant){ dbgDeny++; dbgWhy = diStripWhy; } }   // DI_STRIP_DBG\n"
       "      diDeferred = false;\n    }\n  }\n"
       "  if(diState==DI_IDLE && diTargetState==DI_IDLE && !midAnim && (dbgSN+dbgFN+dbgDeny+dbgOth)>0){   // DI_STRIP_DBG: laporan\n"
       "    char dbgB[64];\n"
       "    snprintf(dbgB, sizeof(dbgB), \"DI S%lu/%lu F%lu/%lu X%lu(%d) L%lu\",\n"
       "             dbgSN, dbgSN?dbgSUs/dbgSN:0UL, dbgFN, dbgFN?dbgFUs/dbgFN:0UL, dbgDeny, dbgWhy, dbgOth);\n"
       "    Serial.printf(\"[di-strip] %s\\n\", dbgB);\n"
       "    showToast(dbgB, 4000);\n"
       "    dbgSN=dbgSUs=dbgFN=dbgFUs=dbgDeny=dbgOth=0;\n"
       "  }\n")
s = rep(s, old, new, "diUpdate")

# 4. loop: ukur frame-strip, frame penuh selama pil aktif, dan alasan lain
s = rep(s, "      if(needRedraw){ redrawBefore=true; }",
        "      if(needRedraw){ redrawBefore=true; dbgOth++; }   // DI_STRIP_DBG", "loop-other")
s = rep(s, "{ diStripRender(); homeWarmMarkReady(); }",
        "{ unsigned long dbgT0=micros(); diStripRender(); homeWarmMarkReady(); dbgSN++; dbgSUs+=micros()-dbgT0; }   // DI_STRIP_DBG", "loop-strip")
s = rep(s, "        renderCurrentFrame(); push();\n        homeCacheValid=false;",
        "        { unsigned long dbgT0=micros(); renderCurrentFrame(); push();   // DI_STRIP_DBG\n"
        "          if(diState!=DI_IDLE || diTargetState!=DI_IDLE){ dbgFN++; dbgFUs+=micros()-dbgT0; } }\n"
        "        homeCacheValid=false;", "loop-full")

open(PH, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
print("OK: DI_STRIP_DBG terpasang")

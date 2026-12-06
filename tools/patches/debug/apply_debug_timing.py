#!/usr/bin/env python3
# apply_debug_timing.py -- DBG_TIMING_V1  (target: lockcred_renphone.ino + phone.ino)  -- SEMENTARA, untuk diagnosa
# Menampilkan waktu langsung di layar (tanpa serial monitor):
#  - setelah PIN benar, pulau notifikasi "Terbuka hash X ms buka Y ms"  (X = verifikasi PIN, Y = render Home + animasi)
#  - setelah mengetuk tile CC, toast "CC aksi X ms frame Y ms"          (X = waktu fungsi aksi tile, Y = waktu menggambar panel CC ke canvas)
# Hapus nanti dengan: git revert <commit patch ini>
import os, sys
PH = os.path.join("firmware", "phone", "phone.ino")
LC = os.path.join("firmware", "phone", "lockcred_renphone.ino")
for p in (PH, LC):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
ph = open(PH, encoding="utf-8", newline="").read()
lc = open(LC, encoding="utf-8", newline="").read()
if "DBG_TIMING_V1" in ph or "DBG_TIMING_V1" in lc: print("sudah terpasang"); sys.exit(0)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)

lc = sub(lc, "static bool lcCheck(const char* b, uint8_t n) {\n",
"static uint32_t lcDbgHash = 0;   // DBG_TIMING_V1\nstatic bool lcCheck(const char* b, uint8_t n) {\n", "lcCheck decl")
lc = sub(lc, "  Serial.printf(\"[LOCK] verifikasi %lu ms (iter=%u)\\n\"",
"  lcDbgHash = millis() - t0;   // DBG_TIMING_V1\n  Serial.printf(\"[LOCK] verifikasi %lu ms (iter=%u)\\n\"", "lcCheck time")
lc = sub(lc, "  diNotify('D', RPTR(\"Terbuka\"), T().accent, 1100, false);\n",
"  { static char dbg[56]; snprintf(dbg, sizeof(dbg), \"Terbuka hash %lums buka %lums\", (unsigned long)lcDbgHash, (unsigned long)(millis() - t0));   // DBG_TIMING_V1\n    diNotify('D', dbg, T().accent, 3000, false); }\n", "lcUnlock notify")

ph = sub(ph, "void drawControlCenter(LGFX_Sprite& s){\n  int ph = (int)ccOffset;",
"unsigned long ccDbgFrameMs = 0;   // DBG_TIMING_V1\nvoid drawControlCenter(LGFX_Sprite& s){\n  int ph = (int)ccOffset;", "drawControlCenter")
ph = sub(ph, "  ccDrawLiveH(s, ph, true);                      // jalur live (diam / PSRAM tipis)",
"  { unsigned long dbgT = millis(); ccDrawLiveH(s, ph, true); ccDbgFrameMs = millis() - dbgT; }   // DBG_TIMING_V1: jalur live (diam / PSRAM tipis)", "live draw")
ph = sub(ph, "  if(actions[i]) actions[i]();\n  needRedraw=true;\n}",
"  unsigned long dbgT = millis();   // DBG_TIMING_V1\n  if(actions[i]) actions[i]();\n  { static char dbg[48]; snprintf(dbg, sizeof(dbg), \"CC aksi %lums frame %lums\", (unsigned long)(millis() - dbgT), ccDbgFrameMs); showToast(dbg, 3000); }\n  needRedraw=true;\n}", "ccRunTap")
open(PH, "w", encoding="utf-8", newline="").write(ph)
open(LC, "w", encoding="utf-8", newline="").write(lc)
print("OK: DBG_TIMING_V1 terpasang.")

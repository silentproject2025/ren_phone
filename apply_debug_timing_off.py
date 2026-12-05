#!/usr/bin/env python3
# apply_debug_timing_off.py -- mematikan DBG_TIMING_V1 (kebalikan apply_debug_timing.py)
# Notifikasi "Terbuka hash X ms buka Y ms" kembali jadi "Terbuka", dan toast "CC aksi ... frame ..." dihapus.
# Jalankan dari root repo:  python3 apply_debug_timing_off.py
import os, sys
PH = os.path.join("firmware", "phone", "phone.ino")
LC = os.path.join("firmware", "phone", "lockcred_renphone.ino")
for p in (PH, LC):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
ph = open(PH, encoding="utf-8", newline="").read()
lc = open(LC, encoding="utf-8", newline="").read()
if "DBG_TIMING_V1" not in ph and "DBG_TIMING_V1" not in lc: print("debug timing tidak terpasang / sudah dimatikan"); sys.exit(0)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)
lc = sub(lc, "static uint32_t lcDbgHash = 0;   // DBG_TIMING_V1\n", "", "lcDbgHash decl")
lc = sub(lc, "  lcDbgHash = millis() - t0;   // DBG_TIMING_V1\n", "", "lcDbgHash set")
lc = sub(lc, "  { static char dbg[56]; snprintf(dbg, sizeof(dbg), \"Terbuka hash %lums buka %lums\", (unsigned long)lcDbgHash, (unsigned long)(millis() - t0));   // DBG_TIMING_V1\n    diNotify('D', dbg, T().accent, 3000, false); }\n",
         "  diNotify('D', RPTR(\"Terbuka\"), T().accent, 1100, false);\n", "lcUnlock notify")
ph = sub(ph, "unsigned long ccDbgFrameMs = 0;   // DBG_TIMING_V1\n", "", "ccDbgFrameMs decl")
ph = sub(ph, "  { unsigned long dbgT = millis(); ccDrawLiveH(s, ph, true); ccDbgFrameMs = millis() - dbgT; }   // DBG_TIMING_V1: jalur live (diam / PSRAM tipis)",
         "  ccDrawLiveH(s, ph, true);                      // jalur live (diam / PSRAM tipis)", "live draw")
ph = sub(ph, "  unsigned long dbgT = millis();   // DBG_TIMING_V1\n  if(actions[i]) actions[i]();\n  { static char dbg[48]; snprintf(dbg, sizeof(dbg), \"CC aksi %lums frame %lums\", (unsigned long)(millis() - dbgT), ccDbgFrameMs); showToast(dbg, 3000); }\n  needRedraw=true;\n}",
         "  if(actions[i]) actions[i]();\n  needRedraw=true;\n}", "ccRunTap")
open(PH, "w", encoding="utf-8", newline="").write(ph)
open(LC, "w", encoding="utf-8", newline="").write(lc)
print("OK: debug timing dimatikan.")

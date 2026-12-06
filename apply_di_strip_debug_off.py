#!/usr/bin/env python3
# apply_di_strip_debug_off.py -- DI_STRIP_DBG_OFF  (target: firmware/phone/phone.ino)
# Mematikan toast debug "DI S.. F.. X.. L.." setelah pil Dynamic Island selesai.
# Log serial "[di-strip] ..." tetap ada (murah, tanpa efek ke layar).
# Jalankan dari root repo:  python3 apply_di_strip_debug_off.py
import os, sys
PH = os.path.join("firmware", "phone", "phone.ino")
if not os.path.exists(PH): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % PH)
s = open(PH, encoding="utf-8", newline="").read()
if "DI_STRIP_DBG_OFF" in s: print("sudah terpasang"); sys.exit(0)
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n")
old = "    showToast(dbgB, 4000);\n    dbgSN=dbgSUs="
if s.count(old) != 1: sys.exit("GAGAL: pola toast debug ditemukan %dx (harus 1x); apply_di_strip_debug.py terpasang?" % s.count(old))
s = s.replace(old, "    // showToast(dbgB, 4000);   // DI_STRIP_DBG_OFF: toast debug dimatikan, log serial tetap\n    dbgSN=dbgSUs=")
open(PH, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
print("OK: toast debug DI dimatikan")

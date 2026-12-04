#!/usr/bin/env python3
# apply_lock_rehash.py -- LOCK_REHASH_V1  (target: firmware/phone/lockcred_renphone.ino)
# PIN lama disimpan dengan 2000 putaran PBKDF2 (~0,1 dtk tiap unlock). Begitu unlock berhasil dan hash tersimpan
# bukan LC_ITER (300), hash disimpan ulang dengan LC_ITER -> unlock berikutnya ~7x lebih ringan. PIN tidak berubah.
# Jalankan dari root repo:  python3 apply_lock_rehash.py
import os, sys
P = os.path.join("firmware", "phone", "lockcred_renphone.ino")
if not os.path.exists(P): sys.exit("GAGAL: jalankan dari root repo.")
s = open(P, encoding="utf-8", newline="").read()
if "LOCK_REHASH_V1" in s: print("sudah terpasang"); sys.exit(0)
o = "      lcOkReset();\n      if (lcPurpose == LCP_GATE) { lcUnlock(); return; }\n"
n = ("      lcOkReset();\n"
     "      if (lcPurpose == LCP_GATE && lcIter != LC_ITER) lcSave(lcMode, lcBuf, lcLen);   // LOCK_REHASH_V1\n"
     "      if (lcPurpose == LCP_GATE) { lcUnlock(); return; }\n")
if s.count(o) != 1: sys.exit("GAGAL: pola ditemukan %dx (harus 1x)." % s.count(o))
open(P, "w", encoding="utf-8", newline="").write(s.replace(o, n))
print("OK: LOCK_REHASH_V1 terpasang.")

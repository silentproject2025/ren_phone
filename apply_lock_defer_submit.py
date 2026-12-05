#!/usr/bin/env python3
# apply_lock_defer_submit.py -- LOCK_DEFER_V1  (target: firmware/phone/lockcred_renphone.ino)
# Bug: lcDigit() memanggil needRedrawNow() lalu lcSubmit() di putaran yang sama. needRedrawNow() hanya menaikkan flag;
# tidak ada yang menggambar. Jadi hash PIN (dan di setup: hash + tulis NVS) jalan SEBELUM digit terakhir / tombol yang
# ditekan sempat tampil -> layar terlihat beku sebentar, baru berubah. Sekarang submit dijalankan di putaran loop()
# berikutnya, sesudah frame dengan digit terakhir benar-benar digambar. Berlaku untuk cek PIN saat unlock, PIN lama,
# dan konfirmasi PIN baru saat setup. (Pola tidak berubah: titik sudah digambar selama jari bergerak.)
# Jalankan dari root repo:  python3 apply_lock_defer_submit.py
import os, sys
P = os.path.join("firmware", "phone", "lockcred_renphone.ino")
if not os.path.exists(P): sys.exit("GAGAL: jalankan dari root repo.")
s = open(P, encoding="utf-8", newline="").read()
if "LOCK_DEFER_V1" in s: print("sudah terpasang"); sys.exit(0)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)
s = sub(s, "static uint32_t lcIter = SEC_PW_ITER;",
"static bool lcSubPend = false;   // LOCK_DEFER_V1: submit PIN menunggu satu frame\nstatic uint32_t lcIter = SEC_PW_ITER;", "decl")
s = sub(s, "  if (lcLen == lcWantLen()) { needRedraw = true; needRedrawNow(); lcSubmit(); }   // gambar titik terakhir dulu (hash ~0,1 dtk)",
"  if (lcLen == lcWantLen()) { needRedraw = true; lcSubPend = true; }   // LOCK_DEFER_V1: submit di loop berikutnya, sesudah titik terakhir digambar", "lcDigit")
s = sub(s, "  if (lcGate) lastLockActivityMs = now;",
"  if (lcSubPend) {   // LOCK_DEFER_V1\n    lcSubPend = false;\n    if (lcOpen && lcLen > 0 && lcLen == lcWantLen()) { lcSubmit(); needRedraw = true; }\n    return;\n  }\n  if (lcGate) lastLockActivityMs = now;", "input")
open(P, "w", encoding="utf-8", newline="").write(s)
print("OK: LOCK_DEFER_V1 terpasang.")

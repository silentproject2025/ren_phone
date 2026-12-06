#!/usr/bin/env python3
# apply_pin_lockout.py -- LC_LOCKOUT_V1  (target: firmware/phone/lockcred_renphone.ino, CHANGELOG.md)
# Saat papan PIN terkunci (salah berkali-kali):
#  1) hitung mundur dibaca manusia: 4:59 / 1:00:00, bukan "3600s"
#  2) tombol angka diredupkan dan tidak menampilkan efek tekan (input memang ditolak, jadi jangan terlihat "bisa ditekan")
# Getar ketuk tombol dan getar PIN salah sudah ada sebelumnya, tidak diubah.
# Jalankan dari root repo:  python3 apply_pin_lockout.py
import os, sys
LC = os.path.join("firmware", "phone", "lockcred_renphone.ino")
CL = "CHANGELOG.md"
for p in (LC, CL):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
s = open(LC, encoding="utf-8", newline="").read()
cl = open(CL, encoding="utf-8", newline="").read()
if "LC_LOCKOUT_V1" in s: print("sudah terpasang"); sys.exit(0)
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n"); cl = cl.replace("\r\n", "\n")
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)

s = sub(s,
"static uint32_t lcLockLeft() { return (uint32_t)((lcLockUntil - millis()) / 1000UL) + 1; }\n",
"static uint32_t lcLockLeft() { return (uint32_t)((lcLockUntil - millis()) / 1000UL) + 1; }\n"
"static void lcFmtLeft(char* o, size_t n, uint32_t sec) {   // LC_LOCKOUT_V1: 59s / 4:59 / 1:00:00\n"
"  if (sec >= 3600) snprintf(o, n, \"%u:%02u:%02u\", (unsigned)(sec / 3600), (unsigned)(sec / 60 % 60), (unsigned)(sec % 60));\n"
"  else if (sec >= 60) snprintf(o, n, \"%u:%02u\", (unsigned)(sec / 60), (unsigned)(sec % 60));\n"
"  else snprintf(o, n, \"%us\", (unsigned)sec);\n"
"}\n", "helper")

s = sub(s,
"  if (lcLockedNow()) { snprintf(mb, sizeof(mb), \"%s %us\", RPTR(\"Coba lagi dalam\"), (unsigned)lcLockLeft()); msg = mb; mc = T().danger; }\n",
"  if (lcLockedNow()) { char tl[16]; lcFmtLeft(tl, sizeof(tl), lcLockLeft()); snprintf(mb, sizeof(mb), \"%s %s\", RPTR(\"Coba lagi dalam\"), tl); msg = mb; mc = T().danger; }   // LC_LOCKOUT_V1\n", "pesan")

s = sub(s,
"      bool pr = (lcPress == i);\n",
"      bool pr = (lcPress == i) && !lcLockedNow();   // LC_LOCKOUT_V1: terkunci = tidak ada efek tekan\n", "pr")

s = sub(s,
"      uint16_t tc = pr ? appIconInk(T().accent) : fg;\n",
"      uint16_t tc = pr ? appIconInk(T().accent) : fg;\n"
"      if (lcLockedNow()) tc = blend565(keyBg, fg, 90);   // LC_LOCKOUT_V1: angka diredupkan saat terkunci\n", "warna angka")

s = sub(s,
"    lcPress = i; needRedraw = true;\n",
"    if (lcLockedNow()) return;   // LC_LOCKOUT_V1: terkunci = abaikan sentuhan, tanpa efek tekan\n"
"    lcPress = i; needRedraw = true;\n", "input")

m = "## Unreleased\n"
if m not in cl: sys.exit("GAGAL: '## Unreleased' tidak ada di CHANGELOG.md")
cl = cl.replace(m, m + "- Improved: PIN lockout screen (LC_LOCKOUT_V1). The countdown reads 4:59 or 1:00:00 instead of raw seconds, and the digit keys are dimmed with no press effect while locked out. Hash and lockout logic unchanged. Not yet compiled or tested on a device. Script: `apply_pin_lockout.py`\n", 1)
open(LC, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
open(CL, "w", encoding="utf-8", newline="").write(cl.replace("\n", nl))
print("OK: LC_LOCKOUT_V1 terpasang")

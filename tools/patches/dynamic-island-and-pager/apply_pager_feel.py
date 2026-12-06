#!/usr/bin/env python3
# apply_pager_feel.py -- PAGER_FEEL_V1  (target: firmware/phone/pager_renphone.ino, CHANGELOG.md)
# Swipe Home landscape: usap pendek langsung pindah halaman, seperti launcher HP.
#  1) kunci arah lebih toleran ke mendatar: swipe miring (dx >= 0.6*dy) dihitung geser halaman. Dulu dx < dy mengunci
#     'vertikal', dan karena HP_VGAIN=0 gesernya tidak melakukan apa-apa (terasa 'tidak mau geser')
#  2) kecepatan lepas = yang lebih besar antara kecepatan akhir dan kecepatan rata-rata seluruh usapan
#     (usapan pendek dan cepat hanya punya 1-3 sampel, rata-rata EMA-nya jadi terlalu kecil)
#  3) ambang flick 0.16 -> 0.12 px/ms
# Jalankan dari root repo:  python3 apply_pager_feel.py
import os, sys
PG = os.path.join("firmware", "phone", "pager_renphone.ino")
CL = "CHANGELOG.md"
for p in (PG, CL):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
s = open(PG, encoding="utf-8", newline="").read()
cl = open(CL, encoding="utf-8", newline="").read()
if "PAGER_FEEL_V1" in s: print("sudah terpasang"); sys.exit(0)
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n"); cl = cl.replace("\r\n", "\n")
def sub(s, o, n, l, cnt=1):
    c = s.count(o)
    if c != cnt: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus %dx)." % (l, c, cnt))
    return s.replace(o, n)

s = sub(s, "hpLock = (abs(dx) >= abs(dy)) ? 1 : 2;",
           "hpLock = (abs(dx) * 5 >= abs(dy) * 3) ? 1 : 2;   // PAGER_FEEL_V1: toleran ke mendatar (vertikal tidak melakukan apa-apa)", "kunci arah", 2)

s = sub(s, "    float v = hpVel; if(v > 2.4f) v = 2.4f; if(v < -2.4f) v = -2.4f;\n",
"    float v = hpVel;\n"
"    {   // PAGER_FEEL_V1: usapan pendek-cepat -> pakai kecepatan rata-rata kalau lebih besar dari kecepatan akhir\n"
"      float dtA = (float)(millis() - swipeStartTime); if(dtA < 40.0f) dtA = 40.0f;\n"
"      const float vAvg = (hpX - (float)(hpStartPage * W)) / dtA;\n"
"      if(fabsf(vAvg) > fabsf(v)) v = vAvg;\n"
"    }\n"
"    if(v > 2.4f) v = 2.4f; if(v < -2.4f) v = -2.4f;\n", "kecepatan")

s = sub(s, "#define HP_FLICK_V    0.16f ", "#define HP_FLICK_V    0.12f ", "flick")

m = "## Unreleased\n"
if m not in cl: sys.exit("GAGAL: '## Unreleased' tidak ada di CHANGELOG.md")
cl = cl.replace(m, m + "- Improved: landscape Home swipe feels like a phone launcher (PAGER_FEEL_V1). A slightly diagonal swipe is now treated as a page swipe (it used to lock to vertical, which does nothing), the release speed also uses the average speed of the whole stroke so short quick swipes flip the page, and the flick threshold is 0.12 px/ms (was 0.16). Not yet tested on a device. Script: `apply_pager_feel.py`\n", 1)
open(PG, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
open(CL, "w", encoding="utf-8", newline="").write(cl.replace("\n", nl))
print("OK: PAGER_FEEL_V1 terpasang")

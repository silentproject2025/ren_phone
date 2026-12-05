#!/usr/bin/env python3
# apply_glass_ui.py -- GLASS_UI_V1  (target: firmware/phone/pager_renphone.ino, firmware/phone/phone.ino, CHANGELOG.md)
#  1) titik halaman Home: titik aktif jadi pil yang memanjang dan mengikuti geseran halaman (gaya sama dgn indikator app switcher)
#  2) kalkulator: tombol pil dapat cincin tipis (serasi dgn papan PIN baru)
#  3) keypad angka (widget numerik): tombol jadi pil + cincin tipis
# Hanya menggambar; posisi tombol, area sentuh, dan logika tidak berubah.
# Jalankan dari root repo:  python3 apply_glass_ui.py
import os, sys
PG = os.path.join("firmware", "phone", "pager_renphone.ino")
PH = os.path.join("firmware", "phone", "phone.ino")
CL = "CHANGELOG.md"
for p in (PG, PH, CL):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
def rd(p): return open(p, encoding="utf-8", newline="").read()
pg, ph, cl = rd(PG), rd(PH), rd(CL)
if "GLASS_UI_V1" in pg or "GLASS_UI_V1" in ph: print("sudah terpasang"); sys.exit(0)
nls = {p: ("\r\n" if "\r\n" in t else "\n") for p, t in ((PG, pg), (PH, ph), (CL, cl))}
pg, ph, cl = [t.replace("\r\n", "\n") for t in (pg, ph, cl)]
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)

pg = sub(pg,
"  const int gap = 11, total = (hpN - 1) * gap;\n"
"  const int cy = RP_NO_DOCK ? (homeDockY() + 6) : (homeDockY() - 2);   // NO-DOCK: titik di strip bawah, tidak nabrak label baris terakhir\n"
"  int x = SCR_W / 2 - total / 2;\n"
"  for(int i = 0; i < hpN; i++, x += gap){\n"
"    if(i == cur) s.fillCircle(x, cy, 3, T().accent);\n"
"    else s.fillCircle(x, cy, 2, T().subtext);\n"
"  }\n",
"  const int cy = RP_NO_DOCK ? (homeDockY() + 6) : (homeDockY() - 2);   // NO-DOCK: titik di strip bawah, tidak nabrak label baris terakhir\n"
"  // GLASS_UI_V1: titik aktif = pil yang memanjang, mengikuti geseran halaman (diam = tepat di halaman sekarang)\n"
"  float pos = (float)cur;\n"
"  if(hpMotionNow()){ const int Wd = hpW(); if(Wd > 0) pos = hpX / (float)Wd; }\n"
"  if(pos < 0.0f) pos = 0.0f;\n"
"  if(pos > (float)(hpN - 1)) pos = (float)(hpN - 1);\n"
"  int wd[HP_MAXP]; float cls[HP_MAXP]; int total = 0;\n"
"  for(int i = 0; i < hpN && i < HP_MAXP; i++){\n"
"    float cl = 1.0f - fabsf((float)i - pos); if(cl < 0.0f) cl = 0.0f;\n"
"    cls[i] = cl; wd[i] = 6 + (int)(8.0f * cl); total += wd[i] + 6;\n"
"  }\n"
"  int x = SCR_W / 2 - (total - 6) / 2;\n"
"  for(int i = 0; i < hpN && i < HP_MAXP; i++){\n"
"    nyxAaRR(s, x, cy - 3, wd[i], 6, 3, lerpColor565(blend565(T().subtext, T().bg, 110), T().accent, cls[i]));\n"
"    x += wd[i] + 6;\n"
"  }\n", "titik halaman")

ph = sub(ph,
"      nyxAaRR(s, x,y,w,h,h/2,bg); // iOS: tombol pil/bulat penuh\n",
"      nyxAaRR(s, x,y,w,h,h/2,bg); // iOS: tombol pil/bulat penuh\n"
"      nyxAaRRRing(s, x,y,w,h,h/2, blend565(bg, (isOp||isEq) ? (uint16_t)0xFFFF : T().text, 50));   // GLASS_UI_V1: cincin tipis\n", "kalkulator")

ph = sub(ph,
"      iosRR(s,x,y,kw,kh,6, special? T().accent2 : T().surface2);\n",
"      {   // GLASS_UI_V1: pil + cincin tipis\n"
"        uint16_t kc = special ? T().accent2 : T().surface2;\n"
"        nyxAaRR(s,x,y,kw,kh,kh/2,kc);\n"
"        nyxAaRRRing(s,x,y,kw,kh,kh/2, blend565(kc, special ? (uint16_t)0xFFFF : T().text, 50));\n"
"      }\n", "keypad angka")

m = "## Unreleased\n"
if m not in cl: sys.exit("GAGAL: '## Unreleased' tidak ada di CHANGELOG.md")
cl = cl.replace(m, m + "- Improved: Home page dots, calculator and numeric keypad share the glass look of the new PIN pad (GLASS_UI_V1). The active page dot is a pill that stretches and follows the swipe; calculator and keypad buttons are pills with a thin ring. Drawing only, touch areas and logic are unchanged. Not yet compiled or tested on a device. Script: `apply_glass_ui.py`\n", 1)
for p, t in ((PG, pg), (PH, ph), (CL, cl)):
    open(p, "w", encoding="utf-8", newline="").write(t.replace("\n", nls[p]))
print("OK: GLASS_UI_V1 terpasang")

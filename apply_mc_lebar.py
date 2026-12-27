#!/usr/bin/env python3
# apply_mc_lebar.py -- MC_LEBAR_V1: mode tampilan "Lebar 400x250". Pasang SESUDAH apply_mc_tampilan.py.
import sys, pathlib
T = pathlib.Path("firmware/phone/mc_touch.h")
D = pathlib.Path("firmware/phone/doom_renphone.ino")
if not T.exists() or not D.exists(): sys.exit("Jalankan dari folder repo ren_phone.")
t = T.read_text(); d = D.read_text()
if "MC_VIEW_V1" not in t: sys.exit("Pasang apply_mc_tampilan.py dulu.")
if "MC_LEBAR_V1" in t: sys.exit("Patch sudah terpasang.")

def sub(s, old, new, count=1):
    if s.count(old) != count: sys.exit("GAGAL, anchor tidak cocok (tidak ada file yang diubah):\n" + old)
    return s.replace(old, new)

t = sub(t, "#define MC_KY 60\n", """#define MC_KY 60
#define MC_LX 40                     // MC_LEBAR_V1: mode 3 = frame 400x250 di tengah
#define MC_LY 35
""")
# sentuh: ketukan menu dan hotbar
t = sub(t, "mcTapX = (uint16_t)constrain(mcView == 2 ? (f.x - MC_KX) * 3 / 2 : f.x, 0, 511); mcTapY = (uint16_t)constrain(mcView == 2 ? (f.y - MC_KY) * 8 / 5 : f.y, 0, 1023);",
"mcTapX = (uint16_t)constrain(mcView == 2 ? (f.x - MC_KX) * 3 / 2 : mcView == 3 ? (f.x - MC_LX) * 6 / 5 : f.x, 0, 511); mcTapY = (uint16_t)constrain(mcView == 2 ? (f.y - MC_KY) * 8 / 5 : mcView == 3 ? (f.y - MC_LY) * 32 / 25 : f.y, 0, 1023);")
t = sub(t, "if(mcView != 2 && y >= SCR_H - 40", "if(mcView < 2 && y >= SCR_H - 40")
t = sub(t, "    if(mcView == 2 && y >= MC_KY + 175", """    if(mcView == 3 && y >= MC_LY + 219 && y < MC_LY + 250 && x >= MC_LX + 88 && x < MC_LX + 313){ mcSlotPick = (x - MC_LX - 88) * 2 / 45 + 1; mcSlotUntil = millis() + 180; return; }
    if(mcView == 2 && y >= MC_KY + 175""")
# susun piksel
t = sub(t, "  if(mcView == 2){\n    const bool in = dy", """  if(mcView == 3){
    const bool in = dy >= MC_LY && dy < MC_LY + 250;
    const uint8_t* src = in ? fb + (size_t)((dy - MC_LY) * 4 / 5) * VF_W : nullptr;
    for(int x = xa; x < xb; x++) o[x - xa] = (in && x >= MC_LX && x < MC_LX + 400) ? palx[src[(x - MC_LX) * 4 / 5]] : 0;
  } else if(mcView == 2){
    const bool in = dy""")
t = sub(t, "mcView == 2 && a*a + b*b >=", "mcView >= 2 && a*a + b*b >=") if "mcView == 2 && a*a + b*b >=" in t else t
# gambar blok
t = sub(t, "    if(mcView == 2){ mcRect(", """    if(mcView == 3){ const int l0 = (y * 5 + 3) / 4, l1 = ((y + n) * 5 + 3) / 4; mcRect(fb, palx, MC_LX, MC_LY + l0, 400, l1 - l0, dmab, c); continue; }
    if(mcView == 2){ mcRect(""")
t = sub(t, "  if(mcView == 2){       // kontrol di bingkai hitam", "  if(mcView >= 2){       // kontrol di bingkai hitam")

d = sub(d, 'mcView = pr.getInt("mcview", 0) % 3;', 'mcView = pr.getInt("mcview", 0) % 4;')
d = sub(d, "mcView = (mcView + 1) % 3;", "mcView = (mcView + 1) % 4;")
d = sub(d, 'VN[3] = { "Layar: Penuh", "Layar: Selang-seling", "Layar: Kecil" };', 'VN[4] = { "Layar: Penuh", "Layar: Selang-seling", "Layar: Kecil", "Layar: Lebar" };')
T.write_text(t); D.write_text(d)
print("OK: MC_LEBAR_V1 terpasang.")

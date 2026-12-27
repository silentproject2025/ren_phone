#!/usr/bin/env python3
# apply_mc_halus.py -- MC_HALUS_V1: mode "Selang halus" (baris baru dicampur 50:50 dengan frame sebelumnya).
# Pasang SESUDAH apply_mc_lebar.py.
import sys, pathlib
T = pathlib.Path("firmware/phone/mc_touch.h")
D = pathlib.Path("firmware/phone/doom_renphone.ino")
if not T.exists() or not D.exists(): sys.exit("Jalankan dari folder repo ren_phone.")
t = T.read_text(); d = D.read_text()
if "MC_LEBAR_V1" not in t: sys.exit("Pasang apply_mc_lebar.py dulu.")
if "MC_HALUS_V1" in t: sys.exit("Patch sudah terpasang.")

def sub(s, old, new):
    if s.count(old) != 1: sys.exit("GAGAL, anchor tidak cocok (tidak ada file yang diubah):\n" + old)
    return s.replace(old, new)

t = sub(t, "// MC_VIEW_V1: susun piksel layar", """static uint8_t* mcPrev = nullptr;    // MC_HALUS_V1: salinan frame sebelumnya (64000 byte, PSRAM)

// MC_VIEW_V1: susun piksel layar""")
t = sub(t, "    for(int x = xa; x < xb; x++) o[x - xa] = palx[src[x * 2 / 3]];\n", """    if(mcView == 4 && mcPrev){
      const uint8_t* old = mcPrev + (src - fb);
      for(int x = xa; x < xb; x++){
        const int i = x * 2 / 3; uint16_t p = palx[src[i]];
        if(old[i] != src[i]){   // rata-rata RGB565 (palx tersimpan terbalik byte-nya)
          const uint16_t a = __builtin_bswap16(p), b = __builtin_bswap16(palx[old[i]]);
          p = __builtin_bswap16((uint16_t)(((a & 0xF7DE) >> 1) + ((b & 0xF7DE) >> 1)));
        }
        o[x - xa] = p;
      }
    } else for(int x = xa; x < xb; x++) o[x - xa] = palx[src[x * 2 / 3]];
""")
t = sub(t, "static uint32_t mcPend = 0, mcSig", "static uint32_t mcPend2 = 0;\nstatic uint32_t mcPend = 0, mcSig")
t = sub(t, "mcViewFresh = false; mcPend = 0;", """mcViewFresh = false; mcPend = 0; mcPend2 = 0;
    if(mcView == 4){ if(!mcPrev) mcPrev = (uint8_t*)ps_malloc(VF_W * VF_H); if(mcPrev) memcpy(mcPrev, fb, VF_W * VF_H); }""")
t = sub(t, "  if(mcView == 1){\n", """  if(mcView == 4){       // butuh satu giliran ekstra supaya baris campuran ikut bersih saat diam
    mcField ^= 1;
    draw |= mcPend | mcPend2;
    mcPend2 = mcPend & ~mask;
    mcPend = mask;
  }
  if(mcView == 1){
""")
t = sub(t, "  if(mcView >= 2){       // kontrol di bingkai hitam", """  if(mcView == 4 && mcPrev) for(int i = 0; i < VF_PKTS; i++){
    if(!(mask & (1u << i))) continue;
    const int y = i * VF_LINES, n = min((int)VF_LINES, VF_H - y);
    memcpy(mcPrev + (size_t)y * VF_W, fb + (size_t)y * VF_W, (size_t)n * VF_W);
  }
  if(mcView == 2 || mcView == 3){       // kontrol di bingkai hitam""")
# garis tepi tombol lompat: repo bisa berisi versi lama atau baru patch tampilan
RIM = "(mcView == 2 || mcView == 3) && a*a + b*b >="
if "mcView >= 2 && a*a + b*b >=" in t:
    t = sub(t, "mcView >= 2 && a*a + b*b >=", RIM)
elif "mcView == 2 && a*a + b*b >=" in t:
    t = sub(t, "mcView == 2 && a*a + b*b >=", RIM)
else:
    t = sub(t, "b >= -14 && b <= 8 && abs(a) <= (b + 14) * 3 / 4);",
            "(b >= -14 && b <= 8 && abs(a) <= (b + 14) * 3 / 4) || (" + RIM + " (MC_AR-3)*(MC_AR-3)));")
t = sub(t, "if(mcView < 2 && y >= SCR_H - 40", "if(mcView != 2 && mcView != 3 && y >= SCR_H - 40")

d = sub(d, 'mcView = pr.getInt("mcview", 0) % 4;', 'mcView = pr.getInt("mcview", 0) % 5;')
d = sub(d, "mcView = (mcView + 1) % 4;", "mcView = (mcView + 1) % 5;")
d = sub(d, 'VN[4] = { "Layar: Penuh", "Layar: Selang-seling", "Layar: Kecil", "Layar: Lebar" };',
           'VN[5] = { "Layar: Penuh", "Layar: Selang-seling", "Layar: Kecil", "Layar: Lebar", "Layar: Selang halus" };')
T.write_text(t); D.write_text(d)
print("OK: MC_HALUS_V1 terpasang.")

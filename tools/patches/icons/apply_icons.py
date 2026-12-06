#!/usr/bin/env python3
# apply_icons.py -- NYX_ICONS_V1  (target: firmware/phone/phone.ino + .github/workflows/build-firmware.yml)
# Ikon app Home/dock/switcher dari pack Phosphor (mask alpha 4-bit di icons_data.h), bukan gambar-tangan.
# Simbol tanpa mask tetap pakai gambar lama (fallback otomatis).
# Urutan (dari ROOT repo):
#   python3 tools/gen_icons.py      # hasilkan firmware/phone/icons_data.h (butuh internet + librsvg)
#   python3 apply_icons.py          # (--check = cek anchor saja)
import os, sys
M = "NYX_ICONS_V1"
P  = os.path.join("firmware", "phone", "phone.ino")
D  = os.path.join("firmware", "phone", "icons_data.h")
W  = os.path.join(".github", "workflows", "build-firmware.yml")
GI = ".gitignore"
CHECK = "--check" in sys.argv
def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)

if not os.path.exists(P): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % P)
if not os.path.exists(D) and not CHECK:
    sys.exit("GAGAL: %s belum ada. Jalankan dulu: python3 tools/gen_icons.py" % D)
s = rd(P)
if M in s: print("sudah terpasang"); sys.exit(0)

# 1) include data
s = sub(s, '#include "devpins.h"',
        '#include "icons_data.h"   // NYX_ICONS_V1: mask ikon Phosphor (dihasilkan tools/gen_icons.py)\n#include "devpins.h"',
        "include devpins")

# 2) helper + dispatch di drawAppIcon
OLD = ('void drawAppIcon(LGFX_Sprite& s, char sym, int cx, int cy, int r, uint16_t bgCircle){\n'
       '  modernIconBase(s,cx,cy,r,bgCircle); // UI-MODERN: squircle (dulu s.fillCircle)\n'
       '  uint16_t ic = appIconInk(bgCircle); // warna vektor ikon (kontras dgn lingkaran berwarna)\n')
HELPER = r'''// NYX_ICONS_V1: gambar mask alpha 4-bit (icons_data.h) berwarna `ink`, diskalakan ke sisi ~1.3*r.
// Skala turun >25% -> 2x2 supersample bilinear (halus), selain itu 1 sampel bilinear (cepat).
static inline uint8_t nyxIcA(const uint8_t* m, int x, int y){
  uint8_t b = pgm_read_byte(m + ((y*NYX_IC_N + x) >> 1));
  return (x & 1) ? (b & 15) : (b >> 4);
}
static bool nyxIconDraw(LGFX_Sprite& s, char sym, int cx, int cy, int r, uint16_t ink){
  const uint8_t* m = nullptr;
  for(int i=0;i<NYX_ICON_COUNT;i++) if(nyxIconTbl[i].sym==sym){ m = nyxIconTbl[i].m; break; }
  if(!m) return false;
  int D = (r*13)/10; if(D<8) D=8;
  const int N = NYX_IC_N;
  const int ns = (D*4 >= N*3) ? 1 : 2;
  const int x0 = cx - D/2, y0 = cy - D/2, sw = s.width(), sh = s.height();
  const uint32_t den = (uint32_t)(ns*ns) * 983040u;   // ns^2 * 15 * 65536
  for(int dy=0; dy<D; dy++){
    int py = y0+dy; if(py<0 || py>=sh) continue;
    for(int dx=0; dx<D; dx++){
      int px = x0+dx; if(px<0 || px>=sw) continue;
      uint32_t acc = 0;
      for(int oy=0; oy<ns; oy++){
        int32_t fy = ((int32_t)(2*ns*dy+2*oy+1)*N*128)/(ns*D) - 128;
        if(fy<0) fy=0; if(fy>(N-1)*256) fy=(N-1)*256;
        int iy=fy>>8, wy=fy&255, iy1=(iy+1<N)?iy+1:N-1;
        for(int ox=0; ox<ns; ox++){
          int32_t fx = ((int32_t)(2*ns*dx+2*ox+1)*N*128)/(ns*D) - 128;
          if(fx<0) fx=0; if(fx>(N-1)*256) fx=(N-1)*256;
          int ix=fx>>8, wx=fx&255, ix1=(ix+1<N)?ix+1:N-1;
          acc += (uint32_t)nyxIcA(m,ix ,iy )*(256-wx)*(256-wy) + (uint32_t)nyxIcA(m,ix1,iy )*wx*(256-wy)
               + (uint32_t)nyxIcA(m,ix ,iy1)*(256-wx)*wy       + (uint32_t)nyxIcA(m,ix1,iy1)*wx*wy;
        }
      }
      uint32_t a = (acc*255u)/den;
      if(a < 10) continue;
      if(a >= 246) s.drawPixel(px, py, ink);
      else s.drawPixel(px, py, blend565((uint16_t)s.readPixel(px,py), ink, (uint8_t)a));
    }
  }
  return true;
}
'''
NEW = HELPER + OLD + '  if(nyxIconDraw(s,sym,cx,cy,r,ic)) return; // NYX_ICONS_V1: pakai pack Phosphor; simbol tanpa mask jatuh ke gambar lama di bawah\n'
s = sub(s, OLD, NEW, "awal drawAppIcon")

# 3) workflow: salin header ke build_sketch
wf_msg = "workflow tidak ditemukan"
if os.path.exists(W):
    w = rd(W)
    if "icons_data.h" in w: wf_msg = "workflow sudah punya cp icons_data.h"
    else:
        a = "          cp firmware/phone/nyxmem.h build_sketch/\n"
        if w.count(a) == 1:
            w = w.replace(a, a + "          cp firmware/phone/icons_data.h build_sketch/   # NYX_ICONS_V1: mask ikon app (Phosphor)\n"); wf_msg = "workflow: cp icons_data.h ditambah"
        else: wf_msg = "PERINGATAN: anchor workflow %dx -- tambah manual: cp firmware/phone/icons_data.h build_sketch/" % w.count(a)
else: w = None

# 4) lisensi pihak ketiga
LIC = os.path.join("docs", "third-party-icons.md")
LICTXT = """# Third-party icons

App icons on the Home screen use masks generated from **Phosphor Icons** (https://phosphoricons.com),
MIT License, Copyright (c) Phosphor Icons (Tobias Fried & Helena Zhang).

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
associated documentation files (the "Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the
following condition: the above copyright notice and this permission notice shall be included in all copies
or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED. See the upstream
LICENSE file for the full text.
"""

if CHECK: print("anchor OK; %s" % wf_msg); sys.exit(0)
wr(P, s)
if w is not None: wr(W, w)
os.makedirs("docs", exist_ok=True)
if not os.path.exists(LIC): wr(LIC, LICTXT)
g = rd(GI) if os.path.exists(GI) else ""
if "tools/icons_cache/" not in g: wr(GI, g + ("" if g.endswith("\n") or not g else "\n") + "tools/icons_cache/\n")
print("OK: phone.ino dipatch (%s); %s; %s dibuat." % (M, wf_msg, LIC))

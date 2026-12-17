#!/usr/bin/env python3
"""CLOCK_OUTLINE_V1: jam Lock Screen gaya outline (vektor, anti-alias) menggantikan font yang di-zoom.
Memasang firmware/phone/clock_outline_core.h dan mengubah firmware/phone/phone.ino. Jalankan dari root repo:
python apply_clock_outline.py   (cocok bersama DEPTH_FX_V1: jam tetap bisa berada di belakang objek wallpaper)"""
import sys, pathlib

P = pathlib.Path("firmware/phone")
INO, HDR = P / "phone.ino", P / "clock_outline_core.h"
src = INO.read_text(encoding="utf-8", errors="surrogateescape")
if "CLOCK_OUTLINE_V1" in src:
    sys.exit("Patch sudah terpasang.")

def sub(old, new):
    global src
    n = src.count(old)
    if n != 1:
        sys.exit(f"GAGAL: anchor ketemu {n}x: {old[:70]!r}\nTidak ada file yang diubah.")
    src = src.replace(old, new)

CORE = r'''// clock_outline_core.h -- CLOCK_OUTLINE_V1: jam Lock Screen gaya outline (tanpa Arduino, bisa dites di PC).
// Digit = goresan garis tengah (garis lurus + busur) dgn setengah tebal CO_R. Gambar = medan jarak ke garis tengah:
// piksel dgn |jarak - CO_R| kecil = garis tepi (anti-alias), jarak < CO_R = isi tipis. Gabungan goresan otomatis jadi satu bentuk.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <math.h>

#define CO_R       0.115f            // setengah tebal goresan (satuan: tinggi garis tengah digit = 1)
#define CO_GAP     0.14f             // jarak antar karakter
#define CO_HU      (1.0f + 2.0f * CO_R)
#define CO_Q       16                // medan jarak: 1/16 px per langkah (maks ~15,9 px)
#define CO_MAXSEG  480

struct CoSeg { float x0, y0, x1, y1; };

struct CoCtx {
  CoSeg* s; int n, cap;
  float ox, oy, sc;                  // asal (px) dan skala (px per satuan)
  bool has; float lx, ly;            // titik terakhir (satuan)
};

static inline void coMove(CoCtx& c, float x, float y) { c.has = true; c.lx = x; c.ly = y; }
static inline void coLine(CoCtx& c, float x, float y) {
  if (!c.has) { coMove(c, x, y); return; }
  if (c.n < c.cap) {
    CoSeg& g = c.s[c.n++];
    g.x0 = c.ox + c.lx * c.sc; g.y0 = c.oy + c.ly * c.sc; g.x1 = c.ox + x * c.sc; g.y1 = c.oy + y * c.sc;
  }
  c.lx = x; c.ly = y;
}
static inline void coArc(CoCtx& c, float cx, float cy, float rx, float ry, float t0, float t1) {   // t: 0 = kanan, pi/2 = bawah (y ke bawah)
  float span = t1 - t0, a = span < 0 ? -span : span;
  int n = (int)(a / 0.22f) + 1;
  for (int i = 0; i <= n; i++) {
    float t = t0 + span * (float)i / (float)n;
    coLine(c, cx + rx * cosf(t), cy + ry * sinf(t));
  }
}
static inline void coQuad(CoCtx& c, float x1, float y1, float x2, float y2) {   // kurva kuadratik dari titik terakhir
  float x0 = c.lx, y0 = c.ly;
  for (int i = 1; i <= 10; i++) {
    float t = (float)i / 10.0f, u = 1.0f - t;
    coLine(c, u * u * x0 + 2 * u * t * x1 + t * t * x2, u * u * y0 + 2 * u * t * y1 + t * t * y2);
  }
}

static inline float coAdvance(char ch) {
  if (ch >= '0' && ch <= '9') return 0.5f + 2 * CO_R + CO_GAP;
  if (ch == ':') return 2 * CO_R + 2 * CO_GAP;
  if (ch == '-') return 0.5f + 2 * CO_R + CO_GAP;
  if (ch == ' ') return 0.4f;
  return 0.0f;
}
// lebar luar seluruh teks (satuan), tanpa jarak setelah karakter terakhir
static inline float coMeasure(const char* t) {
  float w = 0; int n = 0;
  for (; t[n]; n++) w += coAdvance(t[n]);
  return w > CO_GAP ? w - CO_GAP : w;
}

// gambar satu karakter; gx/gy = pojok kiri-atas kotak garis tengah (satuan, sudah termasuk CO_R)
static void coGlyph(CoCtx& c, char ch, float gx, float gy) {
  const float P = 3.14159265f;
  #define X(v) (gx + (v))
  #define Y(v) (gy + (v))
  switch (ch) {
    case '0': coArc(c, X(.25f), Y(.5f), .25f, .5f, 0, 2 * P); break;
    case '1': coMove(c, X(.04f), Y(.2f)); coLine(c, X(.3f), Y(0)); coLine(c, X(.3f), Y(1)); break;
    case '2': coArc(c, X(.25f), Y(.27f), .25f, .27f, P + .1f, 2 * P + .6f); coLine(c, X(0), Y(1)); coLine(c, X(.5f), Y(1)); break;
    case '3': coArc(c, X(.25f), Y(.26f), .24f, .26f, P + .35f, 2.5f * P);
              coArc(c, X(.25f), Y(.76f), .25f, .24f, 1.5f * P, 2.5f * P + .95f); break;
    case '4': coMove(c, X(.36f), Y(0)); coLine(c, X(0), Y(.68f)); coLine(c, X(.5f), Y(.68f));
              coMove(c, X(.36f), Y(0)); coLine(c, X(.36f), Y(1)); break;
    case '5': coMove(c, X(.47f), Y(0)); coLine(c, X(.06f), Y(0)); coLine(c, X(.03f), Y(.46f));
              coArc(c, X(.25f), Y(.68f), .27f, .32f, P + .68f, 2.5f * P + .9f); break;
    case '6': coMove(c, X(.45f), Y(.03f)); coQuad(c, X(0), Y(0), X(0), Y(.68f));
              coArc(c, X(.25f), Y(.68f), .25f, .32f, P, 3 * P); break;
    case '7': coMove(c, X(0), Y(0)); coLine(c, X(.5f), Y(0)); coLine(c, X(.14f), Y(1)); break;
    case '8': coArc(c, X(.25f), Y(.26f), .22f, .26f, 0, 2 * P);
              coMove(c, X(.5f), Y(.75f)); coArc(c, X(.25f), Y(.75f), .26f, .25f, 0, 2 * P); break;
    case '9': coArc(c, X(.25f), Y(.32f), .25f, .32f, 0, 2 * P);
              coMove(c, X(.5f), Y(.32f)); coQuad(c, X(.5f), Y(1), X(.05f), Y(.97f)); break;
    case ':': coMove(c, X(0), Y(.3f)); coLine(c, X(.0001f), Y(.3f));
              coMove(c, X(0), Y(.7f)); coLine(c, X(.0001f), Y(.7f)); break;
    case '-': coMove(c, X(.04f), Y(.5f)); coLine(c, X(.46f), Y(.5f)); break;
    default: break;
  }
  #undef X
  #undef Y
  c.has = false;
}

// susun semua goresan teks; (ox,oy) = pojok kiri-atas kotak LUAR (px), sc = px per satuan. Hasil: jumlah segmen.
static int coBuild(const char* t, float sc, float ox, float oy, CoSeg* out, int cap) {
  CoCtx c; c.s = out; c.n = 0; c.cap = cap; c.ox = ox; c.oy = oy; c.sc = sc; c.has = false; c.lx = c.ly = 0;
  float x = 0;
  for (int i = 0; t[i]; i++) {
    float gx = x + (t[i] == ':' ? CO_R : CO_R);
    coGlyph(c, t[i], gx, CO_R);
    x += coAdvance(t[i]);
  }
  return c.n;
}

// medan jarak (CO_Q langkah per px; 255 = jauh) di buffer w*h yg sudah diisi 255
static void coDistField(const CoSeg* sg, int n, uint8_t* d, int w, int h, float reach) {
  for (int k = 0; k < n; k++) {
    const CoSeg& s = sg[k];
    float mnx = s.x0 < s.x1 ? s.x0 : s.x1, mxx = s.x0 < s.x1 ? s.x1 : s.x0;
    float mny = s.y0 < s.y1 ? s.y0 : s.y1, mxy = s.y0 < s.y1 ? s.y1 : s.y0;
    int x0 = (int)floorf(mnx - reach), x1 = (int)ceilf(mxx + reach), y0 = (int)floorf(mny - reach), y1 = (int)ceilf(mxy + reach);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > w - 1) x1 = w - 1;
    if (y1 > h - 1) y1 = h - 1;
    float vx = s.x1 - s.x0, vy = s.y1 - s.y0, L = vx * vx + vy * vy;
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
      float wx = (float)x + .5f - s.x0, wy = (float)y + .5f - s.y0;
      float t = L > 1e-9f ? (wx * vx + wy * vy) / L : 0.0f;
      if (t < 0) t = 0; else if (t > 1) t = 1;
      float dx = wx - t * vx, dy = wy - t * vy;
      int q = (int)(sqrtf(dx * dx + dy * dy) * CO_Q + .5f);
      if (q > 255) q = 255;
      uint8_t* p = &d[(size_t)y * w + x];
      if (q < *p) *p = (uint8_t)q;
    }
  }
}

// alpha 0..255: garis tepi setebal ring (px) di jarak rpx dari garis tengah + isi tipis (fillA) di dalam
static void coRing(const uint8_t* d, uint8_t* a, size_t cnt, float rpx, float ring, int fillA) {
  for (size_t i = 0; i < cnt; i++) {
    float dist = (float)d[i] / CO_Q, e = dist - rpx; if (e < 0) e = -e;
    float ra = ring * .5f - e + .5f; if (ra < 0) ra = 0; if (ra > 1) ra = 1;
    float fa = rpx - dist + .5f; if (fa < 0) fa = 0; if (fa > 1) fa = 1;
    int v = (int)(ra * 255.0f + .5f), f = (int)(fa * (float)fillA + .5f);
    a[i] = (uint8_t)(v > f ? v : f);
  }
}
'''

BLOCK = r'''// CLOCK_OUTLINE_V1: jam Lock Screen gaya outline (vektor + anti-alias, logika di clock_outline_core.h).
// Bitmap alpha dibuat sekali per menit / per ukuran layar (PSRAM), lalu dicampur ke layar tiap frame.
#include "clock_outline_core.h"
static uint8_t* clkOA = nullptr;
static int  clkOW = 0, clkOH = 0, clkOScr = 0;
static char clkOKey[12] = "";
static void clkOGeom(const char* tb, int& tw, int& fh, float& sc){
  const float wu = coMeasure(tb);
  sc = (SCR_W * 0.62f) / wu;
  const float sh = (SCR_H * 0.30f) / CO_HU;
  if(sh < sc) sc = sh;
  if(sc > 90.0f) sc = 90.0f;
  if(sc < 8.0f)  sc = 8.0f;
  tw = (int)ceilf(wu * sc);
  fh = (int)ceilf(CO_HU * sc) + 6;
}
static bool clkOBuild(const char* tb, int tw, int fh, float sc){
  const int pad = 4, bw = tw + 2 * pad, bh = fh;
  if(clkOA && clkOW == bw && clkOH == bh && clkOScr == SCR_W * 1000 + SCR_H && !strncmp(clkOKey, tb, sizeof(clkOKey) - 1)) return true;
  if(clkOA){ heap_caps_free(clkOA); clkOA = nullptr; }
  clkOKey[0] = 0;
  const size_t cnt = (size_t)bw * bh;
  uint8_t* a  = (uint8_t*)heap_caps_malloc(cnt, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  uint8_t* d  = (uint8_t*)heap_caps_malloc(cnt, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  CoSeg*   sg = (CoSeg*)heap_caps_malloc(sizeof(CoSeg) * CO_MAXSEG, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if(!a || !d || !sg){
    if(a) heap_caps_free(a);
    if(d) heap_caps_free(d);
    if(sg) heap_caps_free(sg);
    return false;
  }
  memset(d, 255, cnt);
  const float rpx = CO_R * sc;
  const float ring = (sc * 0.028f > 1.5f) ? sc * 0.028f : 1.5f;
  const int n = coBuild(tb, sc, (float)pad, 3.0f, sg, CO_MAXSEG);
  coDistField(sg, n, d, bw, bh, rpx + ring + 2.0f);
  coRing(d, a, cnt, rpx, ring, 46);
  heap_caps_free(d); heap_caps_free(sg);
  clkOA = a; clkOW = bw; clkOH = bh; clkOScr = SCR_W * 1000 + SCR_H;
  strncpy(clkOKey, tb, sizeof(clkOKey) - 1); clkOKey[sizeof(clkOKey) - 1] = 0;
  return true;
}
// false = gagal alokasi (pemanggil menggambar teks biasa)
static bool clkODraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, float sc, uint16_t fg){
  if(!clkOBuild(tb, tw, fh, sc)) return false;
  const int bw = clkOW, bh = clkOH, x0 = tx - 4;
  const int SW = s.width(), SH = s.height();
  uint16_t* buf = (s.getColorDepth() == 16) ? (uint16_t*)s.getBuffer() : nullptr;
  const int fr = (fg >> 11) & 31, fgn = (fg >> 5) & 63, fb = fg & 31;
  for(int j = 0; j < bh; j++){
    const int y = ty + j;
    if(y < 0 || y >= SH) continue;
    const uint8_t* row = clkOA + (size_t)j * bw;
    for(int i = 0; i < bw; i++){
      const int x = x0 + i;
      if(x < 0 || x >= SW) continue;
      const int a = row[i];
      const int sa = (i > 0 && j > 0) ? clkOA[(size_t)(j - 1) * bw + i - 1] : 0;
      int sh = ((sa * 100) >> 8);
      sh = (sh * (255 - a)) >> 8;            // bayangan tipis 1 px supaya garis putih tetap terbaca di latar terang
      if(!a && !sh) continue;
      if(buf){
        uint16_t v = buf[(size_t)y * SW + x];
        v = (uint16_t)((v >> 8) | (v << 8));   // buffer sprite = RGB565 byte tertukar
        int r = v >> 11, g = (v >> 5) & 63, b = v & 31;
        if(sh){ r -= (r * sh) >> 8; g -= (g * sh) >> 8; b -= (b * sh) >> 8; }
        if(a){ r += ((fr - r) * a) / 255; g += ((fgn - g) * a) / 255; b += ((fb - b) * a) / 255; }
        v = (uint16_t)((r << 11) | (g << 5) | b);
        buf[(size_t)y * SW + x] = (uint16_t)((v >> 8) | (v << 8));
      } else if(a > 127) s.drawPixel(x, y, fg);
    }
  }
  return true;
}

'''

sub("void drawLockScreen(LGFX_Sprite& s){\n  struct tm t;", BLOCK + "void drawLockScreen(LGFX_Sprite& s){\n  struct tm t;")
sub("""  int csz=4;
  for(;csz>2;csz--){ s.setTextSize(csz); if((int)s.textWidth(tb)<=SCR_W*62/100) break; }
  s.setTextSize(csz);
  int tw = s.textWidth(tb);
  int fh = s.fontHeight();
  int tx = SCR_W/2 - tw/2;
""", """  // CLOCK_OUTLINE_V1: jam outline vektor (lihat clock_outline_core.h); tw/fh = ukuran kotak jam
  int tw, fh; float clkSc; clkOGeom(tb, tw, fh, clkSc);
  int tx = SCR_W/2 - tw/2;
""")
sub("""  {
    uint16_t under=glassSampleAvg(s,tx,ty,tw,fh,3);
    uint16_t sh=blend565(under,0x0000,170);
    s.setTextColor(sh); s.setCursor(tx+3,ty+3); s.print(tb);
    s.setTextColor(blend565(under,0x0000,110)); s.setCursor(tx+2,ty+2); s.print(tb);
  }
  s.setTextColor(fg); s.setCursor(tx,ty); s.print(tb);
""", """  if(!clkODraw(s,tb,tx,ty,tw,fh,clkSc,fg)){   // CLOCK_OUTLINE_V1 (gagal alokasi PSRAM -> teks biasa)
    s.setTextSize(3); s.setTextColor(fg); s.setCursor(SCR_W/2-(int)s.textWidth(tb)/2,ty); s.print(tb);
  }
""")

HDR.write_text(CORE, encoding="utf-8")
INO.write_text(src, encoding="utf-8", errors="surrogateescape")
print("OK: CLOCK_OUTLINE_V1 terpasang.")

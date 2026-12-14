#ifndef GALEDIT_CORE_H
#define GALEDIT_CORE_H
// GALEDIT_V1: inti edit foto, dipakai bersama oleh HP (preview) dan wpprep (hasil penuh di Luckfox).
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { GE_ROT, GE_FLIPH, GE_FLIPV, GE_CROP, GE_POS, GE_BRIGHT, GE_CONTRAST, GE_SAT,
       GE_FILTER, GE_AUTO, GE_SHARP, GE_HALF, GE_N };
// rot 0..3 (x90 searah jarum jam) | crop 0 asli,1 1:1,2 4:3,3 16:9,4 layar | pos -1..1 | bright/contrast/sat -3..3
// filter 0 asli,1 hitam-putih,2 sepia,3 hangat,4 dingin,5 negatif
struct GeParams { int v[GE_N]; int scrW, scrH; };
struct GeGeom   { int w, h, tw, th, cx, cy, cw, ch; };
struct GeLevels { int lo, hi; };

static inline int ge_clamp(int x, int a, int b) { return x < a ? a : (x > b ? b : x); }

static inline void ge_geom(const GeParams* p, int w, int h, GeGeom* g) {
  g->w = w; g->h = h;
  g->tw = (p->v[GE_ROT] & 1) ? h : w; g->th = (p->v[GE_ROT] & 1) ? w : h;
  int rw = g->tw, rh = g->th; const bool land = g->tw >= g->th;
  switch (p->v[GE_CROP]) {
    case 1: rw = 1; rh = 1; break;
    case 2: rw = land ? 4 : 3;  rh = land ? 3 : 4;  break;
    case 3: rw = land ? 16 : 9; rh = land ? 9 : 16; break;
    case 4: rw = p->scrW; rh = p->scrH; break;
  }
  g->cw = g->tw; g->ch = (int)((int64_t)g->tw * rh / rw);
  if (g->ch > g->th) { g->ch = g->th; g->cw = (int)((int64_t)g->th * rw / rh); }
  if (g->cw < 1) g->cw = 1;
  if (g->ch < 1) g->ch = 1;
  g->cx = (g->tw - g->cw) * (p->v[GE_POS] + 1) / 2;
  g->cy = (g->th - g->ch) * (p->v[GE_POS] + 1) / 2;
}

// (x,y) di dalam hasil crop -> koordinat sumber
static inline void ge_map(const GeParams* p, const GeGeom* g, int x, int y, int* sx, int* sy) {
  int u = g->cx + x, v = g->cy + y;
  if (p->v[GE_FLIPH]) u = g->tw - 1 - u;
  if (p->v[GE_FLIPV]) v = g->th - 1 - v;
  switch (p->v[GE_ROT] & 3) {
    case 0:  *sx = u;            *sy = v;            break;
    case 1:  *sx = v;            *sy = g->h - 1 - u; break;
    case 2:  *sx = g->w - 1 - u; *sy = g->h - 1 - v; break;
    default: *sx = g->w - 1 - v; *sy = u;            break;
  }
}

// ambang 1% gelap / 1% terang dari histogram luminans (untuk "Otomatis")
static inline void ge_levels(const uint32_t* hist, uint32_t total, GeLevels* l) {
  uint32_t acc = 0, cut = total / 100; int i;
  for (i = 0; i < 255; i++) { acc += hist[i]; if (acc > cut) break; }
  l->lo = i; acc = 0;
  for (i = 255; i > 0; i--) { acc += hist[i]; if (acc > cut) break; }
  l->hi = i;
  if (l->hi - l->lo < 32) { l->lo = 0; l->hi = 255; }   // gambar hampir polos: jangan ditarik
}
static inline int ge_luma(int r, int g, int b) { return (r * 77 + g * 150 + b * 29) >> 8; }

static inline void ge_color(const GeParams* p, const GeLevels* l, uint8_t* px) {
  int c[3] = { px[0], px[1], px[2] };
  for (int i = 0; i < 3; i++) {
    if (p->v[GE_AUTO]) c[i] = (c[i] - l->lo) * 255 / (l->hi - l->lo);
    c[i] = (c[i] - 128) * (256 + p->v[GE_CONTRAST] * 45) / 256 + 128 + p->v[GE_BRIGHT] * 22;
    c[i] = ge_clamp(c[i], 0, 255);
  }
  int y = ge_luma(c[0], c[1], c[2]);
  for (int i = 0; i < 3; i++) c[i] = y + (c[i] - y) * (256 + p->v[GE_SAT] * 80) / 256;
  switch (p->v[GE_FILTER]) {
    case 1: c[0] = c[1] = c[2] = y; break;
    case 2: c[0] = y * 275 / 256 + 12; c[1] = y * 240 / 256 + 4; c[2] = y * 190 / 256; break;
    case 3: c[0] += 18; c[1] += 6;  c[2] -= 18; break;
    case 4: c[0] -= 18; c[2] += 22; break;
    case 5: for (int i = 0; i < 3; i++) c[i] = 255 - c[i]; break;
  }
  for (int i = 0; i < 3; i++) px[i] = (uint8_t)ge_clamp(c[i], 0, 255);
}

// format permintaan: "id p0..p11 W H\n<sumber>\n<hasil>\n"
static inline void ge_format(char* out, int cap, uint32_t id, const GeParams* p, const char* src, const char* dst) {
  int n = snprintf(out, cap, "%lu", (unsigned long)id);
  for (int i = 0; i < GE_N && n < cap; i++) n += snprintf(out + n, cap - n, " %d", p->v[i]);
  if (n < cap) snprintf(out + n, cap - n, " %d %d\n%s\n%s\n", p->scrW, p->scrH, src, dst);
}
#endif

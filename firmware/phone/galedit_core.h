#ifndef GALEDIT_CORE_H
#define GALEDIT_CORE_H
// GALEDIT_V2: inti edit foto, dipakai bersama oleh HP (preview) dan wpprep (hasil penuh di Luckfox).
// V2 = editor ala HP: crop bebas (kotak ditarik jari), slider halus (-100..100), filter berintensitas.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

enum { GE_ROT, GE_FLIPH, GE_FLIPV,
       GE_CX0, GE_CY0, GE_CX1, GE_CY1,           // kotak potong, per-mil (0..1000) dari gambar SETELAH putar+cermin
       GE_BRIGHT, GE_CONTRAST, GE_SAT, GE_WARM,  // -100..100
       GE_FILTER, GE_FSTR,                       // filter 0..GE_FILTERS-1, intensitas 0..100
       GE_SHARP,                                 // ketajaman 0..100
       GE_AUTO, GE_HALF, GE_N };
#define GE_FILTERS 8
// rot 0..3 (x90 searah jarum jam) | filter 0 asli,1 hitam-putih,2 sepia,3 hangat,4 dingin,5 negatif,6 cerah,7 pudar
struct GeParams { int v[GE_N]; int scrW, scrH; };
struct GeGeom   { int w, h, tw, th, cx, cy, cw, ch; };
struct GeLevels { int lo, hi; };

static inline int ge_clamp(int x, int a, int b) { return x < a ? a : (x > b ? b : x); }

// nilai awal: tanpa perubahan (kotak potong = seluruh gambar, intensitas filter penuh)
static inline void ge_reset(GeParams* p) {
  memset(p->v, 0, sizeof(p->v));
  p->v[GE_CX1] = 1000; p->v[GE_CY1] = 1000; p->v[GE_FSTR] = 100;
}

static inline void ge_geom(const GeParams* p, int w, int h, GeGeom* g) {
  g->w = w; g->h = h;
  g->tw = (p->v[GE_ROT] & 1) ? h : w; g->th = (p->v[GE_ROT] & 1) ? w : h;
  const int x0 = ge_clamp(p->v[GE_CX0], 0, 999), y0 = ge_clamp(p->v[GE_CY0], 0, 999);
  const int x1 = ge_clamp(p->v[GE_CX1], x0 + 1, 1000), y1 = ge_clamp(p->v[GE_CY1], y0 + 1, 1000);
  g->cx = (int)((int64_t)g->tw * x0 / 1000); g->cy = (int)((int64_t)g->th * y0 / 1000);
  g->cw = (int)((int64_t)g->tw * x1 / 1000) - g->cx; g->ch = (int)((int64_t)g->th * y1 / 1000) - g->cy;
  if (g->cw < 1) g->cw = 1;
  if (g->ch < 1) g->ch = 1;
  if (g->cx + g->cw > g->tw) g->cx = g->tw - g->cw;
  if (g->cy + g->ch > g->th) g->cy = g->th - g->ch;
  if (g->cx < 0) { g->cx = 0; g->cw = g->tw; }
  if (g->cy < 0) { g->cy = 0; g->ch = g->th; }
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

// satu filter pada piksel c (sudah 0..255 per kanal), hasilnya ditulis ke f
static inline void ge_filter_px(int idx, const int* c, int* f) {
  const int y = ge_luma(c[0], c[1], c[2]);
  f[0] = c[0]; f[1] = c[1]; f[2] = c[2];
  switch (idx) {
    case 1: f[0] = f[1] = f[2] = y; break;
    case 2: f[0] = y * 275 / 256 + 12; f[1] = y * 240 / 256 + 4; f[2] = y * 190 / 256; break;
    case 3: f[0] += 18; f[1] += 6;  f[2] -= 18; break;
    case 4: f[0] -= 18; f[2] += 22; break;
    case 5: for (int i = 0; i < 3; i++) f[i] = 255 - c[i]; break;
    case 6: for (int i = 0; i < 3; i++) { int t = y + (c[i] - y) * 340 / 256; f[i] = (t - 128) * 280 / 256 + 128; } break;   // cerah
    case 7: for (int i = 0; i < 3; i++) { int t = y + (c[i] - y) * 190 / 256; f[i] = t * 208 / 256 + 40; } break;            // pudar
  }
}

static inline void ge_color(const GeParams* p, const GeLevels* l, uint8_t* px) {
  int c[3] = { px[0], px[1], px[2] };
  const int con = 256 + p->v[GE_CONTRAST] * 135 / 100, off = p->v[GE_BRIGHT] * 64 / 100;
  for (int i = 0; i < 3; i++) {
    if (p->v[GE_AUTO]) c[i] = (c[i] - l->lo) * 255 / (l->hi - l->lo);
    c[i] = (c[i] - 128) * con / 256 + 128 + off;
    c[i] = ge_clamp(c[i], 0, 255);
  }
  const int y = ge_luma(c[0], c[1], c[2]), sat = 256 + p->v[GE_SAT] * 240 / 100;
  for (int i = 0; i < 3; i++) c[i] = y + (c[i] - y) * sat / 256;
  if (p->v[GE_WARM]) { const int w = p->v[GE_WARM]; c[0] += w * 30 / 100; c[1] += w * 6 / 100; c[2] -= w * 30 / 100; }
  if (p->v[GE_FILTER] > 0) {
    for (int i = 0; i < 3; i++) c[i] = ge_clamp(c[i], 0, 255);
    int f[3]; ge_filter_px(p->v[GE_FILTER], c, f);
    const int s = ge_clamp(p->v[GE_FSTR], 0, 100);
    for (int i = 0; i < 3; i++) c[i] += (ge_clamp(f[i], 0, 255) - c[i]) * s / 100;
  }
  for (int i = 0; i < 3; i++) px[i] = (uint8_t)ge_clamp(c[i], 0, 255);
}

// batasi semua nilai ke rentang sah (permintaan dari luar tidak dipercaya)
static inline void ge_sanitize(GeParams* p) {
  int* v = p->v;
  v[GE_ROT] &= 3; v[GE_FLIPH] = v[GE_FLIPH] != 0; v[GE_FLIPV] = v[GE_FLIPV] != 0;
  v[GE_CX0] = ge_clamp(v[GE_CX0], 0, 999); v[GE_CY0] = ge_clamp(v[GE_CY0], 0, 999);
  v[GE_CX1] = ge_clamp(v[GE_CX1], v[GE_CX0] + 1, 1000); v[GE_CY1] = ge_clamp(v[GE_CY1], v[GE_CY0] + 1, 1000);
  v[GE_BRIGHT] = ge_clamp(v[GE_BRIGHT], -100, 100); v[GE_CONTRAST] = ge_clamp(v[GE_CONTRAST], -100, 100);
  v[GE_SAT] = ge_clamp(v[GE_SAT], -100, 100); v[GE_WARM] = ge_clamp(v[GE_WARM], -100, 100);
  v[GE_FILTER] = ge_clamp(v[GE_FILTER], 0, GE_FILTERS - 1); v[GE_FSTR] = ge_clamp(v[GE_FSTR], 0, 100);
  v[GE_SHARP] = ge_clamp(v[GE_SHARP], 0, 100); v[GE_AUTO] = v[GE_AUTO] != 0; v[GE_HALF] = v[GE_HALF] != 0;
}

// format permintaan: "id p0..p(GE_N-1) W H\n<sumber>\n<hasil>\n"
static inline void ge_format(char* out, int cap, uint32_t id, const GeParams* p, const char* src, const char* dst) {
  int n = snprintf(out, cap, "%lu", (unsigned long)id);
  for (int i = 0; i < GE_N && n < cap; i++) n += snprintf(out + n, cap - n, " %d", p->v[i]);
  if (n < cap) snprintf(out + n, cap - n, " %d %d\n%s\n%s\n", p->scrW, p->scrH, src, dst);
}

// kebalikan ge_format untuk baris pertama (dipakai wpprep): true bila persis GE_N nilai + W H
static inline bool ge_parse(const char* line, unsigned long* id, GeParams* p) {
  const char* s = line; char* e = NULL;
  *id = strtoul(s, &e, 10); if (e == s) return false; s = e;
  for (int i = 0; i < GE_N; i++) { long x = strtol(s, &e, 10); if (e == s) return false; p->v[i] = (int)x; s = e; }
  long w = strtol(s, &e, 10); if (e == s) return false; s = e;
  long h = strtol(s, &e, 10); if (e == s) return false;
  p->scrW = (int)w; p->scrH = (int)h;
  ge_sanitize(p);
  return true;
}
#endif

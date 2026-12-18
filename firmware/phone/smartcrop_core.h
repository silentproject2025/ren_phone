#ifndef SMARTCROP_CORE_H
#define SMARTCROP_CORE_H
// SMARTCROP_V1: crop persegi thumbnail Galeri yang mengikuti subjek (logika murni, tanpa Arduino/Linux).
// Dipakai wpprep (Luckfox) lewat galprep.h; diuji di tests/smartcrop. Tanpa model/training: metode
// "frequency-tuned saliency" (jarak warna tiap sel ke warna rata-rata foto) di peta kecil + bobot tengah.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifndef SMARTCROP_V1
#define SMARTCROP_V1 1
#endif
#define SC_GRID 48          // sisi terpanjang peta saliency
#define SC_MINSIDE_PCT 60   // jendela tidak pernah lebih kecil dari 60% sisi pendek foto
#define SC_FC_LEN 8         // berkas pendamping: 'F' 'C' '1' 0 fx fy fs 0

struct ScCrop { int x, y, s; int fx, fy, fs; };   // jendela s x s di piksel sumber; fokus 0..255; fs = s*100/sisi pendek

static inline void scCenter(int w, int h, ScCrop* o) {
  int cs = w < h ? w : h;
  o->s = cs; o->x = (w - cs) / 2; o->y = (h - cs) / 2;
  o->fx = 128; o->fy = 128; o->fs = 100;
}

// rgb = RGB888 (stride dalam piksel). true = subjek ketemu (jendela digeser/diperkecil); false = tengah.
static inline bool scCompute(const uint8_t* rgb, int stride, int w, int h, ScCrop* o) {
  scCenter(w, h, o);
#if SMARTCROP_V1
  if (!rgb || w < 16 || h < 16) return false;
  const int cs = w < h ? w : h;
  const int gw = w >= h ? SC_GRID : (w * SC_GRID / h < 4 ? 4 : w * SC_GRID / h);
  const int gh = h >= w ? SC_GRID : (h * SC_GRID / w < 4 ? 4 : h * SC_GRID / w);
  const int n = gw * gh;
  float* P = (float*)malloc(sizeof(float) * (size_t)n * 3 * 2 + sizeof(float) * (size_t)n);
  if (!P) return false;
  float* Y = P; float* U = P + n; float* V = P + 2 * n;      // peta asli
  float* By = P + 3 * n; float* Bu = P + 4 * n; float* Bv = P + 5 * n;   // setelah blur 3x3
  float* S = P + 6 * n;
  for (int gy = 0; gy < gh; gy++) {
    int y0 = (int)((int64_t)gy * h / gh), y1 = (int)((int64_t)(gy + 1) * h / gh); if (y1 <= y0) y1 = y0 + 1;
    int sy = (y1 - y0) / 6; if (sy < 1) sy = 1;
    for (int gx = 0; gx < gw; gx++) {
      int x0 = (int)((int64_t)gx * w / gw), x1 = (int)((int64_t)(gx + 1) * w / gw); if (x1 <= x0) x1 = x0 + 1;
      int sx = (x1 - x0) / 6; if (sx < 1) sx = 1;
      uint32_t r = 0, g = 0, b = 0, c = 0;
      for (int y = y0; y < y1; y += sy) {
        const uint8_t* p = rgb + ((size_t)y * (size_t)stride + (size_t)x0) * 3;
        for (int x = x0; x < x1; x += sx, p += 3 * sx) { r += p[0]; g += p[1]; b += p[2]; c++; }
      }
      float fr = (float)r / c, fg = (float)g / c, fb = (float)b / c;
      float yy = 0.299f * fr + 0.587f * fg + 0.114f * fb;
      int i = gy * gw + gx; Y[i] = yy; U[i] = fb - yy; V[i] = fr - yy;
    }
  }
  float my = 0, mu = 0, mv = 0;
  for (int i = 0; i < n; i++) { my += Y[i]; mu += U[i]; mv += V[i]; }
  my /= n; mu /= n; mv /= n;
  for (int gy = 0; gy < gh; gy++) for (int gx = 0; gx < gw; gx++) {
    float sy2 = 0, su = 0, sv = 0; int c = 0;
    for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
      int x = gx + dx, y = gy + dy; if (x < 0 || y < 0 || x >= gw || y >= gh) continue;
      int j = y * gw + x; sy2 += Y[j]; su += U[j]; sv += V[j]; c++;
    }
    int i = gy * gw + gx; By[i] = sy2 / c; Bu[i] = su / c; Bv[i] = sv / c;
  }
  float smax = 0;
  for (int gy = 0; gy < gh; gy++) for (int gx = 0; gx < gw; gx++) {
    int i = gy * gw + gx;
    float dy = By[i] - my, du = Bu[i] - mu, dv = Bv[i] - mv;
    float s = dy * dy + du * du + dv * dv;
    float nx = ((gx + 0.5f) / gw - 0.5f) * 2.0f, ny = ((gy + 0.5f) / gh - 0.5f) * 2.0f;
    float dist = sqrtf(nx * nx + ny * ny) * 0.70710678f;       // 0 di tengah .. 1 di sudut
    s *= 1.0f - 0.30f * dist;                                   // sedikit condong ke tengah
    S[i] = s; if (s > smax) smax = s;
  }
  bool found = false;
  if (smax > 120.0f) {                                          // foto rata (langit, tembok) -> tetap tengah
    const float thr = 0.40f * smax;
    double sw = 0, swx = 0, swy = 0, swxx = 0, swyy = 0;
    for (int gy = 0; gy < gh; gy++) for (int gx = 0; gx < gw; gx++) {
      float s = S[gy * gw + gx]; if (s < thr) continue;
      double x = gx + 0.5, y = gy + 0.5;
      sw += s; swx += s * x; swy += s * y; swxx += s * x * x; swyy += s * y * y;
    }
    if (sw > 0) {
      double cx = swx / sw, cy = swy / sw;
      double vx = swxx / sw - cx * cx, vy = swyy / sw - cy * cy;
      if (vx < 0) { vx = 0; }
      if (vy < 0) { vy = 0; }
      double kx = (double)w / gw, ky = (double)h / gh;
      double extx = 3.5 * sqrt(vx) * kx + kx, exty = 3.5 * sqrt(vy) * ky + ky;   // sebaran subjek di piksel sumber (persegi rata: lebar = sqrt(12)*sigma ~ 3,46*sigma)
      double side = (extx > exty ? extx : exty) * 1.15;
      int lo = cs * SC_MINSIDE_PCT / 100;
      int sd = (int)(side + 0.5);
      if (sd < lo) { sd = lo; }
      if (sd > cs) { sd = cs; }
      sd &= ~1;
      int px = (int)(cx * kx + 0.5), py = (int)(cy * ky + 0.5);
      int x0 = px - sd / 2, y0 = py - sd / 2;
      if (x0 > w - sd) { x0 = w - sd; }
      if (x0 < 0) { x0 = 0; }
      if (y0 > h - sd) { y0 = h - sd; }
      if (y0 < 0) { y0 = 0; }
      x0 &= ~1; y0 &= ~1;
      o->s = sd; o->x = x0; o->y = y0;
      o->fx = px * 255 / w; o->fy = py * 255 / h; o->fs = sd * 100 / cs;
      if (o->fx > 255) { o->fx = 255; }
      if (o->fy > 255) { o->fy = 255; }
      found = true;
    }
  }
  free(P);
  return found;
#else
  (void)rgb; (void)stride; (void)cs;
  return false;
#endif
}

static inline void scPutFc(uint8_t* p, const ScCrop* c) {
  memset(p, 0, SC_FC_LEN); p[0] = 'F'; p[1] = 'C'; p[2] = '1';
  p[4] = (uint8_t)c->fx; p[5] = (uint8_t)c->fy; p[6] = (uint8_t)c->fs;
}
static inline bool scGetFc(const uint8_t* p, int* fx, int* fy, int* fs) {
  if (p[0] != 'F' || p[1] != 'C' || p[2] != '1') return false;
  *fx = p[4]; *fy = p[5]; *fs = p[6]; return true;
}
// SMARTCROP_EDIT_V1: kotak potong untuk editor Galeri. Jendela persegi hasil scCompute (di peta kecil sw x sh) diubah jadi
// kotak berrasio R (= lebar/tinggi) pada gambar tw x th (sudah diputar/dicermin), per-mil 0..1000 -> out = { x0, y0, x1, y1 }.
// Kotak selalu memuat jendela subjek (kalau muat), berpusat di subjek, dan digeser masuk ke dalam gambar.
static inline void scBox(const ScCrop* c, int sw, int sh, int tw, int th, float R, int minPm, int* out) {
  if (R < 0.2f) R = 0.2f;
  if (R > 5.0f) R = 5.0f;
  const float side = (float)c->s * (float)tw / (float)sw;
  const float cx = ((float)c->x + c->s * 0.5f) * (float)tw / (float)sw;
  const float cy = ((float)c->y + c->s * 0.5f) * (float)th / (float)sh;
  float bh = side > side / R ? side : side / R, bw = bh * R;
  if (bw > (float)tw) { bw = (float)tw; bh = bw / R; }
  if (bh > (float)th) { bh = (float)th; bw = bh * R; }
  float x0 = cx - bw * 0.5f, y0 = cy - bh * 0.5f;
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x0 + bw > (float)tw) x0 = (float)tw - bw;
  if (y0 + bh > (float)th) y0 = (float)th - bh;
  int a = (int)(x0 * 1000.0f / tw + 0.5f), b = (int)(y0 * 1000.0f / th + 0.5f);
  int e = (int)((x0 + bw) * 1000.0f / tw + 0.5f), f = (int)((y0 + bh) * 1000.0f / th + 0.5f);
  if (a < 0) a = 0;
  if (b < 0) b = 0;
  if (e > 1000) e = 1000;
  if (f > 1000) f = 1000;
  if (e - a < minPm) { a = e - minPm; if (a < 0) { a = 0; e = minPm; } }
  if (f - b < minPm) { b = f - minPm; if (b < 0) { b = 0; f = minPm; } }
  out[0] = a; out[1] = b; out[2] = e; out[3] = f;
}
#endif

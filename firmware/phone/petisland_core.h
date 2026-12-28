// PET_ISLAND_V1: wajah pet kecil di Dynamic Island. Logika murni (tanpa Arduino), tepi anti-alias (SDF).
#pragma once
#include <stdint.h>
#include <math.h>

#define PI_W 112
#define PI_H 30
#define PI_ACTS 7            // 0..6 = santai: lirik, kedip, ketawa, cinta, ngantuk, siul, kaget; 7 joget musik; 8 mengecas
#define PI_GROW_MS 420
#define PI_SHOW_MS 6000
#define PI_SPEED 1.4f          // pengali kecepatan gerak (kedip, lirik, hiasan)

// PET_SETT_V1: gaya pet yang bisa diatur user
struct PiStyle {
  bool on = true, mouth = true, deco = true, aod = true;
  uint32_t color = 0x3CEBFF;
  uint8_t shape = 1, eye = 1, size = 2, speed = 1, freq = 1, dur = 1;
  uint8_t acts = 0x7F, events = 0x3F;
};
static const float PI_SIZE_K[3] = {0.72f, 0.86f, 1.0f};
static const uint32_t PI_DUR_MS[3] = {4000, 6000, 10000};

enum { PI_RR, PI_RING, PI_CAP, PI_HEART };
struct PiPrim { uint8_t type, a; uint16_t col; float x, y, p, q, r, cutY, cutR; };   // a = alfa 0..255
struct PiScene { PiPrim v[24]; int n; float w, h; };

static inline float piClamp(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline float piSmooth(float v) { v = piClamp(v, 0, 1); return v * v * (3 - 2 * v); }
static inline uint16_t piRgb(int r, int g, int b) { return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)); }
static inline uint16_t piRgb888(uint32_t c) { return piRgb((c >> 16) & 255, (c >> 8) & 255, c & 255); }
static inline uint16_t piBlend(uint16_t bg, uint16_t fg, int a) {   // a 0..256
  const int br = bg >> 11, bgg = (bg >> 5) & 63, bb = bg & 31;
  return (uint16_t)(((br + ((((fg >> 11) - br) * a) >> 8)) << 11) | ((bgg + (((((fg >> 5) & 63) - bgg) * a) >> 8)) << 5) | (bb + ((((fg & 31) - bb) * a) >> 8)));
}
static inline PiPrim* piAdd(PiScene& s, int type, float x, float y, float p, float q, float r, uint16_t col, float alpha) {
  if (s.n >= 24) return nullptr;
  PiPrim& m = s.v[s.n++];
  m.type = (uint8_t)type; m.a = (uint8_t)(255 * piClamp(alpha, 0, 1)); m.col = col;
  m.x = x; m.y = y; m.p = p; m.q = q; m.r = r; m.cutY = 0; m.cutR = 0;
  return &m;
}

// Koordinat relatif ke tengah-atas pil. el = ms sejak muncul, total = lama tampil.
static void piBuild(PiScene& s, int act, uint32_t el, uint32_t total, uint16_t eye, const PiStyle* st = nullptr) {
  const PiStyle def;
  const PiStyle& o = st ? *st : def;
  const float speed = o.speed == 0 ? 0.9f : o.speed == 2 ? 2.0f : PI_SPEED;
  const float eyeK = o.eye == 0 ? 0.75f : o.eye == 2 ? 1.12f : 1.0f;
  const float rad = o.shape == 0 ? 20.0f : o.shape == 2 ? 1.2f : 4.5f;
  s.n = 0;
  float grow = piSmooth((float)el / PI_GROW_MS);
  if (el + PI_GROW_MS > total) grow = piSmooth(el < total ? (float)(total - el) / PI_GROW_MS : 0);
  s.h = PI_H * piSmooth(grow * 2.0f);
  s.w = s.h + (PI_W - s.h) * piSmooth((grow - 0.2f) / 0.8f);
  if (s.h < 1) return;
  const float cy = s.h / 2;
  piAdd(s, PI_RR, 0, cy, s.w / 2, s.h / 2, s.h / 2, 0, 1);
  piAdd(s, PI_RING, 0, cy, s.w / 2 - 0.5f, s.h / 2 - 0.5f, s.h / 2 - 0.5f, piRgb(70, 74, 86), 1);
  const float fa = piSmooth((grow - 0.65f) / 0.35f);                  // wajah memudar masuk/keluar
  if (fa <= 0) return;
  const float t = el / 1000.0f * speed, k = piClamp((float)((int)el - PI_GROW_MS) / (float)(total - 2 * PI_GROW_MS), 0, 1);   // 0..1
  const float mid = piSmooth((k - 0.12f) / 0.05f) * (1 - piSmooth((k - 0.85f) / 0.05f));                                  // porsi tingkah
  float gx = 0, gy = 0, hw = 6.5f, hh = 8.5f, smile = 0.5f, open = 0, heart = 0;
  float blink = 0; { const float b = fmodf(t + 1.1f, 2.7f); if (b < 0.18f) blink = sinf(b / 0.18f * 3.14159f); }
  float wink = 0;
  if (act == 0) gx = sinf(k * 12.566f * speed) * 9 * mid;
  if (act == 1) { wink = mid; smile = 0.5f + 0.5f * mid; }
  if (act == 2) { smile = 1; gy = -fabsf(sinf(t * 9)) * 2 * mid; }
  if (act == 3) { heart = mid > 0.5f ? 1 : 0; eye = heart ? piRgb(255, 90, 140) : eye; smile = 1; }
  if (act == 4) { hh = 8.5f - 6.5f * mid; gy = 3 * mid; smile = 0.5f * (1 - mid); open = 3.2f * piSmooth(1 - fabsf(k - 0.45f) / 0.2f); }
  if (act == 5) { gx = sinf(t * 2.5f) * 4 * mid; if (mid > 0.5f) open = 1.8f; }
  if (act == 6) { hw = 6.5f - 1.5f * mid; hh = 8.5f + 1.5f * mid; gx = sinf(t * 26) * 1.5f * mid; if (mid > 0.5f) open = 3.0f; }
  for (int e = 0; e < 2; e++) {
    const float ex = (e ? 17.0f : -17.0f) + gx, ey = cy - 2.5f + gy;
    if (heart > 0) { piAdd(s, PI_HEART, ex, ey, 0, 0, 14.0f + sinf(t * 11), eye, fa); continue; }
    float h = fmaxf(hh * eyeK * (1 - blink * 0.85f), 1.3f);
    if (e && wink > 0) h = fmaxf(h * (1 - wink), 1.3f);
    PiPrim* m = piAdd(s, PI_RR, ex, ey, hw * eyeK, h, fminf(rad, fminf(hw * eyeK, h)), eye, fa);
    if (m && act == 2 && mid > 0.01f) { m->cutY = ey + 17.0f - 9.0f * mid; m->cutR = 10.0f; }   // mata "^ ^"
  }
  if (act == 7 || act == 8) {                                          // mata "^ ^" digambar ulang
    s.n -= 2;
    const float bx = act == 7 ? sinf(t * 7) * 5 * mid : 0, by = act == 7 ? -fabsf(sinf(t * 7)) * 2.5f * mid : 0;
    gx = bx; gy = by; smile = 1;
    for (int e = 0; e < 2; e++) {
      const float ex = (e ? 17.0f : -17.0f) + gx, ey = cy - 2.5f + gy;
      PiPrim* m = piAdd(s, PI_RR, ex, ey, 6.5f * eyeK, fmaxf(8.5f * eyeK * (1 - blink * 0.85f), 1.3f), 1.3f, eye, fa);
      if (m) { m->r = fminf(rad, fminf(m->p, m->q)); if (mid > 0.01f) { m->cutY = ey + 17.0f - 9.0f * mid; m->cutR = 10.0f; } }
    }
  }
  const float my = cy + 8.5f + gy * 0.4f, mx = gx * 0.4f;
  if (!o.mouth) {}
  else if (open > 0.5f) piAdd(s, PI_RR, mx, my, open, open, open, eye, fa);
  else {
    float px = 0, py = 0;
    for (int i = 0; i <= 6; i++) {
      const float u = i / 3.0f - 1, x = mx + u * 6, y = my + smile * 3.0f * (0.5f - u * u);
      if (i) piAdd(s, PI_CAP, px, py, x, y, 1.1f, eye, fa);
      px = x; py = y;
    }
  }
  for (int i = 0; i < 2 && o.deco; i++) {                              // hiasan di sisi pil
    const float p = fmodf(t * 0.7f + i * 0.5f, 1.0f), al = sinf(p * 3.14159f) * mid * fa;
    const float x = (i ? 40.0f : -40.0f) + sinf(p * 6) * 2, y = cy + 8 - p * 16;
    if (act == 3) piAdd(s, PI_HEART, x, y, 0, 0, 7, piRgb(255, 90, 140), al);
    if (act == 4 && i) { const float z = 1.5f + p * 2; piAdd(s, PI_CAP, x - z, y - z, x + z, y - z, 0.8f, eye, al);
      piAdd(s, PI_CAP, x + z, y - z, x - z, y + z, 0.8f, eye, al); piAdd(s, PI_CAP, x - z, y + z, x + z, y + z, 0.8f, eye, al); }
    if (act == 5 || act == 7) { piAdd(s, PI_RR, x - 1, y + 3, 2.6f, 2.0f, 2.0f, eye, al); piAdd(s, PI_CAP, x + 1, y + 3, x + 1, y - 4, 0.8f, eye, al);
      piAdd(s, PI_CAP, x + 1, y - 4, x + 4, y - 2, 0.8f, eye, al); }
    if (act == 8 && i) { const uint16_t c = piRgb(255, 220, 60); const float a = mid * fa;
      piAdd(s, PI_CAP, x + 2, cy - 8, x - 3, cy + 1, 1.3f, c, a); piAdd(s, PI_CAP, x - 3, cy + 1, x + 3, cy - 1, 1.3f, c, a); piAdd(s, PI_CAP, x + 3, cy - 1, x - 2, cy + 8, 1.3f, c, a); }
    if (act == 6 && i) { piAdd(s, PI_CAP, x, cy - 7, x, cy + 1, 1.5f, piRgb(255, 220, 60), mid * fa); piAdd(s, PI_CAP, x, cy + 6, x, cy + 6, 1.5f, piRgb(255, 220, 60), mid * fa); }
  }
}

static inline float piDist(const PiPrim& m, float x, float y) {
  if (m.type == PI_CAP) {
    const float ax = x - m.x, ay = y - m.y, bx = m.p - m.x, by = m.q - m.y, l = bx * bx + by * by;
    const float h = l > 0 ? piClamp((ax * bx + ay * by) / l, 0, 1) : 0, dx = ax - bx * h, dy = ay - by * h;
    return sqrtf(dx * dx + dy * dy) - m.r;
  }
  if (m.type == PI_HEART) {                                           // r = ukuran (px)
    const float px = fabsf(x - m.x) / m.r, py = 0.55f - (y - m.y) / m.r;
    if (px + py > 1) return (sqrtf((px - 0.25f) * (px - 0.25f) + (py - 0.75f) * (py - 0.75f)) - 0.35355f) * m.r;
    const float a = px * px + (py - 1) * (py - 1), j = 0.5f * fmaxf(px + py, 0), b = (px - j) * (px - j) + (py - j) * (py - j);
    return sqrtf(fminf(a, b)) * (px > py ? 1.0f : -1.0f) * m.r;
  }
  const float qx = fabsf(x - m.x) - m.p + m.r, qy = fabsf(y - m.y) - m.q + m.r;
  const float ox = fmaxf(qx, 0), oy = fmaxf(qy, 0);
  float d = sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0) - m.r;
  if (m.type == PI_RING) return fabsf(d) - 0.5f;
  if (m.cutR > 0) { const float dx = x - m.x, dy = y - m.cutY; d = fmaxf(d, m.cutR - sqrtf(dx * dx + dy * dy)); }
  return d;
}

// bg = warna piksel di bawahnya; (x,y) = pusat piksel relatif ke tengah-atas pil. dim 0..256.
static inline uint16_t piShade(const PiScene& s, float x, float y, uint16_t bg, int dim, float scale = 1.0f) {
  uint16_t c = bg;
  for (int i = 0; i < s.n; i++) {
    const PiPrim& m = s.v[i];
    if (m.type != PI_CAP && (fabsf(x - m.x) > (m.type == PI_HEART ? m.r : m.p) + 1.5f)) continue;   // lewati cepat
    float cov = 0.5f - piDist(m, x, y) * scale;
    if (cov <= 0) continue;
    if (cov > 1) cov = 1;
    c = piBlend(c, piBlend(0, m.col, dim), (int)(cov * m.a * 256.0f / 255.0f));
  }
  return c;
}

// PET_FPS_V1: gambar langsung ke sprite, hanya piksel di sekitar tiap bentuk
template <class S> static void piBlit(S& s, const PiScene& sc, int cx, int top, float k, int half, int ph, int dim) {
  // PET_FPS_V1: hanya piksel di sekitar tiap bentuk yang dihitung, bukan seluruh kotak wajah
  for (int i = 0; i < sc.n; i++) {
    const PiPrim& m = sc.v[i];
    float x0, x1, y0, y1;
    if (m.type == PI_CAP) { x0 = fminf(m.x, m.p) - m.r; x1 = fmaxf(m.x, m.p) + m.r; y0 = fminf(m.y, m.q) - m.r; y1 = fmaxf(m.y, m.q) + m.r; }
    else { const float ex = m.type == PI_HEART ? m.r : m.p, ey = m.type == PI_HEART ? m.r : m.q; x0 = m.x - ex; x1 = m.x + ex; y0 = m.y - ey; y1 = m.y + ey; }
    const int ax = (int)fmaxf(-half, (int)floorf(x0 * k) - 1), bx = (int)fminf(half, (int)ceilf(x1 * k) + 1);
    const int ay = (int)fmaxf(0, (int)floorf(y0 * k) - 1), by = (int)fminf(ph, (int)ceilf(y1 * k) + 1);
    const uint16_t col = dim < 256 ? piBlend(0, m.col, dim) : m.col;
    for (int py = ay; py < by; py++)
      for (int px = ax; px < bx; px++) {
        float cov = 0.5f - piDist(m, (px + 0.5f) / k, (py + 0.5f) / k) * k;
        if (cov <= 0) continue;
        if (cov > 1) cov = 1;
        s.drawPixel(cx + px, top + py, piBlend(s.readPixel(cx + px, top + py), col, (int)(cov * m.a * 256.0f / 255.0f)));
      }
  }
}

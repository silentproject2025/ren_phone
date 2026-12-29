// Wajah Accretion Pet: semua bentuk = poligon, digambar dengan bilangan bulat (ringan di ESP32-C3), tepi halus.
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
#if __has_include(<sdkconfig.h>)
#include <sdkconfig.h>
#endif
// PET_C6_V1: adegan tetap digambar 320x240; di layar 240x240 diperkecil 0,75x (240x180) di tengah, jadi animasinya sama.
#if CONFIG_IDF_TARGET_ESP32C6
constexpr int PW = 240, VY = 30, VH = 180;
constexpr float VS = 0.75f;
#else
constexpr int PW = 320, VY = 0, VH = 240;
constexpr float VS = 1.0f;
#endif
enum Mood { IDLE, HAPPY, TIRED, ASLEEP, SEARCH, UPDATING, MUSIC };
struct Face { float w, h, top, smile, gx, gy, mouth, r, g, b, bob, wink, heart, star, oh, blush, shades, tongue, dizzy; int fx; float ph; };   // ACPET_ANIM2: ph = waktu tingkah 0..3 (tidak dihaluskan)
constexpr int NV = 19;   // jumlah float yang dihaluskan

static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
// diatur dari halaman config (diisi loop utama)
static uint32_t gMask = 0x0FFFFFFE, gColor = 0x3CEBFF;   // bit 1..27 = tingkah santai aktif; warna mata RRGGBB
static float gSec = 3.0f, gPlayK = 0;                  // lama tiap tingkah; waktu tingkah yang dipaksa
static uint32_t gMusColor = 0;                         // warna sampul lagu, 0 = tidak ada
static int gPlay = -1;                                 // -1 = tidak ada
static Face target(Mood m, float t) {
  Face f{}; f.w = 70; f.h = 88; f.mouth = 0.3f; f.r = (gColor >> 16) & 255; f.g = (gColor >> 8) & 255; f.b = gColor & 255; f.bob = sinf(t * 2.0f) * 3;
  if (m == IDLE) {                                   // 16 tingkah, masing-masing 3 detik
    int act = (int)(t / gSec) % 28; float k = fmodf(t, gSec) * 3.0f / gSec;
    if (act && !((gMask >> act) & 1)) act = 0;
    if (gPlay >= 0) { act = gPlay; k = gPlayK; }
    f.ph = k;
    bool on = k > 0.5f && k < 2.5f;
    if (act == 1) { if (k < 1.4f) f.gx = -26; else if (k < 2.3f) f.gx = 26; }
    if (act == 2 && on) { f.wink = 1; f.mouth = 1; f.blush = 1; }
    if (act == 3 && on) { f.w = 80; f.h = 100; f.oh = 1; f.gy = -8; f.fx = 4; }
    if (act == 4 && on) { f.smile = 1; f.mouth = 1; f.blush = 1; f.gx = sinf(t * 18) * 6; f.bob = fabsf(sinf(t * 10)) * -10; }
    if (act == 5 && on) { f.heart = 1; f.mouth = 1; f.blush = 1; f.r = 255; f.g = 90; f.b = 140; f.fx = 1; }
    if (act == 6 && on) { f.top = 0.35f; f.h = 40; f.oh = 1.5f; f.gy = -6; }
    if (act == 7) { f.gx = sinf(k * 2.1f) * 24; f.gy = -fabsf(cosf(k * 2.1f)) * 14; f.mouth = 0.6f; }
    if (act == 8 && on) { f.shades = 1; f.mouth = 1; f.gy = -4; f.h = 36; f.w = 60; }
    if (act == 9 && on) { f.star = 1; f.mouth = 1; f.r = 255; f.g = 220; f.b = 60; f.fx = 2; }
    if (act == 10 && on) { f.dizzy = 1; f.oh = 0.8f; f.gx = sinf(t * 7) * 10; }
    if (act == 11 && on) { f.smile = 1; f.mouth = 1; f.tongue = 1; f.blush = 1; }
    if (act == 12 && on) { f.top = 0.3f; f.mouth = -1; f.r = 255; f.g = 80; f.b = 60; f.fx = 9; f.gx = sinf(t * 30) * 3; f.blush = 1; }
    if (act == 13 && on) { f.mouth = -1; f.h = 70; f.gy = 6; f.r = 100; f.g = 170; f.b = 255; f.fx = 7; }
    if (act == 14 && on) { f.smile = 1; f.mouth = 1; f.gx = sinf(t * 5) * 14; f.bob = fabsf(sinf(t * 5)) * -8; f.fx = 8; }
    if (act == 16 && on) { f.smile = 1; f.mouth = 1; f.blush = 1; f.gx = sinf(t * 6) * 30; f.bob = fabsf(sinf(t * 6)) * -14; f.fx = 8; }   // joget
    if (act == 17 && on) { f.h = 12; f.gy = -6; f.oh = 2.0f; f.fx = 5; }                                                             // menguap
    if (act == 40 && on) { f.w = 58; f.h = 100; f.oh = 0.9f; f.gx = sinf(t * 28) * 16; f.fx = 4; }                                    // kaget: charger dicabut
    if (act == 18 && on) { f.smile = 0.6f; f.mouth = 1; f.blush = 1; f.gx = 14; f.gy = 8; f.fx = 10; }                              // makan kue
    if (act == 19 && on) { f.top = 0.35f; f.mouth = 1; f.blush = 1; f.gx = -8; f.fx = 11; }                                          // ngopi
    if (act == 20 && on) { if (k < 1.7f) { f.h = 30; f.oh = 0.8f + (k - 0.5f); f.gy = -14; } else { f.h = 10; f.oh = 1.8f; f.gy = 18; f.fx = 12; } }   // bersin
    if (act == 21 && on) { f.top = 0.3f; f.mouth = -0.8f; f.gy = 10; f.r = 120; f.g = 160; f.b = 220; f.fx = 13; }                    // kehujanan
    if (act == 22 && on) { float u = (k - 0.5f) * 3.14159f; f.gx = sinf(u * 1.5f) * 28; f.gy = 10 - fabsf(sinf(u * 3)) * 22; f.mouth = 1; f.fx = 14; }   // main bola
    if (act == 23 && on) { f.gx = 18; f.gy = -14; f.h = 70; f.mouth = -0.2f; f.fx = 15; }                                            // mikir
    if (act == 24 && on) { f.top = 0.4f; f.oh = 0.6f; f.gx = sinf(t * 3) * 12; f.fx = 8; }                                           // bersiul
    if (act == 25 && on) { f.oh = 1.1f; f.gy = -6; f.fx = 16; }                                                                      // tiup gelembung
    if (act == 26 && on) { f.gx = sinf(t * 2.2f) * 28; f.gy = sinf(t * 4.4f) * 10 - 6; f.mouth = 1; f.fx = 17; }                     // kupu-kupu
    if (act == 27 && on) { f.smile = 1; f.mouth = 1; f.blush = 1; f.bob = fabsf(sinf(t * 9)) * -12; f.fx = 18; }                      // pesta
    if (act == 15) { if (k < 1.0f) f.gy = 160; else if (k < 2.2f) { f.gy = -10; f.h = 98; f.mouth = 1; } }
  }
  if (m == HAPPY)  { f.smile = 1; f.mouth = 1; f.w = 76; f.h = 80; f.r = 90; f.g = 255; f.b = 170; f.bob = sinf(t * 6) * 6; f.blush = 1; f.fx = 2; }
  if (m == TIRED)  { f.top = 0.52f; f.h = 76; f.gy = 8; f.mouth = -0.6f; f.r = 255; f.g = 180; f.b = 50; f.bob = sinf(t * 1.2f) * 3; f.fx = 3; }
  if (m == ASLEEP) { f.h = 10; f.w = 78; f.gy = 18; f.mouth = 0; f.r = 80; f.g = 140; f.b = 255; f.bob = sinf(t * 1.4f) * 5; f.fx = 5; }
  if (m == SEARCH) { f.gx = sinf(t * 2.4f) * 32; f.h = 92; f.w = 62; f.mouth = -0.2f; f.r = 210; f.g = 220; f.b = 230; f.fx = 6; }
  if (m == MUSIC) {                                  // joget, ganti gaya tiap 6 detik
    if (gMusColor) {                                 // dicerahkan supaya sampul gelap tetap kelihatan di latar hitam
      const float r = (gMusColor >> 16) & 255, g = (gMusColor >> 8) & 255, b = gMusColor & 255, mx = fmaxf(fmaxf(r, g), fmaxf(b, 1.0f));
      f.r = 40 + r * 215 / mx; f.g = 40 + g * 215 / mx; f.b = 40 + b * 215 / mx;
    }
    const float beat = t * 6.28318f;                 // 2 ketukan per detik
    const int style = (int)(t / 6.0f) % 3;
    f.mouth = 1; f.blush = 1; f.fx = 8; f.bob = fabsf(sinf(beat)) * -12;
    if (style == 0)      { f.smile = 1; f.gx = sinf(beat * 0.5f) * 30; }              // goyang kiri-kanan
    else if (style == 1) { f.shades = 1; f.h = 36; f.w = 60; f.gy = -4; f.gx = sinf(beat * 0.5f) * 14; }   // kacamata
    else                 { f.oh = 0.8f + fabsf(sinf(beat)) * 0.5f; f.h = 70; f.gx = sinf(beat * 0.25f) * 22; }   // nyanyi
  }
  if (m == UPDATING) { f.h = 68; f.mouth = 0.15f; f.bob = sinf(t * 1.6f) * 1.5f; }   // tenang, biru seperti biasa
  return f;
}
static void ease(Face& c, const Face& t, float dt) {
  float a = 1.0f - expf(-dt * 10.0f); float* p = &c.w; const float* q = &t.w;
  for (int i = 0; i < NV; i++) p[i] += (q[i] - p[i]) * a;
  c.fx = t.fx; c.ph = t.ph;
}
static float blinkAt(float t) { float k = fmodf(t + 2.8f, 3.6f); return k < 0.22f ? sinf(k / 0.22f * 3.14159f) : 0; }

// ---------------- daftar bentuk per frame ----------------
constexpr int MAXV = 40, MAXS = 240;
struct Shape { uint16_t first, n, color; int16_t y0, y1, x0, x1; };
struct Scene {
  Shape s[MAXS]; int32_t vx[3600], vy[3600], slope[3600]; int ns = 0, nv = 0;
  void clear() { ns = nv = 0; }
  void add(const float* x, const float* y, int n, uint16_t color) {   // koordinat piksel
    if (ns >= MAXS || nv + n > 3600 || n < 3) return;
    Shape& h = s[ns]; h.first = nv; h.n = n; h.color = color;
    float ax = 1e9f, bx = -1e9f, ay = 1e9f, by = -1e9f;
    for (int i = 0; i < n; i++) { const float sx = x[i] * VS, sy = y[i] * VS + VY; vx[nv + i] = (int32_t)(sx * 256); vy[nv + i] = (int32_t)(sy * 256);
      ax = fminf(ax, sx); bx = fmaxf(bx, sx); ay = fminf(ay, sy); by = fmaxf(by, sy); }
    for (int i = 0; i < n; i++) { int j = (i + 1) % n; int32_t dy = vy[nv + j] - vy[nv + i];
      slope[nv + i] = dy ? (int32_t)(((int64_t)(vx[nv + j] - vx[nv + i]) << 16) / dy) : 0; }
    if (by < VY || ay > VY + VH || bx < 0 || ax > PW) return;
    h.y0 = (int16_t)floorf(ay); h.y1 = (int16_t)ceilf(by); h.x0 = (int16_t)clampf(floorf(ax), 0, PW - 1); h.x1 = (int16_t)clampf(ceilf(bx), 0, PW - 1);
    nv += n; ns++;
  }
  // gambar satu baris (4 sub-baris untuk tepi halus)
  void row(int y, uint16_t* out) const {
    static uint16_t cov[321];
    memset(out, 0, PW * 2);
    if (y < VY || y >= VY + VH) return;
    for (int k = 0; k < ns; k++) {
      const Shape& h = s[k];
      if (y < h.y0 || y > h.y1) continue;
      memset(cov + h.x0, 0, (h.x1 - h.x0 + 1) * 2);
      for (int sub = 0; sub < 4; sub++) {
        const int32_t sy = y * 256 + 32 + sub * 64;
        int32_t xs[12]; int m = 0;
        for (int i = 0; i < h.n; i++) {
          const int a = h.first + i, b = h.first + (i + 1) % h.n;
          if ((vy[a] <= sy) == (vy[b] <= sy) || m >= 12) continue;
          const int32_t x = vx[a] + (int32_t)(((int64_t)(sy - vy[a]) * slope[a]) >> 16);
          int j = m++; while (j > 0 && xs[j - 1] > x) { xs[j] = xs[j - 1]; j--; } xs[j] = x;
        }
        for (int i = 0; i + 1 < m; i += 2) {
          int32_t a = xs[i] < 0 ? 0 : xs[i], b = xs[i + 1] > PW * 256 ? PW * 256 : xs[i + 1];
          if (b <= a) continue;
          int pa = a >> 8, pb = b >> 8;
          if (pa == pb) { cov[pa] += (b - a) >> 2; continue; }
          cov[pa] += (256 - (a & 255)) >> 2;
          for (int p = pa + 1; p < pb; p++) cov[p] += 64;
          if (pb < PW) cov[pb] += (b & 255) >> 2;
        }
      }
      const int cr = h.color >> 11, cg = (h.color >> 5) & 63, cb = h.color & 31;
      for (int x = h.x0; x <= h.x1; x++) {
        const int c = cov[x]; if (!c) continue;
        if (c >= 255) { out[x] = h.color; continue; }
        const int o = out[x], or_ = o >> 11, og = (o >> 5) & 63, ob = o & 31;
        out[x] = (uint16_t)((or_ + (((cr - or_) * c) >> 8)) << 11 | (og + (((cg - og) * c) >> 8)) << 5 | (ob + (((cb - ob) * c) >> 8)));
      }
    }
  }
};
static uint16_t rgb(float r, float g, float b, float v = 1) {
  return (uint16_t)(((int)(r * v) >> 3) << 11 | ((int)(g * v) >> 2) << 5 | ((int)(b * v) >> 3));
}
// ---------------- bentuk dasar ----------------
static void ellipse(Scene& s, float cx, float cy, float rx, float ry, uint16_t col) {
  float x[20], y[20];
  for (int i = 0; i < 20; i++) { float a = i * 0.314159f; x[i] = cx + cosf(a) * rx; y[i] = cy + sinf(a) * ry; }
  s.add(x, y, 20, col);
}
static void line(Scene& s, float ax, float ay, float bx, float by, float r, uint16_t col) {   // garis tebal ujung bulat
  float x[14], y[14], an = atan2f(by - ay, bx - ax);
  for (int i = 0; i < 7; i++) {
    float a = an - 1.5708f + i * 0.5236f, c = cosf(a) * r, d = sinf(a) * r;
    x[i] = bx + c; y[i] = by + d; x[7 + i] = ax - c; y[7 + i] = ay - d;
  }
  s.add(x, y, 14, col);
}
// titik ke-i (dari 40) kotak bulat, hati, bintang: urutannya sama supaya bisa saling berubah mulus
static void roundPt(int i, float hw, float hh, float r, float& x, float& y) {
  int q = i / 10; float a = (q + (i % 10) / 9.0f) * 1.5708f;
  x = (q == 0 || q == 3 ? 1 : -1) * (hw - r) + r * cosf(a);
  y = (q < 2 ? 1 : -1) * (hh - r) + r * sinf(a);
}
static void heartPt(int i, float s, float& x, float& y) {
  float a = i / 40.0f * 6.28318f - 0.6f, sn = sinf(a - 1.5708f), cs = cosf(a - 1.5708f);
  x = s * 16 * sn * sn * sn / 14.0f; y = -s * (13 * cs - 5 * cosf(2 * a - 3.14159f) - 2 * cosf(3 * a - 4.71239f) - cosf(4 * a - 6.28318f)) / 14.0f;
}
static void starPt(int i, float s, float& x, float& y) {   // 10 sudut, 4 titik per sisi
  int v = (i + 2) / 4 % 10; float u = ((i + 2) % 4) / 4.0f;
  float a0 = -1.5708f + v * 0.628318f, a1 = a0 + 0.628318f, r0 = s * (v & 1 ? 0.55f : 1.22f), r1 = s * (v & 1 ? 1.22f : 0.55f);
  x = r0 * cosf(a0) * (1 - u) + r1 * cosf(a1) * u; y = r0 * sinf(a0) * (1 - u) + r1 * sinf(a1) * u;
}
// ACPET_ANIM2: hiasan untuk tingkah 18..27
static void animExtra(Scene& s, const Face& f, float t) {
  const float k = f.ph, cy = 112 + f.gy + f.bob, mx = 160 + f.gx * 0.4f, my = cy + 66 + f.gy * 0.2f;
  auto box = [&](float x, float y, float w, float h, uint16_t c) { float px[4] = {x, x + w, x + w, x}, py[4] = {y, y, y + h, y + h}; s.add(px, py, 4, c); };
  if (f.fx == 10) {                                        // kue: digigit 3 kali
    const float x = mx + 46, y = my + 4;
    ellipse(s, x, y, 18, 18, rgb(215, 150, 75));
    for (int i = 0; i < 4; i++) ellipse(s, x + (i & 1 ? 6 : -4) + i, y + (i & 2 ? 7 : -6), 3, 3, rgb(90, 50, 25));
    const int bite = (int)clampf((k - 0.8f) / 0.5f, 0, 3);
    for (int i = 0; i < bite; i++) ellipse(s, x - 16 + i * 5, y - 8 + i * 8, 9, 9, 0);
  }
  if (f.fx == 11) {                                        // cangkir + uap
    const float x = 262, y = 176;
    line(s, x + 22, y + 8, x + 30, y + 16, 3, rgb(235, 235, 245)); line(s, x + 30, y + 16, x + 22, y + 24, 3, rgb(235, 235, 245));
    box(x - 20, y, 42, 32, rgb(235, 235, 245)); box(x - 16, y + 3, 34, 6, rgb(130, 80, 45));
    for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) {
      const float ux = x - 11 + i * 12, a = j * 9.0f, b = a + 9;
      line(s, ux + sinf(t * 4 + a * 0.2f + i) * 4, y - 6 - a, ux + sinf(t * 4 + b * 0.2f + i) * 4, y - 6 - b, 2, rgb(170, 180, 200, 1 - j * 0.22f));
    }
  }
  if (f.fx == 12) {                                        // semburan bersin
    const float u = clampf((k - 1.7f) / 0.8f, 0, 1);
    for (int i = 0; i < 12; i++) {
      const float a = 0.3f + i * 0.22f, d = 18 + u * (60 + (i % 3) * 18);
      ellipse(s, mx + cosf(a) * d * 1.5f, cy + 68 + sinf(a) * d * 0.6f, 4 * (1 - u) + 1, 4 * (1 - u) + 1, rgb(160, 220, 255));
    }
  }
  if (f.fx == 13) {                                        // awan + hujan
    const uint16_t c = rgb(150, 160, 185);
    ellipse(s, 135, 30, 26, 18, c); ellipse(s, 165, 22, 30, 22, c); ellipse(s, 195, 32, 24, 16, c);
    for (int i = 0; i < 14; i++) {
      const float p = fmodf(t * 1.3f + i * 0.37f, 1.0f), x = 18 + i * 22.0f, y = 45 + p * 180;
      line(s, x, y, x - 3, y + 10, 1.6f, rgb(110, 190, 255));
    }
  }
  if (f.fx == 14) {                                        // bola memantul
    const float u = (k - 0.5f) * 3.14159f, x = 160 + sinf(u * 1.5f) * 130, y = 218 - fabsf(sinf(u * 3)) * 60;
    ellipse(s, x, y, 14, 14, rgb(255, 110, 70)); ellipse(s, x + cosf(u * 8) * 6, y + sinf(u * 8) * 6, 4, 4, rgb(255, 235, 220));
  }
  if (f.fx == 15) {                                        // titik mikir lalu lampu ide
    const uint16_t c = rgb(235, 235, 245);
    if (k < 1.9f) { for (int i = 0; i < 3; i++) if (k > 0.6f + i * 0.35f) ellipse(s, 250 + i * 22, 56 - i * 11, 4 + i * 2, 4 + i * 2, c); }
    else {
      const uint16_t yl = rgb(255, 225, 70);
      ellipse(s, 278, 40, 14, 14, yl); box(272, 53, 12, 9, rgb(150, 160, 180));
      for (int i = 0; i < 8; i++) { const float a = i * 0.7854f; line(s, 278 + cosf(a) * 20, 40 + sinf(a) * 20, 278 + cosf(a) * 27, 40 + sinf(a) * 27, 2, yl); }
    }
  }
  if (f.fx == 16) for (int i = 0; i < 6; i++) {            // gelembung sabun
    const float p = fmodf(t * 0.5f + i / 6.0f, 1.0f), r = 4 + p * 12;
    const float x = mx + (i & 1 ? 1 : -1) * p * (60 + i * 12) + sinf(p * 9 + i) * 8, y = cy + 68 - p * 150;
    for (int j = 0; j < 12; j++) { const float a = j * 0.5236f, b = a + 0.5236f; line(s, x + cosf(a) * r, y + sinf(a) * r, x + cosf(b) * r, y + sinf(b) * r, 1.1f, rgb(150, 220, 255)); }
    ellipse(s, x - r * 0.35f, y - r * 0.35f, 2, 2, rgb(255, 255, 255));
  }
  if (f.fx == 17) {                                        // kupu-kupu
    const float x = 160 + sinf(t * 2.2f) * 125, y = 44 + sinf(t * 4.4f) * 20, w = 4 + 8 * fabsf(sinf(t * 14));
    const uint16_t c = rgb(255, 150, 210);
    ellipse(s, x - w, y - 5, w, 9, c); ellipse(s, x + w, y - 5, w, 9, c);
    ellipse(s, x - w * 0.7f, y + 7, w * 0.7f, 6, c); ellipse(s, x + w * 0.7f, y + 7, w * 0.7f, 6, c);
    line(s, x, y - 9, x, y + 10, 2, rgb(255, 235, 120));
  }
  if (f.fx == 18) for (int i = 0; i < 24; i++) {           // konfeti
    static const uint8_t C[4][3] = {{255, 90, 120}, {255, 220, 60}, {90, 255, 170}, {60, 200, 255}};
    const float p = fmodf(t * (0.45f + (i % 3) * 0.12f) + i * 0.173f, 1.0f), x = 10 + (i * 67 % 300) + sinf(t * 3 + i) * 8, y = p * 250 - 10;
    const float a = t * 6 + i; line(s, x - cosf(a) * 5, y - sinf(a) * 5, x + cosf(a) * 5, y + sinf(a) * 5, 2.2f, rgb(C[i & 3][0], C[i & 3][1], C[i & 3][2]));
  }
}
// ---------------- susun satu frame ----------------
static void buildFace(Scene& s, const Face& f, float blink, float t) {
  s.clear();
  const uint16_t col = rgb(f.r, f.g, f.b), black = 0;
  float h = fmaxf(f.h * (1 - blink * 0.93f), 8);
  const float cy = 112 + f.gy + f.bob;
  for (int e = 0; e < 2; e++) {
    const float cx = 160 + (e ? 62 : -62) + f.gx, hw = f.w / 2; float hh = h / 2;
    if (e) hh = hh * (1 - f.wink) + 4 * f.wink;
    if (f.dizzy > 0.5f) {                                  // mata pusing: spiral berputar
      float px = cx, py = cy;
      for (int i = 1; i <= 44; i++) {
        float a = i * 0.375f * (e ? -1 : 1) + t * 8 * (e ? -1 : 1), rr = i * hw / 45.0f;
        float nx = cx + cosf(a) * rr, ny = cy + sinf(a) * rr;
        line(s, px, py, nx, ny, 3.2f, col); px = nx; py = ny;
      }
      continue;
    }
    float x[40], y[40], r = fminf(24, fminf(hw, hh));
    for (int i = 0; i < 40; i++) {
      float ax, ay; roundPt(i, hw, hh, r, ax, ay);
      if (f.heart > 0.01f) { float bx, by; heartPt(i, hw * (1.0f + 0.08f * sinf(t * 12)), bx, by); ax += (bx - ax) * f.heart; ay += (by - ay) * f.heart; }
      if (f.star > 0.01f) { float bx, by; starPt(i, hw, bx, by); ax += (bx - ax) * f.star; ay += (by - ay) * f.star; }
      x[i] = cx + ax; y[i] = cy + ay;
    }
    s.add(x, y, 40, col);
    if (f.top > 0.02f) {                                   // kelopak miring
      float base = cy - hh + f.top * 2 * hh, sl = f.top * 0.22f * hw * (e ? 1 : -1);
      float lx[4] = {cx - hw - 2, cx + hw + 2, cx + hw + 2, cx - hw - 2}, ly[4] = {cy - hh - 4, cy - hh - 4, base + sl, base - sl};
      s.add(lx, ly, 4, black);
    }
    if (f.smile > 0.01f) ellipse(s, cx, cy + hh + hw * 1.25f - f.smile * hh * 1.25f, hw * 1.25f, hw * 1.25f, black);
  }
  const float mx = 160 + f.gx * 0.4f, my = cy + 66 + f.gy * 0.2f;
  if (f.tongue > 0.05f) ellipse(s, mx, my + 10 * f.tongue, 10, 11 * f.tongue, rgb(255, 100, 130));
  if (f.oh > 0.3f) ellipse(s, mx, cy + 68, 9 * f.oh, 10 * f.oh, col);
  else {
    float px = 0, py = 0;
    for (int i = 0; i <= 8; i++) {
      float u = i / 4.0f - 1, x = mx + u * 18, y = my + f.mouth * 9 * (0.5f - u * u);
      if (i) line(s, px, py, x, y, 3, col); px = x; py = y;
    }
  }
  if (f.blush > 0.05f) for (int e = 0; e < 2; e++) {
    float bx = 160 + (e ? 88 : -88) + f.gx;
    ellipse(s, bx, cy + 56, 20, 7, rgb(255, 90, 120, 0.3f * f.blush)); ellipse(s, bx, cy + 56, 13, 4.5f, rgb(255, 90, 120, 0.55f * f.blush));
  }
  if (f.shades > 0.02f) {
    const float sy = cy - (1 - f.shades) * 170, c = 160 + f.gx;
    line(s, c - 16, sy - 14, c + 16, sy - 14, 3, rgb(235, 235, 245));
    for (int e = 0; e < 2; e++) {
      float x[40], y[40], lx = c + (e ? 62 : -62);
      for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < 40; i++) { float ax, ay; roundPt(i, pass ? 48 : 52, pass ? 32 : 36, pass ? 18 : 22, ax, ay); x[i] = lx + ax; y[i] = sy + ay; }
        s.add(x, y, 40, pass ? rgb(30, 34, 60) : rgb(235, 235, 245));
      }
      line(s, lx - 28, sy - 20, lx + 2, sy + 20, 4, rgb(120, 130, 170));
    }
  }
  animExtra(s, f, t);
  // efek kecil
  for (int i = 0; i < 3 && f.fx; i++) {
    float p = fmodf(t * 0.6f + i / 3.0f, 1.0f), k = clampf(sinf(p * 3.14159f) * 1.5f, 0, 1);
    float x = 270 + sinf(p * 6 + i) * 10, y = 110 - p * 90, z = 6 + p * 8;
    if (f.fx == 1) { float hx[40], hy[40]; for (int j = 0; j < 40; j++) { float a, b; heartPt(j, z * k, a, b); hx[j] = x + a; hy[j] = y + b; } s.add(hx, hy, 40, rgb(255, 80, 130)); }
    if (f.fx == 2) { x = i == 0 ? 30 : i == 1 ? 290 : 262; y = i == 0 ? 70 : i == 1 ? 150 : 38; z = (4 + 9 * k);
      float qx[8], qy[8]; for (int j = 0; j < 8; j++) { float a = j * 0.7854f, rr = j & 1 ? z * 0.25f : z; qx[j] = x + cosf(a) * rr; qy[j] = y + sinf(a) * rr; } s.add(qx, qy, 8, rgb(255, 235, 120)); }
    if (f.fx == 3 && !i) { y = 60 + p * 50; ellipse(s, 262, y, 7, 7, rgb(110, 200, 255)); float qx[3] = {256, 268, 262}, qy[3] = {y - 3, y - 3, y - 17}; s.add(qx, qy, 3, rgb(110, 200, 255)); }
    if (f.fx == 4 && !i) { float yy = 48 + sinf(t * 5) * 5; line(s, 278, yy - 16, 278, yy + 4, 3.5f, col); line(s, 278, yy + 15, 278, yy + 16, 3.5f, col); }
    if (f.fx == 5) { float a = z * 0.6f; uint16_t c = rgb(80, 140, 255, k); line(s, x - a, y - a, x + a, y - a, 2, c); line(s, x + a, y - a, x - a, y + a, 2, c); line(s, x - a, y + a, x + a, y + a, 2, c); }
    if (f.fx == 6 && !i) { float yy = 48 + sinf(t * 5) * 5; const float q[5][2] = {{-7, -9}, {0, -14}, {7, -9}, {0, -1}, {0, 4}};
      for (int j = 0; j < 4; j++) line(s, 278 + q[j][0], yy + q[j][1], 278 + q[j + 1][0], yy + q[j + 1][1], 3, col); line(s, 278, yy + 12, 278, yy + 13, 3, col); }
    if (f.fx == 7 && i < 2) { float q = fmodf(t * 1.4f + i / 3.0f, 1.0f), dx = 160 + (i ? 82 : -82) + f.gx, dy = 150 + q * 70, a = 5 * (1 - q * q);
      ellipse(s, dx, dy, a, a, rgb(120, 200, 255)); float qx[3] = {dx - a * 0.85f, dx + a * 0.85f, dx}, qy[3] = {dy - a * 0.5f, dy - a * 0.5f, dy - a * 2.3f}; s.add(qx, qy, 3, rgb(120, 200, 255)); }
    if (f.fx == 8) { x = i == 1 ? 284 : i == 0 ? 36 : 40; y = (i == 2 ? 200 : 150) - p * 100; ellipse(s, x - 3, y + 7, 6, 4.5f, col); line(s, x + 2, y + 6, x + 2, y - 11, 2, col); line(s, x + 2, y - 11, x + 10, y - 6, 2, col); }
    if (f.fx == 9 && !i) { float a = 11 + sinf(t * 12) * 2; for (int j = 0; j < 4; j++) { float sx = j & 1 ? -1 : 1, sy = j & 2 ? -1 : 1; uint16_t c = rgb(255, 80, 60);
      line(s, 276 + sx * 3, 52 + sy * a, 276 + sx * 4, 52 + sy * 4, 2.2f, c); line(s, 276 + sx * 4, 52 + sy * 4, 276 + sx * a, 52 + sy * 3, 2.2f, c); } }
  }
}
// tanda ada update: bulatan oranye berpanah di kanan atas, denyutnya pelan
static void updateBadge(Scene& s, float t) {
  const float bx = 284, by = 34 + sinf(t * 4.7f) * 2, u = fmodf(t, 2.0f) / 1.2f;
  if (u < 1) {
    const float r = 17 + 13 * u; const uint16_t c = rgb(255, 170, 50, 1 - u);
    for (int i = 0; i < 40; i++) { float a = i * 0.15708f, b = a + 0.15708f;
      line(s, bx + cosf(a) * r, by + sinf(a) * r, bx + cosf(b) * r, by + sinf(b) * r, 2 * (1 - u) + 0.3f, c); }
  }
  ellipse(s, bx, by, 17, 17, rgb(255, 170, 50));
  const uint16_t white = rgb(255, 255, 255);
  line(s, bx, by - 6, bx, by + 8, 2.8f, white); line(s, bx - 7, by - 1, bx, by - 8, 2.8f, white); line(s, bx + 7, by - 1, bx, by - 8, 2.8f, white);
}
// ajakan melihat tanda update: lihat user -> lirik tanda -> balik ke user -> lirik lagi -> senyum ke user (ulang 5 dtk)
static void lookUpdate(Face& f, float t) {
  const float k = fmodf(t, 5.0f);
  auto ramp = [k](float a) { float x = clampf((k - a) / 0.3f, 0, 1); return x * x * (3 - 2 * x); };
  const float w = ramp(0.8f) - ramp(1.5f) + ramp(2.0f) - ramp(2.9f);   // 0 = ke user, 1 = ke tanda
  f.gx = 28 * w; f.gy = -16 * w; f.h += (80 - f.h) * w;
  if (k > 3.1f && k < 4.2f) f.mouth = 1;
}
// bar kemajuan saat pet sedang update (menggantikan posisi IP di bawah)
static void updateBar(Scene& s, float pct, float t) {
  const float x0 = 60, x1 = 260, y = 214;
  line(s, x0, y, x1, y, 7, rgb(50, 55, 70));
  const float x = x0 + (x1 - x0) * clampf(pct, 0, 100) / 100.0f;
  if (pct > 0) line(s, x0, y, x, y, 5, rgb(60, 235, 255));
  ellipse(s, x, y, 8 + sinf(t * 6), 8 + sinf(t * 6), rgb(200, 250, 255));
}
// mantengin progress bar: mata turun & ikut ujung bar, sesekali lihat user; selesai -> senyum ke user
static void watchProgress(Face& f, float pct, float t) {
  if (pct >= 99) { f.smile = 1; f.mouth = 1; f.blush = 1; f.gx = 0; f.gy = 0; return; }
  if (fmodf(t, 4.5f) > 3.8f) { f.gx = 0; f.gy = 0; f.h = 84; return; }          // lirik user sebentar
  f.gx = -28 + 56 * clampf(pct, 0, 100) / 100.0f; f.gy = 15;
}

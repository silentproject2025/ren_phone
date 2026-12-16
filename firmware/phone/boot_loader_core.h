// boot_loader_core.h -- BOOT_LOADER_V1: loading boot "3 komet serempak" di bawah logo accretion (tanpa Arduino, bisa dites di PC).
// Tiga komet berputar di satu lingkaran, fase SAMA, panjang ekor SAMA (kepala bulat oranye, ekor meruncing lalu memudar ke pucat).
// Panjang ekor, jari-jari dan kecepatan "bernapas" serempak. Anti-alias: tiap piksel = cakupan (coverage) dari jarak bertanda
// ke bentuk komet (ramp 1 px), jadi tepi halus tanpa supersampling.
#pragma once
#include <stdint.h>
#include <math.h>

#define BL_PI     3.14159265f
#define BL_PERIOD (2.0f * BL_PI / 3.0f)      // 3 komet -> 120 derajat per komet
#define BL_EXT    24                         // kotak gambar: pusat +- BL_EXT piksel (R maks + hw + tepi AA < 24)

struct BlParams { float R, hw, L, head; };   // jari-jari (px), setengah tebal kepala (px), panjang ekor (rad), sudut kepala (rad)

static inline float blSmooth(float x) { return x <= 0.0f ? 0.0f : (x >= 1.0f ? 1.0f : x * x * (3.0f - 2.0f * x)); }

// t = detik sejak loader mulai. Satu napas = 1,6 dtk: ekor memanjang 40 -> 88 derajat, lingkaran sedikit membesar, putaran melambat-cepat.
static inline void blParams(float t, BlParams& p) {
  const float ph = 2.0f * BL_PI * t / 1.6f;
  const float br = 0.5f - 0.5f * cosf(ph);                            // 0..1
  p.R    = 14.0f;                  // LOADER_TETAP_V1
  p.hw   = 3.4f;
  p.L    = (40.0f + 48.0f * br) * BL_PI / 180.0f;
  p.head = 2.0f * BL_PI * 0.87f * t + 0.55f * sinf(ph);               // searah jarum jam di layar (y ke bawah)
}

// dx,dy = posisi piksel relatif pusat. Hasil: alpha 0..1 (sudah termasuk AA). *mix: 0 = oranye kepala, 1 = pucat ujung ekor.
static inline float blPixel(float dx, float dy, const BlParams& p, float* mix) {
  *mix = 0.0f;
  const float r = sqrtf(dx * dx + dy * dy), rd = r - p.R, lim = p.hw + 1.5f;
  if (rd > lim || rd < -lim) return 0.0f;
  float d = p.head - atan2f(dy, dx);                                  // sudut di belakang kepala terdekat
  d = fmodf(d, BL_PERIOD); if (d < 0.0f) d += BL_PERIOD;
  float a = 0.0f, m = 0.0f;
  if (d <= p.L) {                                                     // badan + ekor (meruncing)
    const float s = 1.0f - d / p.L, w = p.hw * s * sqrtf(sqrtf(s));  // lebar ~ s^1.25... kepala penuh, ujung nol
    float cov = 0.5f - (fabsf(rd) - w); cov = cov < 0.0f ? 0.0f : (cov > 1.0f ? 1.0f : cov);
    const float u = d / p.L;
    a = cov * (1.0f - 0.80f * u * sqrtf(u));
    m = blSmooth(u * 1.25f);
  }
  const float ah = (BL_PERIOD - d) * p.R;                             // jarak busur ke kepala komet berikutnya (tutup bulat di depan)
  if (ah < p.hw + 1.5f) {
    float cov = 0.5f - (sqrtf(rd * rd + ah * ah) - p.hw); cov = cov < 0.0f ? 0.0f : (cov > 1.0f ? 1.0f : cov);
    if (cov > a) { a = cov; m = 0.0f; }
  }
  *mix = m;
  return a;
}

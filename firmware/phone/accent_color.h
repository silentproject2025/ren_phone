// accent_color.h -- ACCENT_WP_V1: warna aksen UI dari wallpaper (matematika warna murni, tanpa Arduino/LovyanGFX).
// Dipakai phone.ino; dites di PC lewat tests/accent (g++). Semua warna RGB565 standar (0xF800 = merah).
//
// Alur: phone.ino mencuplik ~560 titik wallpaper -> accHueAdd() -> accHueDominant() memberi satu hue (derajat)
// -> accMake() membuat warna aksen (dan aksen2) yg kontras dgn latar tema (gelap / terang).
#pragma once
#include <stdint.h>
#include <math.h>

static inline void accRgb565ToHsv(uint16_t c, float& h, float& s, float& v){
  float r = ((c >> 11) & 31) / 31.0f, g = ((c >> 5) & 63) / 63.0f, b = (c & 31) / 31.0f;
  float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b)), d = mx - mn;
  v = mx; s = (mx <= 0.0001f) ? 0.0f : d / mx;
  if(d < 0.0001f){ h = 0.0f; return; }
  if(mx == r)      h = 60.0f * fmodf((g - b) / d, 6.0f);
  else if(mx == g) h = 60.0f * ((b - r) / d + 2.0f);
  else             h = 60.0f * ((r - g) / d + 4.0f);
  if(h < 0.0f) h += 360.0f;
}

static inline uint16_t accHsvToRgb565(float h, float s, float v){
  h = fmodf(h, 360.0f); if(h < 0.0f) h += 360.0f;
  s = fminf(1.0f, fmaxf(0.0f, s));
  v = fminf(1.0f, fmaxf(0.0f, v));
  float c = v * s, x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f)), m = v - c;
  float r = 0, g = 0, b = 0;
  switch((int)(h / 60.0f) % 6){
    case 0: r = c; g = x; break;
    case 1: r = x; g = c; break;
    case 2: g = c; b = x; break;
    case 3: g = x; b = c; break;
    case 4: r = x; b = c; break;
    default: r = c; b = x; break;
  }
  int R = (int)((r + m) * 31.0f + 0.5f), G = (int)((g + m) * 63.0f + 0.5f), B = (int)((b + m) * 31.0f + 0.5f);
  return (uint16_t)((R << 11) | (G << 5) | B);
}

// kecerahan persepsi 0..255 (Rec.601)
static inline int accLuma565(uint16_t c){
  int r = ((c >> 11) & 31) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
  return (r * 299 + g * 587 + b * 114) / 1000;
}

// ---- histogram hue 12 keranjang (30 derajat), bobot = saturasi * kecerahan ----
struct AccHue { float w[12], sx[12], sy[12]; float total; int n; };

static inline void accHueInit(AccHue& a){
  for(int i = 0; i < 12; i++){ a.w[i] = 0; a.sx[i] = 0; a.sy[i] = 0; }
  a.total = 0; a.n = 0;
}

// piksel hampir abu-abu / hampir hitam tidak ikut menentukan hue (tapi tetap dihitung di n)
static inline void accHueAdd(AccHue& a, uint16_t c){
  a.n++;
  float h, s, v; accRgb565ToHsv(c, h, s, v);
  if(s < 0.22f || v < 0.22f) return;
  float w = s * v, rad = h * 0.0174532925f;
  int b = (int)(h / 30.0f) % 12;
  a.w[b] += w; a.sx[b] += w * cosf(rad); a.sy[b] += w * sinf(rad); a.total += w;
}

// false = wallpaper hampir abu-abu/hitam-putih (aksen tema dipertahankan)
static inline bool accHueDominant(const AccHue& a, float& hueDeg){
  if(a.n <= 0 || a.total < 0.04f * (float)a.n) return false;
  int best = 0; float bestScore = -1.0f;
  for(int b = 0; b < 12; b++){
    float sc = a.w[b] + 0.5f * (a.w[(b + 11) % 12] + a.w[(b + 1) % 12]);
    if(sc > bestScore){ bestScore = sc; best = b; }
  }
  float sx = 0, sy = 0;
  for(int k = -1; k <= 1; k++){ int b = (best + 12 + k) % 12; sx += a.sx[b]; sy += a.sy[b]; }
  float h = atan2f(sy, sx) * 57.2957795f;
  if(h < 0.0f) h += 360.0f;
  hueDeg = h;
  return true;
}

// aksen untuk satu hue. lightBg = tema terang (aksen lebih pekat). second = aksen2 (hue +40, sedikit lebih lembut).
// Di latar gelap kecerahan diturunkan kalau warnanya terlalu terang (teks putih di atas aksen tetap terbaca).
static inline uint16_t accMake(float hueDeg, bool lightBg, bool second){
  float h = hueDeg + (second ? 40.0f : 0.0f);
  float s = lightBg ? (second ? 0.70f : 0.80f) : (second ? 0.50f : 0.58f);
  float v = lightBg ? (second ? 0.66f : 0.74f) : (second ? 0.95f : 1.00f);
  uint16_t c = accHsvToRgb565(h, s, v);
  for(int i = 0; i < 8 && accLuma565(c) > 170; i++){ v *= 0.93f; c = accHsvToRgb565(h, s, v); }
  return c;
}

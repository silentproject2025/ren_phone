// depth_core.h -- DEPTH_FX_V1: logika mask (tanpa Arduino). Piksel = RGB565 byte tertukar (buffer sprite LovyanGFX).
#pragma once
#include <stdint.h>
#include <stddef.h>
static inline uint16_t dpSwap(uint16_t v){ return (uint16_t)((v >> 8) | (v << 8)); }
// onBlack/onWhite = potongan PNG digambar di atas hitam / putih. Hasil hampir sama = piksel tidak tembus (alpha > ~50%).
static inline bool dpOpaque(uint16_t onBlack, uint16_t onWhite){
  int a = (dpSwap(onBlack) >> 5) & 63, b = (dpSwap(onWhite) >> 5) & 63;
  return b - a < 32;
}
static inline int dpDiff(uint16_t x, uint16_t y){   // rata-rata selisih kanal, skala 0..255
  x = dpSwap(x); y = dpSwap(y);
  int r = ((x >> 11) - (y >> 11)) * 8, g = (((x >> 5) & 63) - ((y >> 5) & 63)) * 4, b = ((x & 31) - (y & 31)) * 8;
  return ((r < 0 ? -r : r) + (g < 0 ? -g : g) + (b < 0 ? -b : b)) / 3;
}
static inline bool dpBit(const uint8_t* m, size_t i){ return (m[i >> 3] >> (i & 7)) & 1; }
// Timpa area jam dgn piksel wallpaper yg termasuk objek. false = tidak dipakai (objek menutupi > 55% -> jam tak terbaca).
static inline bool dpApply(uint16_t* dst, const uint16_t* wp, const uint8_t* mask, int W, int H, int x, int y, int w, int h){
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > W) w = W - x;
  if (y + h > H) h = H - y;
  if (w <= 0 || h <= 0) return false;
  long n = 0;
  for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) n += dpBit(mask, (size_t)j * W + i);
  if (n * 100 > (long)w * h * 55) return false;
  for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) { size_t k = (size_t)j * W + i; if (dpBit(mask, k)) dst[k] = wp[k]; }
  return true;
}

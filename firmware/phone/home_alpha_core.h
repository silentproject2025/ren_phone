// HOME_WP_CACHE_V1: campur cache Home (premultiplied + alpha) di atas wallpaper.
// Tanpa ketergantungan Arduino. Semua piksel = isi buffer sprite LovyanGFX (swap565 / big-endian).
#pragma once
#include <stdint.h>
#include <string.h>
#pragma GCC push_options
#pragma GCC optimize ("O2")

// Konten digambar 2x: di atas hitam (onBlack) dan putih (onWhite). Selisih kanal hijau = tembus pandang.
static inline uint8_t haAlpha(uint16_t onBlack, uint16_t onWhite){
  int d = (int)((__builtin_bswap16(onWhite) >> 5) & 0x3F) - (int)((__builtin_bswap16(onBlack) >> 5) & 0x3F);
  if(d < 0) d = 0;
  return (uint8_t)(255 - (d * 255 + 31) / 63);
}

// fg = hasil di atas hitam (sudah premultiplied), bg = wallpaper.
static inline uint16_t haOver(uint16_t fg, uint16_t bg, uint8_t a){
  const uint16_t f = __builtin_bswap16(fg), b = __builtin_bswap16(bg);
  const uint32_t ia = 255u - a;
  uint32_t r = (f >> 11)         + (((b >> 11)         * ia + 127u) * 257u >> 16);
  uint32_t g = ((f >> 5) & 0x3F) + (((((b >> 5) & 0x3F)) * ia + 127u) * 257u >> 16);
  uint32_t l = (f & 0x1F)        + (((b & 0x1F)        * ia + 127u) * 257u >> 16);
  if(r > 31) r = 31;
  if(g > 63) g = 63;
  if(l > 31) l = 31;
  return __builtin_bswap16((uint16_t)((r << 11) | (g << 5) | l));
}

// Satu baris. Deretan transparan/solid disalin sekaligus (bagian terbesar layar Home).
static inline void haRow(uint16_t* dst, const uint16_t* wp, const uint16_t* fg, const uint8_t* a, int w){
  int x = 0;
  while(x < w){
    const uint8_t v = a[x];
    if(v == 0 || v == 255){
      int e = x + 1;
      while(e < w && a[e] == v) e++;
      memcpy(dst + x, (v ? fg : wp) + x, (size_t)(e - x) * 2);
      x = e;
    } else { dst[x] = haOver(fg[x], wp[x], v); x++; }
  }
}
#pragma GCC pop_options

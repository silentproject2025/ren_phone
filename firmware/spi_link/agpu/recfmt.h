#pragma once
// recfmt.h -- REC_LFX_V1: format berkas rekaman layar Luckfox (.nyxrec). Dipakai perekam (rec.h, di dalam doom/emu/mc)
// dan pengubah ke MP4 (recmux.c). Header ini sengaja berdiri sendiri (tanpa splink.h) supaya recmux kecil dan mudah diuji di PC.
//
// Berkas: "NYXREC1\0" (8) | lebar u16 | tinggi u16 | cadangan u32   lalu rekaman berurutan (little-endian):
//   'F' | flags u8 | t_ms u32 | clen u32 | [palet 256 x u16 RGB565 bila REC_F_PAL] | data (clen byte)
//       data = PackBits dari piksel (REC_F_KEY) atau dari XOR terhadap frame sebelumnya (bukan key)
//   'A' | fmt u8 (1 = 11025 Hz, 2 = 22050 Hz) | t_ms u32 (waktu AKHIR potongan) | n u16 | n sampel PCM s16 mono
// Potongan terakhir yang terpotong (daya mati, kartu penuh) dibuang saja oleh pembaca.
#include <stdint.h>
#include <string.h>

#define REC_MAGIC   "NYXREC1"
#define REC_HDR     16
#define REC_F_PAL   1      // palet baru ikut dalam rekaman ini
#define REC_F_SWAP  2      // HP menukar merah<->biru (tombol R/B): terapkan juga saat membuat video
#define REC_F_KEY   4      // data = piksel utuh, bukan selisih

static inline void rec_p16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void rec_p32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static inline uint16_t rec_g16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline uint32_t rec_g32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

// PackBits: c < 128 = (c+1) byte literal mengikuti; c >= 128 = ulang byte berikutnya (c-126) kali (2..129).
// Mengembalikan panjang hasil, atau -1 bila melebihi cap (cap = n + n/64 + 64 selalu cukup).
static inline long rec_rle_enc(const uint8_t* s, long n, uint8_t* d, long cap) {
  long i = 0, o = 0;
  while (i < n) {
    long r = 1;
    while (i + r < n && r < 129 && s[i + r] == s[i]) r++;
    if (r >= 2) {
      if (o + 2 > cap) return -1;
      d[o++] = (uint8_t)(126 + r); d[o++] = s[i]; i += r;
    } else {
      long st = i, l = 1; i++;
      while (i < n && l < 128) {
        if (i + 2 < n && s[i] == s[i + 1] && s[i] == s[i + 2]) break;     // awal pengulangan panjang: akhiri literal
        i++; l++;
      }
      if (o + 1 + l > cap) return -1;
      d[o++] = (uint8_t)(l - 1); memcpy(d + o, s + st, (size_t)l); o += l;
    }
  }
  return o;
}
// 0 = sukses dan tepat n byte, -1 = rusak
static inline int rec_rle_dec(const uint8_t* s, long len, uint8_t* d, long n) {
  long i = 0, o = 0;
  while (i < len) {
    const int c = s[i++];
    if (c < 128) {
      const long l = c + 1;
      if (i + l > len || o + l > n) return -1;
      memcpy(d + o, s + i, (size_t)l); i += l; o += l;
    } else {
      const long r = c - 126;
      if (i >= len || o + r > n) return -1;
      memset(d + o, s[i++], (size_t)r); o += r;
    }
  }
  return o == n ? 0 : -1;
}

// REC_HW_V2 / REC_LIVE_V1: frame berpalet w x h -> NV12 (2w x 2h, tetangga terdekat) BT.601 rentang terbatas. Satu piksel asli = blok 2x2 = tepat satu sampel
// chroma, jadi tidak ada warna yang hilang. out harus (2w)*(2h)*3/2 byte. Dipakai recmux (jalur hardware) dan rec.h (rekam live) supaya hasilnya identik.
static inline void rec_nv12_expand(const uint8_t* idx, int w, int h, const uint16_t* pal, int swap, int bgr, uint8_t* out) {
  uint8_t ly[256], lu[256], lv[256];
  for (int i = 0; i < 256; i++) {
    uint16_t v = pal[i]; if (swap) v = (uint16_t)(((v & 31) << 11) | (v & 0x07E0) | (v >> 11));
    const int r5 = v >> 11, g6 = (v >> 5) & 63, b5 = v & 31;
    int r = (r5 << 3) | (r5 >> 2), g = (g6 << 2) | (g6 >> 4), b = (b5 << 3) | (b5 >> 2);
    if (bgr) { const int t = r; r = b; b = t; }
    int y = ((66 * r + 129 * g + 25 * b + 128) >> 8) + 16, u = ((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128, q = ((112 * r - 94 * g - 18 * b + 128) >> 8) + 128;
    ly[i] = (uint8_t)(y < 16 ? 16 : y > 235 ? 235 : y); lu[i] = (uint8_t)(u < 16 ? 16 : u > 240 ? 240 : u); lv[i] = (uint8_t)(q < 16 ? 16 : q > 240 ? 240 : q);
  }
  const size_t ow = (size_t)w * 2, oh = (size_t)h * 2; uint8_t* Y = out; uint8_t* UV = out + ow * oh;
  for (int y = 0; y < h; y++) {
    uint8_t* o = Y + (size_t)y * 2 * ow; uint8_t* c = UV + (size_t)y * ow; const uint8_t* s = idx + (size_t)y * w;
    for (int x = 0; x < w; x++) { const uint8_t i = s[x]; o[2 * x] = o[2 * x + 1] = ly[i]; c[2 * x] = lu[i]; c[2 * x + 1] = lv[i]; }
    memcpy(o + ow, o, ow);
  }
}

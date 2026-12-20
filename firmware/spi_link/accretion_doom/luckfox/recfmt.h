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

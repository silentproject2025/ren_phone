#pragma once
// mc_upscale.h -- MC_SMOOTH_V1: perbesar frame Minecraft 320x200 (indeks palet) ke layar 480x320 dengan "sharp bilinear".
//
// Masalah lama: tiap piksel tujuan mengambil piksel sumber terdekat (x*2/3, y*200/320). Skalanya 1,5x dan 1,6x, bukan bilangan
// bulat, jadi lebar piksel selang-seling 1 dan 2: tepi blok bergelombang dan "bergetar" waktu kamera bergerak.
// Sekarang: bagian dalam piksel sumber tetap tajam (tidak diburamkan), hanya sambungan antar piksel sumber yang dicampur
// selebar 1 piksel layar. Hasilnya piksel terlihat sama lebar, dan tepi diagonal ikut sedikit ter-anti-alias.
//
// Satu baris tujuan = dua baris sumber (atas, bawah) x dua kolom. Baris sumber disaring horizontal sekali, lalu dipakai ulang
// oleh baris tujuan di bawahnya (cache 2 baris), jadi ongkosnya ~1 pencarian palet per piksel tujuan + campuran di sambungan.
// Ditulis sebagai C murni supaya bisa dites di PC (test/mc_smooth_pc.c) dan dipakai dari .ino.
#include <stdint.h>
#include <string.h>
#include <math.h>

#define MCU_MAXW 480
#define MCU_MAXH 320
#ifndef MCU_SOFT
#define MCU_SOFT 1.0f        // 1.0 = sambungan selebar 1 piksel layar (tajam); 0.5 = lebih lembut; 0 = nearest seperti dulu
#endif
#define MCU_BS16(x) __builtin_bswap16(x)

typedef struct {
  int sw, sh, dw, dh;
  int ra, rb;                           // nomor baris sumber yang sedang ada di la / lb (-1 = kosong)
  uint16_t xi[MCU_MAXW]; uint8_t xw[MCU_MAXW];     // kolom sumber kiri + bobot kolom kanan 0..31 (0 = murni)
  int16_t  yi[MCU_MAXH], yl[MCU_MAXH]; uint8_t yw[MCU_MAXH];   // baris sumber atas, baris sumber terbawah yang dibutuhkan, bobot baris bawah
  uint16_t la[MCU_MAXW], lb[MCU_MAXW];  // dua baris sumber yang sudah disaring horizontal (RGB565 biasa, bukan byte-swap)
} mcu_t;

// campur a (bobot 32-w) dan b (bobot w), w 0..32, RGB565 biasa
static inline uint16_t mcu_mix(uint16_t a, uint16_t b, uint32_t w) {
  const uint32_t A = (a | ((uint32_t)a << 16)) & 0x07E0F81Fu, B = (b | ((uint32_t)b << 16)) & 0x07E0F81Fu;
  const uint32_t r = (A + ((((B - A) * w) + 0x02008010u) >> 5)) & 0x07E0F81Fu;   // +16 per kolom = pembulatan, bukan pemotongan
  return (uint16_t)(r | (r >> 16));
}

// posisi sumber untuk piksel tujuan k: indeks kiri + bobot kanan 0..31
static void mcu_tap(int s, int d, int k, int* i0, int* w32) {
  const float u = ((float)k + 0.5f) * (float)s / (float)d - 0.5f;
  int i = (int)floorf(u);
  float wf = 0.5f + ((u - (float)i) - 0.5f) * ((float)d / (float)s) * MCU_SOFT;
  if (wf < 0.0f) wf = 0.0f;
  if (wf > 1.0f) wf = 1.0f;
  int w = (int)(wf * 32.0f + 0.5f);
  if (i < 0) { i = 0; w = 0; } else if (i >= s - 1) { i = s - 1; w = 0; }
  if (w >= 32) { i++; w = 0; }
  *i0 = i; *w32 = w;
}

static int mcu_init(mcu_t* u, int sw, int sh, int dw, int dh) {
  if (dw <= 0 || dh <= 0 || dw > MCU_MAXW || dh > MCU_MAXH || sw < 2 || sh < 2) return 0;
  u->sw = sw; u->sh = sh; u->dw = dw; u->dh = dh; u->ra = u->rb = -1;
  for (int k = 0; k < dw; k++) { int i, w; mcu_tap(sw, dw, k, &i, &w); u->xi[k] = (uint16_t)i; u->xw[k] = (uint8_t)w; }
  for (int k = 0; k < dh; k++) { int i, w; mcu_tap(sh, dh, k, &i, &w); u->yi[k] = (int16_t)i; u->yw[k] = (uint8_t)w; u->yl[k] = (int16_t)(w ? i + 1 : i); }
  return 1;
}

static inline void mcu_begin(mcu_t* u) { u->ra = u->rb = -1; }   // panggil sekali per pita/frame: isi fb atau palet bisa sudah berubah

// Baris tujuan [d0, d1) yang "dimiliki" pita sumber [y, y+n): yaitu yang baris sumber terbawahnya ada di pita itu. Dengan begitu
// sebuah baris tujuan hanya digambar setelah SEMUA baris sumber yang dipakainya tiba, dan tiap baris tepat satu kali.
static void mcu_rows(const mcu_t* u, int y, int n, int* d0, int* d1) {
  int a = 0; while (a < u->dh && u->yl[a] < y) a++;
  int b = a; while (b < u->dh && u->yl[b] < y + n) b++;
  *d0 = a; *d1 = b;
}

static void mcu_hline(const mcu_t* u, const uint8_t* src, const uint16_t* palN, uint16_t* out) {
  for (int x = 0; x < u->dw; x++) {
    const int i = u->xi[x]; const uint32_t w = u->xw[x];
    const uint8_t s0 = src[i];
    if (!w) { out[x] = palN[s0]; continue; }
    const uint8_t s1 = src[i + 1];
    out[x] = s0 == s1 ? palN[s0] : mcu_mix(palN[s0], palN[s1], w);
  }
}

static uint16_t* mcu_line(mcu_t* u, const uint8_t* fb, const uint16_t* palN, int r, int keep) {
  if (u->ra == r) return u->la;
  if (u->rb == r) return u->lb;
  int useA;
  if (u->ra == keep) useA = 0; else if (u->rb == keep) useA = 1; else useA = u->ra <= u->rb;
  uint16_t* dst = useA ? u->la : u->lb;
  if (useA) u->ra = r; else u->rb = r;
  mcu_hline(u, fb + (size_t)r * u->sw, palN, dst);
  return dst;
}

// Baris tujuan dy -> out (dw piksel, sudah byte-swap untuk lgfx::swap565_t). palN = palet RGB565 biasa (bukan byte-swap).
static void mcu_row(mcu_t* u, const uint8_t* fb, const uint16_t* palN, int dy, uint16_t* out) {
  const int ya = u->yi[dy], w = u->yw[dy], dw = u->dw;
  const uint16_t* A = mcu_line(u, fb, palN, ya, -1);
  if (!w) { for (int x = 0; x < dw; x++) out[x] = MCU_BS16(A[x]); return; }
  const uint16_t* B = mcu_line(u, fb, palN, ya + 1, ya);
  A = u->ra == ya ? u->la : u->lb;       // jaga-jaga: pastikan A tetap baris ya
  for (int x = 0; x < dw; x++) { const uint16_t a = A[x], b = B[x]; out[x] = MCU_BS16(a == b ? a : mcu_mix(a, b, (uint32_t)w)); }
}

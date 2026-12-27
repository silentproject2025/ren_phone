#pragma once
// Format video di atas splink. HARUS IDENTIK di luckfox/ dan s3_video_test/.
// Satu frame 320x200 (8-bit indeks palet) = 17 paket; paket terakhir sekalian membawa palet RGB565.
#include <string.h>
#include "splink.h"

#define VF_W      320
#define VF_H      200
#define VF_LINES  12                                  // baris per paket
#define VF_PKTS   ((VF_H + VF_LINES - 1) / VF_LINES)  // 17
#define VF_HDR    8                                   // no(u16) paket(u8) total(u8) y(u16) baris(u16)
#define SL_T_VIDEO 'V'                                // Luckfox -> S3
#define SL_T_INPUT 'I'                                // S3 -> Luckfox: tombol(u16) fps(u16) drop(u32)

// VID_RGB565_V1: frame video 16-bit, opsional (hanya pemutar video). 320x200 = 34 paket @ 6 baris; tanpa palet.
// Header 8 byte sama dengan paket 'V'. Hanya dikirim kalau HP mengiklankan VTX_CAP_RGB565 (bit2 kemampuan).
#define SL_T_VIDEO565  'H'                             // Luckfox -> S3
#define VF565_LINES    6
#define VF565_PKTS     ((VF_H + VF565_LINES - 1) / VF565_LINES)  // 34

// AGPU_HD_V1: frame 8-bit 480x320 (hanya AGPU). Paket baris: header 8 byte sama dengan 'V' + 8 baris.
// Penutup frame: y = VFH_H, n = 0, isi = palet RGB565 (512 byte). Hanya dikirim kalau HP mengiklankan VTX_CAP_HD.
#define SL_T_VIDEOHD  'G'                             // Luckfox -> S3
#define VFH_W      480
#define VFH_H      320
#define VFH_LINES  8
#define VFH_PKTS   (VFH_H / VFH_LINES + 1)            // 40 baris + 1 palet
#define VTX_CAP_HD 16                                 // bit kemampuan S3

#define VTX_CAP_NOFLOOR 32                            // AGPU_FLOOR_V1: HP minta lantai petak tidak digambar

// AGPU_RECT_V1: seperti 'G' tetapi hanya kolom yang berubah. Payload: header 8 byte + x(u16) w(u16) + n*w byte.
#define SL_T_VIDEORC  'K'                             // Luckfox -> S3 (palet tetap paket 'G')
#define VFR_HDR    12
#define VTX_CAP_HDRECT 64
// AGPU_RLE_V1: seperti 'K', tetapi piksel dipadatkan per baris: pasangan (jumlah 1..255, warna).
#define SL_T_VIDEORL  'L'                             // Luckfox -> S3
#define VTX_CAP_HDRLE 128
// AGPU_AQC_V1: seperti 'L', tetapi baris dipadatkan AQC (aqc.h).
#define SL_T_VIDEOAQ  'R'                             // Luckfox -> S3
#define VTX_CAP_HDAQC 512
// CODEC_PILIH: AQC Turbo (aqct.h), untuk perbandingan
#define SL_T_VIDEOTQ  'Q'
#define VTX_CAP_HDTQ 256

#define BTN_UP 1
#define BTN_DOWN 2
#define BTN_LEFT 4
#define BTN_RIGHT 8
#define BTN_FIRE 16
#define BTN_USE 32
#define BTN_MENU 64
#define BTN_OK    128    // ENTER (pilih di menu DOOM)
#define BTN_QUIT  256    // S3 minta proses doom berhenti (daemon file Luckfox lalu kembali)
#define BTN_SLEFT 512    // geser kiri (strafe)
#define BTN_SRIGHT 1024  // geser kanan (strafe)
#define BTN_RUN   2048   // lari (ditahan)
#define BTN_MAP   4096   // peta (TAB)
#define BTN_QSAVE 8192   // simpan cepat (slot 4), hanya Luckfox
#define BTN_QLOAD 16384  // muat cepat / lanjut dari simpanan terakhir, hanya Luckfox

// Susun paket ke-i ke dalam payload p. Mengembalikan panjang payload.
static inline uint16_t vf_pack(uint8_t* p, uint16_t no, int i, const uint8_t* pix, const uint16_t* pal) {
  int y = i * VF_LINES, n = VF_H - y < VF_LINES ? VF_H - y : VF_LINES;
  sl_put16(p, no); p[2] = (uint8_t)i; p[3] = VF_PKTS; sl_put16(p + 4, (uint16_t)y); sl_put16(p + 6, (uint16_t)n);
  memcpy(p + VF_HDR, pix + y * VF_W, (size_t)n * VF_W);
  uint16_t len = (uint16_t)(VF_HDR + n * VF_W);
  if (i == VF_PKTS - 1) { for (int c = 0; c < 256; c++) sl_put16(p + len + c * 2, pal[c]); len += 512; }
  return len;
}

typedef struct { uint16_t no; uint32_t got; } vf_rx_t;

// Rakit paket masuk. 1 = frame lengkap (pix + pal terisi), 0 = belum.
static inline int vf_unpack(vf_rx_t* s, const uint8_t* p, uint16_t len, uint8_t* pix, uint16_t* pal) {
  if (len < VF_HDR) return 0;
  uint16_t no = sl_get16(p), y = sl_get16(p + 4), n = sl_get16(p + 6);
  int i = p[2], last = (i == VF_PKTS - 1);
  if (i >= VF_PKTS || y != i * VF_LINES || y + n > VF_H) return 0;
  if (len != VF_HDR + n * VF_W + (last ? 512 : 0)) return 0;
  if (no != s->no) { s->no = no; s->got = 0; }
  memcpy(pix + y * VF_W, p + VF_HDR, (size_t)n * VF_W);
  if (last) for (int c = 0; c < 256; c++) pal[c] = sl_get16(p + VF_HDR + n * VF_W + c * 2);
  s->got |= 1u << i;
  if (s->got != (1u << VF_PKTS) - 1) return 0;
  s->got = 0; return 1;
}

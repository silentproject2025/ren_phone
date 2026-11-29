#pragma once
// ============================================================
//  splink.h -- protokol link SPI  Luckfox (master)  <->  ESP32-S3 (slave)
//  FILE INI HARUS IDENTIK di dua sisi:
//     firmware/spi_link/luckfox/splink.h
//     firmware/spi_link/s3_link_test/splink.h      (CI memeriksa dengan cmp)
//  Bisa dikompilasi sebagai C maupun C++, tanpa dependensi Arduino/Linux.
//
//  Satu transaksi SPI = SATU frame tetap 4096 byte, full-duplex:
//    master mengirim frame-nya sambil menerima frame yang SUDAH disiapkan slave.
//  Handshake: slave menaikkan pin HS (data-ready) setelah transaksi di-arm,
//    master baru menarik CS & clock kalau HS = 1. HS turun lagi di akhir transaksi.
//
//  Frame (semua little-endian):
//   0     1     2      3      4-5   6-7   8-9   10-11  12-15
//  [0x5A][0xA5][type][flags][seq ][ack ][len ][rsv  ][crc32 ][payload ... sampai SL_FRAME]
//  crc32 = CRC-32 (IEEE) atas byte 0..11 lalu payload[0..len)
//  seq = nomor urut kiriman pengirim; ack = seq terakhir yang diterima dari lawan
//        (karena full-duplex, ack selalu telat satu transaksi - itu normal)
// ============================================================
#include <stdint.h>
#include <stddef.h>

#define SL_FRAME    4096              // = default spidev.bufsiz Linux (lebih besar butuh kernel param)
#define SL_HDR      16
#define SL_PAYLOAD  (SL_FRAME - SL_HDR)
#define SL_SOF0     0x5A
#define SL_SOF1     0xA5

#define SL_T_NOP    0                 // frame kosong
#define SL_T_TEST   1                 // tes throughput (payload pseudo-acak)
// cadangan: 'F' RPC file (SD di Luckfox), 'C' kamera, 'N' NPU ...

#define SL_OK        0
#define SL_E_SOF    -1
#define SL_E_LEN    -2
#define SL_E_CRC    -3

typedef struct { uint8_t type, flags; uint16_t seq, ack, len; } sl_hdr_t;

static uint32_t sl_crc_tab[256];
static int      sl_crc_ready = 0;

static inline void sl_crc_init(void) {
  for (uint32_t i = 0; i < 256; i++) {
    uint32_t c = i;
    for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
    sl_crc_tab[i] = c;
  }
  sl_crc_ready = 1;
}
static inline uint32_t sl_crc_upd(uint32_t c, const uint8_t* p, size_t n) {
  while (n--) c = sl_crc_tab[(c ^ *p++) & 0xFF] ^ (c >> 8);
  return c;
}
static inline uint32_t sl_crc32(const uint8_t* p, size_t n) {
  if (!sl_crc_ready) sl_crc_init();
  return ~sl_crc_upd(0xFFFFFFFFu, p, n);
}

static inline void     sl_put16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline uint16_t sl_get16(const uint8_t* p)       { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline void     sl_put32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static inline uint32_t sl_get32(const uint8_t* p)       { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

static inline uint32_t sl_frame_crc(const uint8_t* f, uint16_t len) {
  if (!sl_crc_ready) sl_crc_init();
  uint32_t c = sl_crc_upd(0xFFFFFFFFu, f, 12);
  c = sl_crc_upd(c, f + SL_HDR, len);
  return ~c;
}

// Payload sudah ditaruh di f + SL_HDR (len byte). Mengisi header + CRC.
static inline void sl_seal(uint8_t* f, uint8_t type, uint8_t flags, uint16_t seq, uint16_t ack, uint16_t len) {
  if (len > SL_PAYLOAD) len = SL_PAYLOAD;
  f[0] = SL_SOF0; f[1] = SL_SOF1; f[2] = type; f[3] = flags;
  sl_put16(f + 4, seq); sl_put16(f + 6, ack); sl_put16(f + 8, len); sl_put16(f + 10, 0);
  sl_put32(f + 12, sl_frame_crc(f, len));
}

// Memeriksa frame yang diterima. SL_OK -> h terisi. Selain itu kode SL_E_*.
static inline int sl_open(const uint8_t* f, sl_hdr_t* h) {
  if (f[0] != SL_SOF0 || f[1] != SL_SOF1) return SL_E_SOF;
  uint16_t len = sl_get16(f + 8);
  if (len > SL_PAYLOAD) return SL_E_LEN;
  if (sl_get32(f + 12) != sl_frame_crc(f, len)) return SL_E_CRC;
  h->type = f[2]; h->flags = f[3]; h->seq = sl_get16(f + 4); h->ack = sl_get16(f + 6); h->len = len;
  return SL_OK;
}

// Isi payload tes pseudo-acak (LCG), deterministik dari seq + salt.
static inline void sl_fill_pattern(uint8_t* p, size_t n, uint16_t seq, uint8_t salt) {
  uint32_t x = (uint32_t)seq * 2654435761u + salt;
  for (size_t i = 0; i < n; i++) { x = x * 1664525u + 1013904223u; p[i] = (uint8_t)(x >> 24); }
}

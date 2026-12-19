#pragma once
// ============================================================
//  splweb.h -- WEB_LFX_V1: halaman web dari S3 ke Luckfox TANPA keluar dari program yang sedang jalan.
//  FILE INI HARUS IDENTIK di dua sisi:
//     firmware/spi_link/luckfox/splweb.h
//     firmware/phone/splweb.h                      (CI memeriksa dengan cmp)
//  Bisa dikompilasi sebagai C maupun C++.
//
//  Jalur yang dipakai ulang (tidak ada tipe frame yang diubah artinya):
//   S3 -> Luckfox : frame INPUT ('I'). Isi lama (22 byte: tombol, fps, dx, audio, senjata, slot, dy) tidak berubah.
//                   Frame itu sudah 4096 byte, jadi S3 menambahkan SATU potongan halaman setelah byte ke-22.
//                   Program Luckfox lama hanya membaca <= 22 byte pertama, jadi tetap jalan.
//   Luckfox -> S3 : frame 'U' (SL_T_WREQ) sesekali menggantikan satu paket video: permintaan URL atau ack.
//                   S3 lama membuang tipe yang tidak dikenal (sama seperti 'A'/'S').
//
//  Payload INPUT diperluas (little-endian), indeks dari awal payload:
//   0..21  isi INPUT lama
//   22..23 cadangan (0)
//   24..25 id permintaan   26 flags (WF_*)   27 status   28..31 offset byte   32..33 dlen   34..35 cadangan   36.. data
//  Payload 'U':
//   0..1 id   2 op (WOP_*)   3 cadangan   4..7 ack = byte berurutan yang sudah diterima (WEB_ACK_ERR bila galat diterima)
//   8..9 panjang url   10.. url (tanpa NUL)
//
//  Keandalan: link bisa kehilangan frame (CRC rusak -> dibuang). Penerima hanya menerima potongan BERURUTAN (offset ==
//  jumlah yang sudah diterima), pengirim mengirim maksimal WEB_WINDOW potongan di depan ack terakhir dan mundur ke ack
//  bila ack macet WEB_STALL transaksi.
// ============================================================
#include <string.h>
#include "splink.h"

#define SL_T_WREQ       'U'            // Luckfox -> S3
#define WEB_EXT_OFF     24
#define WEB_EXT_HDR     12
#define WEB_DATA_OFF    (WEB_EXT_OFF + WEB_EXT_HDR)   // 36
#define WEB_CHUNK       3800
#define WEB_URLMAX      1024
#define WEB_WINDOW      8              // potongan yang boleh belum di-ack
#define WEB_STALL       48             // transaksi tanpa kemajuan ack sebelum pengirim mundur
#define WEB_ACK_ERR     0xFFFFFFFFu

enum { WOP_GET = 1, WOP_ACK = 2, WOP_CANCEL = 3 };
enum { WF_FIRST = 1, WF_LAST = 2, WF_ERR = 4 };
enum { WS_OK = 0, WS_NET = 1, WS_HTTP = 2, WS_TOOBIG = 3, WS_BUSY = 4 };

// ---------------- permintaan / ack (Luckfox -> S3) ----------------
typedef struct { uint16_t id; uint8_t op; uint32_t ack; uint16_t urllen; const uint8_t* url; } web_req_t;

// Menyusun payload 'U' di p (minimal SL_PAYLOAD byte). url boleh NULL. Mengembalikan panjang payload.
static inline uint16_t web_pack_req(uint8_t* p, uint16_t id, uint8_t op, uint32_t ack, const char* url) {
  size_t n = url ? strlen(url) : 0;
  if (n > WEB_URLMAX) n = WEB_URLMAX;
  sl_put16(p, id); p[2] = op; p[3] = 0; sl_put32(p + 4, ack); sl_put16(p + 8, (uint16_t)n);
  if (n) memcpy(p + 10, url, n);
  return (uint16_t)(10 + n);
}
static inline int web_parse_req(const uint8_t* p, uint16_t len, web_req_t* r) {
  if (len < 10) return 0;
  r->id = sl_get16(p); r->op = p[2]; r->ack = sl_get32(p + 4); r->urllen = sl_get16(p + 8);
  if (r->urllen > WEB_URLMAX || (uint32_t)10 + r->urllen > len) return 0;
  r->url = p + 10;
  return 1;
}

// ---------------- potongan halaman (S3 -> Luckfox) ----------------
typedef struct { uint16_t id; uint8_t flags, status; uint32_t off; uint16_t dlen; const uint8_t* data; } web_chunk_t;

static inline uint16_t web_pack_chunk(uint8_t* p, uint16_t id, uint8_t flags, uint8_t status, uint32_t off, const uint8_t* d, uint16_t n) {
  if (n > WEB_CHUNK) n = WEB_CHUNK;
  p[22] = 0; p[23] = 0;
  sl_put16(p + 24, id); p[26] = flags; p[27] = status; sl_put32(p + 28, off); sl_put16(p + 32, n); sl_put16(p + 34, 0);
  if (n) memmove(p + WEB_DATA_OFF, d, n);
  return (uint16_t)(WEB_DATA_OFF + n);
}
// 1 = ada potongan, 0 = frame INPUT biasa (len <= 22) atau rusak.
static inline int web_parse_chunk(const uint8_t* p, uint16_t len, web_chunk_t* c) {
  if (len < WEB_DATA_OFF) return 0;
  c->id = sl_get16(p + 24); c->flags = p[26]; c->status = p[27]; c->off = sl_get32(p + 28); c->dlen = sl_get16(p + 32);
  if (c->dlen > WEB_CHUNK || (uint32_t)WEB_DATA_OFF + c->dlen > len) return 0;
  c->data = p + WEB_DATA_OFF;
  return 1;
}

// ---------------- penerima (Luckfox) ----------------
enum { WRX_IDLE = 0, WRX_RECV, WRX_DONE, WRX_ERR };
typedef struct { uint8_t* buf; uint32_t cap, got; uint16_t id; uint8_t state, status; } web_rx_t;

static inline void web_rx_begin(web_rx_t* r, uint8_t* buf, uint32_t cap, uint16_t id) {
  r->buf = buf; r->cap = cap; r->got = 0; r->id = id; r->state = WRX_RECV; r->status = WS_OK;
}
// 1 = potongan diterima (maju atau galat), 0 = diabaikan (id lain, ganda, atau loncat).
static inline int web_rx_feed(web_rx_t* r, const web_chunk_t* c) {
  if (r->state != WRX_RECV || c->id != r->id) return 0;
  if (c->flags & WF_ERR) { r->state = WRX_ERR; r->status = c->status ? c->status : (uint8_t)WS_NET; return 1; }
  if (c->off != r->got) return 0;
  if ((uint64_t)r->got + c->dlen > r->cap) { r->state = WRX_ERR; r->status = WS_TOOBIG; return 1; }
  if (c->dlen) memcpy(r->buf + r->got, c->data, c->dlen);
  r->got += c->dlen;
  if (c->flags & WF_LAST) r->state = WRX_DONE;
  return 1;
}
// Nilai ack yang harus dikirim sekarang.
static inline uint32_t web_rx_ack(const web_rx_t* r) { return r->state == WRX_ERR ? WEB_ACK_ERR : r->got; }

// ---------------- pengirim (S3) ----------------
typedef struct { const uint8_t* buf; uint32_t len, sent, acked; uint16_t id; uint8_t active, err, status; uint16_t stall; } web_tx_t;

static inline void web_tx_fail(web_tx_t* t, uint16_t id, uint8_t status) {   // unduh gagal: kirim satu potongan galat sampai di-ack
  t->buf = 0; t->len = 0; t->sent = 0; t->acked = 0; t->id = id; t->active = 1; t->err = 1; t->status = status; t->stall = 0;
}
static inline void web_tx_begin(web_tx_t* t, const uint8_t* buf, uint32_t len, uint16_t id) {
  if (len == 0) { web_tx_fail(t, id, WS_NET); return; }   // halaman kosong dianggap galat
  t->buf = buf; t->len = len; t->sent = 0; t->acked = 0; t->id = id; t->active = 1; t->err = 0; t->status = WS_OK; t->stall = 0;
}
static inline void web_tx_ack(web_tx_t* t, uint16_t id, uint32_t ack) {
  if (!t->active || id != t->id) return;
  if (t->err) { if (ack == WEB_ACK_ERR) t->active = 0; return; }
  if (ack > t->len || ack <= t->acked) return;
  t->acked = ack; t->stall = 0;
  if (t->sent < ack) t->sent = ack;
  if (t->acked >= t->len) t->active = 0;
}
// Dipanggil sekali per transaksi. Mengisi p (payload INPUT, byte 0..21 sudah diisi pemanggil). 0 = tidak ada potongan,
// selain itu panjang payload yang harus dipakai pada sl_seal.
static inline uint16_t web_tx_next(web_tx_t* t, uint8_t* p) {
  if (!t->active) return 0;
  if (t->err) {
    if (++t->stall > 4000) t->active = 0;      // lepas bila Luckfox tidak pernah menjawab
    return web_pack_chunk(p, t->id, WF_ERR | WF_FIRST | WF_LAST, t->status, 0, 0, 0);
  }
  const uint32_t window = (uint32_t)WEB_WINDOW * WEB_CHUNK;
  if (t->sent >= t->len || t->sent - t->acked >= window) {
    if (++t->stall >= WEB_STALL) { t->sent = t->acked; t->stall = 0; }   // ack macet: ulang dari ack terakhir
    if (t->sent >= t->len || t->sent - t->acked >= window) return 0;
  }
  uint32_t n = t->len - t->sent; if (n > WEB_CHUNK) n = WEB_CHUNK;
  uint8_t fl = (uint8_t)((t->sent == 0 ? WF_FIRST : 0) | (t->sent + n >= t->len ? WF_LAST : 0));
  uint16_t r = web_pack_chunk(p, t->id, fl, WS_OK, t->sent, t->buf + t->sent, (uint16_t)n);
  t->sent += n;
  return r;
}

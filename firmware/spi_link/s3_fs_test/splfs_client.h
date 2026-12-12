#pragma once
// Klien RPC file. Transportnya diberikan lewat callback (SPI di S3, simulasi di tes PC).
#include "splfs.h"

// Kirim frame tx, terima frame rx (masing-masing SL_FRAME byte). 0 = sukses.
typedef int (*fs_xfer_t)(void* ctx, const uint8_t* tx, uint8_t* rx);

typedef struct { fs_xfer_t xfer; void* ctx; uint8_t *tx, *rx; uint16_t id, seq; uint32_t retries; } fs_client_t;

// q->id diisi otomatis. r menunjuk ke dalam c->rx (berlaku sampai panggilan berikutnya).
static inline int fs_call(fs_client_t* c, fs_msg_t* q, fs_msg_t* r) {
  q->id = ++c->id;
  if (FS_HDR + q->plen + q->dlen > SL_PAYLOAD) return FS_EBADOP;
  for (int attempt = 0; attempt < 5; attempt++) {
    if (attempt) c->retries++;
    uint16_t len = fs_pack(c->tx + SL_HDR, q);
    sl_seal(c->tx, SL_T_REQ, 0, ++c->seq, 0, len);
    if (c->xfer(c->ctx, c->tx, c->rx) != 0) return FS_ELINK;
    for (int i = 0; i < 3; i++) {            // ambil balasan dengan frame kosong
      sl_hdr_t h;
      sl_seal(c->tx, SL_T_NOP, 0, ++c->seq, 0, 0);
      if (c->xfer(c->ctx, c->tx, c->rx) != 0) return FS_ELINK;
      if (sl_open(c->rx, &h) == SL_OK && h.type == SL_T_RSP &&
          fs_unpack(c->rx + SL_HDR, h.len, r) == 0 && r->id == q->id) return r->status;
    }
  }
  return FS_ELINK;
}

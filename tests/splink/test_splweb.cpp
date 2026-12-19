// Tes splweb.h: pengiriman halaman S3 -> Luckfox lewat frame INPUT di kanal yang membuang dan merusak frame.
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <cstring>
#include "splweb.h"

static uint32_t rng = 12345;
static uint32_t rnd() { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("GAGAL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

// Satu proses kanal: tiap transaksi S3 mengirim frame 'I' (kadang membawa potongan); Luckfox mengirim 'V' atau (tiap 4) frame 'U' ack.
// drop = persen frame hilang/rusak (CRC gagal), per arah. ackLag: ack Luckfox baru terbaca S3 pada transaksi berikutnya (full-duplex).
static int run(const std::vector<uint8_t>& page, int drop, bool fail, uint8_t failStatus, int* txCount) {
  static uint8_t s3tx[SL_FRAME], lfxtx[SL_FRAME], hold[SL_FRAME];
  std::vector<uint8_t> out(page.size() + 8192);
  web_tx_t tx; web_rx_t rx;
  const uint16_t id = 0x1234;
  if (fail) web_tx_fail(&tx, id, failStatus); else web_tx_begin(&tx, page.data(), (uint32_t)page.size(), id);
  web_rx_begin(&rx, out.data(), (uint32_t)out.size(), id);
  bool haveHold = false;
  int t = 0;
  for (; t < 200000; t++) {
    // --- S3: bangun frame INPUT (22 byte isi lama + potongan bila ada)
    memset(s3tx + SL_HDR, 0, 22);
    s3tx[SL_HDR] = 0x5A;                                   // "tombol" palsu, harus tetap utuh
    uint16_t plen = web_tx_next(&tx, s3tx + SL_HDR);
    uint16_t len = plen ? plen : 22;
    sl_seal(s3tx, 'I', 0, (uint16_t)t, 0, len);
    // --- Luckfox: frame 'U' ack tiap 4 transaksi atau saat selesai; selain itu 'V' kosong
    bool sendAck = (t % 4 == 3) || rx.state != WRX_RECV;
    if (sendAck) { uint16_t l = web_pack_req(lfxtx + SL_HDR, id, WOP_ACK, web_rx_ack(&rx), nullptr); sl_seal(lfxtx, SL_T_WREQ, 0, (uint16_t)t, 0, l); }
    else { memset(lfxtx + SL_HDR, 0, 16); sl_seal(lfxtx, 'V', 0, (uint16_t)t, 0, 16); }
    // --- kanal: Luckfox membaca s3tx (lag nol), S3 membaca lfxtx dari transaksi SEBELUMNYA (ack telat satu)
    uint8_t rxl[SL_FRAME]; memcpy(rxl, s3tx, SL_FRAME);
    if ((int)(rnd() % 100) < drop) rxl[SL_HDR + (rnd() % 20)] ^= 0x40;      // rusak -> CRC gagal
    sl_hdr_t h;
    if (sl_open(rxl, &h) == SL_OK && h.type == 'I') {
      CHECK(h.len < 22 || rxl[SL_HDR] == 0x5A, "isi INPUT lama rusak");
      web_chunk_t c;
      if (web_parse_chunk(rxl + SL_HDR, h.len, &c)) web_rx_feed(&rx, &c);
    }
    if (haveHold) {
      if ((int)(rnd() % 100) < drop) hold[SL_HDR + (rnd() % 8)] ^= 0x01;
      if (sl_open(hold, &h) == SL_OK && h.type == SL_T_WREQ) {
        web_req_t r;
        if (web_parse_req(hold + SL_HDR, h.len, &r) && r.op == WOP_ACK) { web_tx_ack(&tx, r.id, r.ack); }
      }
    }
    memcpy(hold, lfxtx, SL_FRAME); haveHold = true;
    if (!tx.active && (rx.state == WRX_DONE || rx.state == WRX_ERR)) break;
  }
  *txCount = t;
  if (fail) { CHECK(rx.state == WRX_ERR && rx.status == failStatus, "galat tidak sampai (state %d status %d)", rx.state, rx.status); return rx.state == WRX_ERR; }
  CHECK(rx.state == WRX_DONE, "halaman tidak selesai (state %d, got %u/%zu, t=%d)", rx.state, rx.got, page.size(), t);
  CHECK(rx.got == page.size() && memcmp(out.data(), page.data(), page.size()) == 0, "isi halaman berbeda");
  return rx.state == WRX_DONE;
}

int main() {
  sl_crc_init();
  struct { size_t n; int drop; } cases[] = { {1, 0}, {WEB_CHUNK, 0}, {WEB_CHUNK + 1, 0}, {300000, 0}, {300000, 10}, {300000, 30}, {1000000, 15}, {7, 50} };
  for (auto& k : cases) {
    std::vector<uint8_t> page(k.n);
    for (size_t i = 0; i < k.n; i++) page[i] = (uint8_t)(rnd() >> 3);
    int t = 0; run(page, k.drop, false, 0, &t);
    printf("halaman %7zu B, buang %2d%% : %6d transaksi\n", k.n, k.drop, t);
  }
  { std::vector<uint8_t> empty; int t = 0; run(empty, 0, true, WS_NET, &t); printf("halaman kosong -> galat: %d transaksi\n", t); }
  { std::vector<uint8_t> none; int t = 0; run(none, 20, true, WS_HTTP, &t); printf("galat HTTP, buang 20%%: %d transaksi\n", t); }
  // Chunk dari id lain, ganda, dan loncat harus diabaikan
  {
    std::vector<uint8_t> page(10000, 7), out(10000);
    web_rx_t rx; web_rx_begin(&rx, out.data(), (uint32_t)out.size(), 5);
    uint8_t p[SL_PAYLOAD]; web_chunk_t c;
    web_pack_chunk(p, 6, WF_FIRST, 0, 0, page.data(), 100); web_parse_chunk(p, WEB_DATA_OFF + 100, &c); CHECK(!web_rx_feed(&rx, &c), "id lain diterima");
    web_pack_chunk(p, 5, 0, 0, 100, page.data(), 100); web_parse_chunk(p, WEB_DATA_OFF + 100, &c); CHECK(!web_rx_feed(&rx, &c), "loncat diterima");
    web_pack_chunk(p, 5, WF_FIRST, 0, 0, page.data(), 100); web_parse_chunk(p, WEB_DATA_OFF + 100, &c); CHECK(web_rx_feed(&rx, &c), "urutan benar ditolak");
    CHECK(!web_rx_feed(&rx, &c), "ganda diterima");
    CHECK(rx.got == 100, "got salah %u", rx.got);
    uint8_t small[8]; web_rx_begin(&rx, small, 8, 9);
    web_pack_chunk(p, 9, WF_FIRST, 0, 0, page.data(), 100); web_parse_chunk(p, WEB_DATA_OFF + 100, &c);
    CHECK(web_rx_feed(&rx, &c) && rx.state == WRX_ERR && rx.status == WS_TOOBIG, "melebihi kapasitas tidak jadi galat");
  }
  // Frame INPUT lama (len 22) tidak dianggap potongan
  { uint8_t p[SL_PAYLOAD] = {0}; web_chunk_t c; CHECK(!web_parse_chunk(p, 22, &c), "INPUT lama dianggap potongan"); }
  // URL bolak-balik
  { uint8_t p[SL_PAYLOAD]; web_req_t r; uint16_t l = web_pack_req(p, 3, WOP_GET, 0, "https://example.com/a?b=1");
    CHECK(web_parse_req(p, l, &r) && r.op == WOP_GET && r.urllen == 25 && memcmp(r.url, "https://example.com/a?b=1", 25) == 0, "url salah"); }
  printf(fails ? "\nADA %d KEGAGALAN\n" : "\nLULUS\n", fails);
  return fails ? 1 : 0;
}

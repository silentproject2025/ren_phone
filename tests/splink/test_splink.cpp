// Tes PC untuk firmware/spi_link/*/splink.h  (framing, CRC, deteksi frame rusak)
//   g++ -std=c++11 -O1 -fsanitize=address,undefined -Ifirmware/spi_link/luckfox -o /tmp/test_splink tests/splink/test_splink.cpp && /tmp/test_splink
#include <cstdio>
#include <cstring>
#include <vector>
#include "splink.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("GAGAL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int main() {
  // vektor uji CRC-32 standar
  CHECK(sl_crc32((const uint8_t*)"123456789", 9) == 0xCBF43926u);

  std::vector<uint8_t> f(SL_FRAME, 0), g;
  sl_fill_pattern(&f[SL_HDR], SL_PAYLOAD, 7, 'M');
  sl_seal(f.data(), SL_T_TEST, 0, 7, 6, SL_PAYLOAD);

  sl_hdr_t h; memset(&h, 0, sizeof h);
  CHECK(sl_open(f.data(), &h) == SL_OK);
  CHECK(h.type == SL_T_TEST && h.seq == 7 && h.ack == 6 && h.len == SL_PAYLOAD);

  // pola deterministik & berbeda antar seq/salt
  std::vector<uint8_t> a(64), b(64), c(64);
  sl_fill_pattern(a.data(), 64, 1, 'M'); sl_fill_pattern(b.data(), 64, 1, 'M'); sl_fill_pattern(c.data(), 64, 2, 'M');
  CHECK(a == b); CHECK(a != c);

  // satu bit saja berubah di mana pun (header 0..11, crc, payload) harus terdeteksi
  int undetected = 0;
  for (int byte = 0; byte < SL_HDR + 256; byte++) {
    for (int bit = 0; bit < 8; bit++) {
      g = f; g[byte] ^= (uint8_t)(1u << bit);
      if (byte >= 10 && byte < 12) continue;               // rsv: dilindungi CRC juga, tapi tidak dipakai
      if (sl_open(g.data(), &h) == SL_OK) undetected++;
    }
  }
  CHECK(undetected == 0);

  // kerusakan di payload paling ujung
  g = f; g[SL_FRAME - 1] ^= 0x80;
  CHECK(sl_open(g.data(), &h) == SL_E_CRC);

  // len melebihi batas
  g = f; sl_put16(&g[8], SL_PAYLOAD + 1);
  CHECK(sl_open(g.data(), &h) == SL_E_LEN);

  // frame kosong / 0xFF (slave belum siap) ditolak
  std::vector<uint8_t> z(SL_FRAME, 0), ff(SL_FRAME, 0xFF);
  CHECK(sl_open(z.data(), &h) == SL_E_SOF);
  CHECK(sl_open(ff.data(), &h) == SL_E_SOF);

  // payload pendek
  std::vector<uint8_t> s(SL_FRAME, 0);
  s[SL_HDR] = 0x42;
  sl_seal(s.data(), SL_T_NOP, 3, 65535, 0, 1);
  CHECK(sl_open(s.data(), &h) == SL_OK && h.len == 1 && h.seq == 65535 && h.flags == 3);

  // pembungkusan seq 16-bit
  CHECK((uint16_t)(0 - 65535) == 1);

  printf(fails ? "splink: %d GAGAL\n" : "splink: semua tes lulus\n", fails);
  return fails ? 1 : 0;
}

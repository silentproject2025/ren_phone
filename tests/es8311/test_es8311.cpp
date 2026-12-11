// Tes PC untuk es8311_core.h (urutan register) dan es8311_codec.h (lem Arduino, dgn stub).
// Jalankan: sh tests/es8311/run.sh   (dari akar repo atau dari foldernya)
#include <stdio.h>
#include <string.h>
#include <vector>
#include "Arduino.h"
#include "Wire.h"
StubSerial Serial; int g_gpio[64]; int g_mtxCreated = 0, g_mtxLocked = 0; StubWire Wire;
#include "display_conf.h"
#include "es8311_codec.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("GAGAL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

// ---- bus tiruan utk es8311_core.h murni ----
struct Mock { uint8_t reg[256]; std::vector<std::pair<int,int>> log; int failAfter = -1; int delays = 0; uint32_t delaySum = 0; bool rdFail = false; };
static bool mWr(void* c, uint8_t r, uint8_t v) { Mock* m = (Mock*)c; if (m->failAfter >= 0 && (int)m->log.size() >= m->failAfter) return false; m->reg[r] = v; m->log.push_back({r, v}); return true; }
static bool mRd(void* c, uint8_t r, uint8_t* v) { Mock* m = (Mock*)c; if (m->rdFail) return false; *v = m->reg[r]; return true; }
static void mDl(void* c, uint32_t ms) { Mock* m = (Mock*)c; m->delays++; m->delaySum += ms; }
static Es8311Bus busOf(Mock& m) { Es8311Bus b; b.ctx = &m; b.wr = mWr; b.rd = mRd; b.delayMs = mDl; return b; }

static void testCoreInit() {
  Mock m; memset(m.reg, 0, sizeof(m.reg)); m.reg[0x06] = 0xE3; m.reg[0x02] = 0xFF; m.reg[0x07] = 0xFF;   // nilai awal "kotor"
  Es8311Cfg c = es8311DefaultCfg(); c.dacVol = 0xBF; c.micGain = 4;
  CHECK(es8311Init(busOf(m), c));
  // reset: 0x1F, jeda >= 20 ms, 0x00, 0x80 -- urutan pertama
  CHECK(m.log.size() > 4);
  CHECK(m.log[0] == std::make_pair(0x00, 0x1F));
  CHECK(m.log[1] == std::make_pair(0x00, 0x00));   // jeda terjadi di antara 0 dan 1
  CHECK(m.log[2] == std::make_pair(0x00, 0x80));
  CHECK(m.delays >= 1 && m.delaySum >= 20);
  // hasil akhir register (MCLK = 256 x fs, slave, I2S 16 bit)
  CHECK(m.reg[0x01] == 0x3F);                      // semua clock, sumber pin MCLK (bit7 = 0)
  CHECK((m.reg[0x02] & 0xF8) == 0x00);             // pre_div 1, pre_multi x1
  CHECK(m.reg[0x03] == 0x10 && m.reg[0x04] == 0x10 && m.reg[0x05] == 0x00);
  CHECK((m.reg[0x06] & 0x3F) == 0x03);             // bclk_div 4 -> 3, bit 5 (invert) = 0
  CHECK((m.reg[0x06] & 0xC0) == 0xC0);             // bit 7:6 dipertahankan
  CHECK((m.reg[0x07] & 0x3F) == 0x00 && m.reg[0x08] == 0xFF);   // pembagi LRCK 256
  CHECK((m.reg[0x00] & 0x40) == 0);                // SLAVE
  CHECK((m.reg[0x00] & 0x80) == 0x80);             // tetap menyala
  CHECK(m.reg[0x09] == 0x0C && m.reg[0x0A] == 0x0C);
  CHECK(m.reg[0x0D] == 0x01 && m.reg[0x0E] == 0x02 && m.reg[0x12] == 0x00 && m.reg[0x13] == 0x10);
  CHECK(m.reg[0x1C] == 0x6A && m.reg[0x37] == 0x08);
  CHECK(m.reg[0x14] == 0x1A);                      // mic analog
  CHECK(m.reg[0x16] == 4 && m.reg[0x17] == 0xC8 && m.reg[0x32] == 0xBF);
  CHECK((m.reg[0x31] & 0x60) == 0x60);             // DAC terbisu setelah init
}
static void testCoreMisc() {
  Mock m; memset(m.reg, 0, sizeof(m.reg));
  CHECK(es8311Mute(busOf(m), true) && (m.reg[0x31] & 0x60) == 0x60);
  m.reg[0x31] |= 0x01;                              // bit lain tidak boleh ikut berubah
  CHECK(es8311Mute(busOf(m), false) && m.reg[0x31] == 0x01);
  CHECK(es8311SetMicGain(busOf(m), 9) && m.reg[0x16] == 7);   // dijepit
  Es8311Cfg c = es8311DefaultCfg(); c.micDigital = true; c.micGain = 200;
  CHECK(es8311Init(busOf(m), c) && m.reg[0x14] == 0x5A && m.reg[0x16] == 7);
  // kegagalan tulis di mana pun -> false (tidak menggantung / tidak lanjut)
  Mock ok; memset(ok.reg, 0, sizeof(ok.reg)); CHECK(es8311Init(busOf(ok), es8311DefaultCfg()));
  const int N = (int)ok.log.size();                 // jumlah tulisan pada init sukses
  CHECK(N >= 25 && N <= 40);
  for (int k = 0; k < N + 3; k++) { Mock f; memset(f.reg, 0, sizeof(f.reg)); f.failAfter = k; bool r = es8311Init(busOf(f), es8311DefaultCfg()); CHECK(r == (k >= N)); }
  // baca gagal (bus sibuk) tidak membatalkan init: nilai awal 0 dipakai
  Mock g; memset(g.reg, 0, sizeof(g.reg)); g.rdFail = true; CHECK(es8311Init(busOf(g), es8311DefaultCfg()) && g.reg[0x08] == 0xFF);
  uint8_t a = 0, b2 = 0, v = 0; Mock id; memset(id.reg, 0, sizeof(id.reg)); id.reg[0xFD] = 0x83; id.reg[0xFE] = 0x11; id.reg[0xFF] = 0x01;
  CHECK(es8311ReadId(busOf(id), &a, &b2, &v) && a == 0x83 && b2 == 0x11 && v == 0x01);
  id.rdFail = true; CHECK(!es8311ReadId(busOf(id), &a, &b2, &v));
}
#if RP_CODEC_ES8311
static void testGlue() {
  memset(Wire.regs, 0, sizeof(Wire.regs)); Wire.regs[0xFD] = 0x83; Wire.regs[0xFE] = 0x11; Wire.writesDone = 0;
  g_gpio[RP_PIN_PA_EN] = -1;
  rpI2cInit(); rpI2cInit();
  CHECK(g_mtxCreated == 1);                                        // idempoten
  CHECK(rpCodecClockUp());
  CHECK(rpCodecIsUp());
  CHECK(Wire.regs[0x01] == 0x3F && Wire.regs[0x08] == 0xFF && (Wire.regs[0x31] & 0x60) == 0x60);
  CHECK(g_gpio[RP_PIN_PA_EN] == (RP_PA_ACTIVE_LEVEL ? LOW : HIGH));   // amplifier mati setelah init
  rpCodecPa(true);
  CHECK((Wire.regs[0x31] & 0x60) == 0);                            // DAC dibuka
  CHECK(g_gpio[RP_PIN_PA_EN] == (RP_PA_ACTIVE_LEVEL ? HIGH : LOW));
  int w = Wire.writesDone; rpCodecPa(true); CHECK(Wire.writesDone == w);   // pemanggilan ulang tidak menulis lagi
  rpCodecPa(false);
  CHECK((Wire.regs[0x31] & 0x60) == 0x60 && g_gpio[RP_PIN_PA_EN] == (RP_PA_ACTIVE_LEVEL ? LOW : HIGH));
  rpCodecPa(true); rpCodecClockDown();
  CHECK(!rpCodecIsUp() && g_gpio[RP_PIN_PA_EN] == (RP_PA_ACTIVE_LEVEL ? LOW : HIGH));
  // mutex: sentuh (Take(0)) harus gagal saat codec memegang bus, dan berhasil lagi setelah dilepas
  CHECK(rpI2cTake(0)); CHECK(!rpI2cTake(0)); rpI2cGive(); CHECK(rpI2cTake(0)); rpI2cGive();
  CHECK(g_mtxLocked == 0);
  // codec tidak menjawab -> init gagal, rpCodecIsUp() false, tapi pemanggil tidak crash
  Wire.failWrites = true; CHECK(!rpCodecClockUp() && !rpCodecIsUp()); rpCodecPa(true); rpCodecPa(false); Wire.failWrites = false;
  CHECK(g_mtxLocked == 0);
}
#endif
int main() {
#if !RP_CODEC_ES8311
  printf("profil tanpa codec: semua fungsi harus kosong\n");
  rpI2cInit(); CHECK(rpI2cTake(0)); rpI2cGive(); CHECK(rpCodecClockUp()); rpCodecPa(true); rpCodecClockDown(); CHECK(!rpCodecIsUp());
  CHECK(RP_I2S_MCLK == -1);
  testCoreInit(); testCoreMisc();   // inti murni tidak bergantung pada board
#else
  printf("profil ES3C35P: MCLK GPIO%d, PA GPIO%d, alamat 0x%02X\n", (int)RP_I2S_MCLK, (int)RP_PIN_PA_EN, (unsigned)RP_CODEC_ADDR);
  CHECK(RP_I2S_MCLK == 17 && RP_PIN_PA_EN == 1 && RP_CODEC_ADDR == 0x18);
  testCoreInit(); testCoreMisc(); testGlue();
#endif
  printf(fails ? "%d GAGAL\n" : "SEMUA LULUS\n", fails);
  return fails ? 1 : 0;
}

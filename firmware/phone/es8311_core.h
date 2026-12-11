#pragma once
// =====================================================================
// es8311_core.h -- ES3C35P_AUDIO_V1: urutan register codec audio ES8311 (logika murni, TANPA Arduino/FreeRTOS).
//
// Dipisah dari es8311_codec.h supaya bisa diuji di PC (tests/es8311). Bus I2C, jeda, dan log disuntik lewat
// struct Es8311Bus.
//
// Mode yang dipakai proyek ini: ES8311 = SLAVE, format I2S, kata 16 bit, MCLK dari pin MCLK = 256 x fs
// (ESP_I2S memakai mclk_multiple 256 secara bawaan). Pada rasio 256 x fs SEMUA register pembagi clock bernilai
// sama untuk setiap sample rate 8..64 kHz (diperiksa terhadap tabel koefisien driver Espressif es8311.c,
// 10 baris dgn MCLK = 256 x fs, semuanya identik), jadi konfigurasi clock tidak bergantung pada sample rate.
//
// Urutan register mengikuti driver referensi Espressif (esp-bsp components/es8311, Apache-2.0): reset ->
// clock -> format -> power analog -> bypass equalizer -> mic. Tertulis ulang di sini tanpa menyalin kodenya.
//
// BELUM diuji di perangkat. Semua nilai bisa ditimpa lewat Es8311Cfg.
// =====================================================================
#include <stdint.h>

struct Es8311Bus {
  void* ctx;
  bool (*wr)(void* ctx, uint8_t reg, uint8_t val);          // tulis 1 register
  bool (*rd)(void* ctx, uint8_t reg, uint8_t* val);         // baca 1 register
  void (*delayMs)(void* ctx, uint32_t ms);
};

struct Es8311Cfg {
  uint8_t dacVol;      // reg 0x32 (0xBF = 0 dB)
  uint8_t micGain;     // reg 0x16, 0..7 (0..42 dB, langkah 6 dB)
  uint8_t adcVol;      // reg 0x17 (0xC8 = nilai referensi Espressif)
  bool    micDigital;  // true = mic PDM digital (board ini: analog)
};

// register (nama mengikuti datasheet ES8311)
enum {
  ES8311_R_RESET   = 0x00, ES8311_R_CLK1  = 0x01, ES8311_R_CLK2 = 0x02, ES8311_R_CLK3 = 0x03,
  ES8311_R_CLK4    = 0x04, ES8311_R_CLK5  = 0x05, ES8311_R_CLK6 = 0x06, ES8311_R_CLK7 = 0x07,
  ES8311_R_CLK8    = 0x08, ES8311_R_SDPIN = 0x09, ES8311_R_SDPOUT = 0x0A,
  ES8311_R_SYS0D   = 0x0D, ES8311_R_SYS0E = 0x0E, ES8311_R_SYS12 = 0x12, ES8311_R_SYS13 = 0x13,
  ES8311_R_SYS14   = 0x14, ES8311_R_ADC16 = 0x16, ES8311_R_ADC17 = 0x17, ES8311_R_ADC1C = 0x1C,
  ES8311_R_DAC31   = 0x31, ES8311_R_DAC32 = 0x32, ES8311_R_DAC37 = 0x37,
  ES8311_R_CHIPID1 = 0xFD, ES8311_R_CHIPID2 = 0xFE, ES8311_R_CHIPVER = 0xFF
};

static inline Es8311Cfg es8311DefaultCfg() {
  Es8311Cfg c; c.dacVol = 0xBF; c.micGain = 4; c.adcVol = 0xC8; c.micDigital = false; return c;
}

// baca ID chip (0xFD,0xFE,0xFF). Mengembalikan true bila bus menjawab; id1/id2/ver diisi.
static inline bool es8311ReadId(const Es8311Bus& b, uint8_t* id1, uint8_t* id2, uint8_t* ver) {
  uint8_t a = 0, c = 0, v = 0;
  if (!b.rd(b.ctx, ES8311_R_CHIPID1, &a)) return false;
  if (!b.rd(b.ctx, ES8311_R_CHIPID2, &c)) return false;
  if (!b.rd(b.ctx, ES8311_R_CHIPVER, &v)) return false;
  if (id1) { *id1 = a; }
  if (id2) { *id2 = c; }
  if (ver) { *ver = v; }
  return true;
}

// DAC: bisukan / aktifkan (reg 0x31 bit 6 dan 5)
static inline bool es8311Mute(const Es8311Bus& b, bool mute) {
  uint8_t v = 0;
  if (!b.rd(b.ctx, ES8311_R_DAC31, &v)) v = 0;
  if (mute) v |= 0x60; else v &= (uint8_t)~0x60;
  return b.wr(b.ctx, ES8311_R_DAC31, v);
}

static inline bool es8311SetDacVol(const Es8311Bus& b, uint8_t reg32) { return b.wr(b.ctx, ES8311_R_DAC32, reg32); }
static inline bool es8311SetMicGain(const Es8311Bus& b, uint8_t g)    { return b.wr(b.ctx, ES8311_R_ADC16, (uint8_t)(g > 7 ? 7 : g)); }

// Inisialisasi penuh. Dipanggil SETELAH MCLK berjalan (I2S sudah di-begin). DAC dibiarkan TERBISU; panggil
// es8311Mute(false) setelah amplifier siap. Mengembalikan false pada kegagalan tulis I2C pertama.
static inline bool es8311Init(const Es8311Bus& b, const Es8311Cfg& c) {
#define ES_W(r, v) do { if (!b.wr(b.ctx, (r), (uint8_t)(v))) return false; } while (0)
  uint8_t v;
  // reset -> nyalakan
  ES_W(ES8311_R_RESET, 0x1F);
  b.delayMs(b.ctx, 20);
  ES_W(ES8311_R_RESET, 0x00);
  ES_W(ES8311_R_RESET, 0x80);
  // clock: semua clock aktif, sumber = pin MCLK (bit7 = 0)
  ES_W(ES8311_R_CLK1, 0x3F);
  // pembagi untuk MCLK = 256 x fs (sama utk semua sample rate, lihat catatan di atas)
  if (!b.rd(b.ctx, ES8311_R_CLK2, &v)) v = 0;    // pre_div = 1, pre_multi = x1 -> bit 7:3 = 0 (bit 2:0 dipertahankan)
  v &= 0x07;
  ES_W(ES8311_R_CLK2, v);
  ES_W(ES8311_R_CLK3, 0x10);                     // fs_mode single speed | adc_osr 0x10
  ES_W(ES8311_R_CLK4, 0x10);                     // dac_osr 0x10
  ES_W(ES8311_R_CLK5, 0x00);                     // adc_div = 1, dac_div = 1
  if (!b.rd(b.ctx, ES8311_R_CLK6, &v)) v = 0;
  v &= 0xC0; v |= 0x03;                          // bclk_div 4 -> 3 ; bit 5 (invert SCLK) = 0
  ES_W(ES8311_R_CLK6, v);
  if (!b.rd(b.ctx, ES8311_R_CLK7, &v)) v = 0;
  v &= 0xC0;                                     // lrck_h = 0
  ES_W(ES8311_R_CLK7, v);
  ES_W(ES8311_R_CLK8, 0xFF);                     // lrck_l = 0xFF -> pembagi LRCK 256
  // format serial: mode SLAVE (reg00 bit6 = 0), I2S, kata 16 bit di kedua arah
  if (!b.rd(b.ctx, ES8311_R_RESET, &v)) v = 0x80;
  v &= 0xBF;
  ES_W(ES8311_R_RESET, v);
  ES_W(ES8311_R_SDPIN, 0x0C);
  ES_W(ES8311_R_SDPOUT, 0x0C);
  // power analog, ADC + DAC
  ES_W(ES8311_R_SYS0D, 0x01);
  ES_W(ES8311_R_SYS0E, 0x02);
  ES_W(ES8311_R_SYS12, 0x00);
  ES_W(ES8311_R_SYS13, 0x10);
  ES_W(ES8311_R_ADC1C, 0x6A);                    // bypass EQ ADC, buang DC
  ES_W(ES8311_R_DAC37, 0x08);                    // bypass EQ DAC
  // mikrofon
  ES_W(ES8311_R_SYS14, 0x1A | (c.micDigital ? 0x40 : 0x00));   // mic analog + PGA maks (+30 dB)
  ES_W(ES8311_R_ADC17, c.adcVol);
  ES_W(ES8311_R_ADC16, c.micGain > 7 ? 7 : c.micGain);
  // DAC: volume + terbisu sampai amplifier siap
  ES_W(ES8311_R_DAC32, c.dacVol);
  if (!es8311Mute(b, true)) return false;
#undef ES_W
  return true;
}

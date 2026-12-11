#pragma once
// =====================================================================
// es8311_codec.h -- ES3C35P_AUDIO_V1: lem Arduino untuk codec audio ES8311 (board ES3C35P).
//
//  - rpI2cTake()/rpI2cGive(): kunci bus I2C `Wire` yang DIBAGI sentuh (ST77922 @0x55) dan codec (@0x18).
//    Tanpa ini, tulis register codec dari task musik/mic bisa menyela transaksi baca sentuh di loop().
//  - rpCodecClockUp(): dipanggil SETELAH I2S dibuka (MCLK sudah berjalan) -> init penuh ES8311, DAC terbisu.
//  - rpCodecPa(true/false): buka bisu DAC + nyalakan amplifier speaker (GPIO RP_PIN_PA_EN) / matikan keduanya.
//  - rpCodecClockDown(): dipanggil SEBELUM I2S ditutup (MCLK akan berhenti).
//
// Di board lain (RP_CODEC_ES8311 = 0) semua fungsi ini kosong, jadi tempat pemanggilnya tidak perlu #if.
// Logika urutan register ada di es8311_core.h (diuji di PC: tests/es8311). Header ini dimuat dari blok yang
// di-hoist CI ke rp_types.h: JANGAN taruh tipe/prototipe yg bergantung pada kode .ino di sini.
// BELUM diuji di perangkat.
// =====================================================================
#include <Arduino.h>
#include <Wire.h>
#ifdef ESP_PLATFORM
#include <freertos/semphr.h>   // xSemaphoreCreateMutex (tidak selalu ikut dari Arduino.h)
#endif
#include "display_conf.h"
#include "es8311_core.h"

#if RP_CODEC_ES8311

static SemaphoreHandle_t rpI2cMuxH = nullptr;
static bool              rpCodecUp = false;
static bool              rpCodecPaOn = false;

static inline void rpI2cInit() {                      // aman dipanggil berulang; panggil sekali saat boot (touchBegin)
  if (!rpI2cMuxH) rpI2cMuxH = xSemaphoreCreateMutex();
}
static inline bool rpI2cTake(uint32_t ms) {           // ms = 0: jangan menunggu (poll sentuh lebih baik dilewati)
  if (!rpI2cMuxH) return true;
  return xSemaphoreTake(rpI2cMuxH, pdMS_TO_TICKS(ms)) == pdTRUE;
}
static inline void rpI2cGive() {
  if (rpI2cMuxH) xSemaphoreGive(rpI2cMuxH);
}

static bool rpEsWr(void*, uint8_t reg, uint8_t val) {
  if (!rpI2cTake(50)) return false;
  Wire.beginTransmission((uint8_t)RP_CODEC_ADDR);
  Wire.write(reg); Wire.write(val);
  bool ok = (Wire.endTransmission() == 0);
  rpI2cGive();
  return ok;
}
static bool rpEsRd(void*, uint8_t reg, uint8_t* val) {
  if (!rpI2cTake(50)) return false;
  Wire.beginTransmission((uint8_t)RP_CODEC_ADDR);
  Wire.write(reg);
  bool ok = (Wire.endTransmission(false) == 0) && (Wire.requestFrom((int)RP_CODEC_ADDR, 1) == 1);
  if (ok) *val = (uint8_t)Wire.read();
  else    { while (Wire.available()) Wire.read(); }
  rpI2cGive();
  return ok;
}
static void rpEsDelay(void*, uint32_t ms) { delay(ms); }

static inline Es8311Bus rpCodecBus() {
  Es8311Bus b; b.ctx = nullptr; b.wr = rpEsWr; b.rd = rpEsRd; b.delayMs = rpEsDelay; return b;
}

static inline void rpCodecPaPin(bool on) {
  if (RP_PIN_PA_EN < 0) return;
  digitalWrite(RP_PIN_PA_EN, on ? (RP_PA_ACTIVE_LEVEL ? HIGH : LOW) : (RP_PA_ACTIVE_LEVEL ? LOW : HIGH));
}

// Dipanggil setelah I2S dibuka (MCLK berjalan). Mengembalikan true bila codec menjawab dan init berhasil.
static bool rpCodecClockUp() {
  rpI2cInit();
  if (RP_PIN_PA_EN >= 0) { pinMode(RP_PIN_PA_EN, OUTPUT); rpCodecPaPin(false); }
  rpCodecPaOn = false;
  Es8311Bus b = rpCodecBus();
  uint8_t id1 = 0, id2 = 0, ver = 0;
  bool seen = es8311ReadId(b, &id1, &id2, &ver);
  Es8311Cfg c = es8311DefaultCfg();
  c.dacVol = (uint8_t)RP_ES8311_DAC_VOL;
  c.micGain = (uint8_t)RP_ES8311_MIC_GAIN;
  bool ok = es8311Init(b, c);
  rpCodecUp = ok;
  Serial.printf("[codec] ES8311 @0x%02X %s (id %02X %02X ver %02X) init %s, MCLK GPIO%d, PA GPIO%d aktif-%s\n",
                (unsigned)RP_CODEC_ADDR, seen ? "menjawab" : "TIDAK menjawab", id1, id2, ver,
                ok ? "OK" : "GAGAL", (int)RP_PIN_I2S_MCLK, (int)RP_PIN_PA_EN, RP_PA_ACTIVE_LEVEL ? "HIGH" : "LOW");
  return ok;
}

// Buka bisu DAC lalu nyalakan amplifier (urutan ini mencegah letupan); atau kebalikannya.
static void rpCodecPa(bool on) {
  if (on == rpCodecPaOn) return;
  Es8311Bus b = rpCodecBus();
  if (on) {
    if (rpCodecUp) es8311Mute(b, false);
    delay(5);
    rpCodecPaPin(true);
  } else {
    rpCodecPaPin(false);
    if (rpCodecUp) es8311Mute(b, true);
  }
  rpCodecPaOn = on;
}

// Dipanggil sebelum I2S ditutup.
static void rpCodecClockDown() {
  rpCodecPa(false);
  rpCodecUp = false;
}

static inline bool rpCodecIsUp() { return rpCodecUp; }

#else  // board tanpa codec: semua kosong (perilaku lama tidak berubah)

static inline void rpI2cInit() {}
static inline bool rpI2cTake(uint32_t) { return true; }
static inline void rpI2cGive() {}
static inline bool rpCodecClockUp() { return true; }
static inline void rpCodecPa(bool) {}
static inline void rpCodecClockDown() {}
static inline bool rpCodecIsUp() { return false; }

#endif

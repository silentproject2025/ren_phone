#pragma once
// =====================================================================
//  musspk.h -- pemutar MP3/WAV LOKAL: SD -> decoder Helix -> I2S -> MAX98357A
//
//  Dipakai app Musik (musicbt_renphone.ino) saat output = "SPK". Jalur
//  Bluetooth lewat ESP32-CAM TIDAK berubah; ini hanya jalur tambahan.
//
//  HEMAT RAM INTERNAL:
//   - Task punya stack di PSRAM; buffer baca SD & buffer PCM di PSRAM.
//   - Decoder Helix (state ~20+ KB, biasanya malloc kecil -> RAM internal)
//     dialokasikan sementara dgn heap_caps_malloc_extmem_enable() supaya
//     masuk PSRAM (matikan lewat -DMUS_SPK_DEC_PSRAM=0 kalau tidak mau).
//   - Decoder + I2S dibuat HANYA saat lagu main dan dibuang saat berhenti,
//     jadi saat idle tidak menahan RAM sama sekali.
//
//  Library: arduino-libhelix (pschatzmann) -- decoder yg sama dgn yg
//  dipakai firmware CAM. BELUM PERNAH di-compile/dites di board.
//
//  JANGAN pakai tipe buatan sendiri di signature fungsi (prototipe otomatis
//  arduino-cli disisipkan sebelum tipe dikenal) -- cuma tipe dasar di sini.
// =====================================================================
#include <Arduino.h>
#include <FS.h>
#include <SD_MMC.h>
#include <ESP_I2S.h>
#include <esp_heap_caps.h>
#include "musfs.h"      // SPK_FFAT_V1: worker FFat + musRamLog
#include "musEq.h"      // MUS_EQ_V1: equalizer 7 band
#include "MP3DecoderHelix.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>   // JAM_STREAM_V1: sumber lagu dari jaringan (Jamendo)
using namespace libhelix;

// MUS_SPECTRUM_V1: analisis spektrum PCM yg diputar ke speaker (dibaca visualizer app Musik)
#include <stdint.h>
#include <math.h>
#define SPEC_NB 32
#define SPEC_N  512
struct AudioSpec {
  int16_t  ring[SPEC_N];          // sampel mono terakhir (melingkar); ditulis dari callback audio
  volatile uint32_t wp;
  float    coef[SPEC_NB];
  float    win[SPEC_N];
  uint32_t sr;
  bool     ready;
  static float bandFreq(int i) {  // pusat pita, log 70 Hz .. 12 kHz
    return 70.f * powf(12000.f / 70.f, (float)i / (float)(SPEC_NB - 1));
  }
  void setRate(uint32_t rate) {
    if (rate < 8000) rate = 44100;
    if (ready && rate == sr) return;
    sr = rate;
    for (int i = 0; i < SPEC_NB; i++) {
      float f = bandFreq(i); if (f > 0.45f * (float)sr) f = 0.45f * (float)sr;
      coef[i] = 2.f * cosf(6.2831853f * f / (float)sr);
    }
    if (!ready) for (int n = 0; n < SPEC_N; n++) win[n] = 0.5f - 0.5f * cosf(6.2831853f * (float)n / (float)(SPEC_N - 1));
    ready = true;
  }
  void clear() { for (int i = 0; i < SPEC_N; i++) ring[i] = 0; wp = 0; }
  // dipanggil dari callback audio: ch = 1 (mono) atau 2 (L,R berselang-seling)
  inline void push(const int16_t* pcm, int frames, int ch) {
    uint32_t w = wp;
    if (ch >= 2) for (int i = 0; i < frames; i++) ring[w++ & (SPEC_N - 1)] = (int16_t)(((int)pcm[2 * i] + (int)pcm[2 * i + 1]) >> 1);
    else         for (int i = 0; i < frames; i++) ring[w++ & (SPEC_N - 1)] = pcm[i];
    wp = w;
  }
  // hasil: 32 byte, 0..255 (skala dB: -62..-6 dBFS + kemiringan +12 dB ke arah treble)
  void compute(uint8_t* out) {
    if (!ready) setRate(44100);
    float x[SPEC_N];
    uint32_t w = wp;
    for (int n = 0; n < SPEC_N; n++) x[n] = (float)ring[(w + n) & (SPEC_N - 1)] * (1.f / 32768.f) * win[n];
    for (int b = 0; b < SPEC_NB; b++) {
      float c = coef[b], s1 = 0.f, s2 = 0.f;
      for (int n = 0; n < SPEC_N; n++) { float s0 = x[n] + c * s1 - s2; s2 = s1; s1 = s0; }
      float p = s1 * s1 + s2 * s2 - c * s1 * s2; if (p < 1e-12f) p = 1e-12f;
      float amp = sqrtf(p) * (4.f / (float)SPEC_N);          // 1.0 = sinus skala penuh
      float db = 20.f * log10f(amp) + 12.f * (float)b / (float)(SPEC_NB - 1);
      float v = (db + 62.f) * (1.f / 56.f);
      if (v < 0.f) v = 0.f; if (v > 1.f) v = 1.f;
      out[b] = (uint8_t)(v * 255.f + 0.5f);
    }
  }
};
static AudioSpec spkSpec EXT_RAM_BSS_ATTR;

#ifndef MUS_SPK_DEC_PSRAM
#define MUS_SPK_DEC_PSRAM 1
#endif
// Ambang bawaan Arduino-ESP32 (CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL). Dipulihkan setelah decoder dibuat.
// MUSIK_HEAP_FIX_V1: pulihkan ke nilai SDK yg sebenarnya (preset hemat RAM = 2048), bukan 16384 tetap.
#ifndef MUS_SPK_HEAP_THRESHOLD
 #ifdef CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL
  #define MUS_SPK_HEAP_THRESHOLD CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL
 #else
  #define MUS_SPK_HEAP_THRESHOLD 512
 #endif
#endif
#define SPK_IN_CHUNK    2048          // byte file dibaca per putaran
#define SPK_OUT_FRAMES  1152          // frame stereo maks per tulisan I2S (1 frame MP3)

static I2SClass          spkI2S;
static bool              spkI2SOpen   = false;
static uint32_t          spkI2SRate   = 0;

// ---- perintah dari musTask -> spkTask (task = satu-satunya pemilik File/decoder/I2S) ----
static volatile uint32_t spkCmdSeq    = 0;
static char              spkCmdPath[128] EXT_RAM_BSS_ATTR;
static volatile bool     spkCmdWav    = false;
static volatile uint32_t spkCmdOff    = 0;
static volatile bool     spkCmdFfat   = false;   // SPK_FFAT_V1: sesi ini membaca dari FFat
static char              spkCmdUrl[256] EXT_RAM_BSS_ATTR;         // JAM_STREAM_V1: URL MP3 (http/https)
static volatile bool     spkCmdRing   = false;   // VID_AUDIO_V1: sumber = ring di RAM (audio video)
static int (*spkRingRead)(uint8_t*, size_t) = nullptr;   // >0 byte, 0 = kosong sementara
static volatile bool     spkCmdNet    = false;   // JAM_STREAM_V1: sesi ini membaca dari jaringan

// ---- status ----
static volatile bool     spkPausedF   = false;
static volatile bool     spkEndedF    = false;
static volatile bool     spkFailF     = false;
static volatile uint32_t spkFrames    = 0;      // frame yg sudah ditulis ke I2S (untuk waktu putar)
static volatile uint32_t spkRate      = 0;
static volatile int      spkGainQ     = 160;    // 0..256 (256 = tanpa pelemahan)
static volatile uint32_t spkSeenSeq   = 0;      // perintah terakhir yg sudah diproses spkTask
static volatile bool     spkIdleF     = true;   // true = spkTask tidak sedang memutar & I2S sudah ditutup
static volatile bool     spkLive      = false;  // true = telepon memakai I2S (mode "live"); musik tidak boleh jalan
static volatile bool     spkPreemptF  = false;  // musik dihentikan krn telepon
// ES3C35P_AUDIO_V1 (board dgn codec ES8311: mic & speaker berbagi BCLK/WS -> hanya satu objek I2S boleh memegang pin):
static volatile bool     spkLiveCall  = false;  // mode live dibuka TELEPON (boleh menumpang di micI2S); TTS Suara AI = false
static volatile bool     spkDuplex    = false;  // speaker live menulis ke micI2S (duplex 16 kHz / slot 32 bit), bukan ke spkI2S
static bool              spkLiveParked = false; // speaker live ditutup sementara sambil menunggu micI2S dibuka
static volatile bool     spkMicClaim  = false;  // mic sedang mengklaim I2S (antara pengusiran musik dan micI2S.begin)

static TaskHandle_t      spkTaskH     = nullptr;
static StackType_t*      spkStack     = nullptr;
static StaticTask_t*      spkTCB = nullptr;
static int16_t*          spkOut       = nullptr;   // PSRAM: SPK_OUT_FRAMES * 2 sampel
static MP3DecoderHelix*  spkDec       = nullptr;

// ---------------------------------------------------------------------
static MusEqDsp spkEq;   // MUS_EQ_V1 (dipakai spkTask saja)
static bool spkEnsureBuf() {
  if (!spkOut) spkOut = (int16_t*)heap_caps_malloc(SPK_OUT_FRAMES * 4, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return spkOut != nullptr;
}
static bool spkOpenI2S(uint32_t rate) {
  if (spkI2SOpen && spkI2SRate == rate) return true;
  if (spkI2SOpen) { rpCodecClockDown(); spkI2S.end(); spkI2SOpen = false; }
#if RP_CODEC_ES8311
  // ES3C35P_AUDIO_V1: BCLK/WS dipakai bersama mic. Membuka objek I2S kedua di pin itu akan mematikan micI2S, jadi tolak.
  if (micI2SReady && !spkMicClaim) wakeYieldMic(1500);   // wake word melepas mic dulu
  if (micI2SReady || spkMicClaim) { Serial.println("[audio] speaker ditolak: mic memegang clock I2S"); return false; }
#endif
  spkI2S.setPins(AUDIO_I2S_BCLK, AUDIO_I2S_LRC, AUDIO_I2S_DOUT, -1, RP_I2S_MCLK);
  static uint32_t i2sFailMs = 0;                   // I2S_GUARD_V1
  if (i2sFailMs && millis() - i2sFailMs < 3000) return false;
  if (!spkI2S.begin(I2S_MODE_STD, rate, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)) {
    spkI2S.end();                                  // coba lepas channel yang setengah terbuka
    i2sFailMs = millis(); spkFailF = true;
    Serial.printf("[i2s] speaker gagal dibuka, err=%d heapInt=%u blok=%u\n", (int)spkI2S.lastError(),
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    return false;
  }
  i2sFailMs = 0;
  rpCodecClockUp(); rpCodecPa(true);               // ES3C35P_AUDIO_V1: init ES8311 + amplifier (kosong di board lain)
  spkI2S.setTimeout(1000);                         // tulisan musik boleh menunggu DMA (jadi pengatur tempo)
  spkI2SOpen = true; spkI2SRate = rate;
  musRamLog("i2s");
  return true;
}
static void spkCloseI2S() {
  if (!spkI2SOpen) return;
  rpCodecClockDown();                              // ES3C35P_AUDIO_V1: amplifier mati sebelum MCLK berhenti
  spkI2S.end(); spkI2SOpen = false; spkI2SRate = 0;
}
// Tulis keheningan: DMA I2S mengulang buffer terakhir kalau kehabisan data -> bisa berdengung saat pause/stop.
static void spkSilence() {
  if (!spkI2SOpen || !spkOut) return;
  memset(spkOut, 0, SPK_OUT_FRAMES * 4);
  for (int i = 0; i < 2; i++) spkI2S.write((uint8_t*)spkOut, SPK_OUT_FRAMES * 4);
}

// PCM (mono/stereo, 16-bit) -> stereo + volume -> I2S. Blocking sampai DMA punya ruang (itu pengatur tempo).
static void spkWritePcm(const int16_t* in, size_t frames, int ch, uint32_t sr) {
  if (!spkEnsureBuf() || !spkOpenI2S(sr)) return;
  spkRate = sr;
  spkSpec.setRate(sr); spkSpec.push(in, (int)frames, ch);   // MUS_SPECTRUM_V1
  const int g = spkGainQ;
  const bool useEq = spkEq.prepare(sr);   // MUS_EQ_V1: false = bypass penuh (jalur lama persis)
  size_t done = 0;
  while (done < frames) {
    size_t n = frames - done; if (n > SPK_OUT_FRAMES) n = SPK_OUT_FRAMES;
    for (size_t i = 0; i < n; i++) {
      int32_t l, r;
      if (ch == 1) { l = r = in[done + i]; }
      else         { l = in[2 * (done + i)]; r = in[2 * (done + i) + 1]; }
      if (useEq) { spkOut[2 * i] = (int16_t)l; spkOut[2 * i + 1] = (int16_t)r; }   // EQ memberi volume sendiri
      else {
        spkOut[2 * i]     = (int16_t)((l * g) >> 8);
        spkOut[2 * i + 1] = (int16_t)((r * g) >> 8);
      }
    }
    if (useEq) spkEq.process(spkOut, n, g);   // MUS_EQ_V1: 7 band + pre-gain + limiter + volume
    spkI2S.write((uint8_t*)spkOut, n * 4);
    done += n;
    spkFrames += (uint32_t)n;
  }
}

// dipanggil Helix tiap satu frame MP3 selesai di-decode. len = jumlah sampel (semua kanal).
static void spkPcmCb(MP3FrameInfo& info, short* pcm, size_t len, void* ref) {
  int ch = info.nChans; if (ch < 1 || ch > 2) ch = 2;
  spkWritePcm((const int16_t*)pcm, len / (size_t)ch, ch, (uint32_t)info.samprate);
}

static bool spkDecCreate() {
  if (spkDec) return true;
#if MUS_SPK_DEC_PSRAM
  heap_caps_malloc_extmem_enable(64);                  // alokasi >= 64 byte -> PSRAM selama decoder dibangun
#endif
  spkDec = new MP3DecoderHelix();
  spkDec->setDataCallback(spkPcmCb);
  spkDec->begin();
#if MUS_SPK_DEC_PSRAM
  heap_caps_malloc_extmem_enable(MUS_SPK_HEAP_THRESHOLD);   // kembalikan perilaku malloc normal
#endif
  musRamLog("decoder");
  return spkDec != nullptr;
}
static void spkDecDestroy() {
  if (!spkDec) return;
  spkDec->end();
  delete spkDec;
  spkDec = nullptr;
}

// ---- SPK_FFAT_V1: akses file lagu. SD langsung; FFat lewat worker ber-stack internal (musfs.h) ----
static File spkF;                                  // file SD (spkTask pemilik tunggal)
struct SpkIo { int op; const char* path; uint8_t* dst; size_t n; uint32_t pos; long ret; };
static void spkIoFn(void* p) {                     // jalan di worker
  SpkIo* o = (SpkIo*)p;
  o->ret = 0;
  switch (o->op) {
    case 0:  mffPlayF = FFat.open(o->path, FILE_READ); o->ret = mffPlayF ? 1 : 0; break;
    case 1:  o->ret = mffPlayF ? (long)mffReadI(mffPlayF, o->dst, o->n) : -1; break;
    case 2:  o->ret = (mffPlayF && mffPlayF.seek(o->pos)) ? 1 : 0; break;
    default: if (mffPlayF) mffPlayF.close(); o->ret = 1; break;
  }
}
static long spkIo(int op, const char* path, uint8_t* dst, size_t n, uint32_t pos) {
  SpkIo o; o.op = op; o.path = path; o.dst = dst; o.n = n; o.pos = pos; o.ret = -1;
  if (!mffRun(spkIoFn, &o)) return -1;
  return o.ret;
}
// ---- JAM_STREAM_V1: sumber jaringan. Hanya spkTask yang menyentuh ini ----
static bool            spkNetOn  = false;          // sesi yg sedang berjalan membaca dari jaringan
static HTTPClient*     spkHttp   = nullptr;
static WiFiClientSecure* spkNetCli = nullptr;
static WiFiClient*     spkNetStr = nullptr;
static int32_t         spkNetLen = -1;             // Content-Length (-1 = tidak diketahui)
static uint32_t        spkNetGot = 0;              // byte yg sudah dibaca
static volatile int    musNetErr = 0;              // STREAM_ERR_V1: kode HTTP (<0 = error koneksi/TLS)
static bool spkNetOpen(const char* url) {
  musNetErr = 0;
  if (WiFi.status() != WL_CONNECTED) return false;
  smEnsureContig(16u * 1024u);                        // RAMGUARD_MUS_V1: lepas cadangan SysMem kalau blok sempit
  spkNetCli = new WiFiClientSecure(); spkNetCli->setInsecure();
  spkHttp   = new HTTPClient();
  spkHttp->setConnectTimeout(10000); spkHttp->setTimeout(8000);
  spkHttp->setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  spkHttp->setReuse(false);                          // server menutup koneksi setelah selesai
  spkNetLen = -1; spkNetGot = 0;
  bool ok = false;
  if (spkHttp->begin(*spkNetCli, url)) { musNetErr = spkHttp->GET(); ok = (musNetErr == 200); }
  Serial.printf("[stream] SPK kode=%d heapInt=%u blok=%u\n", (int)musNetErr,
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  if (ok) { spkNetStr = spkHttp->getStreamPtr(); spkNetLen = spkHttp->getSize(); }   // MP3 dikirim apa adanya (bukan chunked)
  if (!ok || !spkNetStr) {
    spkHttp->end(); delete spkHttp; delete spkNetCli; spkHttp = nullptr; spkNetCli = nullptr; spkNetStr = nullptr;
    return false;
  }
  return true;
}
// >0 = byte terbaca, 0 = stream selesai, <0 = putus/timeout
static int spkNetRead(uint8_t* b, size_t n) {
  if (!spkNetStr) return -1;
  uint32_t t0 = millis();
  for (;;) {
    int av = spkNetStr->available();
    if (spkNetLen > 0 && spkNetGot >= (uint32_t)spkNetLen) return 0;   // semua byte sudah diterima = selesai (walau koneksi masih terbuka)
    if (av > 0) { if ((size_t)av < n) n = (size_t)av; int r = spkNetStr->readBytes(b, n); if (r > 0) spkNetGot += (uint32_t)r; return r; }
    if (!spkNetStr->connected()) return 0;           // server menutup & buffer kosong = selesai
    if (millis() - t0 > 8000) return -1;
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}
static void spkNetClose() {
  if (spkHttp)   { spkHttp->end(); delete spkHttp; spkHttp = nullptr; }
  if (spkNetCli) { spkNetCli->stop(); delete spkNetCli; spkNetCli = nullptr; }
  spkNetStr = nullptr;
}

static bool spkOpenFile(const char* p, bool ffat) {
  if (spkNetOn) return spkNetOpen(p);                // JAM_STREAM_V1
  if (ffat) return spkIo(0, p, nullptr, 0, 0) == 1;
  spkF = SD_MMC.open(p, FILE_READ);
  return (bool)spkF;
}
static int spkReadFile(bool ffat, uint8_t* b, size_t n) {
  if (spkNetOn) return spkNetRead(b, n);             // JAM_STREAM_V1
  if (ffat) return (int)spkIo(1, nullptr, b, n, 0);
  return spkF.read(b, n);
}
static void spkSeekFile(bool ffat, uint32_t pos) {
  if (spkNetOn) return;                              // JAM_STREAM_V1: stream tidak bisa di-seek
  if (ffat) spkIo(2, nullptr, nullptr, 0, pos); else spkF.seek(pos);
}
static void spkCloseFile(bool ffat) {
  if (spkNetOn) { spkNetClose(); return; }           // JAM_STREAM_V1
  if (ffat) spkIo(3, nullptr, nullptr, 0, 0); else if (spkF) spkF.close();
}

static void spkTaskFn(void* arg) {
  uint8_t* buf = (uint8_t*)heap_caps_malloc(SPK_IN_CHUNK, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf || !spkEnsureBuf()) {
    if (buf) free(buf);
    spkFailF = true; spkTaskH = nullptr;
    vTaskDelete(nullptr);
    return;
  }
  uint32_t seen = 0;
  bool fileOpen = false, ffat = false, ringOn = false;
  bool playing = false, wav = false, pausedHandled = false, ramLogged = false;
  uint32_t wavSr = 16000; int wavCh = 1;

  for (;;) {
    if (spkCmdSeq != seen) {                         // perintah baru: bongkar sesi lama, mulai sesi baru
      seen = spkCmdSeq;
      if (fileOpen) { spkCloseFile(ffat); fileOpen = false; }
      spkDecDestroy();
      if (spkI2SOpen && !spkLive) { spkSilence(); spkCloseI2S(); }   // mode live: I2S milik telepon, jangan ditutup di sini
      playing = false; pausedHandled = false; ramLogged = false;
      if (spkCmdPath[0]) musRamLog("pra");
      if (spkCmdPath[0] && !spkLive) {
        spkNetOn = spkCmdNet;                        // JAM_STREAM_V1 (sesi lama sudah ditutup di atas)
        ffat = spkCmdFfat && !spkNetOn;
        ringOn = spkCmdRing;
        bool ok = ringOn ? true : spkOpenFile(spkNetOn ? spkCmdUrl : spkCmdPath, ffat);
        fileOpen = ok && !ringOn;
        wav = spkCmdWav;
        if (ok && wav && !spkNetOn) {                             // memo WAV (selalu dari SD): header 44 byte, PCM 16-bit
          uint8_t h[44];
          ok = (spkF.read(h, 44) == 44) && memcmp(h, "RIFF", 4) == 0 && h[34] == 16;
          wavCh = h[22];
          wavSr = (uint32_t)h[24] | ((uint32_t)h[25] << 8) | ((uint32_t)h[26] << 16) | ((uint32_t)h[27] << 24);
          if (wavCh < 1 || wavCh > 2 || wavSr < 8000 || wavSr > 96000) ok = false;
        } else if (ok) {
          if (spkCmdOff && !spkNetOn) spkSeekFile(ffat, spkCmdOff);   // lewati tag ID3
          ok = spkDecCreate();
        }
        if (ok) playing = true;
        else { if (fileOpen) { spkCloseFile(ffat); fileOpen = false; } spkDecDestroy(); spkFailF = true; }
      }
      spkIdleF = !playing;
      spkSeenSeq = seen;
    }
    if (!playing) { vTaskDelay(pdMS_TO_TICKS(30)); continue; }

    if (spkPausedF) {
      if (!pausedHandled) { spkSilence(); pausedHandled = true; }
      vTaskDelay(pdMS_TO_TICKS(30));
      continue;
    }
    pausedHandled = false;

    if (!ramLogged && spkRate && spkFrames > spkRate * 2u) { ramLogged = true; musRamLog("main-2d"); }

    int n = ringOn ? spkRingRead(buf, SPK_IN_CHUNK) : spkReadFile(ffat, buf, SPK_IN_CHUNK);
    if (ringOn && n == 0) { vTaskDelay(pdMS_TO_TICKS(5)); continue; }
    if (n <= 0) {                                    // file habis (atau FFat macet kalau n < 0)
      spkSilence();
      if (fileOpen) { spkCloseFile(ffat); fileOpen = false; }
      spkDecDestroy();
      spkCloseI2S();
      playing = false;
      spkIdleF = true;
      if (n < 0) spkFailF = true;
      else if (spkCmdSeq == seen) spkEndedF = true;  // jangan tandai "habis" kalau sudah ada perintah baru
      musRamLog("stop");
      continue;
    }
    if (wav) spkWritePcm((const int16_t*)buf, (size_t)n / (2u * (size_t)wavCh), wavCh, wavSr);
    else     spkDec->write(buf, (size_t)n);
    vTaskDelay(1);                                   // kasih IDLE kebagian CPU (anti task-watchdog)
  }
}

// =====================================================================
//  API untuk musTask (tipe dasar saja)
// =====================================================================
static bool spkEnsureTask() {
  if (spkTaskH) return true;
  const uint32_t stackBytes = 16384;                 // JAM_STREAM_V1: handshake TLS butuh stack lebih besar (di PSRAM)
  if (!spkStack)
    spkStack = (StackType_t*)heap_caps_aligned_alloc(16, stackBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (spkStack)
    spkTaskH = rpCreateStaticPinned(spkTaskFn, "spkTask", stackBytes, NULL, 4, spkStack, &spkTCB, 0);
  else
    xTaskCreatePinnedToCore(spkTaskFn, "spkTask", stackBytes, NULL, 4, &spkTaskH, 0);
  return spkTaskH != nullptr;
}
static bool spkPlay(const char* path, bool wav, uint32_t off) {
  if (spkLive) return false;                         // telepon sedang memakai speaker
  if (!spkEnsureTask()) return false;
  strncpy(spkCmdPath, path, sizeof(spkCmdPath) - 1);
  spkCmdPath[sizeof(spkCmdPath) - 1] = 0;
  spkCmdWav = wav; spkCmdOff = off;
  spkCmdFfat = (!wav && musUseFfat);          // memo WAV selalu dari SD; lagu ikut hasil pindai
  spkCmdNet = false; spkCmdRing = false;      // JAM_STREAM_V1
  spkPausedF = false; spkEndedF = false; spkFailF = false;
  spkFrames = 0;
  __sync_synchronize();
  spkCmdSeq++;
  return true;
}
// JAM_STREAM_V1: putar MP3 dari URL (mis. dari jamUrl(i)). Dekode & I2S sama dgn lagu SD.
static bool spkPlayUrl(const char* url) {
  if (spkLive || !url || !url[0]) return false;
  if (!spkEnsureTask()) return false;
  strncpy(spkCmdUrl, url, sizeof(spkCmdUrl) - 1); spkCmdUrl[sizeof(spkCmdUrl) - 1] = 0;
  strcpy(spkCmdPath, "net");                         // hanya penanda "ada perintah"
  spkCmdWav = false; spkCmdOff = 0; spkCmdFfat = false; spkCmdNet = true; spkCmdRing = false;
  spkPausedF = false; spkEndedF = false; spkFailF = false;
  spkFrames = 0;
  __sync_synchronize();
  spkCmdSeq++;
  return true;
}
static bool spkPlayRing() {                           // VID_AUDIO_V1
  if (spkLive || !spkRingRead || !spkEnsureTask()) return false;
  strcpy(spkCmdPath, "ring");
  spkCmdWav = false; spkCmdOff = 0; spkCmdFfat = false; spkCmdNet = false; spkCmdRing = true;
  spkPausedF = false; spkEndedF = false; spkFailF = false;
  spkFrames = 0;
  __sync_synchronize();
  spkCmdSeq++;
  return true;
}
static void spkStopPlay() {
  if (!spkTaskH) return;
  spkCmdPath[0] = 0;
  spkPausedF = false;
  __sync_synchronize();
  spkCmdSeq++;
}
static void spkSetPause(bool p) { spkPausedF = p; }
static void spkSetVolume(int v) {                    // v = 0..127 (skala UI), kurva kuadrat biar terasa linear di telinga
  if (v < 0) v = 0; if (v > 127) v = 127;
  spkGainQ = (v * v * 256) / (127 * 127);
}
static uint32_t spkPlayedMs() {
  uint32_t r = spkRate;
  return r ? (uint32_t)(((uint64_t)spkFrames * 1000ULL) / r) : 0;
}
static bool spkTakePreempt() { if (spkPreemptF) { spkPreemptF = false; return true; } return false; }
static bool spkTakeEnded() { if (spkEndedF) { spkEndedF = false; return true; } return false; }
static bool spkTakeFail()  { if (spkFailF)  { spkFailF  = false; return true; } return false; }

// =====================================================================
//  MODE LIVE (telepon): PCM mono 8 kHz didorong dari callTask -> I2S.
//  Tulisan pakai timeout pendek: kalau DMA penuh, sisa sampel DIBUANG
//  (menjaga latensi) dan callTask tidak pernah tertahan lama.
// =====================================================================
static bool spkLiveBegin(uint32_t sr) {
  if (!spkEnsureBuf()) return false;
  spkLive = true;
  if (spkTaskH) {                                    // hentikan musik yg sedang jalan & tunggu spkTask melepas I2S
    bool wasBusy = !spkIdleF;
    spkStopPlay();
    uint32_t t0 = millis();
    while (!(spkSeenSeq == spkCmdSeq && spkIdleF) && millis() - t0 < 400) vTaskDelay(pdMS_TO_TICKS(5));
    if (!(spkSeenSeq == spkCmdSeq && spkIdleF)) { spkLive = false; return false; }   // spkTask belum melepas I2S: jangan dipaksa
    if (wasBusy) spkPreemptF = true;
  }
#if RP_CODEC_ES8311
  if (spkLiveCall) {                                 // telepon di board ES3C35P
    if (micI2SReady) wakeYieldMic(4000);             // wake word melepas mic dulu
    if (micI2SReady) {                               // micI2S (duplex) sudah terbuka: speaker telepon menumpang di sana
      if (spkI2SOpen) { spkSilence(); spkCloseI2S(); }
      spkDuplex = true; spkRate = sr; rpCodecPa(true);
      return true;
    }
  }
#endif
  if (spkI2SOpen) { spkSilence(); spkCloseI2S(); }
  if (!spkOpenI2S(sr)) { spkLive = false; return false; }
  spkI2S.setTimeout(10);
  spkRate = sr;
  return true;
}
#if RP_CODEC_ES8311
// Duplex: PCM mono 8 kHz -> micI2S yg berjalan 16 kHz, slot stereo 32 bit (data 16 bit di bagian atas; ES8311 membaca
// 16 bit pertama tiap slot). Penggandaan 2x dgn interpolasi linier; tulisan parsial = sisa dibuang.
static void spkLiveWriteDuplex(const int16_t* pcm, int n) {
  if (!micI2SReady || !spkOut || n <= 0) return;
  static int16_t prev = 0;
  const int g = spkGainQ;
  int32_t* o = (int32_t*)spkOut;                     // SPK_OUT_FRAMES*4 byte = 576 frame stereo 32 bit
  while (n > 0) {
    int c = n > 256 ? 256 : n;                       // 256 sampel -> 512 frame (4096 byte) <= buffer
    for (int i = 0; i < c; i++) {
      int16_t v = (int16_t)(((int32_t)pcm[i] * g) >> 8);
      int32_t a = ((int32_t)((prev + v) >> 1)) << 16;
      int32_t b = ((int32_t)v) << 16;
      o[4 * i] = a; o[4 * i + 1] = a; o[4 * i + 2] = b; o[4 * i + 3] = b;
      prev = v;
    }
    micI2S.write((uint8_t*)spkOut, (size_t)c * 16);
    pcm += c; n -= c;
  }
}
#endif
static void spkLiveWrite(const int16_t* pcm, int n) {
#if RP_CODEC_ES8311
  if (spkLive && spkDuplex) { spkLiveWriteDuplex(pcm, n); return; }
#endif
  if (!spkLive || !spkI2SOpen || !spkOut || n <= 0) return;
  const int g = spkGainQ;
  while (n > 0) {
    int c = n > SPK_OUT_FRAMES ? SPK_OUT_FRAMES : n;
    for (int i = 0; i < c; i++) {
      int16_t v = (int16_t)(((int32_t)pcm[i] * g) >> 8);
      spkOut[2 * i] = v; spkOut[2 * i + 1] = v;
    }
    spkI2S.write((uint8_t*)spkOut, (size_t)c * 4);   // tulisan parsial = sisa dibuang (timeout 10 ms)
    pcm += c; n -= c;
  }
}
static void spkLiveEnd() {
  if (!spkLive) return;
#if RP_CODEC_ES8311
  if (spkDuplex) { spkDuplex = false; rpCodecPa(false); }   // micI2S tetap milik pemakai mic
  spkLiveParked = false;
#endif
  if (spkI2SOpen) { spkSilence(); spkCloseI2S(); }
  spkLive = false;
  spkLiveCall = false;
}

// Jembatan untuk call_renphone.ino: file itu digabung SEBELUM musicbt_renphone.ino (urutan abjad), jadi ia
// tidak bisa melihat fungsi static di sini -- ia memakai deklarasi maju fungsi non-static di bawah ini.

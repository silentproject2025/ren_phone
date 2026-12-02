// =====================================================================
//  voiceai_renphone.ino -- app "Suara AI" (SCR_VOICEAI)   // VOICEAI_V1
//
//  Percakapan suara dengan AI lewat API Gemini:
//    mic INMP441 -> rekam (berhenti otomatis saat diam)
//      -> Gemini (audio + riwayat teks) -> balas "TRANSKRIP: ..  JAWAB: .."
//      -> Gemini TTS -> PCM 24 kHz -> speaker MAX98357A
//  Mode "Auto": selesai bicara langsung mendengarkan lagi (ngobrol terus).
//
//  Butuh: WiFi, API key Gemini (Setting), speaker MAX98357A (pin Opsi Developer) ATAU TWS
//  (Musik > Output: BT + TWS tersambung -> suara AI lewat ESP32-CAM ke TWS, seperti memo suara).
//  File ini digabung SESUDAH musicbt_renphone.ino (urutan abjad), jadi fungsi
//  static di musspk.h (spkLiveBegin, spkWritePcm, ...) terlihat di sini.
//  Memakai ulang dari phone.ino: micEnsureI2S/micReleaseI2S, wakeYieldMic,
//  nasaWaitForHeap, geminiApiKey, aiModelId.
//
//  Aturan project: tipe buatan sendiri TIDAK dipakai di signature fungsi
//  (prototipe otomatis arduino-cli) -- buffer body JSON lewat variabel global.
//  BELUM DICOMPILE / DITES DI BOARD.
// =====================================================================
#include <mbedtls/base64.h>
#include "freertos/timers.h"

#define VA_REC_SEC        10            // batas panjang satu rekaman
#define VA_NOSPEECH_MS    6000          // tidak ada suara sama sekali selama ini -> menyerah
#define VA_SILENCE_MS     1400          // diam sepanjang ini setelah bicara -> rekaman selesai
#define VA_HIST_MAX       6             // 3 giliran (user+model) dikirim ulang sebagai konteks
#define VA_CHAT_RESP_MAX  (64 * 1024)
// VA_TTS_DYN_V1: panjang suara menyesuaikan sisa PSRAM (bukan angka tetap).
//   buffer balasan = (PSRAM kosong - VA_TTS_PSRAM_KEEP), dibatasi VA_TTS_RESP_CAP;
//   teks yg boleh diucapkan = buffer / VA_TTS_B64_PER_CHAR (24 kHz 16-bit = 64 KB/s base64, ~13 huruf/detik).
#define VA_TTS_PSRAM_KEEP (1536 * 1024) // PSRAM yang SELALU disisakan utk UI / SD / app lain (jaga-jaga crash)
#define VA_TTS_RESP_MIN   (192 * 1024)  // buffer lebih kecil dari ini = menyerah ("PSRAM kurang")
#define VA_TTS_RESP_CAP   (6 * 1024 * 1024)   // batas atas buffer (~90 detik suara)
#define VA_TTS_B64_PER_CHAR 4800        // byte balasan base64 per huruf yg diucapkan (konservatif)
#define VA_TTS_CHARS_MAX  1500          // batas atas teks apa pun kondisi PSRAM-nya
#define VA_TTS_MIN_CHARS  60
static volatile bool vaTtsCut = false;  // teks terakhir dipotong krn PSRAM / batas panjang

// anggaran buffer balasan TTS (byte) dari PSRAM yang tersisa; 0 = tidak cukup
static size_t vaTtsBudget() {
  size_t big  = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  size_t tot  = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  size_t have = big < tot ? big : tot;
  if (have <= (size_t)VA_TTS_PSRAM_KEEP + VA_TTS_RESP_MIN) return 0;
  size_t b = have - VA_TTS_PSRAM_KEEP;
  return b > (size_t)VA_TTS_RESP_CAP ? (size_t)VA_TTS_RESP_CAP : b;
}
#define VA_TTS_MODEL      "gemini-3.1-flash-tts-preview"
#define VA_TTS_VOICE      "Kore"
#define VA_TTS_RATE       24000

#define VA_SYS_PROMPT \
  "Kamu adalah asisten suara di HP kecil. Dengarkan audio pengguna lalu balas. " \
  "Format jawabanmu WAJIB tepat dua baris:\\nTRANSKRIP: <apa yang pengguna ucapkan, apa adanya>\\n" \
  "JAWAB: <jawaban lisan dalam bahasa yang sama dengan pengguna, santai, MAKSIMAL 2 kalimat pendek, " \
  "tanpa markdown, tanpa emoji, tanpa daftar, tanpa simbol>. " \
  "Kalau audio kosong atau tidak jelas: TRANSKRIP: (tidak jelas) dan JAWAB: minta pengguna mengulang."

enum { VA_IDLE = 0, VA_LISTEN, VA_THINK, VA_SPEAK };

static volatile uint8_t vaState     = VA_IDLE;
static volatile bool    vaStop      = false;   // batalkan seluruh giliran
static volatile bool    vaFinishRec = false;   // ketuk saat mendengarkan = selesai bicara
static bool             vaAuto      = false;   // ngobrol terus
static volatile float   vaLevel     = 0.f;     // 0..1 level mic (animasi)
static volatile bool    vaViaBt     = false;   // giliran terakhir diputar lewat TWS (label UI)

static TaskHandle_t     vaTaskH     = NULL;
static StackType_t*     vaStack     = nullptr;
static StaticTask_t     vaTCB;
static TimerHandle_t    vaTimer     = NULL;

static char   vaUserBuf[256] = "";
static char   vaReplyBuf[512] = "";
static char   vaErrBuf[64]   = "";
static String vaHist[VA_HIST_MAX];
static int    vaHistN = 0;

static uint8_t* vaWav    = nullptr;            // hasil rekam (PSRAM)
static size_t   vaWavLen = 0;

// ---- penyusun body JSON (variabel global, bukan struct) ----
static char*  vaBp = nullptr;
static size_t vaBcap = 0, vaBlen = 0;
static bool   vaBok = true;

static void vaBInit(size_t cap) {
  vaBp = (char*)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  vaBcap = cap; vaBlen = 0; vaBok = (vaBp != nullptr);
  if (vaBp) vaBp[0] = 0;
}
static void vaBCat(const char* s, size_t n) {
  if (!vaBok) return;
  if (vaBlen + n + 1 > vaBcap) { vaBok = false; return; }
  memcpy(vaBp + vaBlen, s, n); vaBlen += n; vaBp[vaBlen] = 0;
}
static void vaBStr(const char* s) { vaBCat(s, strlen(s)); }
static void vaBEsc(const char* s) {                    // isi string JSON (UTF-8 lewat apa adanya)
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') { char t[2] = { '\\', (char)c }; vaBCat(t, 2); }
    else if (c == '\n' || c == '\r' || c == '\t') vaBCat(" ", 1);
    else if (c < 32) { }
    else vaBCat(s, 1);
  }
}
static void vaBFree() {
  if (vaBp) heap_caps_free(vaBp);
  vaBp = nullptr; vaBcap = 0; vaBlen = 0; vaBok = true;
}

static void vaSetErr(const char* m) { strncpy(vaErrBuf, m, sizeof(vaErrBuf) - 1); vaErrBuf[sizeof(vaErrBuf) - 1] = 0; }

static void vaPushHist(const String& u, const String& a) {
  if (vaHistN + 2 > VA_HIST_MAX) {
    for (int i = 0; i + 2 < VA_HIST_MAX; i++) vaHist[i] = vaHist[i + 2];
    vaHistN = VA_HIST_MAX - 2;
  }
  vaHist[vaHistN++] = u;
  vaHist[vaHistN++] = a;
}

// ---- parser string JSON "text" pertama ----
static int vaHex4(const char* p) {
  int v = 0;
  for (int i = 0; i < 4; i++) {
    char c = p[i]; int h;
    if (c >= '0' && c <= '9') h = c - '0';
    else if (c >= 'a' && c <= 'f') h = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') h = c - 'A' + 10;
    else return -1;
    v = (v << 4) | h;
  }
  return v;
}
static void vaUtf8(String& o, uint32_t cp) {
  if (cp < 0x80) o += (char)cp;
  else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 0x3F)); }
  else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
  else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 0x3F)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
}
static bool vaJsonText(const char* r, size_t n, String& out) {
  out = "";
  const char* k = strstr(r, "\"text\"");
  if (!k) return false;
  const char* p = k + 6;
  const char* e = r + n;
  while (p < e && *p != ':') p++;
  if (p >= e) return false;
  p++;
  while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
  if (p >= e || *p != '"') return false;
  p++;
  while (p < e) {
    char c = *p++;
    if (c == '"') break;
    if (c != '\\') { out += c; continue; }
    if (p >= e) break;
    char d = *p++;
    switch (d) {
      case 'n': case 'r': case 't': out += ' '; break;
      case 'u': {
        if (p + 4 > e) break;
        int cp = vaHex4(p);
        if (cp < 0) break;
        p += 4;
        if (cp >= 0xD800 && cp <= 0xDBFF && p + 6 <= e && p[0] == '\\' && p[1] == 'u') {
          int lo = vaHex4(p + 2);
          if (lo >= 0xDC00 && lo <= 0xDFFF) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); p += 6; }
        }
        vaUtf8(out, (uint32_t)cp);
        break;
      }
      default: out += d; break;
    }
  }
  return out.length() > 0;
}

// ---- rekam dari mikrofon: 0 ok | 1 tidak ada suara | 2 error | 3 dibatalkan ----
static uint8_t vaRecord() {
  vaWav = nullptr; vaWavLen = 0;
  wakeYieldMic((uint32_t)VA_REC_SEC * 1000u + 1500u);   // wake word melepas micI2S selama rekaman
  micRecording = true;
  micEnsureI2S();
  size_t maxPcm = (size_t)MIC_SAMPLE_RATE * VA_REC_SEC * 2;
  uint8_t* buf = (uint8_t*)heap_caps_malloc(WAV_HEADER_SIZE + maxPcm, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf) { micRecording = false; micReleaseI2S(); vaSetErr("RAM tidak cukup untuk merekam"); return 2; }
  size_t pcmLen = 0;
  int32_t raw[512];                                     // stereo: L,R berselang-seling
  bool heard = false;
  uint32_t t0 = millis(), lastLoud = t0;
  while (!vaStop && !vaFinishRec && pcmLen < maxPcm) {
    size_t got = micI2S.readBytes((char*)raw, sizeof(raw));
    int frames = (int)(got / (2 * sizeof(int32_t)));
    int16_t peak = 0;
    for (int i = 0; i < frames && pcmLen < maxPcm; i++) {
      int16_t s16 = (int16_t)(raw[i * 2] >> MIC_SAMPLE_SHIFT);
      int16_t a = s16 < 0 ? (int16_t)(-s16) : s16;
      if (a > peak) peak = a;
      buf[WAV_HEADER_SIZE + pcmLen] = (uint8_t)(s16 & 0xFF); pcmLen++;
      buf[WAV_HEADER_SIZE + pcmLen] = (uint8_t)((s16 >> 8) & 0xFF); pcmLen++;
    }
    float lv = (float)peak / 9000.f; if (lv > 1.f) lv = 1.f;
    vaLevel = lv;
    uint32_t now = millis();
    if (peak >= MIC_SILENCE_THRESHOLD) { heard = true; lastLoud = now; }
    if (heard && (now - lastLoud) > VA_SILENCE_MS) break;
    if (!heard && (now - t0) > VA_NOSPEECH_MS) break;
    yield();
  }
  micReleaseI2S();
  micRecording = false;
  vaLevel = 0.f;
  if (vaStop) { heap_caps_free(buf); return 3; }
  if (!heard || pcmLen < (size_t)(MIC_SAMPLE_RATE / 4 * 2)) { heap_caps_free(buf); return 1; }
  micWriteWavHeader(buf, (uint32_t)pcmLen, MIC_SAMPLE_RATE);
  vaWav = buf; vaWavLen = WAV_HEADER_SIZE + pcmLen;
  return 0;
}

// ---- Gemini: audio + riwayat -> transkrip + jawaban. vaWav dibebaskan di sini. ----
static bool vaAsk(String& transcript, String& reply) {
  transcript = ""; reply = "";
  size_t b64Len = 0;
  mbedtls_base64_encode(NULL, 0, &b64Len, vaWav, vaWavLen);       // hanya menghitung ukuran
  size_t histBytes = 0;
  for (int i = 0; i < vaHistN; i++) histBytes += (size_t)vaHist[i].length() * 2 + 80;
  vaBInit(b64Len + histBytes + 3072);
  if (!vaBok) { heap_caps_free(vaWav); vaWav = nullptr; vaSetErr("RAM tidak cukup (payload)"); return false; }

  vaBStr("{\"system_instruction\":{\"parts\":[{\"text\":\"");
  vaBStr(VA_SYS_PROMPT);
  vaBStr("\"}]},\"contents\":[");
  for (int i = 0; i < vaHistN; i++) {
    vaBStr("{\"role\":\""); vaBStr((i % 2 == 0) ? "user" : "model"); vaBStr("\",\"parts\":[{\"text\":\"");
    vaBEsc(vaHist[i].c_str());
    vaBStr("\"}]},");
  }
  vaBStr("{\"role\":\"user\",\"parts\":[{\"inline_data\":{\"mime_type\":\"audio/wav\",\"data\":\"");
  if (vaBok && vaBlen + b64Len + 1 < vaBcap) {
    size_t w = 0;
    if (mbedtls_base64_encode((unsigned char*)vaBp + vaBlen, b64Len, &w, vaWav, vaWavLen) != 0) vaBok = false;
    else { vaBlen += w; vaBp[vaBlen] = 0; }
  } else vaBok = false;
  heap_caps_free(vaWav); vaWav = nullptr;                          // audio mentah sudah tidak dipakai
  vaBStr("\"}}]}],\"generationConfig\":{\"maxOutputTokens\":800,\"temperature\":0.7}}");
  if (!vaBok) { vaBFree(); vaSetErr("Gagal menyusun payload"); return false; }
  if (vaStop) { vaBFree(); return false; }

  if (WiFi.status() != WL_CONNECTED) { vaBFree(); vaSetErr("WiFi belum terhubung"); return false; }
  char* resp = (char*)heap_caps_malloc(VA_CHAT_RESP_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!resp) { vaBFree(); vaSetErr("RAM tidak cukup (balasan)"); return false; }
  nasaWaitForHeap();                                                // guard RAM internal sebelum TLS
  int code = -1, rl = 0;
  {
    WiFiClientSecure client; client.setInsecure(); client.setTimeout(25000);
    HTTPClient http; http.setTimeout(25000); http.setConnectTimeout(15000);
    String url = String("https://generativelanguage.googleapis.com/v1beta/models/") + aiModelId +
                 ":generateContent?key=" + geminiApiKey;
    if (http.begin(client, url)) {
      http.addHeader("Content-Type", "application/json");
      code = http.POST((uint8_t*)vaBp, vaBlen);
      if (code == HTTP_CODE_OK) {
        JamSink sink(resp, VA_CHAT_RESP_MAX);
        http.writeToStream(&sink);
        rl = (int)sink.len; resp[rl] = 0;
      }
      http.end();
    }
  }
  vaBFree();
  if (code != HTTP_CODE_OK) {
    heap_caps_free(resp);
    char m[40]; snprintf(m, sizeof(m), "Gemini gagal (HTTP %d)", code);
    vaSetErr(m); return false;
  }
  String txt;
  bool got = vaJsonText(resp, (size_t)rl, txt);
  heap_caps_free(resp);
  if (!got) { vaSetErr("Gemini tidak memberi jawaban"); return false; }

  int ti = txt.indexOf("TRANSKRIP:"), ji = txt.indexOf("JAWAB:");
  if (ji >= 0) {
    reply = txt.substring(ji + 6);
    if (ti >= 0 && ti < ji) transcript = txt.substring(ti + 10, ji);
  } else reply = txt;
  transcript.trim(); reply.trim();
  reply.replace("*", ""); reply.replace("#", ""); reply.replace("`", "");   // sisa markdown mengganggu TTS
  if (transcript.length() == 0) transcript = "(suara)";
  if (reply.length() == 0) { vaSetErr("Jawaban kosong"); return false; }
  return true;
}

// ---- Gemini TTS + putar ke speaker ----
static bool vaSpeak(const String& full) {
  String t = full;
  vaTtsCut = false;
  size_t respMax = vaTtsBudget();
  size_t maxChars = respMax / VA_TTS_B64_PER_CHAR;
  if (respMax == 0 || maxChars < VA_TTS_MIN_CHARS) { vaSetErr("PSRAM kurang utk suara"); return false; }
  if (maxChars > VA_TTS_CHARS_MAX) maxChars = VA_TTS_CHARS_MAX;
  {   // ambil secukupnya saja: teks pendek = buffer kecil (hemat PSRAM), tidak pernah melebihi anggaran
    size_t useChars = (size_t)full.length() < maxChars ? (size_t)full.length() : maxChars;
    size_t need = useChars * VA_TTS_B64_PER_CHAR + 64 * 1024;
    if (need < (size_t)VA_TTS_RESP_MIN) need = VA_TTS_RESP_MIN;
    if (need < respMax) respMax = need;
  }
  if ((int)t.length() > (int)maxChars) {
    vaTtsCut = true;
    t = t.substring(0, maxChars);
    int cut = t.lastIndexOf('.');
    int c2 = t.lastIndexOf('!'); if (c2 > cut) cut = c2;
    c2 = t.lastIndexOf('?');     if (c2 > cut) cut = c2;
    if (cut < 40) cut = t.lastIndexOf(' ');
    if (cut > 0) t = t.substring(0, cut + 1);
  }
  vaBInit((size_t)t.length() * 2 + 800);
  if (!vaBok) { vaBFree(); vaSetErr("RAM tidak cukup (TTS)"); return false; }
  vaBStr("{\"contents\":[{\"parts\":[{\"text\":\"Say naturally and warmly: ");
  vaBEsc(t.c_str());
  vaBStr("\"}]}],\"generationConfig\":{\"responseModalities\":[\"AUDIO\"],\"speechConfig\":{\"voiceConfig\":{\"prebuiltVoiceConfig\":{\"voiceName\":\"" VA_TTS_VOICE "\"}}}}}");
  if (!vaBok) { vaBFree(); vaSetErr("Gagal menyusun payload TTS"); return false; }

  char* resp = (char*)heap_caps_malloc(respMax, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!resp) { vaBFree(); vaSetErr("RAM tidak cukup (suara)"); return false; }
  nasaWaitForHeap();
  int code = -1, rl = 0;
  {
    WiFiClientSecure client; client.setInsecure(); client.setTimeout(75000);   // VA_TTS_DYN_V1: teks panjang = generate lebih lama
    HTTPClient http; http.setTimeout(75000); http.setConnectTimeout(15000);
    String url = String("https://generativelanguage.googleapis.com/v1beta/models/") + VA_TTS_MODEL +
                 ":generateContent?key=" + geminiApiKey;
    if (http.begin(client, url)) {
      http.addHeader("Content-Type", "application/json");
      code = http.POST((uint8_t*)vaBp, vaBlen);
      if (code == HTTP_CODE_OK) {
        JamSink sink(resp, respMax);
        http.writeToStream(&sink);
        rl = (int)sink.len; resp[rl] = 0;
      }
      http.end();
    }
  }
  vaBFree();
  if (code != HTTP_CODE_OK) {
    heap_caps_free(resp);
    char m[40]; snprintf(m, sizeof(m), "TTS gagal (HTTP %d)", code);
    vaSetErr(m); return false;
  }
  if (vaStop) { heap_caps_free(resp); return false; }

  // cari string base64 pada kunci "data"; dekode di tempat lalu geser ke awal buffer (alamat int16 harus rata)
  char* k = strstr(resp, "\"data\"");
  char* b64 = nullptr;
  if (k) { b64 = strchr(k + 6, '"'); if (b64) b64++; }
  if (!b64) { heap_caps_free(resp); vaSetErr("TTS tidak memberi audio"); return false; }
  char* b64e = strchr(b64, '"');
  size_t b64n = b64e ? (size_t)(b64e - b64) : strlen(b64);
  b64n &= ~(size_t)3;                                   // balasan terpotong: pakai kelipatan 4 saja
  size_t olen = 0;
  if (b64n < 8 || mbedtls_base64_decode((unsigned char*)b64, b64n, &olen, (const unsigned char*)b64, b64n) != 0 || olen < 480) {
    heap_caps_free(resp); vaSetErr("Audio TTS rusak"); return false;
  }
  memmove(resp + 44, b64, olen);                        // sisakan 44 byte di depan untuk header WAV (alamat PCM tetap rata)
  micWriteWavHeader((uint8_t*)resp, (uint32_t)olen, VA_TTS_RATE);
  const int16_t* pcm = (const int16_t*)(resp + 44);
  size_t frames = olen / 2;

  // Output Bluetooth + TWS tersambung -> kirim WAV ke CAM -> TWS (CAM me-resample ke 44,1 kHz)
  if (aiBtSelected() && aiPlayRamWav((uint8_t*)resp, (uint32_t)(44 + olen))) {
    vaState = VA_SPEAK; vaViaBt = true; needRedraw = true;
    uint32_t t0 = millis();
    uint32_t maxMs = (uint32_t)(olen / 2 * 1000ULL / VA_TTS_RATE) + 12000u;
    while (!memoPlayActive() && !vaStop && millis() - t0 < 4000) vTaskDelay(pdMS_TO_TICKS(40));   // tunggu musTask memulai
    while (memoPlayActive() && !vaStop && millis() - t0 < maxMs) vTaskDelay(pdMS_TO_TICKS(80));
    if (vaStop || memoPlayActive()) memoStopPlay();
    return true;                                        // buffer sudah dimiliki modul musik
  }
  vaViaBt = false;

  if (!spkLiveBegin(VA_TTS_RATE)) { heap_caps_free(resp); vaSetErr("Speaker sedang dipakai / tidak ada"); return false; }
  spkI2S.setTimeout(1000);                              // spkLiveBegin memakai timeout 10 ms (membuang sampel); di sini harus menunggu DMA
  vaState = VA_SPEAK; needRedraw = true;
  for (size_t off = 0; off < frames && !vaStop; off += 2400) {
    size_t n = frames - off; if (n > 2400) n = 2400;
    spkWritePcm(pcm + off, n, 1, VA_TTS_RATE);
  }
  spkLiveEnd();
  heap_caps_free(resp);
  return true;
}

// ---- satu sesi percakapan (task) ----
static void vaTaskFn(void*) {
  int empty = 0;
  for (;;) {
    if (vaStop) break;
    vaFinishRec = false; vaErrBuf[0] = 0;
    vaState = VA_LISTEN; needRedraw = true;
    uint8_t rc = vaRecord();
    if (rc == 3 || rc == 2) break;
    if (rc == 1) {
      if (vaAuto && ++empty < 2) continue;              // sekali tidak ada suara: dengarkan lagi
      vaSetErr("Tidak ada suara terdengar");
      break;
    }
    empty = 0;
    vaState = VA_THINK; needRedraw = true;
    String tr, rp;
    bool ok = vaAsk(tr, rp);
    if (vaStop) break;
    if (!ok) break;
    strncpy(vaUserBuf, tr.c_str(), sizeof(vaUserBuf) - 1);   vaUserBuf[sizeof(vaUserBuf) - 1] = 0;
    strncpy(vaReplyBuf, rp.c_str(), sizeof(vaReplyBuf) - 1); vaReplyBuf[sizeof(vaReplyBuf) - 1] = 0;
    vaPushHist(tr, rp);
    needRedraw = true;
    if (!vaSpeak(rp)) break;                            // teks jawaban tetap tampil walau suara gagal
    if (vaStop || !vaAuto) break;
    vTaskDelay(pdMS_TO_TICKS(300));                     // jeda singkat: jangan merekam gema speaker
  }
  vaState = VA_IDLE; vaLevel = 0.f; needRedraw = true;
  vaTaskH = NULL;
  vTaskDelete(NULL);
}

static void vaTimerCb(TimerHandle_t) { if (vaState != VA_IDLE) needRedraw = true; }   // animasi saat aktif

// ---- UI ----
static int vaMicR()  { return 26; }
static int vaMicCx() { return SCR_W / 2; }
static int vaMicCy() { return backY() - vaMicR() - 8; }
static void vaAutoRect(int* x, int* y, int* w, int* h)  { *w = 58; *h = BACK_H; *x = SCR_W - 8 - *w; *y = backY(); }
static void vaClearRect(int* x, int* y, int* w, int* h) { *w = 58; *h = BACK_H; *x = SCR_W - 8 - 58 - 6 - *w; *y = backY(); }

static void vaChip(LGFX_Sprite& s, int x, int y, int w, int h, const char* label, bool on) {
  drawGlassCard(s, x, y, w, h, h / 2, on ? (uint16_t)T().accent : (uint16_t)T().surface2, on ? 200 : 170);
  s.setTextSize(1);
  s.setTextColor(on ? (uint16_t)T().bg : (uint16_t)T().text);
  s.setCursor(x + (w - s.textWidth(label)) / 2, y + (h - 8) / 2);
  s.print(label);
}

// bungkus teks per kata (UTF-8 aman), maks maxLines baris, baris terakhir diakhiri ".." bila terpotong
static int vaWrap(LGFX_Sprite& s, const char* t, int x, int y, int maxCh, int maxLines, uint16_t col) {
  s.setTextColor(col);
  int line = 0;
  const char* p = t;
  while (*p && line < maxLines) {
    int cnt = 0; const char* q = p; const char* lastSp = nullptr;
    while (*q && cnt < maxCh) {
      if (*q == ' ') lastSp = q;
      q++;
      while (((unsigned char)*q & 0xC0) == 0x80) q++;
      cnt++;
    }
    const char* e = q;
    if (*q && lastSp && lastSp > p) e = lastSp;
    char buf[100];
    int n = (int)(e - p); if (n > 92) n = 92;
    memcpy(buf, p, (size_t)n); buf[n] = 0;
    if (line == maxLines - 1 && *e) {
      while (n > 0 && ((unsigned char)buf[n - 1] & 0xC0) == 0x80) n--;   // jangan potong di tengah huruf
      buf[n] = 0;
      strcat(buf, "..");
    }
    s.setCursor(x, y + line * 10); s.print(buf);
    p = e; while (*p == ' ') p++;
    line++;
  }
  return line;
}

static void vaDrawMicIcon(LGFX_Sprite& s, int cx, int cy, uint16_t ic) {
  nyxAaRR(s, cx - 5, cy - 14, 10, 18, 5, ic);
  s.fillArc(cx, cy - 4, 9, 11, 0.0f, 180.0f, ic);
  s.fillRect(cx - 1, cy + 7, 3, 6, ic);
  s.fillRect(cx - 6, cy + 13, 13, 2, ic);
}

void drawVoiceAi(LGFX_Sprite& s) {
  if (wallpaperReady) wallpaperImg.pushSprite(&s, 0, 0); else iosBackdrop(s);
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  s.setTextWrap(false, false);
  iosTitle(s, 8, 26, RPTR("Suara AI"));
  {                                                      // label output: TWS atau speaker
    const char* ot = aiBtSelected() ? "TWS" : "SPK";
    s.setTextColor(aiBtSelected() ? (uint16_t)T().good : (uint16_t)T().subtext);
    s.setCursor(SCR_W - 8 - s.textWidth(ot), 30); s.print(ot);
  }

  uint8_t st = vaState;
  int cx = vaMicCx(), cy = vaMicCy(), r = vaMicR();
  uint16_t acc = T().accent;

  // kartu percakapan
  int cardX = 8, cardY = 44, cardW = SCR_W - 16, cardH = (cy - r - 10) - cardY;
  if (cardH > 24) {
    drawGlassCard(s, cardX, cardY, cardW, cardH, 12, T().surface2, 150);
    int tx = cardX + 10, ty = cardY + 8, maxCh = (cardW - 20) / 6;
    const char* status;
    uint16_t sc = acc;
    if (st == VA_LISTEN)     status = RPTR("Mendengarkan... (ketuk mik jika selesai)");
    else if (st == VA_THINK) status = RPTR("Memikirkan jawaban...");
    else if (st == VA_SPEAK) status = RPTR("Berbicara... (ketuk mik untuk berhenti)");
    else if (vaErrBuf[0])    { status = vaErrBuf; sc = T().danger; }
    else                     status = RPTR("Ketuk mikrofon lalu bicara");
    s.setTextColor(sc); s.setCursor(tx, ty); s.print(status);
    ty += 16;
    if (vaUserBuf[0] || vaReplyBuf[0]) {
      int left = (cardY + cardH - 6 - ty) / 10;           // jumlah baris yang muat
      int ul = left >= 5 ? 2 : 1;
      s.setTextColor(T().subtext); s.setCursor(tx, ty); s.print(RPTR("Kamu:"));
      int n = vaWrap(s, vaUserBuf, tx + 36, ty, maxCh - 6, ul, T().subtext);
      ty += (n > 0 ? n : 1) * 10 + 4;
      left = (cardY + cardH - 4 - ty) / 10;
      if (left > 0) {
        s.setTextColor(acc); s.setCursor(tx, ty); s.print("AI:");
        vaWrap(s, vaReplyBuf, tx + 36, ty, maxCh - 6, left, T().text);
      }
    } else if (st == VA_IDLE && !vaErrBuf[0]) {
      s.setTextColor(T().subtext);
      vaWrap(s, RPTR("Bicara bebas, AI menjawab dengan suara. Nyalakan Auto untuk ngobrol terus tanpa mengetuk lagi."), tx, ty, maxCh, (cardY + cardH - 6 - ty) / 10, T().subtext);
    }
  }

  // tombol mikrofon
  uint32_t now = millis();
  if (st == VA_LISTEN) {
    int rr = r + 4 + (int)(vaLevel * 14.f);
    nyxAaCircle(s, cx, cy, rr, blend565(T().bg, T().danger, 90));
  }
  uint16_t fillc = (st == VA_LISTEN) ? (uint16_t)T().danger : (st == VA_THINK ? (uint16_t)T().surface2 : acc);
  nyxAaCircle(s, cx, cy, r + 2, blend565(T().bg, fillc, 90));
  nyxAaCircle(s, cx, cy, r, fillc);
  uint16_t ic = (st == VA_THINK) ? (uint16_t)T().text : (uint16_t)T().bg;
  if (st == VA_THINK) {
    int a = (int)((now / 4) % 360);
    s.fillArc(cx, cy, r + 5, r + 8, (float)a, (float)(a + 100), acc);
    for (int i = 0; i < 3; i++) nyxAaCircle(s, cx - 10 + i * 10, cy, ((now / 200 + i) % 3 == 0) ? 4 : 2, ic);
  } else if (st == VA_SPEAK) {
    for (int i = 0; i < 5; i++) {
      float f = 0.35f + 0.65f * fabsf(sinf((float)now * 0.008f * (1.f + 0.35f * i) + i * 1.7f));
      int h = 6 + (int)(f * 22.f);
      nyxAaRR(s, cx - 16 + i * 8, cy - h / 2, 4, h, 2, ic);
    }
  } else {
    vaDrawMicIcon(s, cx, cy, ic);
  }

  // chip Hapus + Auto
  int x, y, w, h;
  vaClearRect(&x, &y, &w, &h); vaChip(s, x, y, w, h, RPTR("Hapus"), false);
  vaAutoRect(&x, &y, &w, &h);  vaChip(s, x, y, w, h, vaAuto ? "Auto: ON" : "Auto", vaAuto);

  drawBack(s);
  drawToast(s);
}

static void vaMicTap() {
  uint8_t st = vaState;
  if (st == VA_LISTEN) { vaFinishRec = true; vibTap(); return; }            // selesai bicara
  if (st == VA_THINK || st == VA_SPEAK) {                                   // batalkan
    vaStop = true; vaState = VA_IDLE; vaLevel = 0.f; needRedraw = true; vibTap();
    return;
  }
  if (vaTaskH) { showToast(RPTR("Tunggu sebentar...")); return; }           // sesi sebelumnya masih menutup
  geminiApiKey.trim();
  if (geminiApiKey.length() == 0 || geminiApiKey == "YOUR_GEMINI_API_KEY_HERE") {
    showToast(RPTR("Isi API Key Gemini dulu di Setting")); vibError(); return;
  }
  if (WiFi.status() != WL_CONNECTED) { showToast(RPTR("WiFi belum terhubung")); vibWarn(); return; }
  vaStop = false; vaFinishRec = false; vaErrBuf[0] = 0;
  vaState = VA_LISTEN;
  BaseType_t ok = createTaskPsramStackPrio(vaTaskFn, "vaTask", 20480, NULL, &vaStack, &vaTCB, &vaTaskH, 1, 2);
  if (ok != pdPASS) { vaState = VA_IDLE; vaTaskH = NULL; showToast(RPTR("Gagal memulai")); vibError(); return; }
  vibTap();
  needRedraw = true;
}

void vaiTouch(int x, int y, bool held, bool isNew) {
  (void)held;
  if (!isNew) return;
  if (isBack(x, y)) { navBack(); return; }
  int dx = x - vaMicCx(), dy = y - vaMicCy(), rr = vaMicR() + 12;
  if (dx * dx + dy * dy <= rr * rr) { vaMicTap(); return; }
  int bx, by, bw, bh;
  vaAutoRect(&bx, &by, &bw, &bh);
  if (x >= bx && x < bx + bw && y >= by - 4 && y < by + bh + 4) {
    vaAuto = !vaAuto; vibTap();
    showToast(vaAuto ? RPTR("Auto: ngobrol terus") : RPTR("Auto mati"));
    needRedraw = true; return;
  }
  vaClearRect(&bx, &by, &bw, &bh);
  if (x >= bx && x < bx + bw && y >= by - 4 && y < by + bh + 4) {
    if (vaState != VA_IDLE || vaTaskH) { showToast(RPTR("Tunggu sampai selesai")); return; }
    vaHistN = 0; for (int i = 0; i < VA_HIST_MAX; i++) vaHist[i] = "";
    vaUserBuf[0] = vaReplyBuf[0] = vaErrBuf[0] = 0;
    showToast(RPTR("Percakapan dihapus")); vibTap();
    needRedraw = true; return;
  }
}

void vaiEnter() {
  if (!vaTaskH) { vaStop = false; vaState = VA_IDLE; }
  vaErrBuf[0] = 0;
  if (!vaTimer) vaTimer = xTimerCreate("vaTmr", pdMS_TO_TICKS(110), pdTRUE, NULL, vaTimerCb);
  if (vaTimer) xTimerStart(vaTimer, 0);
  needRedraw = true;
}

void vaiExit() {
  vaStop = true; vaFinishRec = true;                    // task berhenti sendiri di titik cek berikutnya
  if (vaTimer) xTimerStop(vaTimer, 0);
}

// =====================================================================
//  AI_TTS_V1 -- AI Chat bisa MENGUCAPKAN jawabannya (text to speech).
//  Memakai ulang vaSpeak(): Gemini TTS -> PCM 24 kHz -> TWS (kalau Output = BT & TWS tersambung)
//  atau speaker MAX98357A. Jalan di task sendiri; phone.ino memanggil lewat 4 fungsi non-static
//  di bawah (tipe dasar saja, deklarasi maju ada di phone.ino dekat drawAiChat).
//  Panjang teks menyesuaikan sisa PSRAM (lihat VA_TTS_DYN_V1), selalu menyisakan VA_TTS_PSRAM_KEEP. BELUM DICOMPILE / DITES DI BOARD.
// =====================================================================
static TaskHandle_t  aiTtsH     = NULL;
static StackType_t*  aiTtsStack = nullptr;
static StaticTask_t  aiTtsTCB;
static String        aiTtsText;
static volatile bool aiTtsRun   = false;

// buang markdown, emoji / kode privat emoji firmware, baris @@CMD, dan rapikan spasi supaya enak diucapkan
static void aiTtsClean(const char* in, String& out) {
  out = "";
  out.reserve(strlen(in) + 4);
  bool lastSp = true;
  for (const unsigned char* p = (const unsigned char*)in; *p; ) {
    unsigned char c = *p;
    if (c == '@' && p[1] == '@') {                      // sisa "@@CMD {json}" sampai akhir baris
      while (*p && *p != '\n') p++;
      continue;
    }
    if (c >= 0xF0) { for (int i = 0; i < 4 && *p; i++) p++; continue; }       // emoji 4 byte
    if (c == 0xEE || c == 0xEF) { for (int i = 0; i < 3 && *p; i++) p++; continue; }   // kode privat emoji / simbol lebar
    if (c == '*' || c == '#' || c == '`' || c == '~' || c == '|') { p++; continue; }
    if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    if (c == ' ') { if (!lastSp) out += ' '; lastSp = true; p++; continue; }
    out += (char)c; lastSp = false; p++;
  }
  out.trim();
}

static void aiTtsTaskFn(void*) {
  vaErrBuf[0] = 0;
  bool ok = vaSpeak(aiTtsText);
  if (!ok && !vaStop && vaErrBuf[0]) showToast(vaErrBuf);
  else if (ok && vaTtsCut) showToast(RPTR("Jawaban dipotong (batas PSRAM)"));
  aiTtsText = "";
  vaState = VA_IDLE; vaStop = false;
  aiTtsRun = false; needRedraw = true;
  aiTtsH = NULL;
  vTaskDelete(NULL);
}

// 0 = diam, 1 = menyiapkan suara (minta Gemini TTS), 2 = sedang bicara
int aiTtsState() {
  if (!aiTtsRun) return 0;
  return (vaState == VA_SPEAK) ? 2 : 1;
}

bool aiTtsSpeak(const char* text) {
  if (!text || !text[0]) return false;
  if (aiTtsRun || aiTtsH || vaTaskH || vaState != VA_IDLE) { showToast(RPTR("Suara sedang dipakai")); return false; }
  geminiApiKey.trim();
  if (geminiApiKey.length() == 0 || geminiApiKey == "YOUR_GEMINI_API_KEY_HERE") {
    showToast(RPTR("Isi API Key Gemini dulu di Setting")); vibError(); return false;
  }
  if (WiFi.status() != WL_CONNECTED) { showToast(RPTR("WiFi belum terhubung")); vibWarn(); return false; }
  String clean; aiTtsClean(text, clean);
  if (clean.length() == 0) return false;
  aiTtsText = clean;
  vaStop = false; vaErrBuf[0] = 0;
  vaState = VA_THINK;
  aiTtsRun = true;
  BaseType_t ok = createTaskPsramStackPrio(aiTtsTaskFn, "aiTts", 20480, NULL, &aiTtsStack, &aiTtsTCB, &aiTtsH, 1, 2);
  if (ok != pdPASS) {
    aiTtsRun = false; aiTtsH = NULL; vaState = VA_IDLE;
    showToast(RPTR("Gagal memulai suara")); vibError(); return false;
  }
  needRedraw = true;
  return true;
}

void aiTtsStop() {                                       // berhenti di titik cek berikutnya (loop putar / sebelum putar)
  if (aiTtsRun) { vaStop = true; needRedraw = true; }
}

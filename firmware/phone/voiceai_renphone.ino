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
//  (Musik > Output: BT + TWS tersambung -> suara AI lewat ESP32-CAM ke TWS; AI_STREAM_V1: SATU sesi putar terbuka
//  yang diisi terus selama AI bicara, jadi tanpa jeda antar potongan).
//  File ini digabung SESUDAH musicbt_renphone.ino (urutan abjad), jadi fungsi
//  static di musspk.h (spkLiveBegin, spkWritePcm, ...) terlihat di sini.
//  Memakai ulang dari phone.ino: micEnsureI2S/micReleaseI2S, wakeYieldMic,
//  nasaWaitForHeap, geminiApiKey, aiModelId.
//
//  VOICEAI_WS_V1: secara bawaan sekarang memakai WebSocket (Gemini Live), lihat blok VOICEAI_WS_V1 di bawah;
//  alur REST di atas tetap ada (-DVA_USE_WS=0).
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

// =====================================================================
//  VA_VOICE_PICK_V1 -- pilih SUARA dan MODEL Gemini dari layar Suara AI (chip nama suara di kanan atas judul).
//  Satu pilihan suara (30 suara bawaan Gemini) dipakai Live (WebSocket) DAN TTS (REST, AI Chat).
//  Disimpan di FFat /voiceai.cfg (VA_FFAT_V1; voice / lmodel / tmodel). FFat hanya disentuh dari loop utama
//  (vaPrefsBoot() dari setup(), vaiEnter() dari UI) -- JANGAN dari task ber-stack PSRAM (aiTtsSpeak dipanggil dari task Gemini).
//  Nilai dari NVS hanya diterima kalau PERSIS ada di tabel di bawah, jadi aman dimasukkan ke URL / JSON.
//  BELUM DICOMPILE / DITES DI BOARD.
// =====================================================================
#ifndef VA_LIVE_MODEL
#define VA_LIVE_MODEL     "gemini-3.1-flash-live-preview"
#endif
#ifndef VA_LIVE_VOICE
#define VA_LIVE_VOICE     "Kore"
#endif
#define VA_VOICE_N   30
#define VA_VOICE_NF  14          // 14 suara wanita dulu (indeks 0..13), lalu 16 suara pria (14..29)
static const char* const VA_VOICES[VA_VOICE_N] = {
  "Kore", "Zephyr", "Aoede", "Leda", "Autonoe", "Callirrhoe", "Despina", "Erinome", "Laomedeia",
  "Achernar", "Gacrux", "Pulcherrima", "Sulafat", "Vindemiatrix",
  "Puck", "Charon", "Fenrir", "Orus", "Enceladus", "Iapetus", "Umbriel", "Algieba", "Algenib",
  "Rasalgethi", "Alnilam", "Schedar", "Achird", "Zubenelgenubi", "Sadachbia", "Sadaltager"
};
#define VA_LM_N 4                // model Live (percakapan Suara AI)
static const char* const VA_LM_ID[VA_LM_N] = {
  "gemini-3.8-live", "gemini-3.8-live-extended-thinking", "gemini-3.1-flash-live-preview",
  "gemini-2.5-flash-native-audio-preview-12-2025"
};
static const char* const VA_LM_LABEL[VA_LM_N] = { "3.8 Live", "3.8 Live Pikir", "3.1 Flash Live", "2.5 Native Audio" };
#define VA_TM_N 3                // model TTS (jawaban AI Chat)
static const char* const VA_TM_ID[VA_TM_N] = { "gemini-3.8-flash-tts", "gemini-3.8-flash-lite-tts", "gemini-3.1-flash-tts-preview" };
static const char* const VA_TM_LABEL[VA_TM_N] = { "3.8 Flash", "3.8 Lite", "3.1 Preview" };

static char vaVoiceName[20]   = VA_LIVE_VOICE;
static char vaLiveModelId[56] = VA_LIVE_MODEL;
static char vaTtsModelId[40]  = VA_TTS_MODEL;
static bool    vaPrefsLoaded = false;
static bool    vaPick = false;                         // layar pilih suara terbuka
static uint8_t vaPickTab = 0, vaPickPage = 0;          // tab 0 Wanita, 1 Pria, 2 Model
static bool    vaSearchOn = false;                     // VA_SEARCH_V1: Live memakai Google Search (bawaan mati; disimpan di /voiceai.cfg baris search=)

static bool vaTtsIs38() { return strncmp(vaTtsModelId, "gemini-3.8", 10) == 0; }

static int vaTableFind(const char* const* tab, int n, const char* v) {
  for (int i = 0; i < n; i++) if (strcmp(tab[i], v) == 0) return i;
  return -1;
}

// VA_FFAT_V1: pilihan suara/model disimpan di FFat (/voiceai.cfg, 3 baris "kunci=nilai"), bukan NVS:
// satu tulis kecil, dan hanya bila isinya berubah. NVS "voiceai" lama dibaca sekali bila berkas belum ada.
#define VA_CFG_FILE "/voiceai.cfg"
#define VA_CFG_TMP  "/voiceai.tmp"
extern bool ffatReady;
static String vaCfgLast;                                // isi terakhir yang sama dengan berkas

static void vaPrefsSave() {
  if (!ffatReady) return;
  String cur = String("voice=") + vaVoiceName + "\nlmodel=" + vaLiveModelId + "\ntmodel=" + vaTtsModelId + "\nsearch=" + (vaSearchOn ? "1" : "0") + "\n";   // VA_SEARCH_V1
  if (cur == vaCfgLast) return;
  File f = FFat.open(VA_CFG_TMP, FILE_WRITE);
  if (!f) return;
  size_t n = cur.length(), w = f.write((const uint8_t*)cur.c_str(), n);
  f.close();
  if (w != n) { FFat.remove(VA_CFG_TMP); return; }
  FFat.remove(VA_CFG_FILE);
  if (FFat.rename(VA_CFG_TMP, VA_CFG_FILE)) vaCfgLast = cur;
}

static String vaCfgGet(const String& txt, const char* key) {
  String k = String(key) + "=";
  int p = 0, L = (int)txt.length();
  while (p < L) {
    int e = txt.indexOf('\n', p); if (e < 0) e = L;
    if (txt.startsWith(k, p)) return txt.substring(p + (int)k.length(), e);
    p = e + 1;
  }
  return "";
}

static void vaPrefsLoad() {
  if (vaPrefsLoaded) return;
  vaPrefsLoaded = true;
  String v, lm, tm, se;
  bool fromFile = false;
  if (ffatReady && FFat.exists(VA_CFG_FILE)) {
    File f = FFat.open(VA_CFG_FILE, FILE_READ);
    if (f) {
      if (f.size() > 0 && f.size() < 512) { String t = f.readString(); v = vaCfgGet(t, "voice"); lm = vaCfgGet(t, "lmodel"); tm = vaCfgGet(t, "tmodel"); se = vaCfgGet(t, RPTR("search")); fromFile = true; vaCfgLast = t; }
      f.close();
    }
  }
  if (!fromFile) {                                       // migrasi dari NVS lama (pilihan lama tidak hilang)
    Preferences p;
    if (!p.begin("voiceai", true)) return;               // belum pernah disimpan: pakai bawaan
    v = p.getString("voice", ""); lm = p.getString("lmodel", ""); tm = p.getString("tmodel", "");
    p.end();
  }
  int i;
  if ((i = vaTableFind(VA_VOICES, VA_VOICE_N, v.c_str())) >= 0) strcpy(vaVoiceName, VA_VOICES[i]);
  if ((i = vaTableFind(VA_LM_ID, VA_LM_N, lm.c_str())) >= 0) strcpy(vaLiveModelId, VA_LM_ID[i]);
  if ((i = vaTableFind(VA_TM_ID, VA_TM_N, tm.c_str())) >= 0) strcpy(vaTtsModelId, VA_TM_ID[i]);
  vaSearchOn = (se == "1");                              // VA_SEARCH_V1
  if (!fromFile) vaPrefsSave();                          // pindahkan ke FFat (vaPrefsBoot dari setup = loop utama)
}

void vaPrefsBoot() { vaPrefsLoad(); }                  // dipanggil setup() di phone.ino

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
static StaticTask_t*     vaTCB = nullptr;
static TimerHandle_t    vaTimer     = NULL;

static char   vaUserBuf[256] EXT_RAM_BSS_ATTR = "";
static char   vaReplyBuf[512] EXT_RAM_BSS_ATTR = "";
static char   vaErrBuf[64] EXT_RAM_BSS_ATTR   = "";
static String vaHist[VA_HIST_MAX] EXT_RAM_BSS_ATTR;   // PSRAM_MOVE_V2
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
  if (!buf) { micRecording = false; micReleaseI2S(); vaSetErr(RPTR("RAM tidak cukup untuk merekam")); return 2; }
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
  if (!vaBok) { heap_caps_free(vaWav); vaWav = nullptr; vaSetErr(RPTR("RAM tidak cukup (payload)")); return false; }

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
  if (!vaBok) { vaBFree(); vaSetErr(RPTR("Gagal menyusun payload")); return false; }
  if (vaStop) { vaBFree(); return false; }

  if (WiFi.status() != WL_CONNECTED) { vaBFree(); vaSetErr(RPTR("WiFi belum terhubung")); return false; }
  char* resp = (char*)heap_caps_malloc(VA_CHAT_RESP_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!resp) { vaBFree(); vaSetErr(RPTR("RAM tidak cukup (balasan)")); return false; }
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
    char m[40]; snprintf(m, sizeof(m), RPTR("Gemini gagal (HTTP %d)"), code);
    vaSetErr(m); return false;
  }
  String txt;
  bool got = vaJsonText(resp, (size_t)rl, txt);
  heap_caps_free(resp);
  if (!got) { vaSetErr(RPTR("Gemini tidak memberi jawaban")); return false; }

  int ti = txt.indexOf("TRANSKRIP:"), ji = txt.indexOf("JAWAB:");
  if (ji >= 0) {
    reply = txt.substring(ji + 6);
    if (ti >= 0 && ti < ji) transcript = txt.substring(ti + 10, ji);
  } else reply = txt;
  transcript.trim(); reply.trim();
  reply.replace("*", ""); reply.replace("#", ""); reply.replace("`", "");   // sisa markdown mengganggu TTS
  if (transcript.length() == 0) transcript = RPTR("(suara)");
  if (reply.length() == 0) { vaSetErr(RPTR("Jawaban kosong")); return false; }
  return true;
}

// ---- Gemini TTS + putar ke speaker ----
static bool vaSpeak(const String& full) {
  String t = full;
  vaTtsCut = false;
  size_t respMax = vaTtsBudget();
  size_t maxChars = respMax / VA_TTS_B64_PER_CHAR;
  if (respMax == 0 || maxChars < VA_TTS_MIN_CHARS) { vaSetErr(RPTR("PSRAM kurang utk suara")); return false; }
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
  if (!vaBok) { vaBFree(); vaSetErr(RPTR("RAM tidak cukup (TTS)")); return false; }
  vaBStr(vaTtsIs38() ? "{\"contents\":[{\"parts\":[{\"text\":\"" : "{\"contents\":[{\"parts\":[{\"text\":\"Say naturally and warmly: ");   // VA_VOICE_PICK_V1: 3.8 = teks dibacakan apa adanya
  vaBEsc(t.c_str());
  vaBStr("\"}]}],\"generationConfig\":{\"responseModalities\":[\"AUDIO\"],\"speechConfig\":{\"voiceConfig\":{\"prebuiltVoiceConfig\":{\"voiceName\":\"");
  vaBStr(vaVoiceName);
  vaBStr("\"}}}}}");
  if (!vaBok) { vaBFree(); vaSetErr(RPTR("Gagal menyusun payload TTS")); return false; }

  char* resp = (char*)heap_caps_malloc(respMax, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!resp) { vaBFree(); vaSetErr(RPTR("RAM tidak cukup (suara)")); return false; }
  nasaWaitForHeap();
  int code = -1, rl = 0;
  {
    WiFiClientSecure client; client.setInsecure(); client.setTimeout(75000);   // VA_TTS_DYN_V1: teks panjang = generate lebih lama
    HTTPClient http; http.setTimeout(75000); http.setConnectTimeout(15000);
    String url = String("https://generativelanguage.googleapis.com/v1beta/models/") + vaTtsModelId +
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
    char m[40]; snprintf(m, sizeof(m), RPTR("TTS gagal (HTTP %d)"), code);
    vaSetErr(m); return false;
  }
  if (vaStop) { heap_caps_free(resp); return false; }

  // cari string base64 pada kunci "data"; dekode di tempat lalu geser ke awal buffer (alamat int16 harus rata)
  char* k = strstr(resp, "\"data\"");
  char* b64 = nullptr;
  if (k) { b64 = strchr(k + 6, '"'); if (b64) b64++; }
  if (!b64) { heap_caps_free(resp); vaSetErr(RPTR("TTS tidak memberi audio")); return false; }
  char* b64e = strchr(b64, '"');
  size_t b64n = b64e ? (size_t)(b64e - b64) : strlen(b64);
  b64n &= ~(size_t)3;                                   // balasan terpotong: pakai kelipatan 4 saja
  size_t olen = 0;
  if (b64n < 8 || mbedtls_base64_decode((unsigned char*)b64, b64n, &olen, (const unsigned char*)b64, b64n) != 0 || olen < 480) {
    heap_caps_free(resp); vaSetErr(RPTR("Audio TTS rusak")); return false;
  }
  uint32_t rate = VA_TTS_RATE;                          // VA_VOICE_PICK_V1: model 3.8 membalas WAV (header RIFF); model lama PCM mentah
  if (olen >= 44 && memcmp(b64, "RIFF", 4) == 0 && memcmp(b64 + 8, "WAVE", 4) == 0) {
    const unsigned char* w = (const unsigned char*)b64;
    size_t p = 12, dOff = 0, dLen = 0;
    while (p + 8 <= olen) {
      uint32_t csz = (uint32_t)w[p + 4] | ((uint32_t)w[p + 5] << 8) | ((uint32_t)w[p + 6] << 16) | ((uint32_t)w[p + 7] << 24);
      if (memcmp(w + p, "fmt ", 4) == 0 && csz >= 16 && p + 24 <= olen) {
        uint32_t r = (uint32_t)w[p + 12] | ((uint32_t)w[p + 13] << 8) | ((uint32_t)w[p + 14] << 16) | ((uint32_t)w[p + 15] << 24);
        if (r >= 8000 && r <= 48000) rate = r;
      }
      if (memcmp(w + p, "data", 4) == 0) {
        dOff = p + 8; dLen = olen - dOff;
        if (csz > 0 && csz < dLen) dLen = csz;           // 0 / 0xFFFFFFFF = ukuran tidak diketahui: pakai sisa balasan
        break;
      }
      if (csz > olen - p - 8) break;                     // ukuran chunk tidak masuk akal
      p += 8 + (size_t)csz + (csz & 1u);
    }
    if (dOff == 0 || dLen < 480) { heap_caps_free(resp); vaSetErr(RPTR("Audio TTS rusak")); return false; }
    b64 += dOff; olen = dLen & ~(size_t)1;
  }
  memmove(resp + 44, b64, olen);                        // sisakan 44 byte di depan untuk header WAV (alamat PCM tetap rata)
  micWriteWavHeader((uint8_t*)resp, (uint32_t)olen, rate);
  const int16_t* pcm = (const int16_t*)(resp + 44);
  size_t frames = olen / 2;

  // Output Bluetooth + TWS tersambung -> kirim WAV ke CAM -> TWS (CAM me-resample ke 44,1 kHz)
  if (aiBtSelected() && aiPlayRamWav((uint8_t*)resp, (uint32_t)(44 + olen))) {
    vaState = VA_SPEAK; vaViaBt = true; needRedraw = true;
    uint32_t t0 = millis();
    uint32_t maxMs = (uint32_t)(olen / 2 * 1000ULL / rate) + 12000u;
    while (!memoPlayActive() && !vaStop && millis() - t0 < 4000) vTaskDelay(pdMS_TO_TICKS(40));   // tunggu musTask memulai
    while (memoPlayActive() && !vaStop && millis() - t0 < maxMs) vTaskDelay(pdMS_TO_TICKS(80));
    if (vaStop || memoPlayActive()) memoStopPlay();
    return true;                                        // buffer sudah dimiliki modul musik
  }
  vaViaBt = false;

  if (!spkLiveBegin(rate)) { heap_caps_free(resp); vaSetErr(RPTR("Speaker sedang dipakai / tidak ada")); return false; }
  spkI2S.setTimeout(1000);                              // spkLiveBegin memakai timeout 10 ms (membuang sampel); di sini harus menunggu DMA
  vaState = VA_SPEAK; needRedraw = true;
  for (size_t off = 0; off < frames && !vaStop; off += 2400) {
    size_t n = frames - off; if (n > 2400) n = 2400;
    spkWritePcm(pcm + off, n, 1, rate);
  }
  spkLiveEnd();
  heap_caps_free(resp);
  return true;
}

// =====================================================================
//  VOICEAI_WS_V1 -- Suara AI lewat WebSocket (Gemini Live API)
//
//  Menggantikan alur REST (rekam -> generateContent -> TTS -> putar) dengan SATU koneksi
//  WSS ke BidiGenerateContent: mic 16 kHz di-stream per 100 ms, jawaban datang sebagai
//  PCM 24 kHz dan langsung diputar. Deteksi akhir bicara dilakukan server (VAD).
//
//  Client WebSocket (RFC 6455) ditulis sendiri di atas WiFiClientSecure, tanpa library
//  tambahan: tidak ada batas WEBSOCKETS_MAX_DATA_SIZE, tidak ada masalah prototipe
//  WStype_t, dan buffer besar (pesan, PCM) ada di PSRAM. TLS memakai mbedTLS PSRAM
//  dari library core kustom seperti biasa.
//
//  Matikan dengan -DVA_USE_WS=0 (kembali ke alur REST lama, kode lamanya tetap ada).
//  Ganti model dengan -DVA_LIVE_MODEL=\"...\". BELUM DICOMPILE / DITES DI BOARD.
// =====================================================================
#ifndef VA_USE_WS
#define VA_USE_WS 1
#endif
// VA_VOICE_PICK_V1: VA_LIVE_MODEL / VA_LIVE_VOICE sekarang didefinisikan di dekat VA_TTS_RATE (nilai awal pilihan, bisa diganti lewat UI)
#define VA_WS_HOST        "generativelanguage.googleapis.com"
#define VA_WS_PATH        "/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent"
#define VA_WS_RX_MAX      (96 * 1024)   // pesan server terbesar yg ditampung (lebih besar = dibuang)
#define VA_WS_JS_MAX      6000          // buffer JSON kirim
#define VA_WS_TX_MAX      6016          // frame kirim (header + payload bertopeng)
#define VA_WS_CHUNK       1600          // sampel per paket mic (100 ms @ 16 kHz)
#define VA_WS_IDLE_MS     15000         // tidak ada suara sama sekali -> sesi ditutup
#define VA_WS_REPLY_MS    25000
#ifndef VA_BT_FIRST_MS
#define VA_BT_FIRST_MS    700           // TWS: sesi putar dibuka setelah terkumpul segini (ms audio) sbg penyangga jitter WiFi; sesudahnya audio mengalir TANPA jeda (AI_STREAM_V1). Lebih besar = mulai lebih lambat tapi lebih tahan WiFi putus-putus
#endif
#ifndef VA_BT_CHUNK_MS
#define VA_BT_CHUNK_MS    1000          // (tidak dipakai lagi sejak AI_STREAM_V1; dibiarkan agar flag build lama tidak error)
#endif
#define VA_WS_WARM_MS     90000         // sambungan siaga (belum diketuk) ditutup diam-diam setelah ini         // sudah bicara tapi AI tidak menjawab -> menyerah
#define VA_LIVE_PROMPT \
  "Kamu adalah asisten suara di HP kecil. Jawab dalam bahasa yang sama dengan pengguna, " \
  "santai, MAKSIMAL 2 kalimat pendek. Tanpa markdown, tanpa emoji, tanpa daftar."

// =====================================================================
//  WW_LIVE_OVERLAY_V1 -- wake word "Hei Nyx" membuka PANEL OVERLAY (bukan app) dan bicara lewat Gemini Live.
//  * Sambungan WebSocket dijaga siaga selama wake word aktif (vaOvWarmWanted), jadi saat kata kunci terdengar
//    tinggal membuka mik: tanpa handshake TLS, tanpa rekam-lalu-kirim.
//  * Function calling: setup Live memuat fungsi phone_action. Gemini memanggilnya, HP mengantrekan perintah ke
//    nyxVoiceExtract() (eksekusi di loop utama, sama dengan jalur AI Chat), lalu toolResponse dibalas SEGERA,
//    jadi aksi jalan sebelum jawaban suara selesai.
//  * Matikan: -DWW_LIVE_OVERLAY=0 (perilaku lama) atau -DVA_LIVE_TOOLS=0 (Live tanpa kontrol HP).
//  BELUM DICOMPILE / DITES DI BOARD.
// =====================================================================
#ifndef WW_LIVE_OVERLAY
#define WW_LIVE_OVERLAY 1
#endif
#ifndef VA_LIVE_TOOLS
#define VA_LIVE_TOOLS 1
#endif
#ifndef VA_OV_WARM_MS
#define VA_OV_WARM_MS 480000            // sambungan siaga utk wake word ditutup & disambung ulang otomatis setelah ini (8 menit)
#endif
#define VA_OV_LINGER_MS 2600            // panel tetap tampil segini lama setelah giliran selesai
#define VA_LIVE_PROMPT2 VA_LIVE_PROMPT \
  " Kamu terhubung langsung ke HP DIY ini dan bisa mengontrolnya lewat fungsi phone_action." \
  " Kalau pengguna meminta aksi di HP, PANGGIL fungsi itu dulu (boleh beberapa kali), lalu konfirmasi dalam satu kalimat pendek." \
  " Untuk permintaan relatif seperti naikin atau turunin pakai delta. Jangan panggil fungsi untuk pertanyaan biasa."

extern volatile bool wkEnabled;         // wakeword_renphone.ino
static volatile bool vaOv = false;      // panel overlay tampil
static bool     vaOvGrab = false;       // sentuhan yang dimulai di panel ditelan sampai jari lepas
static uint32_t vaOvT0 = 0, vaOvIdleT0 = 0, vaOvDrawMs = 0, vaOvGoneMs = 0;
static int      vaOvFail = 0;
static bool     vaOvPrevTask = false, vaOvEverWarm = false;

// true = sambungan Live sebaiknya dijaga siaga (wake word aktif, WiFi + API key ada, HP terbuka)
static bool vaOvWarmWanted() {
#if WW_LIVE_OVERLAY
  if (!wkEnabled || locked || gameModeActive) return false;
  if (WiFi.status() != WL_CONNECTED) return false;
  if (geminiApiKey.length() == 0 || geminiApiKey == "YOUR_GEMINI_API_KEY_HERE") return false;
  Screen sc = curScreen();
  if (sc == SCR_CAMERA || sc == SCR_MJPEG || sc == SCR_NES || sc == SCR_DOOM || sc == SCR_PPU || sc == SCR_CALL) return false;
  return true;
#else
  return false;
#endif
}

static WiFiClientSecure* vaWc = nullptr;
static char*    vaWsRx  = nullptr;  static size_t vaWsRxLen = 0;  static bool vaWsOver = false;
static uint8_t* vaWsTx  = nullptr;
static char*    vaWsJs  = nullptr;
static uint8_t* vaPcm   = nullptr;  static size_t vaPcmCap = 0;
static int16_t  vaAcc[VA_WS_CHUNK] EXT_RAM_BSS_ATTR; static int vaAccN = 0;
static uint8_t* vaBtBuf = nullptr;  static size_t vaBtCap = 0, vaBtLen = 0;   // mode TWS: [44 hdr][PCM]
static bool vaWsBt = false, vaSpkOpen = false, vaWsReady = false, vaWsMicOn = false;
static bool vaWsSpoke = false, vaWsTurnDone = false, vaWsNewTurn = true, vaWsAny = false, vaWsHeard = false;
static bool vaBtPlaying = false, vaBtStarted = false, vaBtFirst = true;   // sesi TWS yg sedang diputar modul musik
static bool vaBtStream = false;                                            // AI_STREAM_V1: sesi putar TERBUKA sudah dimulai (buffer milik modul musik; isi lewat aiStreamAppend)
static uint32_t vaBtT0 = 0, vaBtTotal = 0;
static volatile bool vaGo = false;      // mik sudah diketuk (sesi boleh mulai merekam)
static volatile bool vaWarm = false;    // sambungan siap & menunggu ketukan
static uint32_t vaWsLastLoud = 0, vaWsListenT0 = 0, vaWsWaitT0 = 0;

static void vaWsFreeAll() {
  if (vaWsRx)  heap_caps_free(vaWsRx);
  if (vaWsTx)  heap_caps_free(vaWsTx);
  if (vaWsJs)  heap_caps_free(vaWsJs);
  if (vaPcm)   heap_caps_free(vaPcm);
  if (vaBtBuf) heap_caps_free(vaBtBuf);
  vaWsRx = nullptr; vaWsTx = nullptr; vaWsJs = nullptr; vaPcm = nullptr; vaBtBuf = nullptr;
  vaWsRxLen = 0; vaPcmCap = 0; vaBtCap = 0; vaBtLen = 0; vaBtStream = false;
}

static bool vaWsAlloc() {
  const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
  vaPcmCap = (size_t)VA_WS_RX_MAX / 4 * 3 + 16;
  vaWsRx = (char*)heap_caps_malloc(VA_WS_RX_MAX + 1, caps);
  vaWsTx = (uint8_t*)heap_caps_malloc(VA_WS_TX_MAX, caps);
  vaWsJs = (char*)heap_caps_malloc(VA_WS_JS_MAX, caps);
  vaPcm  = (uint8_t*)heap_caps_malloc(vaPcmCap, caps);
  if (!vaWsRx || !vaWsTx || !vaWsJs || !vaPcm) { vaWsFreeAll(); return false; }
  return true;
}

// ---- I/O mentah ----
static bool vaWsReadN(uint8_t* d, size_t n, uint32_t toMs) {
  uint32_t t0 = millis();
  while (n) {
    if (vaStop) return false;
    int a = vaWc->available();
    if (a <= 0) {
      if (!vaWc->connected()) return false;
      if (millis() - t0 > toMs) return false;
      vTaskDelay(pdMS_TO_TICKS(2));
      continue;
    }
    int r = vaWc->read(d, n > (size_t)a ? (size_t)a : n);
    if (r <= 0) continue;
    d += r; n -= (size_t)r; t0 = millis();
  }
  return true;
}

// kirim satu frame (FIN=1) dari klien: wajib bertopeng (masking) menurut RFC 6455
static bool vaWsSend(uint8_t opcode, const uint8_t* p, size_t n) {
  if (!vaWc || n + 8 > (size_t)VA_WS_TX_MAX) return false;
  size_t hl = 0;
  vaWsTx[hl++] = 0x80 | (opcode & 0x0F);
  if (n < 126) vaWsTx[hl++] = (uint8_t)(0x80 | n);
  else { vaWsTx[hl++] = 0x80 | 126; vaWsTx[hl++] = (uint8_t)(n >> 8); vaWsTx[hl++] = (uint8_t)n; }
  uint32_t r = esp_random();
  uint8_t mk[4]; memcpy(mk, &r, 4);
  memcpy(vaWsTx + hl, mk, 4); hl += 4;
  for (size_t i = 0; i < n; i++) vaWsTx[hl + i] = p[i] ^ mk[i & 3];
  size_t tot = hl + n;
  return vaWc->write(vaWsTx, tot) == tot;
}

// 0 = belum ada pesan | 1 = pesan lengkap di vaWsRx (NUL-terminated) | -1 = putus / ditutup
static int vaWsPoll() {
  for (;;) {
    if (vaWc->available() < 2) return (vaWc->connected() || vaWc->available() > 0) ? 0 : -1;
    uint8_t h[2];
    if (!vaWsReadN(h, 2, 3000)) return -1;
    uint8_t op = h[0] & 0x0F;
    bool fin = (h[0] & 0x80) != 0;
    uint64_t len = h[1] & 0x7F;
    if (len == 126) { uint8_t e[2]; if (!vaWsReadN(e, 2, 3000)) return -1; len = ((uint32_t)e[0] << 8) | e[1]; }
    else if (len == 127) { uint8_t e[8]; if (!vaWsReadN(e, 8, 3000)) return -1; len = 0; for (int i = 0; i < 8; i++) len = (len << 8) | e[i]; }
    if (h[1] & 0x80) { uint8_t mk[4]; if (!vaWsReadN(mk, 4, 3000)) return -1; }   // server tidak seharusnya bertopeng
    if (op >= 8) {                                                   // frame kontrol (maks 125 byte)
      uint8_t cb[126]; size_t n = len > 125 ? 125 : (size_t)len;
      if (!vaWsReadN(cb, n, 3000)) return -1;
      if (op == 8) {                                                 // close: simpan alasan buat debug
        if (!vaStop && !vaErrBuf[0]) {
          int code = n >= 2 ? ((cb[0] << 8) | cb[1]) : 0;
          char rs[40]; size_t rn = n > 2 ? n - 2 : 0; if (rn > sizeof(rs) - 1) rn = sizeof(rs) - 1;
          memcpy(rs, cb + 2, rn); rs[rn] = 0;
          char m[64]; snprintf(m, sizeof(m), RPTR("Ditutup server (%d) %s"), code, rs);
          if (vaSearchOn && code == 1011) { vaSearchOn = false; snprintf(m, sizeof(m), RPTR("Pencarian ditolak server (kuota?), dimatikan")); }   // VA_SEARCH_V1: tidak disimpan; ketuk lagi = tanpa pencarian
          vaSetErr(m);
        }
        return -1;
      }
      if (op == 9) vaWsSend(0x0A, cb, n);                            // ping -> pong
      continue;
    }
    if (op != 0) { vaWsRxLen = 0; vaWsOver = false; }                // 1/2 = pesan baru, 0 = lanjutan
    size_t remain = (size_t)len;
    while (remain) {
      size_t n = remain > 4096 ? 4096 : remain;
      if (!vaWsOver && vaWsRxLen + n <= (size_t)VA_WS_RX_MAX) {
        if (!vaWsReadN((uint8_t*)vaWsRx + vaWsRxLen, n, 5000)) return -1;
        vaWsRxLen += n;
      } else {                                                       // terlalu besar: buang
        vaWsOver = true;
        uint8_t tmp[256]; size_t left = n;
        while (left) { size_t c = left > sizeof(tmp) ? sizeof(tmp) : left; if (!vaWsReadN(tmp, c, 5000)) return -1; left -= c; }
      }
      remain -= n;
    }
    if (fin) {
      if (vaWsOver) { vaWsOver = false; vaWsRxLen = 0; continue; }
      vaWsRx[vaWsRxLen] = 0;
      return 1;
    }
  }
}

// ---- kirim audio mic ----
static void vaWsSendAudio(const int16_t* pcm, size_t samples) {
  int n = snprintf(vaWsJs, VA_WS_JS_MAX, "{\"realtimeInput\":{\"audio\":{\"mimeType\":\"audio/pcm;rate=16000\",\"data\":\"");
  size_t olen = 0;
  if (mbedtls_base64_encode((unsigned char*)vaWsJs + n, (size_t)(VA_WS_JS_MAX - n - 8), &olen,
                            (const unsigned char*)pcm, samples * 2) != 0) return;
  n += (int)olen;
  memcpy(vaWsJs + n, "\"}}}", 4); n += 4;
  vaWsSend(1, (const uint8_t*)vaWsJs, (size_t)n);
}

static void vaWsMicStart() {
  wakeYieldMic(8000);                                   // wake word melepas micI2S
  micRecording = true;
  micEnsureI2S();
  if (!micI2SReady) Serial.println("[WakeOv] mic I2S TIDAK hidup saat mulai mendengar (speaker/TTS masih memegang?)");   // WW_I2S_GUARD_V1
  vaAccN = 0; vaWsMicOn = true; vaWsHeard = false;
  vaWsLastLoud = vaWsListenT0 = millis();
}
static void vaWsMicStop() {
  vaWsMicOn = false; vaAccN = 0; vaLevel = 0.f;
  micReleaseI2S(); micRecording = false;
}

// baca satu blok mic, kirim tiap VA_WS_CHUNK sampel. Mengembalikan puncak amplitudo blok ini.
static int vaWsMicStep() {
  int32_t raw[512];
  if (!micI2SReady) {                                   // WW_I2S_GUARD_V1: coba buka lagi tiap ±200 ms, jangan baca channel mati
    static uint32_t lastTry = 0;
    if (millis() - lastTry > 200) { lastTry = millis(); micEnsureI2S(); }
    if (!micI2SReady) { vTaskDelay(pdMS_TO_TICKS(20)); return 0; }
  }
  size_t got = micI2S.readBytes((char*)raw, sizeof(raw));
  int frames = (int)(got / (2 * sizeof(int32_t)));
  int peak = 0;
  for (int i = 0; i < frames; i++) {
    int16_t s16 = (int16_t)(raw[i * 2] >> MIC_SAMPLE_SHIFT);
    int a = s16 < 0 ? -(int)s16 : (int)s16;
    if (a > peak) peak = a;
    vaAcc[vaAccN++] = s16;
    if (vaAccN >= VA_WS_CHUNK) { vaWsSendAudio(vaAcc, VA_WS_CHUNK); vaAccN = 0; }
  }
  float lv = (float)peak / 9000.f; if (lv > 1.f) lv = 1.f;
  vaLevel = lv;
  return peak;
}

// ---- parser pesan server ----
static bool vaJBool(const char* m, const char* key) {
  char pat[40]; snprintf(pat, sizeof(pat), "\"%s\"", key);
  const char* p = strstr(m, pat);
  if (!p) return false;
  p += strlen(pat);
  while (*p == ' ' || *p == ':' || *p == '\n' || *p == '\r' || *p == '\t') p++;
  return strncmp(p, "true", 4) == 0;
}

static void vaAppendUtf8(char* dst, size_t cap, const String& s) {
  size_t l = strlen(dst);
  if (l + 1 >= cap) return;
  size_t n = s.length();
  if (n > cap - 1 - l) {
    n = cap - 1 - l;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;   // jangan potong di tengah huruf
  }
  memcpy(dst + l, s.c_str(), n); dst[l + n] = 0;
}

static void vaWsNewTurnClear() {
  if (!vaWsNewTurn) return;
  vaWsNewTurn = false; vaUserBuf[0] = 0; vaReplyBuf[0] = 0;
}

// tambah transkrip dari objek bernama `key` (inputTranscription / outputTranscription)
static void vaWsTranscript(const char* key, char* dst, size_t cap) {
  char pat[40]; snprintf(pat, sizeof(pat), "\"%s\"", key);
  const char* p = strstr(vaWsRx, pat);
  if (!p) return;
  const char* t = strstr(p, "\"text\"");
  if (!t || t - p > 40) return;                         // objek kosong: jangan ambil "text" milik bagian lain
  String s;
  if (!vaJsonText(t, (size_t)(vaWsRx + vaWsRxLen - t), s)) return;
  vaWsNewTurnClear();
  vaAppendUtf8(dst, cap, s);
  needRedraw = true;
}

static bool vaBtAlloc() {
  if (vaBtBuf) return true;
  size_t b = vaTtsBudget();
  if (b < (size_t)VA_TTS_RESP_MIN) { vaSetErr(RPTR("PSRAM kurang utk suara")); return false; }
  if (b > (size_t)(2 * 1024 * 1024)) b = 2 * 1024 * 1024;
  vaBtBuf = (uint8_t*)heap_caps_malloc(b, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!vaBtBuf) { vaSetErr(RPTR("RAM tidak cukup (suara)")); return false; }
  vaBtCap = b; vaBtLen = 0;
  return true;
}

static void vaBtPump(bool final);                       // didefinisikan di bawah (mode TWS)

// potongan PCM 24 kHz dari AI: mode speaker = langsung diputar; mode TWS (AI_STREAM_V1) = dikumpulkan sebentar (VA_BT_FIRST_MS)
// lalu satu sesi putar terbuka dimulai dan sisanya ditambahkan langsung (aiStreamAppend)
static void vaWsPlay(const uint8_t* pcm, size_t bytes) {
  bytes &= ~(size_t)1;
  if (bytes < 2) return;
  if (!vaWsSpoke) {                                     // AI mulai bicara: mic dimatikan (setengah dupleks, cegah gema)
    vaWsSpoke = true;
    vaWsMicStop();
    vaState = VA_SPEAK; needRedraw = true;
  }
  if (vaWsBt) {
    if (vaBtStream) {                                   // sesi sudah jalan: tambahkan langsung, CAM memutar terus tanpa jeda
      uint32_t put = aiStreamAppend(pcm, (uint32_t)bytes);
      vaBtTotal += put;
      if (put < bytes) vaTtsCut = true;
      return;
    }
    if (!vaBtAlloc()) { vaStop = true; return; }
    size_t room = vaBtCap - 44 - vaBtLen;
    size_t n = bytes < room ? bytes : room;
    if (n < bytes) vaTtsCut = true;
    memcpy(vaBtBuf + 44 + vaBtLen, pcm, n); vaBtLen += n;
    vaBtPump(false);
    return;
  }
  if (!vaSpkOpen) {
    if (!spkLiveBegin(VA_TTS_RATE)) { vaSetErr(RPTR("Speaker sedang dipakai / tidak ada")); vaStop = true; return; }
    spkI2S.setTimeout(1000);                            // tunggu DMA (jadi pengatur tempo), jangan buang sampel
    vaSpkOpen = true;
  }
  const int16_t* s = (const int16_t*)pcm;               // vaPcm dari heap_caps_malloc: rata 4 byte
  size_t frames = bytes / 2;
  for (size_t off = 0; off < frames && !vaStop; off += 2400) {
    size_t n = frames - off; if (n > 2400) n = 2400;
    spkWritePcm(s + off, n, 1, VA_TTS_RATE);
  }
}

// ---- mode TWS: audio diputar per potongan (WAV kecil) lewat modul musik ----
// true = modul musik masih memutar / akan memutar potongan sebelumnya
static bool vaBtBusy() {
  if (!vaBtPlaying) return false;
  if (memoPlayActive()) { vaBtStarted = true; return true; }
  if (!vaBtStarted && millis() - vaBtT0 < 4000) return true;     // beri waktu musTask memulai
  vaBtPlaying = false; vaBtStarted = false;
  return false;
}

// AI_STREAM_V1: buka SATU sesi putar begitu penyangga awal terisi (atau saat giliran selesai kalau jawabannya pendek).
// Sebelumnya tiap ~1 dtk audio dikirim sebagai sesi terpisah dan harus menunggu yg lama habis -> ada jeda di tiap sambungan.
static void vaBtPump(bool final) {
  if (!vaWsBt || !vaBtBuf || vaBtStream) return;
  size_t minB = final ? 480 : (size_t)VA_BT_FIRST_MS * 48;   // 24 kHz 16-bit = 48 byte/ms
  if (vaBtLen < minB) return;
  micWriteWavHeader(vaBtBuf, (uint32_t)vaBtLen, VA_TTS_RATE);
  uint32_t pcm = (uint32_t)vaBtLen;
  if (aiBtSelected() && aiPlayRamWavOpen(vaBtBuf, (uint32_t)vaBtCap, (uint32_t)(44 + pcm))) {
    vaBtBuf = nullptr; vaBtCap = 0; vaBtLen = 0;        // buffer sekarang milik modul musik
    vaBtStream = true; vaBtPlaying = true; vaBtStarted = false; vaBtT0 = millis(); vaBtFirst = false; vaBtTotal += pcm;
    vaViaBt = true; vaState = VA_SPEAK; needRedraw = true;
  } else {
    vaBtLen = 0;                                        // gagal dibuka: penyangga dibuang, buffer dipakai ulang
  }
}

// giliran AI selesai: tutup speaker, atau habiskan potongan TWS yang tersisa
static void vaWsTurnEnd() {
  if (vaSpkOpen) { spkLiveEnd(); vaSpkOpen = false; return; }
  if (!vaWsBt) return;
  uint32_t t0 = millis();
  if (!vaBtStream) vaBtPump(true);                      // jawaban pendek (di bawah penyangga awal): buka sesi sekarang
  if (vaBtStream) aiStreamEnd();                        // tidak ada data lagi -> musTask kirim RP_FINISH setelah sisa terkirim
  uint32_t maxMs = (uint32_t)((uint64_t)vaBtTotal / 2 * 1000ULL / VA_TTS_RATE) + 20000u;
  while (vaBtStream && !vaStop && millis() - t0 < maxMs) {
    if (!vaBtBusy()) break;                             // CAM selesai memutar semuanya
    vTaskDelay(pdMS_TO_TICKS(40));
  }
  if (vaStop || vaBtBusy()) memoStopPlay();
  vaBtStream = false; vaBtPlaying = false; vaBtStarted = false; vaBtFirst = true; vaBtTotal = 0; vaBtLen = 0;
}

// =====================================================================
//  WW_LIVE_OVERLAY_V1 -- function calling Gemini Live: toolCall -> antrean perintah HP -> toolResponse
//  Pemindai JSON kecil (sadar string & tingkat kurung) supaya "id"/"name" milik args tidak tertukar.
// =====================================================================
// WW_PARSER_BEGIN
static const char* vaJSkipWs(const char* p) { while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++; return p; }

// p menunjuk '"': kembalikan pointer SESUDAH tanda kutip penutup (nullptr kalau rusak)
static const char* vaJSkipStr(const char* p) {
  if (*p != '"') return nullptr;
  p++;
  while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; p++; }
  return *p == '"' ? p + 1 : nullptr;
}

// p menunjuk '{' atau '[': kembalikan pointer SESUDAH penutupnya (nullptr kalau rusak)
static const char* vaJSkipBlock(const char* p) {
  int depth = 0;
  while (*p) {
    if (*p == '"') { p = vaJSkipStr(p); if (!p) return nullptr; continue; }
    if (*p == '{' || *p == '[') depth++;
    else if (*p == '}' || *p == ']') { depth--; if (depth == 0) return p + 1; }
    p++;
  }
  return nullptr;
}

// nilai milik kunci `key` di TINGKAT-1 objek yang dimulai di o ('{'); pointer ke awal nilai, atau nullptr
static const char* vaJTop(const char* o, const char* key) {
  size_t kl = strlen(key);
  o = vaJSkipWs(o);
  if (*o != '{') return nullptr;
  o++;
  for (;;) {
    o = vaJSkipWs(o);
    if (*o == ',') o = vaJSkipWs(o + 1);
    if (*o != '"') return nullptr;                      // '}' atau rusak
    const char* ks = o + 1;
    const char* ke = vaJSkipStr(o);
    if (!ke) return nullptr;
    size_t len = (size_t)(ke - 1 - ks);
    o = vaJSkipWs(ke);
    if (*o != ':') return nullptr;
    o = vaJSkipWs(o + 1);
    if (len == kl && strncmp(ks, key, kl) == 0) return o;
    if (*o == '"') o = vaJSkipStr(o);
    else if (*o == '{' || *o == '[') o = vaJSkipBlock(o);
    else { while (*o && *o != ',' && *o != '}') o++; }
    if (!o) return nullptr;
  }
}

static bool vaJCopyStr(const char* v, char* out, size_t cap) {      // v menunjuk '"'
  out[0] = 0;
  if (!v || *v != '"') return false;
  v++;
  size_t n = 0;
  while (*v && *v != '"' && n + 1 < cap) { if (*v == '\\' && v[1]) v++; out[n++] = *v++; }
  out[n] = 0;
  return n > 0;
}

static bool vaJCopyBlock(const char* v, char* out, size_t cap) {    // v menunjuk '{'
  out[0] = 0;
  if (!v || *v != '{') return false;
  const char* e = vaJSkipBlock(v);
  if (!e) return false;
  size_t n = (size_t)(e - v);
  if (n + 1 > cap) return false;
  memcpy(out, v, n); out[n] = 0;
  return true;
}
// WW_PARSER_END

// terima toolCall dari server: setiap panggilan phone_action -> antrean perintah (dijalankan loop utama),
// lalu SATU toolResponse berisi semua hasilnya dikirim segera (model lanjut bicara tanpa menunggu aksi selesai).
static void vaWsToolCall() {
  const char* tc = strstr(vaWsRx, "\"toolCall\"");
  if (!tc) return;
  Serial.printf("[WakeOv] pesan toolCall diterima (%u byte)\n", (unsigned)vaWsRxLen);   // WW_LIVE_DIAG_V1
  const char* fc = strstr(tc, "\"functionCalls\"");
  if (!fc) return;
  const char* p = vaJSkipWs(fc + 15);
  if (*p != ':') return;
  p = vaJSkipWs(p + 1);
  if (*p != '[') return;
  p++;
  int n = snprintf(vaWsJs, VA_WS_JS_MAX, "{\"toolResponse\":{\"functionResponses\":[");
  int cnt = 0;
  char id[64], nm[32], args[340];
  for (int guard = 0; guard < 6; guard++) {
    p = vaJSkipWs(p);
    if (*p == ',') p = vaJSkipWs(p + 1);
    if (*p != '{') break;
    const char* oe = vaJSkipBlock(p);
    if (!oe) break;
    vaJCopyStr(vaJTop(p, "id"), id, sizeof(id));
    vaJCopyStr(vaJTop(p, "name"), nm, sizeof(nm));
    bool hasArgs = vaJCopyBlock(vaJTop(p, "args"), args, sizeof(args));
    p = oe;
    for (char* q = id; *q; q++) if (!(isalnum((unsigned char)*q) || *q == '-' || *q == '_' || *q == '.' || *q == ':')) *q = '_';
    for (char* q = nm; *q; q++) if (!(isalnum((unsigned char)*q) || *q == '_')) *q = '_';
    bool ok = false;
    if (strcmp(nm, "phone_action") == 0 && hasArgs) {
      uint32_t w0 = millis();
      while (nyxCmdReady && millis() - w0 < 400) vTaskDelay(pdMS_TO_TICKS(10));   // antrean masih dipakai panggilan sebelumnya
      for (char* q = args; *q; q++) if (*q == '\n' || *q == '\r' || *q == '\t') *q = ' ';   // WW_ARGS_FLAT_V1: JSON args multi-baris bikin nyxVoiceExtract() gagal
      String cmd = String("@@CMD ") + args;
      ok = nyxVoiceExtract(cmd);
    }
    Serial.printf("[WakeOv] toolCall %s args=%s -> %s\n", nm, hasArgs ? args : "(kosong)", ok ? "diantrekan" : "GAGAL");   // WW_LIVE_DIAG_V1
    n += snprintf(vaWsJs + n, VA_WS_JS_MAX - n, "%s{\"id\":\"%s\",\"name\":\"%s\",\"response\":{\"result\":\"%s\"}}",
                  cnt ? "," : "", id, nm[0] ? nm : "phone_action", ok ? "ok" : RPTR("gagal"));
    cnt++;
    if (n > VA_WS_JS_MAX - 220) break;
  }
  if (!cnt) return;
  n += snprintf(vaWsJs + n, VA_WS_JS_MAX - n, "]}}");
  vaWsSend(1, (const uint8_t*)vaWsJs, (size_t)n);
}

static void vaWsHandleMsg() {
  const char* m = vaWsRx;
  if (strstr(m, "\"setupComplete\"")) vaWsReady = true;
  if (strstr(m, "\"goAway\"")) vaSetErr(RPTR("Sesi hampir habis, mulai lagi"));
  if (strstr(m, "\"toolCall\"")) vaWsToolCall();   // WW_LIVE_OVERLAY_V1
  vaWsTranscript("inputTranscription",  vaUserBuf,  sizeof(vaUserBuf));
  vaWsTranscript("outputTranscription", vaReplyBuf, sizeof(vaReplyBuf));
  const char* k = m;
  while ((k = strstr(k, "\"inlineData\"")) != nullptr) {          // bisa lebih dari satu part per pesan
    k += 12;
    const char* d = strstr(k, "\"data\"");
    if (!d) break;
    d += 6;
    const char* b = strchr(d, '"');
    if (!b) break;
    b++;
    const char* e = strchr(b, '"');
    size_t n = e ? (size_t)(e - b) : strlen(b);
    n &= ~(size_t)3;
    size_t olen = 0;
    if (n >= 4 && n / 4 * 3 <= vaPcmCap &&
        mbedtls_base64_decode(vaPcm, vaPcmCap, &olen, (const unsigned char*)b, n) == 0 && olen > 0) {
      vaWsPlay(vaPcm, olen);
    }
    if (vaStop) return;
    k = e ? e : b + n;
  }
  if (vaJBool(m, "turnComplete") && !strstr(m, "\"IN_PROGRESS\"")) vaWsTurnDone = true;   // VA_VOICE_PICK_V1: model Pikir bisa mengirim turnComplete saat masih berpikir
}

// VA_VOICE_PICK_V1: model 3.8 memakai endpoint v1alpha (sesuai dokumentasi Google); model lain tetap v1beta seperti sebelumnya.
static const char* vaWsPath() {
  if (strncmp(vaLiveModelId, "gemini-3.8", 10) == 0)
    return "/ws/google.ai.generativelanguage.v1alpha.GenerativeService.BidiGenerateContent";
  return VA_WS_PATH;
}

// WW_LIVE_OVERLAY_V1: bagian akhir pesan setup = tools (phone_action [+ googleSearch]) lalu penutup "}}".
// Ditambahkan ke vaWsJs yang sudah berisi awal setup. Nama app diambil dari apps[] supaya Gemini memakai nama yang PERSIS.
static int vaSApp(int n, const char* s) {
  int l = (int)strlen(s);
  if (n < 0 || n + l + 1 >= VA_WS_JS_MAX - 8) return n;
  memcpy(vaWsJs + n, s, (size_t)l); n += l; vaWsJs[n] = 0;
  return n;
}
static int vaSAppEsc(int n, const char* s, int reserve) {
  for (; *s && n + 8 < VA_WS_JS_MAX - reserve; s++) {
    unsigned char c = (unsigned char)*s;
    if (c < 0x20) continue;
    if (c == '"' || c == '\\') vaWsJs[n++] = '\\';
    vaWsJs[n++] = (char)c;
  }
  vaWsJs[n] = 0;
  return n;
}
static int vaWsSetupTail(int n) {
  bool tools = false;
#if VA_LIVE_TOOLS
  n = vaSApp(n,
    ",\"tools\":[{\"functionDeclarations\":[{\"name\":\"phone_action\","
    "\"description\":\"Jalankan SATU aksi di HP. Panggil setiap pengguna meminta aksi (buka app, timer, musik, volume, kecerahan, wifi, dll). "
    "Jangan dipanggil untuk pertanyaan biasa.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"a\":{\"type\":\"STRING\",\"description\":\"Jenis aksi: open, timer, stopwatch, music, volume, brightness, wifi, bluetooth, airplane, dnd, "
    "silent, theme, rotate, led, note, pomodoro, notif, screenshot, lock, home, back\"},"
    "\"app\":{\"type\":\"STRING\",\"description\":\"a=open: nama app PERSIS dari daftar: ");
  for (int i = 0; i < APP_COUNT; i++) {
    if (strcmp(apps[i].name, "Atur Home") == 0) continue;
    n = vaSAppEsc(n, apps[i].name, 1800);
    n = vaSApp(n, ", ");
  }
  n = vaSApp(n,
    "\"},"
    "\"op\":{\"type\":\"STRING\",\"description\":\"timer: cancel. stopwatch: start|stop|reset. music: play|pause|next|prev|shuffle. "
    "wifi/bluetooth/airplane/dnd/silent/led: on|off (led juga rainbow). theme: next. rotate: portrait|landscape. "
    "note: add|replace|clear|open. pomodoro: start|pause|reset|skip. notif: clear\"},"
    "\"sec\":{\"type\":\"INTEGER\",\"description\":\"timer: durasi detik 1-86400\"},"
    "\"val\":{\"type\":\"INTEGER\",\"description\":\"volume 0-100, brightness 10-100, led terang 1-100 (nilai pasti)\"},"
    "\"delta\":{\"type\":\"INTEGER\",\"description\":\"volume -100..100, brightness -90..90 (naik/turun relatif)\"},"
    "\"name\":{\"type\":\"STRING\",\"description\":\"music play: judul lagu; theme: nama tema\"},"
    "\"color\":{\"type\":\"STRING\",\"description\":\"led: merah|hijau|biru|kuning|ungu|putih|oranye|pink|cyan\"},"
    "\"text\":{\"type\":\"STRING\",\"description\":\"note: isi catatan, maks 250 huruf\"},"
    "\"focus\":{\"type\":\"INTEGER\",\"description\":\"pomodoro: 15, 25, 45 atau 50 menit\"}"
    "},\"required\":[\"a\"]}}]}");
  tools = true;
#endif
  if (vaSearchOn) n = vaSApp(n, tools ? ",{\"googleSearch\":{}}" : ",\"tools\":[{\"googleSearch\":{}}");   // VA_SEARCH_V1
  if (tools || vaSearchOn) n = vaSApp(n, "]");
  n = vaSApp(n, "}}");
  return n;
}

// ---- koneksi: TLS + handshake HTTP Upgrade + pesan setup ----
static bool vaWsConnect() {
  nasaWaitForHeap();                                    // guard RAM internal sebelum TLS
  vaWc = new WiFiClientSecure();
  if (!vaWc) { vaSetErr(RPTR("RAM tidak cukup (TLS)")); return false; }
  vaWc->setInsecure();
  vaWc->setTimeout(25000);
  if (!vaWc->connect(VA_WS_HOST, 443)) { vaSetErr(RPTR("Gagal terhubung ke Gemini")); return false; }
  if (vaStop) return false;

  uint8_t kr[16]; for (int i = 0; i < 16; i++) kr[i] = (uint8_t)esp_random();
  char key[32]; size_t kl = 0;
  mbedtls_base64_encode((unsigned char*)key, sizeof(key) - 1, &kl, kr, 16); key[kl] = 0;
  int n = snprintf(vaWsJs, VA_WS_JS_MAX,
    "GET %s?key=%s HTTP/1.1\r\nHost: " VA_WS_HOST "\r\nUpgrade: websocket\r\n"
    "Connection: Upgrade\r\nSec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n",
    vaWsPath(), geminiApiKey.c_str(), key);
  if (vaWc->write((const uint8_t*)vaWsJs, (size_t)n) != (size_t)n) { vaSetErr(RPTR("Gagal kirim handshake")); return false; }

  char hb[600]; int hl = 0; hb[0] = 0;
  uint32_t t0 = millis();
  while (millis() - t0 < 10000 && !vaStop) {            // baca byte per byte: jangan sampai menelan frame pertama
    if (vaWc->available() > 0) {
      int c = vaWc->read();
      if (c < 0) continue;
      if (hl < (int)sizeof(hb) - 1) { hb[hl++] = (char)c; hb[hl] = 0; }
      if (hl >= 4 && memcmp(hb + hl - 4, "\r\n\r\n", 4) == 0) break;
    } else if (!vaWc->connected()) break;
    else vTaskDelay(pdMS_TO_TICKS(5));
  }
  if (vaStop) return false;
  if (strncmp(hb, "HTTP/1.1 101", 12) != 0) {
    char m[40]; int code = hl > 12 ? atoi(hb + 9) : -1;
    snprintf(m, sizeof(m), RPTR("Live gagal (HTTP %d)"), code);
    vaSetErr(m); return false;
  }

  n = snprintf(vaWsJs, VA_WS_JS_MAX,
    "{\"setup\":{\"model\":\"models/%s\","
    "\"generationConfig\":{\"responseModalities\":[\"AUDIO\"],\"speechConfig\":{\"voiceConfig\":"
    "{\"prebuiltVoiceConfig\":{\"voiceName\":\"%s\"}}}},"
    "\"systemInstruction\":{\"parts\":[{\"text\":\"" VA_LIVE_PROMPT2 "\"}]},"
    "\"inputAudioTranscription\":{},\"outputAudioTranscription\":{}", vaLiveModelId, vaVoiceName);
  n = vaWsSetupTail(n);   // WW_LIVE_OVERLAY_V1: tools phone_action (+ VA_SEARCH_V1 googleSearch) lalu penutup
  if (!vaWsSend(1, (const uint8_t*)vaWsJs, (size_t)n)) { vaSetErr(RPTR("Gagal kirim setup")); return false; }

  vaWsReady = false;
  t0 = millis();
  while (!vaWsReady && !vaStop && millis() - t0 < 10000) {
    int r = vaWsPoll();
    if (r < 0) { if (!vaErrBuf[0]) vaSetErr(RPTR("Koneksi putus saat setup")); return false; }
    if (r == 1) vaWsHandleMsg(); else vTaskDelay(pdMS_TO_TICKS(10));
  }
  if (!vaWsReady) { if (!vaStop && !vaErrBuf[0]) vaSetErr(RPTR("Setup Live tidak dijawab")); return false; }
  return true;
}

static void vaWsClose() {
  if (vaWc) {
    if (vaWsTx && vaWc->connected()) { uint8_t cc[2] = { 0x03, 0xE8 }; vaWsSend(8, cc, 2); }
    vaWc->stop();
    delete vaWc; vaWc = nullptr;
  }
  if (vaSpkOpen) { spkLiveEnd(); vaSpkOpen = false; }
  if (vaBtStream) { aiStreamEnd(); memoStopPlay(); vaBtStream = false; }   // AI_STREAM_V1: sesi putus di tengah jawaban -> jangan biarkan CAM menunggu data
  vaWsMicStop();
  vaWsFreeAll();
}

// satu putaran tanya-jawab di sambungan yang sudah siap.
// true = selesai normal & sambungan boleh dipertahankan (bukan Auto); false = sesi harus ditutup.
// WW_LIVE_CAPTURE_V1: kirim rekaman penyangga task wake word. Berulang sampai hampir menyusul waktu nyata,
// lalu penyangga dihentikan dan mic dipindah ke sini. true = di dalamnya ada suara.
static bool vaFlushWakeCapture() {
  int16_t* b = wakeCaptureBuf();
  int n = wakeCaptureCount();
  if (!b || n <= 0) { wakeCaptureStop(); return false; }
  int sent = 0, peak = 0;
  for (int guard = 0; guard < 10 && !vaStop; guard++) {
    for (int off = sent; off < n; off += VA_WS_CHUNK) {
      int c = n - off; if (c > VA_WS_CHUNK) c = VA_WS_CHUNK;
      for (int i = 0; i < c; i++) { int a = b[off + i]; if (a < 0) a = -a; if (a > peak) peak = a; }
      vaWsSendAudio(b + off, (size_t)c);
    }
    sent = n;
    int cur = wakeCaptureCount();
    if (cur - sent < 800) break;                         // tinggal < 50 ms
    n = cur;
  }
  wakeCaptureStop();
  int fin = wakeCaptureCount();
  for (int off = sent; off < fin; off += VA_WS_CHUNK) {
    int c = fin - off; if (c > VA_WS_CHUNK) c = VA_WS_CHUNK;
    for (int i = 0; i < c; i++) { int a = b[off + i]; if (a < 0) a = -a; if (a > peak) peak = a; }
    vaWsSendAudio(b + off, (size_t)c);
  }
  return peak >= MIC_SILENCE_THRESHOLD;
}

static bool vaLiveTurns() {
  vaWsBt = aiBtSelected(); vaViaBt = vaWsBt; vaTtsCut = false;
  vaBtStream = false; vaBtPlaying = false; vaBtStarted = false; vaBtFirst = true; vaBtTotal = 0; vaBtLen = 0;
  vaWsSpoke = false; vaWsTurnDone = false; vaWsNewTurn = true; vaWsAny = false; vaWsMicOn = false;
  vaUserBuf[0] = 0; vaReplyBuf[0] = 0; vaFinishRec = false; vaErrBuf[0] = 0;
  bool preHeard = vaFlushWakeCapture();                  // WW_LIVE_CAPTURE_V1: audio sejak kata kunci (0 bila sambungan sudah siaga)
  wakeYieldMic(8000);
  vaWsMicStart();
  if (preHeard) { vaWsHeard = true; vaWsLastLoud = millis(); }
  vaState = VA_LISTEN; needRedraw = true;
  uint32_t lastYield = millis();
  bool keep = false;

  while (!vaStop) {
    uint32_t now = millis();
    if (vaWsMicOn) {
      if (vaFinishRec) {                                // ketuk = selesai bicara: beri hening + tutup aliran audio
        vaFinishRec = false;
        memset(vaAcc, 0, sizeof(vaAcc));
        for (int i = 0; i < 8; i++) vaWsSendAudio(vaAcc, VA_WS_CHUNK);
        static const char kEnd[] = "{\"realtimeInput\":{\"audioStreamEnd\":true}}";
        vaWsSend(1, (const uint8_t*)kEnd, sizeof(kEnd) - 1);
        vaWsMicStop();
        vaWsWaitT0 = now; vaState = VA_THINK; needRedraw = true;
      } else {
        int peak = vaWsMicStep();
        now = millis();
        if (peak >= MIC_SILENCE_THRESHOLD) {
          vaWsHeard = true; vaWsLastLoud = now;
          if (vaState != VA_LISTEN) { vaState = VA_LISTEN; needRedraw = true; }
        } else if (vaWsHeard && vaState == VA_LISTEN && now - vaWsLastLoud > 700) {
          vaState = VA_THINK; needRedraw = true;        // hening cukup lama: tampilkan "memikirkan"
        }
        if (now - lastYield > 3000) { wakeYieldMic(8000); lastYield = now; }
        if (!vaWsHeard && now - vaWsListenT0 > (uint32_t)VA_WS_IDLE_MS) {
          if (!vaWsAny) vaSetErr(RPTR("Tidak ada suara terdengar"));
          break;
        }
        if (vaWsHeard && !vaWsSpoke && now - vaWsLastLoud > (uint32_t)VA_WS_REPLY_MS) { vaSetErr(RPTR("AI tidak menjawab")); break; }
      }
    } else {
      vTaskDelay(pdMS_TO_TICKS(8));
      if (!vaWsSpoke && now - vaWsWaitT0 > (uint32_t)VA_WS_REPLY_MS) { vaSetErr(RPTR("AI tidak menjawab")); break; }
    }

    if (vaWsBt && vaWsSpoke) vaBtPump(false);          // potongan TWS berikutnya begitu yang lama selesai
    int r;
    while ((r = vaWsPoll()) == 1) { vaWsHandleMsg(); if (vaStop) break; }
    if (r < 0) { if (!vaStop && !vaErrBuf[0]) vaSetErr(RPTR("Koneksi terputus")); break; }
    if (vaStop) break;

    if (vaWsTurnDone) {
      vaWsTurnDone = false;
      if (vaWsSpoke) {
        vaWsTurnEnd(); vaWsSpoke = false; vaWsAny = true; vaWsNewTurn = true;
        if (vaStop) break;
        if (!vaAuto) { keep = true; break; }            // bukan Auto: satu tanya-jawab, sambungan tetap siaga
        vTaskDelay(pdMS_TO_TICKS(300));                 // jeda: jangan merekam gema speaker
        vaWsMicStart(); vaState = VA_LISTEN; needRedraw = true;
      } else if (!vaWsMicOn) {                          // giliran selesai tanpa suara: dengarkan lagi
        vaWsMicStart(); vaState = VA_LISTEN; needRedraw = true;
      }
    }
  }
  vaWsMicStop();
  wakeResumeMic();   // WW_LIVE_OVERLAY_V1: mic sudah lepas, wake word jalan lagi tanpa menunggu 8 dtk
  return keep;
}

// sesi Live: sambung dulu (saat app dibuka), siaga menunggu ketukan mik, lalu tanya-jawab.
// Sambungan dipertahankan antar tanya-jawab (konteks percakapan ikut terjaga).
static void vaLiveSession() {
  vaWsBt = aiBtSelected(); vaViaBt = vaWsBt;
  vaWsSpoke = false; vaWsTurnDone = false; vaWsMicOn = false;
  vaState = vaGo ? VA_THINK : VA_IDLE; needRedraw = true;   // sudah diketuk = "memikirkan" selama menyambung
  if (!vaGo) {                                          // sambung-duluan: jangan rebutan CPU dengan animasi buka app
    vTaskPrioritySet(NULL, 1);
    vTaskDelay(pdMS_TO_TICKS(800));
    if (vaStop) return;
  }
  if (!vaWsAlloc()) { vaSetErr(RPTR("RAM tidak cukup (sesi)")); return; }
  vTaskPrioritySet(NULL, 1);                            // handshake TLS makan CPU lama: jangan menyalip UI
  bool conOk = vaWsConnect();
  vTaskPrioritySet(NULL, 2);
  if (!conOk) { vaWsClose(); return; }
  for (;;) {
    vaWarm = true;
    uint32_t t0 = millis();
    bool lost = false;
    while (!vaGo && !vaStop) {                          // siaga: layani ping server, tunggu ketukan
      int r = vaWsPoll();
      if (r < 0) { lost = true; break; }
      if (r == 1 && strstr(vaWsRx, "\"goAway\"")) { lost = true; break; }
      if (millis() - t0 > (uint32_t)(vaOvWarmWanted() ? VA_OV_WARM_MS : VA_WS_WARM_MS)) { lost = true; break; }   // WW_LIVE_OVERLAY_V1
      vTaskDelay(pdMS_TO_TICKS(20));
    }
    vaWarm = false;
    if (vaStop) break;
    if (lost) {
      if (vaGo) vaSetErr(RPTR("Koneksi terputus, ketuk lagi"));
      else vaErrBuf[0] = 0;                             // putus saat siaga: diam-diam, ketukan berikut menyambung ulang
      break;
    }
    vaGo = false;
    if (!vaLiveTurns()) break;
    vaState = VA_IDLE; needRedraw = true;
  }
  vaWsClose();
}

static void vaTaskFnRest(void*);                        // alur REST lama (dipakai kalau -DVA_USE_WS=0)

static void vaTaskFn(void* p) {
#if VA_USE_WS
  (void)p;
  vaLiveSession();
  wakeCaptureStop();   // WW_LIVE_CAPTURE_V1
  wakeResumeMic();   // WW_LIVE_OVERLAY_V1
  vaWarm = false; vaGo = false;
  vaState = VA_IDLE; vaLevel = 0.f; needRedraw = true;
  vaTaskH = NULL;
  vTaskDelete(NULL);
#else
  vaTaskFnRest(p);
#endif
}

// mulai task sesi. go=true: pengguna sudah mengetuk mik; go=false: sambung dulu & siaga (saat app dibuka)
static bool vaStartTask(bool go) {
  vaStop = false; vaFinishRec = false; vaErrBuf[0] = 0;
  vaGo = go; vaWarm = false;
  vaState = go ? VA_THINK : VA_IDLE;
  BaseType_t ok = createTaskPsramStackPrio(vaTaskFn, "vaTask", 20480, NULL, &vaStack, &vaTCB, &vaTaskH, 1, 2);
  if (ok != pdPASS) { vaState = VA_IDLE; vaTaskH = NULL; vaGo = false; return false; }
  needRedraw = true;
  return true;
}

// ---- satu sesi percakapan (task), alur REST lama ----
static void vaTaskFnRest(void*) {
  int empty = 0;
  for (;;) {
    if (vaStop) break;
    vaFinishRec = false; vaErrBuf[0] = 0;
    vaState = VA_LISTEN; needRedraw = true;
    uint8_t rc = vaRecord();
    if (rc == 3 || rc == 2) break;
    if (rc == 1) {
      if (vaAuto && ++empty < 2) continue;              // sekali tidak ada suara: dengarkan lagi
      vaSetErr(RPTR("Tidak ada suara terdengar"));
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

static void vaTimerCb(TimerHandle_t) { if (vaState != VA_IDLE || curScreen() == SCR_VOICEAI) needRedraw = true; }   // PET_FACE_V1: wajah pet tetap bergerak saat santai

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
  nyxAaArc(s, cx, cy - 4, 9, 11, 0.0f, 180.0f, ic);
  s.fillRect(cx - 1, cy + 7, 3, 6, ic);
  s.fillRect(cx - 6, cy + 13, 13, 2, ic);
}

// =====================================================================
//  VA_VOICE_PICK_V1 -- layar "Pilih suara": tab Wanita | Pria | Model. Ukuran & posisi dihitung dari SCR_W / SCR_H
//  (portrait & landscape), fungsi rect yang sama dipakai menggambar dan menyentuh supaya tidak bergeser.
// =====================================================================
static int  vaPkCols()   { int c = (SCR_W - 16 + 6) / 86; return c < 2 ? 2 : c; }
static int  vaPkChipW(int cols) { return (SCR_W - 16 - (cols - 1) * 6) / cols; }
static int  vaPkTop()    { return 76; }
static int  vaPkBottom() { return SCR_H - 32; }        // sisakan strip home bar di dasar layar
static int  vaPkRows()   { int r = (vaPkBottom() - 26 - vaPkTop() + 5) / 27; return r < 1 ? 1 : r; }
static int  vaPkPer()    { return vaPkCols() * vaPkRows(); }
static int  vaPkCnt(int tab)   { return tab == 0 ? VA_VOICE_NF : VA_VOICE_N - VA_VOICE_NF; }
static int  vaPkPages(int tab) { int per = vaPkPer(); return (vaPkCnt(tab) + per - 1) / per; }
static int  vaPkPageNow() { int p = vaPkPages(vaPickTab); if (p < 1) p = 1; return vaPickPage >= p ? p - 1 : (int)vaPickPage; }

static void vaPkOpenRect(int* x, int* y, int* w, int* h) { *w = 90; *h = 20; *x = SCR_W - 8 - 90; *y = 24; }   // chip nama suara / "Selesai"
static void vaPkTabRect(int i, int* x, int* y, int* w, int* h) { int tw = (SCR_W - 16 - 12) / 3; *w = tw; *h = 20; *x = 8 + i * (tw + 6); *y = 48; }
static void vaPkVoiceRect(int i, int* x, int* y, int* w, int* h) {
  int cols = vaPkCols(); *w = vaPkChipW(cols); *h = 22;
  *x = 8 + (i % cols) * (*w + 6); *y = vaPkTop() + (i / cols) * 27;
}
static void vaPkPrevRect(int* x, int* y, int* w, int* h) { *w = 44; *h = 20; *x = 8; *y = vaPkBottom() - 22; }
static void vaPkNextRect(int* x, int* y, int* w, int* h) { *w = 44; *h = 20; *x = SCR_W - 8 - 44; *y = vaPkBottom() - 22; }
static void vaPkLmRect(int i, int* x, int* y, int* w, int* h) {
  int cw = (SCR_W - 16 - 6) / 2; *w = cw; *h = 22; *x = 8 + (i % 2) * (cw + 6); *y = vaPkTop() + 12 + (i / 2) * 27;
}
static void vaPkTmRect(int i, int* x, int* y, int* w, int* h) {
  int cw = (SCR_W - 16 - 12) / 3; *w = cw; *h = 22; *x = 8 + i * (cw + 6); *y = vaPkTop() + 12 + 54 + 18;
}
static void vaPkSeRect(int* x, int* y, int* w, int* h) {   // VA_SEARCH_V1: chip saklar pencarian, di bawah catatan model
  int tx, ty, tw, th; vaPkTmRect(0, &tx, &ty, &tw, &th);
  *x = 8; *y = ty + th + 32; *w = SCR_W - 16; *h = 22;
}
static bool vaPkHit(int x, int y, int rx, int ry, int rw, int rh) { return x >= rx && x < rx + rw && y >= ry - 2 && y < ry + rh + 2; }

static void vaPkOpen() {
  vaPick = true; vaPickPage = 0;
  int vi = vaTableFind(VA_VOICES, VA_VOICE_N, vaVoiceName);
  vaPickTab = (vi >= VA_VOICE_NF) ? 1 : 0;
  if (vi >= 0) vaPickPage = (uint8_t)((vi >= VA_VOICE_NF ? vi - VA_VOICE_NF : vi) / vaPkPer());   // buka di halaman suara yang dipakai
  vibTap(); needRedraw = true;
}

static void vaPkClose() {
  vaPick = false;
#if VA_USE_WS
  if (!vaTaskH) {                                        // sambungan Live yang tadi ditutup dibuka lagi dengan pilihan baru
    geminiApiKey.trim();
    if (geminiApiKey.length() > 0 && geminiApiKey != "YOUR_GEMINI_API_KEY_HERE" && WiFi.status() == WL_CONNECTED) vaStartTask(false);
  }
#endif
  vibTap(); needRedraw = true;
}

static void vaPkChanged() {
  vaPrefsSave();                                         // dipanggil dari loop utama (UI), bukan dari task
  if (vaTaskH && vaWarm && vaState == VA_IDLE) vaStop = true;   // sambungan siaga memakai pilihan lama: tutup, dibuka ulang saat layar ditutup
  showToast(RPTR("Tersimpan")); vibTap(); needRedraw = true;
}

static void vaPkNote(LGFX_Sprite& s, int y, const char* t) {   // satu baris teks kecil, dipotong dengan ".."
  char b[64]; int maxc = (SCR_W - 16) / 6; if (maxc > 60) maxc = 60;
  int n = (int)strlen(t);
  if (n > maxc) { n = maxc - 2; memcpy(b, t, (size_t)n); b[n++] = '.'; b[n++] = '.'; } else memcpy(b, t, (size_t)n);
  b[n] = 0;
  s.setCursor(8, y); s.print(b);
}

static void vaPkDraw(LGFX_Sprite& s) {
  iosTitle(s, 8, 26, RPTR("Pilih suara"));
  int x, y, w, h;
  vaPkOpenRect(&x, &y, &w, &h); vaChip(s, x, y, w, h, RPTR("Selesai"), true);
  for (int i = 0; i < 3; i++) {
    vaPkTabRect(i, &x, &y, &w, &h);
    vaChip(s, x, y, w, h, i == 0 ? RPTR("Wanita") : (i == 1 ? RPTR("Pria") : RPTR("Model")), vaPickTab == i);
  }
  if (vaPickTab < 2) {
    int base = vaPickTab == 0 ? 0 : VA_VOICE_NF, cnt = vaPkCnt(vaPickTab), per = vaPkPer();
    int pages = vaPkPages(vaPickTab), pg = vaPkPageNow();
    for (int i = 0; i < per; i++) {
      int li = pg * per + i; if (li >= cnt) break;
      const char* nm = VA_VOICES[base + li];
      vaPkVoiceRect(i, &x, &y, &w, &h);
      vaChip(s, x, y, w, h, nm, strcmp(nm, vaVoiceName) == 0);
    }
    if (pages > 1) {
      vaPkPrevRect(&x, &y, &w, &h); vaChip(s, x, y, w, h, "<", false);
      vaPkNextRect(&x, &y, &w, &h); vaChip(s, x, y, w, h, ">", false);
      char pb[24]; snprintf(pb, sizeof(pb), "%d/%d", pg + 1, pages);
      s.setTextColor(T().subtext);
      s.setCursor((SCR_W - s.textWidth(pb)) / 2, vaPkBottom() - 22 + 6); s.print(pb);
    }
  } else {
    s.setTextColor(T().subtext);
    s.setCursor(8, vaPkTop()); s.print(RPTR("Model percakapan Live"));
    for (int i = 0; i < VA_LM_N; i++) {
      vaPkLmRect(i, &x, &y, &w, &h);
      vaChip(s, x, y, w, h, VA_LM_LABEL[i], strcmp(VA_LM_ID[i], vaLiveModelId) == 0);
    }
    vaPkTmRect(0, &x, &y, &w, &h);
    s.setTextColor(T().subtext);
    s.setCursor(8, y - 12); s.print(RPTR("Model suara jawaban AI Chat"));
    for (int i = 0; i < VA_TM_N; i++) {
      vaPkTmRect(i, &x, &y, &w, &h);
      vaChip(s, x, y, w, h, VA_TM_LABEL[i], strcmp(VA_TM_ID[i], vaTtsModelId) == 0);
    }
    vaPkTmRect(0, &x, &y, &w, &h);
    s.setTextColor(T().text);
    vaPkNote(s, y + h + 8, vaLiveModelId);
    s.setTextColor(T().subtext);
    vaPkNote(s, y + h + 18, RPTR("Dipakai di sambungan Live berikutnya"));
    vaPkSeRect(&x, &y, &w, &h);                          // VA_SEARCH_V1
    vaChip(s, x, y, w, h, vaSearchOn ? RPTR("Pencarian internet: Nyala") : RPTR("Pencarian internet: Mati"), vaSearchOn);
    s.setTextColor(T().subtext);
    vaPkNote(s, y + h + 8, RPTR("Free tier: kuota bisa 0, sambungan putus"));
  }
  drawBack(s);
  drawToast(s);
}

static void vaPkTouch(int x, int y) {
  if (isBack(x, y)) { vaPkClose(); return; }
  int rx, ry, rw, rh;
  vaPkOpenRect(&rx, &ry, &rw, &rh);
  if (vaPkHit(x, y, rx, ry, rw, rh + 4)) { vaPkClose(); return; }
  for (int i = 0; i < 3; i++) {
    vaPkTabRect(i, &rx, &ry, &rw, &rh);
    if (vaPkHit(x, y, rx, ry, rw, rh + 4)) {
      if (vaPickTab != i) { vaPickTab = (uint8_t)i; vaPickPage = 0; vibTap(); needRedraw = true; }
      return;
    }
  }
  if (vaPickTab < 2) {
    int base = vaPickTab == 0 ? 0 : VA_VOICE_NF, cnt = vaPkCnt(vaPickTab), per = vaPkPer();
    int pages = vaPkPages(vaPickTab), pg = vaPkPageNow();
    if (pages > 1) {
      vaPkPrevRect(&rx, &ry, &rw, &rh);
      if (vaPkHit(x, y, rx, ry, rw, rh)) { vaPickPage = (uint8_t)((pg + pages - 1) % pages); vibTap(); needRedraw = true; return; }
      vaPkNextRect(&rx, &ry, &rw, &rh);
      if (vaPkHit(x, y, rx, ry, rw, rh)) { vaPickPage = (uint8_t)((pg + 1) % pages); vibTap(); needRedraw = true; return; }
    }
    for (int i = 0; i < per; i++) {
      int li = pg * per + i; if (li >= cnt) break;
      vaPkVoiceRect(i, &rx, &ry, &rw, &rh);
      if (vaPkHit(x, y, rx, ry, rw, rh)) {
        if (strcmp(vaVoiceName, VA_VOICES[base + li]) != 0) { strcpy(vaVoiceName, VA_VOICES[base + li]); vaPkChanged(); }
        return;
      }
    }
  } else {
    for (int i = 0; i < VA_LM_N; i++) {
      vaPkLmRect(i, &rx, &ry, &rw, &rh);
      if (vaPkHit(x, y, rx, ry, rw, rh)) {
        if (strcmp(vaLiveModelId, VA_LM_ID[i]) != 0) { strcpy(vaLiveModelId, VA_LM_ID[i]); vaPkChanged(); }
        return;
      }
    }
    for (int i = 0; i < VA_TM_N; i++) {
      vaPkTmRect(i, &rx, &ry, &rw, &rh);
      if (vaPkHit(x, y, rx, ry, rw, rh)) {
        if (strcmp(vaTtsModelId, VA_TM_ID[i]) != 0) { strcpy(vaTtsModelId, VA_TM_ID[i]); vaPkChanged(); }
        return;
      }
    }
    vaPkSeRect(&rx, &ry, &rw, &rh);                      // VA_SEARCH_V1
    if (vaPkHit(x, y, rx, ry, rw, rh)) { vaSearchOn = !vaSearchOn; vaPkChanged(); return; }
  }
}

void drawVoiceAi(LGFX_Sprite& s) {
  const bool blur = !vaPick && drawBlurBackdrop(s, 150);   // PET_FACE_V1: seluruh latar buram (salinan buram siap pakai)
  if (!blur) { if (wallpaperReady) wallpaperImg.pushSprite(&s, 0, 0); else iosBackdrop(s); }
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  s.setTextWrap(false, false);
  if (vaPick) { vaPkDraw(s); return; }                   // VA_VOICE_PICK_V1
  iosTitle(s, 8, 26, RPTR("Suara AI"));
  {                                                      // label output: TWS atau speaker
    const char* ot = aiBtSelected() ? "TWS" : "SPK";
    s.setTextColor(aiBtSelected() ? (uint16_t)T().good : (uint16_t)T().subtext);
    int ox, oy, ow, oh; vaPkOpenRect(&ox, &oy, &ow, &oh);   // VA_VOICE_PICK_V1: chip nama suara; label TWS/SPK bergeser ke kirinya
    s.setCursor(ox - 8 - s.textWidth(ot), 30); s.print(ot);
    vaChip(s, ox, oy, ow, oh, vaVoiceName, false);
  }

  uint8_t st = vaState;
  int cx = vaMicCx(), cy = vaMicCy(), r = vaMicR();
  uint16_t acc = T().accent;

  // kartu percakapan
  int cardX = 8, cardY = 44, cardW = SCR_W - 16, cardH = (cy - r - 10) - cardY;
  if (cardH > 24) {
    const uint16_t dimCol = blur ? (uint16_t)0xC618 : (uint16_t)T().subtext;   // PET_FACE_V1: tanpa kartu; teks terang di latar buram
    const uint16_t txtCol = blur ? (uint16_t)0xFFFF : (uint16_t)T().text;
    const int faceH = min(128, cardH * 68 / 100);         // PET_FACE_V1
    vaPetDraw(s, cardX, cardY + 4, cardW, faceH, (int)st, vaLevel, st == VA_IDLE && vaErrBuf[0], vaReplyBuf);
    int tx = cardX + 10, ty = cardY + faceH + 10, maxCh = (cardW - 20) / 6;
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
      int ul = left >= 5 ? 2 : 1;                        // PET_FACE_V1: ruang teks di bawah wajah
      s.setTextColor(dimCol); s.setCursor(tx, ty); s.print(RPTR("Kamu:"));
      int n = vaWrap(s, vaUserBuf, tx + 36, ty, maxCh - 6, ul, dimCol);
      ty += (n > 0 ? n : 1) * 10 + 4;
      left = (cardY + cardH - 4 - ty) / 10;
      if (left > 0) {
        s.setTextColor(acc); s.setCursor(tx, ty); s.print("AI:");
        vaWrap(s, vaReplyBuf, tx + 36, ty, maxCh - 6, left, txtCol);
      }
    } else if (st == VA_IDLE && !vaErrBuf[0]) {
      s.setTextColor(dimCol);
      vaWrap(s, RPTR("Bicara bebas, AI menjawab dengan suara. Nyalakan Auto untuk ngobrol terus tanpa mengetuk lagi."), tx, ty, maxCh, (cardY + cardH - 6 - ty) / 10, dimCol);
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
    nyxAaArc(s, cx, cy, r + 5, r + 8, (float)a, (float)(a + 100), acc);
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
#if VA_USE_WS
  if (vaTaskH && !vaStop) {                                                 // sambungan sudah / sedang disiapkan: pakai itu
    vaGo = true; vaState = vaWarm ? VA_LISTEN : VA_THINK; vibTap(); needRedraw = true;
    return;
  }
#endif
  if (vaTaskH) { showToast(RPTR("Tunggu sebentar...")); return; }           // sesi sebelumnya masih menutup
  geminiApiKey.trim();
  if (geminiApiKey.length() == 0 || geminiApiKey == "YOUR_GEMINI_API_KEY_HERE") {
    showToast(RPTR("Isi API Key Gemini dulu di Setting")); vibError(); return;
  }
  if (WiFi.status() != WL_CONNECTED) { showToast(RPTR("WiFi belum terhubung")); vibWarn(); return; }
  if (!vaStartTask(true)) { showToast(RPTR("Gagal memulai")); vibError(); return; }
  vibTap();
  needRedraw = true;
}

void vaiTouch(int x, int y, bool held, bool isNew) {
  (void)held;
  if (!isNew) return;
  if (vaPick) { vaPkTouch(x, y); return; }               // VA_VOICE_PICK_V1
  if (isBack(x, y)) { navBack(); return; }
  {
    int ox, oy, ow, oh; vaPkOpenRect(&ox, &oy, &ow, &oh);
    if (x >= ox && x < ox + ow && y >= oy - 4 && y < oy + oh + 6) { vaPkOpen(); return; }
  }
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
    if (vaState != VA_IDLE) { showToast(RPTR("Tunggu sampai selesai")); return; }
    if (vaTaskH) vaStop = true;                            // tutup sambungan Live: konteks percakapan ikut hilang
    vaHistN = 0; for (int i = 0; i < VA_HIST_MAX; i++) vaHist[i] = "";
    vaUserBuf[0] = vaReplyBuf[0] = vaErrBuf[0] = 0;
    showToast(RPTR("Percakapan dihapus")); vibTap();
    needRedraw = true; return;
  }
}

void vaiEnter() {
  vaPrefsLoad(); vaPick = false;                         // VA_VOICE_PICK_V1 (loop utama: aman menyentuh NVS)
  if (!vaTaskH) { vaStop = false; vaState = VA_IDLE; }
  vaErrBuf[0] = 0;
  if (!vaTimer) vaTimer = xTimerCreate("vaTmr", pdMS_TO_TICKS(110), pdTRUE, NULL, vaTimerCb);
  if (vaTimer) xTimerStart(vaTimer, 0);
#if VA_USE_WS
  if (!vaTaskH) {                                       // sambung ke Gemini Live sekarang, jadi ketukan mik tidak menunggu
    geminiApiKey.trim();
    if (geminiApiKey.length() > 0 && geminiApiKey != "YOUR_GEMINI_API_KEY_HERE" && WiFi.status() == WL_CONNECTED) vaStartTask(false);
  }
#endif
  needRedraw = true;
}

void vaiExit() {
  vaPick = false;                                        // VA_VOICE_PICK_V1
  vaStop = true; vaFinishRec = true;                    // task berhenti sendiri di titik cek berikutnya
  if (vaTimer) xTimerStop(vaTimer, 0);
}

// =====================================================================
//  WW_LIVE_OVERLAY_V1 -- panel overlay Gemini Live (digambar di atas layar mana pun, lihat renderCurrentFrame())
//  Siklus: wake word -> vaOvWake() -> panel naik -> mendengarkan -> (aksi HP via function calling) -> jawaban
//  suara -> panel menutup sendiri VA_OV_LINGER_MS setelah selesai. Ketuk panel = selesai bicara / batalkan /
//  tanya lagi. Ketuk x = tutup. Ketukan di luar panel diteruskan ke layar di bawahnya.
// =====================================================================
bool vaOvActive() { return vaOv; }

static void vaOvRect(int* x, int* y, int* w, int* h) {
  *x = 8; *w = SCR_W - 16; *h = 84;
  *y = SCR_H - *h - 40;                                  // sisakan strip home bar di dasar layar
}

static void vaOvClose(bool stopTask) {
  vaOv = false; vaOvIdleT0 = 0; vaOvGrab = false; needRedraw = true;
  wakeCaptureStop();                                     // WW_LIVE_CAPTURE_V1
  if (stopTask && vaTaskH && vaState != VA_IDLE) vaStop = true;   // giliran masih jalan: hentikan (penjaga menyambung ulang nanti)
}

// WW_LIVE_NOFALLBACK_V1: alasan terakhir overlay tidak mau mulai (ditampilkan wakeOnFired() sebagai toast)
static const char* vaOvWhyTxt = "Overlay AI gagal mulai";
const char* vaOvWhy() { return vaOvWhyTxt; }

// dipanggil wakeOnFired() (loop utama). true = ditangani overlay; false = gagal mulai (alasan di vaOvWhy()).
bool vaOvWake() {
#if WW_LIVE_OVERLAY
  geminiApiKey.trim();
  if (geminiApiKey.length() == 0 || geminiApiKey == "YOUR_GEMINI_API_KEY_HERE") { vaOvWhyTxt = RPTR("Isi API key Gemini dulu"); return false; }
  if (WiFi.status() != WL_CONNECTED) { vaOvWhyTxt = RPTR("WiFi belum terhubung"); return false; }
  Serial.printf("[WakeOv] kata kunci: task=%d warm=%d state=%d stop=%d\n", vaTaskH != NULL, (int)vaWarm, (int)vaState, (int)vaStop);
  if (curScreen() == SCR_VOICEAI && !vaPick) {           // app Suara AI sedang terbuka: pakai layarnya sendiri
    if (vaState == VA_IDLE) vaMicTap();
    return true;
  }
  if (vaTaskH && vaStop) { showToast(RPTR("Tunggu sebentar...")); return true; }   // sesi sebelumnya masih menutup
  if (vaTaskH) {
    if (vaState == VA_IDLE) {                            // siaga / masih menyambung: langsung mulai mendengarkan
      vaUserBuf[0] = vaReplyBuf[0] = vaErrBuf[0] = 0;
      if (!vaWarm) wakeCaptureBegin();                   // WW_LIVE_CAPTURE_V1: masih menyambung -> rekam dulu
      vaGo = true; vaState = vaWarm ? VA_LISTEN : VA_THINK;
    }
  } else {
    vaUserBuf[0] = vaReplyBuf[0] = vaErrBuf[0] = 0;
    wakeCaptureBegin();                                  // WW_LIVE_CAPTURE_V1: perintah yang diucapkan selama TLS tidak hilang
    if (!vaStartTask(true)) {                            // menyambung dulu (lebih lambat); sesudah ini penjaga menjaganya siaga
      wakeCaptureStop();
      vaOvWhyTxt = RPTR("Gagal membuat task Live (RAM)");
      return false;
    }
  }
  vaOv = true; vaOvT0 = millis(); vaOvIdleT0 = 0; vaOvGrab = false; needRedraw = true;
  return true;
#else
  return false;
#endif
}

void drawVaOverlay(LGFX_Sprite& s) {
  if (!vaOv || curScreen() == SCR_VOICEAI) return;
  int x, y, w, h; vaOvRect(&x, &y, &w, &h);
  uint32_t now = millis();
  float p = (float)(now - vaOvT0) / 200.f; if (p > 1.f) p = 1.f;
  y += (int)((1.f - p * (2.f - p)) * (float)(h + 40));   // naik dari bawah layar
  const bool cap = wakeCaptureOn();                      // WW_LIVE_CAPTURE_V1: masih menyambung tapi suara sudah direkam
  uint8_t st = cap ? (uint8_t)VA_LISTEN : (uint8_t)vaState;
  const float lvl = cap ? wakeLevel() : vaLevel;
  uint16_t acc = T().accent;

  nyxAaRR(s, x + 1, y + 4, w, h, 20, blend565(T().bg, 0x0000, 150));          // bayangan
  drawFrostCard(s, x, y, w, h, 20, T().surface2, 224);
  nyxAaRRRing(s, x, y, w, h, 20, blend565(T().surface2, T().text, 46));
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  s.setTextWrap(false, false);

  // bola status
  int cx = x + 34, cy = y + h / 2, r = 20;
  uint16_t fillc = (st == VA_LISTEN) ? (uint16_t)T().danger : (st == VA_THINK ? (uint16_t)T().surface : acc);
  if (st == VA_LISTEN) nyxAaCircle(s, cx, cy, r + 3 + (int)(lvl * 10.f), blend565(T().surface2, T().danger, 90));
  nyxAaCircle(s, cx, cy, r + 2, blend565(T().surface2, fillc, 90));
  nyxAaCircle(s, cx, cy, r, fillc);
  uint16_t ic = (st == VA_THINK) ? (uint16_t)T().text : (uint16_t)T().bg;
  if (st == VA_THINK) {
    int a = (int)((now / 4) % 360);
    nyxAaArc(s, cx, cy, r + 4, r + 6, (float)a, (float)(a + 100), acc);
    for (int i = 0; i < 3; i++) nyxAaCircle(s, cx - 8 + i * 8, cy, ((now / 200 + i) % 3 == 0) ? 3 : 2, ic);
  } else if (st == VA_SPEAK) {
    for (int i = 0; i < 5; i++) {
      float f = 0.35f + 0.65f * fabsf(sinf((float)now * 0.008f * (1.f + 0.35f * i) + i * 1.7f));
      int bh = 4 + (int)(f * 16.f);
      nyxAaRR(s, cx - 12 + i * 6, cy - bh / 2, 3, bh, 1, ic);
    }
  } else {
    vaDrawMicIcon(s, cx, cy, ic);
  }

  // teks: status, ucapan pengguna (1 baris), jawaban AI (3 baris)
  int tx = x + 64, maxCh = (w - 64 - 30) / 6; if (maxCh < 8) maxCh = 8;
  const char* status; uint16_t sc = acc;
  if (vaErrBuf[0] && st == VA_IDLE) { status = vaErrBuf; sc = T().danger; }
  else if (st == VA_LISTEN) status = RPTR("Mendengarkan...");
  else if (st == VA_THINK)  status = RPTR("Memikirkan...");
  else if (st == VA_SPEAK)  status = RPTR("Berbicara...");
  else                      status = RPTR("Ketuk untuk bicara lagi");
  vaWrap(s, status, tx, y + 12, maxCh, 1, sc);
  if (vaUserBuf[0])  vaWrap(s, vaUserBuf,  tx, y + 28, maxCh, 1, T().subtext);
  if (vaReplyBuf[0]) vaWrap(s, vaReplyBuf, tx, y + 42, maxCh, 3, T().text);

  // tombol tutup
  int ccx = x + w - 18, ccy = y + 18;
  nyxAaCircle(s, ccx, ccy, 9, blend565(T().surface2, T().text, 40));
  s.drawLine(ccx - 3, ccy - 3, ccx + 3, ccy + 3, T().text);
  s.drawLine(ccx - 3, ccy + 3, ccx + 3, ccy - 3, T().text);
}

// true = sentuhan ditelan panel (jangan diteruskan ke layar di bawahnya)
bool vaOvTouch(bool touched, bool newT, int tx, int ty) {
  if (!vaOv) { vaOvGrab = false; return false; }
  if (vaOvGrab) { if (!touched) vaOvGrab = false; return touched; }
  if (!touched || !newT) return false;
  int x, y, w, h; vaOvRect(&x, &y, &w, &h);
  if (tx < x || tx >= x + w || ty < y - 4 || ty >= y + h + 4) return false;
  vaOvGrab = true;
  int ccx = x + w - 18, ccy = y + 18;
  if ((tx - ccx) * (tx - ccx) + (ty - ccy) * (ty - ccy) <= 16 * 16) { vaOvClose(true); vibTap(); return true; }
  uint8_t st = vaState;
  if (st == VA_LISTEN) { vaFinishRec = true; vibTap(); }                       // selesai bicara
  else if (st == VA_THINK || st == VA_SPEAK) { vaStop = true; vaState = VA_IDLE; vaLevel = 0.f; vibTap(); vaOvClose(false); }   // batalkan
  else if (vaTaskH && vaWarm && !vaStop) { vaGo = true; vaState = VA_LISTEN; vaOvIdleT0 = 0; vibTap(); }   // tanya lagi
  else { vaOvWake(); }                                                         // sesi sudah mati: sambung lagi
  needRedraw = true;
  return true;
}

// tiap loop() (dari wakeLoopPoll): siklus panel + penjaga sambungan Live siaga
void vaOvLoopPoll() {
#if WW_LIVE_OVERLAY
  uint32_t now = millis();
  if (vaOv) {
    if (locked) vaOvClose(true);
    else {
      uint8_t st = vaState;
      if (st != VA_IDLE || vaOvIdleT0 == 0) vaOvIdleT0 = now;
      uint32_t linger = vaErrBuf[0] ? 3200UL : (uint32_t)VA_OV_LINGER_MS;
      if (st == VA_IDLE && now - vaOvIdleT0 > linger) vaOvClose(false);
      else if (now - vaOvT0 > 120000UL) vaOvClose(true);                       // pengaman: panel tidak boleh menggantung
      else if (now - vaOvT0 < 240UL || now - vaOvDrawMs > (st == VA_IDLE ? 250UL : 70UL)) { vaOvDrawMs = now; needRedraw = true; }
    }
  }

  // penjaga: sambungan Live siaga selama wake word aktif; gagal berulang = jeda makin panjang (maks 4 menit)
  if (vaTaskH) { if (vaWarm) vaOvEverWarm = true; }
  if (vaOvPrevTask && !vaTaskH) {
    if (vaOvEverWarm) vaOvFail = 0; else if (vaOvFail < 8) vaOvFail++;
    vaOvEverWarm = false; vaOvGoneMs = now;
  }
  vaOvPrevTask = (vaTaskH != NULL);
  if (!vaTaskH && vaOvWarmWanted()) {
    if (vaOvGoneMs == 0) vaOvGoneMs = now;
    uint32_t bo = 800UL;
    if (vaOvFail) { bo = 15000UL; for (int i = 1; i < vaOvFail && bo < 240000UL; i++) bo *= 2; }
    if (now - vaOvGoneMs > bo && heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) > (size_t)(1024 * 1024)) {
      vaOvGoneMs = now;
      if (vaStartTask(false)) vaOvEverWarm = false; else if (vaOvFail < 8) vaOvFail++;
    }
  }
#endif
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
static StaticTask_t*  aiTtsTCB = nullptr;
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

#!/usr/bin/env python3
# apply_voice_pick_patch.py -- VA_VOICE_PICK_V1
# Jalankan dari root repo:  python3 apply_voice_pick_patch.py   (--check = cek anchor saja, tidak menulis)
#
# App "Suara AI" jadi bisa memilih SUARA dan MODEL Gemini:
#   - Chip nama suara di kanan atas judul -> buka layar "Pilih suara" dengan 3 tab:
#       Wanita (14 suara) | Pria (16 suara) | Model
#   - Tab Model: chip model Live (percakapan Suara AI) dan chip model TTS (jawaban AI Chat).
#   - 30 suara bawaan Gemini; satu pilihan suara dipakai Live (WebSocket) DAN TTS (REST / AI Chat).
#   - Model Live : 3.8 Live, 3.8 Live Pikir (extended thinking), 3.1 Flash Live (bawaan lama), 2.5 Native Audio
#   - Model TTS  : 3.8 Flash, 3.8 Lite, 3.1 Preview (bawaan lama)
#   - Tersimpan di NVS ns "voiceai" (voice / lmodel / tmodel), dibaca saat boot (setup) dan saat app dibuka.
#     NVS TIDAK disentuh dari task ber-stack PSRAM (aiTtsSpeak dipanggil dari task Gemini).
#   - Model 3.8 TTS membalas WAV (ada header RIFF), bukan PCM mentah: header dibuang & sample rate dibaca dari header.
#     Model 3.8 TTS memperlakukan teks sebagai transkrip persis, jadi awalan "Say naturally and warmly:" tidak dikirim.
#   - Model 3.8 Live memakai endpoint WebSocket v1alpha (sesuai dokumentasi Google); model lain tetap v1beta.
#   - Default TIDAK berubah (3.1 Live + 3.1 TTS + suara Kore); ganti lewat chip.
import os, re, sys

M = "VA_VOICE_PICK_V1"
PH = os.path.join("firmware", "phone")
F_VA = os.path.join(PH, "voiceai_renphone.ino")
F_PHONE = os.path.join(PH, "phone.ino")
F_CL = "CHANGELOG.md"
F_DOC = os.path.join("docs", "features", "voice-and-ai.md")
CHECK = "--check" in sys.argv


def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)


def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)


def subre(s, pat, n, l):
    ms = re.findall(pat, s)
    if len(ms) != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, len(ms)))
    return re.sub(pat, lambda m: n, s)


for p in (F_VA, F_PHONE):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
va, ph = rd(F_VA), rd(F_PHONE)
if M in va: print("sudah terpasang"); sys.exit(0)

# ======================= voiceai_renphone.ino =======================

# ---- 1) tabel + state + NVS, tepat sesudah #define VA_TTS_RATE ----
BLOCK_STATE = r'''
// =====================================================================
//  VA_VOICE_PICK_V1 -- pilih SUARA dan MODEL Gemini dari layar Suara AI (chip nama suara di kanan atas judul).
//  Satu pilihan suara (30 suara bawaan Gemini) dipakai Live (WebSocket) DAN TTS (REST, AI Chat).
//  Disimpan di NVS ns "voiceai" (voice / lmodel / tmodel). NVS hanya disentuh dari loop utama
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

static bool vaTtsIs38() { return strncmp(vaTtsModelId, "gemini-3.8", 10) == 0; }

static int vaTableFind(const char* const* tab, int n, const char* v) {
  for (int i = 0; i < n; i++) if (strcmp(tab[i], v) == 0) return i;
  return -1;
}

static void vaPrefsSave() {
  Preferences p;
  if (!p.begin("voiceai", false)) return;
  p.putString("voice", vaVoiceName);
  p.putString("lmodel", vaLiveModelId);
  p.putString("tmodel", vaTtsModelId);
  p.end();
}

static void vaPrefsLoad() {
  if (vaPrefsLoaded) return;
  vaPrefsLoaded = true;
  Preferences p;
  if (!p.begin("voiceai", true)) return;               // belum pernah disimpan: pakai bawaan
  String v = p.getString("voice", ""), lm = p.getString("lmodel", ""), tm = p.getString("tmodel", "");
  p.end();
  int i;
  if ((i = vaTableFind(VA_VOICES, VA_VOICE_N, v.c_str())) >= 0) strcpy(vaVoiceName, VA_VOICES[i]);
  if ((i = vaTableFind(VA_LM_ID, VA_LM_N, lm.c_str())) >= 0) strcpy(vaLiveModelId, VA_LM_ID[i]);
  if ((i = vaTableFind(VA_TM_ID, VA_TM_N, tm.c_str())) >= 0) strcpy(vaTtsModelId, VA_TM_ID[i]);
}

void vaPrefsBoot() { vaPrefsLoad(); }                  // dipanggil setup() di phone.ino
'''

anchor_rate = re.search(r'#define VA_TTS_RATE[^\n]*\n', va)
if not anchor_rate or len(re.findall(r'#define VA_TTS_RATE[^\n]*\n', va)) != 1:
    sys.exit("GAGAL: #define VA_TTS_RATE tidak ditemukan 1x.")
va = va[:anchor_rate.end()] + BLOCK_STATE + va[anchor_rate.end():]

# ---- 2) makro Live lama dihapus (sekarang di blok di atas) ----
va = subre(va,
    r'#ifndef VA_LIVE_MODEL\n#define VA_LIVE_MODEL\s+"gemini-3\.1-flash-live-preview"\n#endif\n#define VA_LIVE_VOICE\s+"Kore"\n',
    '// VA_VOICE_PICK_V1: VA_LIVE_MODEL / VA_LIVE_VOICE sekarang didefinisikan di dekat VA_TTS_RATE (nilai awal pilihan, bisa diganti lewat UI)\n',
    'makro VA_LIVE_MODEL / VA_LIVE_VOICE')

# ---- 3) vaSpeak: suara + model dari pilihan, tanpa awalan "Say ..." untuk model 3.8 ----
va = sub(va,
    r'''vaBStr("{\"contents\":[{\"parts\":[{\"text\":\"Say naturally and warmly: ");''',
    r'''vaBStr(vaTtsIs38() ? "{\"contents\":[{\"parts\":[{\"text\":\"" : "{\"contents\":[{\"parts\":[{\"text\":\"Say naturally and warmly: ");   // VA_VOICE_PICK_V1: 3.8 = teks dibacakan apa adanya''',
    'awalan Say naturally')
va = sub(va,
    r'''vaBStr("\"}]}],\"generationConfig\":{\"responseModalities\":[\"AUDIO\"],\"speechConfig\":{\"voiceConfig\":{\"prebuiltVoiceConfig\":{\"voiceName\":\"" VA_TTS_VOICE "\"}}}}}");''',
    r'''vaBStr("\"}]}],\"generationConfig\":{\"responseModalities\":[\"AUDIO\"],\"speechConfig\":{\"voiceConfig\":{\"prebuiltVoiceConfig\":{\"voiceName\":\"");
  vaBStr(vaVoiceName);
  vaBStr("\"}}}}}");''',
    'voiceName TTS')
va = sub(va,
    r'''String("https://generativelanguage.googleapis.com/v1beta/models/") + VA_TTS_MODEL +''',
    r'''String("https://generativelanguage.googleapis.com/v1beta/models/") + vaTtsModelId +''',
    'URL model TTS')

# ---- 4) vaSpeak: balasan WAV (model 3.8) -> buang header, baca sample rate ----
WAV_BLOCK = r'''uint32_t rate = VA_TTS_RATE;                          // VA_VOICE_PICK_V1: model 3.8 membalas WAV (header RIFF); model lama PCM mentah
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
    if (dOff == 0 || dLen < 480) { heap_caps_free(resp); vaSetErr("Audio TTS rusak"); return false; }
    b64 += dOff; olen = dLen & ~(size_t)1;
  }
  memmove(resp + 44, b64, olen);'''
va = sub(va, 'memmove(resp + 44, b64, olen);', WAV_BLOCK, 'memmove header WAV')
va = sub(va, 'micWriteWavHeader((uint8_t*)resp, (uint32_t)olen, VA_TTS_RATE);',
         'micWriteWavHeader((uint8_t*)resp, (uint32_t)olen, rate);', 'micWriteWavHeader')
va = sub(va, 'uint32_t maxMs = (uint32_t)(olen / 2 * 1000ULL / VA_TTS_RATE) + 12000u;',
         'uint32_t maxMs = (uint32_t)(olen / 2 * 1000ULL / rate) + 12000u;', 'maxMs vaSpeak')
va = sub(va, 'if (!spkLiveBegin(VA_TTS_RATE)) { heap_caps_free(resp);',
         'if (!spkLiveBegin(rate)) { heap_caps_free(resp);', 'spkLiveBegin vaSpeak')
va = sub(va, 'spkWritePcm(pcm + off, n, 1, VA_TTS_RATE);',
         'spkWritePcm(pcm + off, n, 1, rate);', 'spkWritePcm vaSpeak')

# ---- 5) Live: model + suara dari pilihan, endpoint v1alpha untuk 3.8, turnComplete saat berpikir ----
va = sub(va, '''"{\\"setup\\":{\\"model\\":\\"models/" VA_LIVE_MODEL "\\","''',
         '''"{\\"setup\\":{\\"model\\":\\"models/%s\\","''', 'setup model')
va = sub(va, '''"{\\"prebuiltVoiceConfig\\":{\\"voiceName\\":\\"" VA_LIVE_VOICE "\\"}}}},"''',
         '''"{\\"prebuiltVoiceConfig\\":{\\"voiceName\\":\\"%s\\"}}}},"''', 'setup voice')
va = sub(va, '''"\\"inputAudioTranscription\\":{},\\"outputAudioTranscription\\":{}}}");''',
         '''"\\"inputAudioTranscription\\":{},\\"outputAudioTranscription\\":{}}}", vaLiveModelId, vaVoiceName);''',
         'setup args')

va = sub(va, '// ---- koneksi: TLS + handshake HTTP Upgrade + pesan setup ----\n',
r'''// VA_VOICE_PICK_V1: model 3.8 memakai endpoint v1alpha (sesuai dokumentasi Google); model lain tetap v1beta seperti sebelumnya.
static const char* vaWsPath() {
  if (strncmp(vaLiveModelId, "gemini-3.8", 10) == 0)
    return "/ws/google.ai.generativelanguage.v1alpha.GenerativeService.BidiGenerateContent";
  return VA_WS_PATH;
}

// ---- koneksi: TLS + handshake HTTP Upgrade + pesan setup ----
''', 'komentar koneksi')
va = sub(va, '"GET " VA_WS_PATH "?key=%s HTTP/1.1', '"GET %s?key=%s HTTP/1.1', 'GET path')
va = sub(va, '    geminiApiKey.c_str(), key);', '    vaWsPath(), geminiApiKey.c_str(), key);', 'GET args')

# extended thinking: turnComplete bersama interactionStatus IN_PROGRESS = ucapan pengisi, giliran belum selesai
va = sub(va, 'if (vaJBool(m, "turnComplete")) vaWsTurnDone = true;',
         'if (vaJBool(m, "turnComplete") && !strstr(m, "\\"IN_PROGRESS\\"")) vaWsTurnDone = true;   // VA_VOICE_PICK_V1: model Pikir bisa mengirim turnComplete saat masih berpikir',
         'turnComplete')

# ---- 6) UI: blok pembantu + layar pilih sebelum drawVoiceAi ----
BLOCK_UI = r'''// =====================================================================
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
  }
}

'''
va = sub(va, 'void drawVoiceAi(LGFX_Sprite& s) {\n', BLOCK_UI + 'void drawVoiceAi(LGFX_Sprite& s) {\n', 'drawVoiceAi')

va = sub(va, '  s.setTextWrap(false, false);\n  iosTitle(s, 8, 26, RPTR("Suara AI"));\n',
         '  s.setTextWrap(false, false);\n  if (vaPick) { vaPkDraw(s); return; }                   // VA_VOICE_PICK_V1\n  iosTitle(s, 8, 26, RPTR("Suara AI"));\n',
         'judul Suara AI')
va = sub(va, '    s.setCursor(SCR_W - 8 - s.textWidth(ot), 30); s.print(ot);\n',
         '    int ox, oy, ow, oh; vaPkOpenRect(&ox, &oy, &ow, &oh);   // VA_VOICE_PICK_V1: chip nama suara; label TWS/SPK bergeser ke kirinya\n'
         '    s.setCursor(ox - 8 - s.textWidth(ot), 30); s.print(ot);\n'
         '    vaChip(s, ox, oy, ow, oh, vaVoiceName, false);\n',
         'label TWS/SPK')

# ---- 7) sentuh, enter, exit ----
va = sub(va, '  if (isBack(x, y)) { navBack(); return; }\n  int dx = x - vaMicCx(), dy = y - vaMicCy(), rr = vaMicR() + 12;',
r'''  if (vaPick) { vaPkTouch(x, y); return; }               // VA_VOICE_PICK_V1
  if (isBack(x, y)) { navBack(); return; }
  {
    int ox, oy, ow, oh; vaPkOpenRect(&ox, &oy, &ow, &oh);
    if (x >= ox && x < ox + ow && y >= oy - 4 && y < oy + oh + 6) { vaPkOpen(); return; }
  }
  int dx = x - vaMicCx(), dy = y - vaMicCy(), rr = vaMicR() + 12;''', 'sentuh')
va = sub(va, 'void vaiEnter() {\n  if (!vaTaskH) { vaStop = false; vaState = VA_IDLE; }',
         'void vaiEnter() {\n  vaPrefsLoad(); vaPick = false;                         // VA_VOICE_PICK_V1 (loop utama: aman menyentuh NVS)\n  if (!vaTaskH) { vaStop = false; vaState = VA_IDLE; }',
         'vaiEnter')
va = sub(va, 'void vaiExit() {\n  vaStop = true; vaFinishRec = true;',
         'void vaiExit() {\n  vaPick = false;                                        // VA_VOICE_PICK_V1\n  vaStop = true; vaFinishRec = true;', 'vaiExit')

# ======================= phone.ino : 2 baris saja =======================
ph = sub(ph, 'void vaiEnter(); void vaiExit(); void drawVoiceAi(LGFX_Sprite&); void vaiTouch(int,int,bool,bool);   // VOICEAI_V1\n',
         'void vaiEnter(); void vaiExit(); void drawVoiceAi(LGFX_Sprite&); void vaiTouch(int,int,bool,bool);   // VOICEAI_V1\n'
         'void vaPrefsBoot();   // VA_VOICE_PICK_V1 (voiceai_renphone.ino)\n', 'deklarasi voiceai')
ph = sub(ph, '  loadAiModel();   // AI_MODEL_PICK_V1\n',
         '  loadAiModel();   // AI_MODEL_PICK_V1\n  vaPrefsBoot();   // VA_VOICE_PICK_V1: suara + model Suara AI / TTS dari NVS\n', 'setup loadAiModel')

# ======================= CHANGELOG + docs (lunak: dilewati bila anchor tidak ada) =======================
CL_LINE = ("- New: voice and model picker in *Suara AI* (VA_VOICE_PICK_V1). A chip with the current voice name at the top right opens a *Pilih suara* screen with three tabs: "
           "**Wanita** (14 voices), **Pria** (16 voices) and **Model**. The 30 built-in Gemini voices work for both the Live conversation and the spoken AI Chat answers (one choice for both). "
           "The Model tab has chips for the Live model (`gemini-3.8-live`, `gemini-3.8-live-extended-thinking`, `gemini-3.1-flash-live-preview`, `gemini-2.5-flash-native-audio-preview-12-2025`) "
           "and the TTS model (`gemini-3.8-flash-tts`, `gemini-3.8-flash-lite-tts`, `gemini-3.1-flash-tts-preview`). The defaults are unchanged (3.1 Live, 3.1 TTS, voice Kore); "
           "Google now calls the 3.1 preview models legacy and recommends 3.8. The choice is stored in NVS (`voiceai`: `voice`, `lmodel`, `tmodel`), loaded in `setup()` and when the app opens; "
           "it is never read or written from a PSRAM-stack task (`aiTtsSpeak()` runs inside the Gemini task). Values from NVS are accepted only if they are in the built-in tables, so they are safe in the URL and JSON. "
           "Changing something closes a standby Live connection and the screen reopens it with the new choice when you tap *Selesai*; a conversation in progress is not interrupted. "
           "Model differences handled: Gemini 3.8 TTS returns WAV with a RIFF header (the header is skipped and the sample rate is read from it) and treats the text as an exact transcript "
           "(the *Say naturally and warmly:* prefix is only sent to older models); Gemini 3.8 Live connects to the `v1alpha` WebSocket endpoint as in Google's docs (older models keep `v1beta`); "
           "with the *Pikir* model a `turnComplete` that comes with `interactionStatus: IN_PROGRESS` no longer ends the turn. Not yet compiled or tested on a device. "
           "Files: `voiceai_renphone.ino`, `phone.ino` (two lines), `docs/features/voice-and-ai.md`. Script: `apply_voice_pick_patch.py`\n")
DOC_PARA = ("\n**Voice and model picker (`VA_VOICE_PICK_V1`, `BETA`).** The chip with the voice name at the top right of *Suara AI* opens *Pilih suara*: tabs **Wanita**, **Pria** "
            "(the 30 built-in Gemini voices) and **Model** (Live model and TTS model chips). One voice is used for the Live conversation and for the spoken AI Chat answers. "
            "Models: Live `gemini-3.8-live`, `gemini-3.8-live-extended-thinking`, `gemini-3.1-flash-live-preview` (default), `gemini-2.5-flash-native-audio-preview-12-2025`; "
            "TTS `gemini-3.8-flash-tts`, `gemini-3.8-flash-lite-tts`, `gemini-3.1-flash-tts-preview` (default). Stored in NVS `voiceai`. If a model no longer exists on Google's side, "
            "the screen shows a connection error (for example *Live gagal (HTTP 404)*); pick another chip. Not yet tested on a device.\n")

warn = []
if os.path.exists(F_CL):
    cl = rd(F_CL)
    if cl.count("## Unreleased\n") == 1: cl = cl.replace("## Unreleased\n", "## Unreleased\n" + CL_LINE, 1)
    else: cl = None; warn.append("CHANGELOG.md: anchor '## Unreleased' tidak ketemu 1x, dilewati")
else: cl = None; warn.append("CHANGELOG.md tidak ada, dilewati")
A_DOC = "With the speaker (*Output: SPK*) nothing changed: PCM is written straight to I2S.\n"
if os.path.exists(F_DOC):
    dc = rd(F_DOC)
    if dc.count(A_DOC) == 1: dc = dc.replace(A_DOC, A_DOC + DOC_PARA, 1)
    else: dc = None; warn.append("voice-and-ai.md: anchor tidak ketemu 1x, dilewati")
else: dc = None; warn.append("voice-and-ai.md tidak ada, dilewati")

if CHECK:
    print("anchor OK (--check, tidak ada yang ditulis)")
    for w in warn: print("PERINGATAN:", w)
    sys.exit(0)
wr(F_VA, va); wr(F_PHONE, ph)
if cl is not None: wr(F_CL, cl)
if dc is not None: wr(F_DOC, dc)
print("OK: %s terpasang di %s dan %s" % (M, F_VA, F_PHONE))
for w in warn: print("PERINGATAN:", w)

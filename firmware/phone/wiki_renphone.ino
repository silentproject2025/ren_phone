// =====================================================================
// wiki_renphone.ino -- app WIKIPEDIA (SCR_WIKI)   // WIKI_APP_V1
// =====================================================================
// * Cari artikel (id / en), baca teks penuh, sampai 8 gambar (ketuk gambar = layar penuh, ketuk kiri/kanan = ganti).
// * Artikel yang pernah dibuka disimpan di SD (/wiki) dan bisa dibaca tanpa internet.
// * Accretion v3: gambar diolah program wikiprep di Luckfox (bila terpasang: /.update/wiki.ok).
//   Board lain, atau bila wikiprep gagal/lama: gambar didekode di ESP32-S3.
// ATURAN PROYEK: fungsi publik hanya bertipe primitif / LGFX_Sprite& (bug prototype arduino-cli).
// =====================================================================
#include "wiki_core.h"

#define WKA_UA       "RenPhone-NyxOS/1.0 (https://github.com/silentproject2025/ren_phone) ESP32HTTPClient"
#define WKA_MAXRES   8
#define WKA_MAXLINES 4000
#define WKA_URL      420
#define WKA_SAVED    30
#define WKA_GO_W     52

enum { WKM_HOME, WKM_RESULTS, WKM_ARTICLE, WKM_IMAGE };
enum { WKJ_NONE, WKJ_SEARCH, WKJ_ARTICLE, WKJ_IMAGE, WKJ_DECODE };
enum { WKI_TODO, WKI_BUSY, WKI_PREP, WKI_READY, WKI_FAIL };

static uint8_t  wkMode = WKM_HOME, wkLang = 0;
static String   wkQuery;
static char     wkTitle[128] EXT_RAM_BSS_ATTR;
static char     wkRes[WKA_MAXRES][128] EXT_RAM_BSS_ATTR;
static int      wkResN = 0;
static char     wkSvT[WKA_SAVED][128] EXT_RAM_BSS_ATTR;
static uint32_t wkSvH[WKA_SAVED] EXT_RAM_BSS_ATTR;
static int      wkSvN = 0;
static char     wkUrl[WIKI_MAX_IMG][WKA_URL] EXT_RAM_BSS_ATTR;
static int      wkImgN = 0, wkView = 0;
static uint8_t  wkSt[WIKI_MAX_IMG];
EXT_RAM_BSS_ATTR static uint16_t* wkPx[WIKI_MAX_IMG];
static uint16_t wkW[WIKI_MAX_IMG], wkH[WIKI_MAX_IMG];
static uint32_t wkHashCur = 0, wkPrepMs = 0, wkPollMs = 0;
static char*    wkText = nullptr;
static uint32_t* wkOff = nullptr;
static uint8_t*  wkLen = nullptr;
static int      wkLines = 0, wkCols = 0;
static float    wkScroll = 0;
#include "ui_kit.h"                                    // UIKIT_V1
extern bool     rpCatchDrag;
static bool     wkFull = false;
static uint8_t  wkTheme = 0, wkLastLang = 0;
static int      wkAcc = 0;
static char     wkLast[128] EXT_RAM_BSS_ATTR;
static int wkCW()    { int c = (SCR_W - 16) / 6; return c > 62 ? 62 : c; }
static int wkListY() { return wkLast[0] ? 104 : 74; }
static void wkPrefs(bool save) {
  Preferences p; p.begin("wkui", !save);
  if (save) { p.putString("last", wkLast); p.putUChar("lang", wkLastLang); p.putUChar("th", wkTheme); }
  else { strlcpy(wkLast, p.getString("last", "").c_str(), sizeof wkLast); wkLastLang = p.getUChar("lang", 0); wkTheme = p.getUChar("th", 0); }
  p.end();
}
static bool     wkDown = false, wkMoved = false;
static int      wkPx0 = 0, wkPy0 = 0, wkLy = 0;
static char     wkMsg[48] EXT_RAM_BSS_ATTR;

// ---- satu pekerjaan latar pada satu waktu. Task hanya menulis variabel wkJ*, loop utama yang memakainya. ----
static volatile bool wkJBusy = false, wkJDone = false;
static uint8_t  wkJType = WKJ_NONE;
static uint32_t wkJGen = 0, wkGen = 0;
static int      wkJIdx = 0;
static char     wkJArg[WKA_URL] EXT_RAM_BSS_ATTR;
static char     wkJLang[3] = "id";
static bool     wkJDecode = true;
static char*    wkJText = nullptr;
static uint8_t* wkJBin = nullptr;     // gambar mentah (JPEG/PNG)
static size_t   wkJBinN = 0;
static uint16_t* wkJPx = nullptr;
static int      wkJW = 0, wkJH = 0, wkJMaxW = 480, wkJMaxH = 320, wkJCode = 0, wkJN = 0;
static TaskHandle_t wkTask = NULL;
static StackType_t* wkStack = nullptr;
static StaticTask_t* wkTCB = nullptr;

static void* wkAlloc(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

class WkSink : public Stream {        // tampung badan HTTP biner di PSRAM (mendukung chunked)
 public:
  uint8_t* buf = nullptr; size_t n = 0, cap = 0; bool over = false;
  size_t write(const uint8_t* d, size_t l) override {
    if (n + l > cap) { over = true; return 0; }
    memcpy(buf + n, d, l); n += l; return l;
  }
  size_t write(uint8_t c) override { return write(&c, 1); }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
};

// ---------------------------------------------------------------------
// Task latar: HTTP + dekode
// ---------------------------------------------------------------------
static bool wkGet(const String& url, String* text, WkSink* bin) {
  nasaWaitForHeap();
  WiFiClientSecure client; client.setInsecure(); client.setTimeout(12000);
  HTTPClient http; http.setTimeout(12000); http.setConnectTimeout(12000);
  http.setUserAgent(WKA_UA);
  if (!http.begin(client, url)) return false;
  int code = http.GET(); wkJCode = code;
  bool ok = false;
  if (code == HTTP_CODE_OK) {
    if (text) { *text = rpHttpBody(http); ok = text->length() > 0; }
    else { int r = http.writeToStream(bin); ok = r > 0 && !bin->over; }
  }
  http.end();
  return ok;
}

static void wkDecodeJob() {
  int w = 0, h = 0, c = 0;
  if (!wkJBin || !stbi_info_from_memory(wkJBin, (int)wkJBinN, &w, &h, &c) || w < 1 || h < 1 || (long)w * h > 900000L) return;
  uint8_t* px = (uint8_t*)stbi_load_from_memory(wkJBin, (int)wkJBinN, &w, &h, &c, 3);
  if (!px) return;
  int dw = w, dh = h;
  if (dw > wkJMaxW) { dh = dh * wkJMaxW / dw; dw = wkJMaxW; }
  if (dh > wkJMaxH) { dw = dw * wkJMaxH / dh; dh = wkJMaxH; }
  if (dw < 1) dw = 1;
  if (dh < 1) dh = 1;
  wkJPx = (uint16_t*)wkAlloc((size_t)dw * dh * 2);
  if (wkJPx) {
    for (int y = 0; y < dh; y++) {
      const uint8_t* row = px + (size_t)(y * h / dh) * w * 3;
      for (int x = 0; x < dw; x++) {
        const uint8_t* s = row + (x * w / dw) * 3;
        wkJPx[y * dw + x] = (uint16_t)(((s[0] & 0xF8) << 8) | ((s[1] & 0xFC) << 3) | (s[2] >> 3));
      }
      if ((y & 31) == 31) vTaskDelay(1);
    }
    wkJW = dw; wkJH = dh;
  }
  stbi_image_free(px);
}

static void wkArticleJob() {
  char enc[400]; wkUrlEnc(wkJArg, enc, sizeof(enc));
  String base = String("https://") + wkJLang + ".wikipedia.org/w/api.php?action=query&format=json&formatversion=2&redirects=1&titles=" + enc;
  String body;
  if (!wkGet(base + "&prop=extracts%7Cpageimages&explaintext=1&piprop=thumbnail&pithumbsize=500", &body, nullptr)) return;
  long p = wkFind(body.c_str(), "extract", 0);
  if (p < 0) return;
  const size_t cap = 160 * 1024;
  wkJText = (char*)wkAlloc(cap);
  if (!wkJText || !wkJsonStr(body.c_str(), body.length(), p, wkJText, cap, true)) return;
  wkJN = 0;
  long src = wkFind(body.c_str(), "source", 0);
  if (src >= 0) {
    wkJsonStr(body.c_str(), body.length(), src, wkUrl[0], WKA_URL, false);
    if (wkImgOk(wkUrl[0], true)) wkJN = 1;
  }
  String imgs;
  if (!wkGet(base + "&generator=images&gimlimit=30&prop=imageinfo&iiprop=url&iiurlwidth=500", &imgs, nullptr)) return;
  long q = 0;
  while (wkJN < WIKI_MAX_IMG && (q = wkFind(imgs.c_str(), "thumburl", q)) >= 0) {
    char* u = wkUrl[wkJN];
    wkJsonStr(imgs.c_str(), imgs.length(), q, u, WKA_URL, false);
    bool dup = false;
    const char* slash = strrchr(u, '/');
    for (int i = 0; i < wkJN && !dup; i++) { const char* s2 = strrchr(wkUrl[i], '/'); dup = slash && s2 && !strcmp(slash, s2); }
    if (!dup && wkImgOk(u, false)) wkJN++;
  }
}

static void wkTaskFunc(void*) {
  if (wkJType == WKJ_SEARCH) {
    char enc[400]; wkUrlEnc(wkJArg, enc, sizeof(enc));
    String url = String("https://") + wkJLang + ".wikipedia.org/w/api.php?action=query&list=search&format=json&formatversion=2&srlimit=8&srsearch=" + enc;
    String body;
    wkJN = -1;
    if (wkGet(url, &body, nullptr)) {
      wkJN = 0; long q = 0;
      while (wkJN < WKA_MAXRES && (q = wkFind(body.c_str(), "title", q)) >= 0) { wkJsonStr(body.c_str(), body.length(), q, wkRes[wkJN], 128, false); wkJN++; }
    }
  } else if (wkJType == WKJ_ARTICLE) {
    wkArticleJob();
  } else {
    if (wkJType == WKJ_IMAGE) {
      WkSink sink; sink.cap = 400 * 1024; sink.buf = (uint8_t*)wkAlloc(sink.cap);
      if (sink.buf) {
        if (wkGet(wkJArg, nullptr, &sink)) { wkJBin = sink.buf; wkJBinN = sink.n; }
        else free(sink.buf);
      }
    }
    if (wkJDecode) wkDecodeJob();
  }
  wkJDone = true;
  wkTask = NULL;
  vTaskDelete(NULL);
}

static bool wkStart(int type, const char* arg, int idx) {
  if (wkJBusy || wkTask != NULL) return false;
  wkJType = type; wkJIdx = idx; wkJGen = wkGen; wkJCode = 0;
  if (arg) strlcpy(wkJArg, arg, sizeof(wkJArg));
  strlcpy(wkJLang, wkLang ? "en" : "id", sizeof(wkJLang));
  wkJDone = false; wkJBusy = true;
  if (createTaskPsramStack(wkTaskFunc, "wikiTask", 16384, NULL, &wkStack, &wkTCB, &wkTask, 1) != pdPASS) {
    wkJBusy = false; wkTask = NULL; return false;
  }
  return true;
}

// ---------------------------------------------------------------------
// Cache SD (hanya dari loop utama)
// ---------------------------------------------------------------------
static void wkPath(char* out, size_t cap, uint32_t h, const char* file) { snprintf(out, cap, "/wiki/%08lx/%s", (unsigned long)h, file); }

static bool wkWriteFile(const char* path, const void* head, size_t hn, const void* data, size_t n) {
  String tmp = String(path) + ".tmp";
  File f = SD_MMC.open(tmp.c_str(), FILE_WRITE);
  if (!f) return false;
  bool ok = (!hn || f.write((const uint8_t*)head, hn) == hn) && f.write((const uint8_t*)data, n) == n;
  f.close();
  if (ok) { SD_MMC.remove(path); ok = SD_MMC.rename(tmp.c_str(), path); }
  if (!ok) SD_MMC.remove(tmp.c_str());
  return ok;
}

static void wkLoadSaved() {
  wkSvN = 0;
  if (!sdReady) return;
  File f = SD_MMC.open("/wiki/index.txt", FILE_READ);
  if (!f) return;
  while (f.available() && wkSvN < WKA_SAVED) {
    String l = f.readStringUntil('\n'); l.trim();
    if (l.length() < 10 || l.charAt(8) != '\t') continue;
    wkSvH[wkSvN] = strtoul(l.substring(0, 8).c_str(), nullptr, 16);
    strlcpy(wkSvT[wkSvN], l.c_str() + 9, sizeof(wkSvT[0]));
    wkSvN++;
  }
  f.close();
}

static void wkRemoveDir(uint32_t h) {
  char p[48];
  wkPath(p, sizeof(p), h, "art.txt"); SD_MMC.remove(p);
  for (int i = 0; i < WIKI_MAX_IMG; i++) {
    const char* ext[3] = { "src", "raw", "bad" };
    for (int e = 0; e < 3; e++) { char n[12]; snprintf(n, sizeof(n), "i%d.%s", i, ext[e]); wkPath(p, sizeof(p), h, n); if (SD_MMC.exists(p)) SD_MMC.remove(p); }
  }
  snprintf(p, sizeof(p), "/wiki/%08lx", (unsigned long)h); SD_MMC.rmdir(p);
}

static void wkSaveArticle() {
  if (!sdReady || !wkText) return;
  char p[48];
  SD_MMC.mkdir("/wiki");
  snprintf(p, sizeof(p), "/wiki/%08lx", (unsigned long)wkHashCur); SD_MMC.mkdir(p);
  String head = String(wkTitle) + "\n" + wkImgN + "\n";
  for (int i = 0; i < wkImgN; i++) { head += wkUrl[i]; head += '\n'; }
  wkPath(p, sizeof(p), wkHashCur, "art.txt");
  if (!wkWriteFile(p, head.c_str(), head.length(), wkText, strlen(wkText))) return;
  wkLoadSaved();
  String idx; char h[12];
  snprintf(h, sizeof(h), "%08lx", (unsigned long)wkHashCur);
  idx += h; idx += '\t'; idx += wkTitle; idx += '\n';
  int kept = 1;
  for (int i = 0; i < wkSvN; i++) {
    if (wkSvH[i] == wkHashCur) continue;
    if (kept >= WKA_SAVED) { wkRemoveDir(wkSvH[i]); continue; }
    snprintf(h, sizeof(h), "%08lx", (unsigned long)wkSvH[i]);
    idx += h; idx += '\t'; idx += wkSvT[i]; idx += '\n'; kept++;
  }
  wkWriteFile("/wiki/index.txt", nullptr, 0, idx.c_str(), idx.length());
}

static bool wkLoadRaw(int i) {
  if (!sdReady) return false;
  char p[48], n[12]; snprintf(n, sizeof(n), "i%d.raw", i); wkPath(p, sizeof(p), wkHashCur, n);
  if (!SD_MMC.exists(p)) return false;
  File f = SD_MMC.open(p, FILE_READ);
  if (!f) return false;
  uint8_t hd[8]; bool ok = f.read(hd, 8) == 8 && !memcmp(hd, "W565", 4);
  int w = hd[4] | (hd[5] << 8), h = hd[6] | (hd[7] << 8);
  if (ok && w > 0 && h > 0 && w <= 480 && h <= 480) {
    size_t bytes = (size_t)w * h * 2, got = 0;
    uint16_t* px = (uint16_t*)wkAlloc(bytes);
    while (px && got < bytes) { int r = f.read((uint8_t*)px + got, min((size_t)4096, bytes - got)); if (r <= 0) break; got += r; }
    if (px && got == bytes) { wkPx[i] = px; wkW[i] = w; wkH[i] = h; wkSt[i] = WKI_READY; }
    else { if (px) free(px); ok = false; }
  } else ok = false;
  f.close();
  return ok;
}

// ---------------------------------------------------------------------
// Artikel
// ---------------------------------------------------------------------
static void wkFreeArticle() {
  wkFull = false;
  wkGen++;                                   // hasil task lama diabaikan
  if (!wkJBusy && wkJBin) { free(wkJBin); wkJBin = nullptr; }
  if (wkText) { free(wkText); wkText = nullptr; }
  for (int i = 0; i < WIKI_MAX_IMG; i++) { if (wkPx[i]) { free(wkPx[i]); wkPx[i] = nullptr; } wkSt[i] = WKI_TODO; }
  wkImgN = 0; wkLines = 0; wkCols = 0; wkScroll = 0; wkView = 0;
}

static void wkOpen(const char* title) {
  char t[128]; strlcpy(t, title, sizeof(t));
  wkFreeArticle();
  strlcpy(wkTitle, t, sizeof(wkTitle));
  wkHashCur = wkHash(wkLang ? "en" : "id", wkTitle);
  wkMode = WKM_ARTICLE; wkMsg[0] = 0;
  strlcpy(wkLast, wkTitle, sizeof wkLast); wkLastLang = wkLang; wkPrefs(true);
  needRedraw = true;
}

static void wkOpenSaved(int idx) {
  if (idx < 0 || idx >= wkSvN) return;
  char p[48]; wkPath(p, sizeof(p), wkSvH[idx], "art.txt");
  uint32_t h = wkSvH[idx];
  File f = SD_MMC.open(p, FILE_READ);
  if (!f) { showToast(RPTR("Artikel tersimpan rusak")); return; }
  wkFreeArticle();
  wkHashCur = h;
  String s = f.readStringUntil('\n'); strlcpy(wkTitle, s.c_str(), sizeof(wkTitle));
  int n = f.readStringUntil('\n').toInt();
  wkImgN = constrain(n, 0, WIKI_MAX_IMG);
  for (int i = 0; i < wkImgN; i++) { String u = f.readStringUntil('\n'); strlcpy(wkUrl[i], u.c_str(), WKA_URL); }
  size_t rest = f.available();
  wkText = (char*)wkAlloc(rest + 1);
  if (wkText) { size_t r = f.read((uint8_t*)wkText, rest); wkText[r] = 0; }
  f.close();
  wkMode = WKM_ARTICLE; wkMsg[0] = 0;
  needRedraw = true;
}

static void wkSearch() {
  String q = wkQuery; q.trim();
  if (q.length() < 2) { showToast(RPTR("Ketik minimal 2 huruf")); vibWarn(); return; }
  if (!wifiConnected) { showToast(RPTR("WiFi belum terhubung")); vibWarn(); return; }
  if (!nasaHeapReadyForTask() || wkJBusy) { showToast(RPTR("Sedang sibuk, coba lagi")); vibWarn(); return; }
  shRecord(SH_WIKI, q.c_str());
  wkGen++;
  wkResN = 0; wkMode = WKM_RESULTS;
  strlcpy(wkMsg, RPTR("Mencari..."), sizeof(wkMsg));
  if (!wkStart(WKJ_SEARCH, q.c_str(), 0)) strlcpy(wkMsg, RPTR("Memori belum cukup"), sizeof(wkMsg));
  needRedraw = true;
}

// Simpan hasil dekode S3 ke memori + SD
static void wkTakePixels(int i) {
  wkPx[i] = wkJPx; wkJPx = nullptr; wkW[i] = wkJW; wkH[i] = wkJH; wkSt[i] = WKI_READY;
  if (sdReady) {
    char p[48], n[12]; snprintf(n, sizeof(n), "i%d.raw", i); wkPath(p, sizeof(p), wkHashCur, n);
    uint8_t hd[8] = { 'W', '5', '6', '5', (uint8_t)wkW[i], (uint8_t)(wkW[i] >> 8), (uint8_t)wkH[i], (uint8_t)(wkH[i] >> 8) };
    wkWriteFile(p, hd, 8, wkPx[i], (size_t)wkW[i] * wkH[i] * 2);
  }
}

static bool wkUseLuckfox() {
#if RP_LFX_LINK
  return sdReady && SD_MMC.exists("/.update/wiki.ok");
#else
  return false;
#endif
}

static void wkFinishJob() {
  const bool stale = wkJGen != wkGen;
  if (!stale && wkJType == WKJ_SEARCH) {
    wkResN = wkJN < 0 ? 0 : wkJN;
    if (wkJN < 0) snprintf(wkMsg, sizeof(wkMsg), RPTR("Gagal mencari (HTTP %d)"), wkJCode);
    else strlcpy(wkMsg, wkResN ? "" : RPTR("Tidak ada hasil"), sizeof(wkMsg));
  } else if (!stale && wkJType == WKJ_ARTICLE) {
    if (wkJText && wkJText[0]) {
      wkText = wkJText; wkJText = nullptr; wkImgN = wkJN; wkCols = 0;
      wkSaveArticle();
    } else snprintf(wkMsg, sizeof(wkMsg), RPTR("Gagal memuat (HTTP %d)"), wkJCode);
  } else if (!stale) {                        // IMAGE / DECODE
    const int i = wkJIdx;
    if (wkJPx) wkTakePixels(i);
    else if (wkJType == WKJ_IMAGE && !wkJDecode && wkJBin) {   // serahkan ke Luckfox
      char p[48], n[12]; snprintf(n, sizeof(n), "i%d.src", i); wkPath(p, sizeof(p), wkHashCur, n);
      wkSt[i] = WKI_FAIL;
      if (wkWriteFile(p, nullptr, 0, wkJBin, wkJBinN)) {
        char req[40]; int l = snprintf(req, sizeof(req), "%08lx %d %d\n", (unsigned long)wkHashCur, max(SCR_W, SCR_H), min(SCR_W, SCR_H));
        if (wkWriteFile("/.update/WIKIPREP", nullptr, 0, req, l)) { wkSt[i] = WKI_PREP; wkPrepMs = millis(); }
      }
      if (wkSt[i] == WKI_PREP) return;       // simpan wkJBin sbg cadangan sampai Luckfox selesai
    } else wkSt[i] = WKI_FAIL;
  }
  if (wkJText) { free(wkJText); wkJText = nullptr; }
  if (wkJBin) { free(wkJBin); wkJBin = nullptr; }
  if (wkJPx) { free(wkJPx); wkJPx = nullptr; }
  needRedraw = true;
}

// Dipanggil dari loop utama selama layar Wikipedia aktif
void wikiPoll() {
  if (wkJBusy) {
    if (!wkJDone) return;
    wkJBusy = false; wkJDone = false;
    wkFinishJob();
    return;
  }
  if (wkMode != WKM_ARTICLE && wkMode != WKM_IMAGE) return;
  // gambar yang sedang menunggu Luckfox
  for (int i = 0; i < wkImgN; i++) {
    if (wkSt[i] != WKI_PREP) continue;
    if (millis() - wkPollMs < 250) return;
    wkPollMs = millis();
    bool done = wkLoadRaw(i);
    if (!done) {
      char p[48], n[12]; snprintf(n, sizeof(n), "i%d.bad", i); wkPath(p, sizeof(p), wkHashCur, n);
      if (SD_MMC.exists(p) || millis() - wkPrepMs > 15000) {       // cadangan: dekode di S3
        wkSt[i] = WKI_BUSY; wkJDecode = true;
        wkJMaxW = max(SCR_W, SCR_H); wkJMaxH = min(SCR_W, SCR_H);
        if (!wkStart(WKJ_DECODE, nullptr, i)) wkSt[i] = WKI_FAIL;
        return;
      }
      return;
    }
    if (wkJBin) { free(wkJBin); wkJBin = nullptr; }
    needRedraw = true;
    return;
  }
  if (!wkText) {                              // muat teks artikel
    if (!wkMsg[0]) {
      if (!wifiConnected) strlcpy(wkMsg, RPTR("WiFi belum terhubung"), sizeof(wkMsg));
      else if (nasaHeapReadyForTask() && wkStart(WKJ_ARTICLE, wkTitle, 0)) return;
      else strlcpy(wkMsg, RPTR("Memori belum cukup"), sizeof(wkMsg));
      needRedraw = true;
    }
    return;
  }
  for (int i = 0; i < wkImgN; i++) {          // gambar satu per satu (patuhi batas Wikimedia)
    if (wkSt[i] != WKI_TODO) continue;
    if (wkLoadRaw(i)) { needRedraw = true; return; }
    if (!wifiConnected || !nasaHeapReadyForTask()) return;
    wkJDecode = !wkUseLuckfox();
    wkJMaxW = max(SCR_W, SCR_H); wkJMaxH = min(SCR_W, SCR_H);
    wkSt[i] = wkStart(WKJ_IMAGE, wkUrl[i], i) ? WKI_BUSY : WKI_FAIL;
    return;
  }
}

// ---------------------------------------------------------------------
// Gambar layar
// ---------------------------------------------------------------------
static int wkTop()    { return wkFull && wkMode == WKM_ARTICLE ? 22 : 58; }
static int wkBot()    { return wkFull && wkMode == WKM_ARTICLE ? SCR_H - 2 : SCR_H - 18; }
static int wkHeroH()  { return wkImgN ? min(150, (wkBot() - wkTop()) / 2) : 0; }
static int wkScrollMax() {
  int total = (wkHeroH() ? wkHeroH() + 8 : 0) + wkLines * 13;
  return max(0, total - (wkBot() - wkTop()));
}

// gambar RGB565 diperkecil (nearest) agar muat di kotak, di tengah
static void wkBlit(LGFX_Sprite& s, int i, int bx, int by, int bw, int bh) {
  if (wkSt[i] != WKI_READY || !wkPx[i]) {
    const char* m = wkSt[i] == WKI_FAIL ? RPTR("Gambar gagal") : RPTR("Memuat gambar...");
    s.setTextColor(T().subtext); s.setCursor(bx + (bw - (int)s.textWidth(m)) / 2, by + bh / 2 - 4); s.print(m);
    return;
  }
  int w = wkW[i], h = wkH[i], dw = w, dh = h;
  if (dw > bw) { dh = dh * bw / dw; dw = bw; }
  if (dh > bh) { dw = dw * bh / dh; dh = bh; }
  if (dw < 1 || dh < 1) return;
  static uint16_t line[480];
  int x0 = bx + (bw - dw) / 2, y0 = by + (bh - dh) / 2;
  if (dw > 480) dw = 480;
  for (int y = 0; y < dh; y++) {
    const uint16_t* src = wkPx[i] + (size_t)(y * h / dh) * w;
    for (int x = 0; x < dw; x++) line[x] = src[x * w / dw];
    s.pushImage(x0, y0 + y, dw, 1, (const lgfx::rgb565_t*)line);
  }
}

static void wkRow(LGFX_Sprite& s, int y, const char* text) {
  drawGlassPanel(s, 8, y, SCR_W - 16, 26, 10, T().surface, 190);
  char b[128]; size_t n = strlen(text);
  wkJsonStr(text, n, 0, b, sizeof(b), true, false);       // judul UTF-8 -> ASCII
  ccFitLabel(s, b, sizeof(b), SCR_W - 36);
  s.setTextColor(T().text); s.setCursor(18, y + 9); s.print(b);
}

static void wkDrawArticle(LGFX_Sprite& s) {
  if (!wkText) {
    s.setTextColor(T().accent); s.setCursor(16, 70);
    s.print(wkMsg[0] ? wkMsg : RPTR("Memuat artikel..."));
    return;
  }
  const uint16_t bg = wkTheme == 1 ? 0xF75A : wkTheme == 2 ? 0x1082 : T().bg;
  const uint16_t fg = wkTheme == 1 ? 0x41A4 : wkTheme == 2 ? 0xD69A : T().text;
  const uint16_t hd = wkTheme == 1 ? 0x9A20 : wkTheme == 2 ? 0x7D7F : T().accent;
  const int cols = wkCW(), mx = (SCR_W - cols * 6) / 2;
  s.fillRect(0, wkTop(), SCR_W, SCR_H - wkTop(), bg);
  if (cols != wkCols) {
    if (!wkOff) wkOff = (uint32_t*)wkAlloc(WKA_MAXLINES * sizeof(uint32_t));
    if (!wkLen) wkLen = (uint8_t*)wkAlloc(WKA_MAXLINES);
    wkLines = (wkOff && wkLen) ? wkWrap(wkText, cols, wkOff, wkLen, WKA_MAXLINES) : 0;
    wkCols = cols;
  }
  if (wkScroll > wkScrollMax()) wkScroll = wkScrollMax();
  int top = wkTop(), y = top - (int)wkScroll;
  s.setClipRect(0, top, SCR_W, wkBot() - top);
  if (wkHeroH()) {
    if (y + wkHeroH() > top) wkBlit(s, 0, 8, y, SCR_W - 16, wkHeroH());
    y += wkHeroH() + 8;
  }
  char b[256];
  for (int i = 0; i < wkLines; i++, y += 13) {
    if (y + 10 < top) continue;
    if (y > wkBot()) break;
    memcpy(b, wkText + wkOff[i], wkLen[i]); b[wkLen[i]] = 0;
    bool head = b[0] == '=' && b[1] == '=';
    char* t = b;
    if (head) { while (*t == '=' || *t == ' ') t++; int l = strlen(t); while (l && (t[l - 1] == '=' || t[l - 1] == ' ')) t[--l] = 0; }
    brwSmooth(s, mx, y, t, head ? hd : fg, bg, 1);
  }
  s.clearClipRect();
  const int mxs = wkScrollMax();
  if (mxs > 0) {
    const int view = wkBot() - top, th = max(18, view * view / (view + mxs));
    s.fillRect(SCR_W - 3, top + (int)((view - th) * wkScroll / mxs), 2, th, blend565(bg, fg, 110));
  }
}

void drawWiki(LGFX_Sprite& s) {
  if (wkMode == WKM_IMAGE) {
    s.fillScreen(TFT_BLACK);
    s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
    wkBlit(s, wkView, 0, 14, SCR_W, SCR_H - 34);
    char n[24]; snprintf(n, sizeof(n), "%d / %d", wkView + 1, wkImgN);
    s.setTextColor(TFT_WHITE); s.setCursor((SCR_W - (int)s.textWidth(n)) / 2, 4); s.print(n);
    drawBack(s); drawToast(s);
    return;
  }
  if (!drawBlurBackdrop(s, 150)) iosBackdrop(s);   // latar buram, tanpa wallpaper tajam
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  const bool full = wkFull && wkMode == WKM_ARTICLE;
  if (!full) drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  if (wkMode == WKM_HOME) {
    int bx = 46, bw = SCR_W - 10 - WKA_GO_W - 4 - bx;
    nyxAaRR(s, 10, 29, 30, 20, 10, blend565(T().bg, T().text, 28));
    s.setTextColor(T().text); s.setCursor(19, 35); s.print(wkLang ? "EN" : "ID");
    nyxAaRR(s, bx, 29, bw, 20, 10, blend565(T().bg, T().text, 28));
    char q[64]; strlcpy(q, wkQuery.c_str(), sizeof(q)); ccFitLabel(s, q, sizeof(q), bw - 20);
    s.setTextColor(q[0] ? T().text : T().subtext); s.setCursor(bx + 10, 35); s.print(q[0] ? q : RPTR("Cari di Wikipedia"));
    nyxAaRR(s, SCR_W - 10 - WKA_GO_W, 29, WKA_GO_W, 20, 10, T().accent);
    s.setTextColor(T().bg); s.setCursor(SCR_W - 10 - WKA_GO_W + 14, 35); s.print(RPTR("Cari"));
    bool kbOn = kbVisible && kbTarget == &wkQuery;
    if (kbOn) { shDraw(s, SH_WIKI, wkQuery.c_str(), 58); drawKb(s); }
    else {
      if (wkLast[0]) {
        brwIcon(s, BI_BOOK, 20, 73, 0.75f, T().accent, 0.8f);
        s.setTextColor(T().subtext); s.setCursor(34, 60); s.print(RPTR("Lanjutkan membaca"));
        char l[128]; wkJsonStr(wkLast, strlen(wkLast), 0, l, sizeof(l), true, false); ccFitLabel(s, l, sizeof(l), SCR_W - 46);
        s.setTextColor(T().text); s.setCursor(34, 74); s.print(l);
      }
      s.setTextColor(T().subtext); s.setCursor(12, wkListY() - 12);
      s.print(wkSvN ? RPTR("Tersimpan (bisa dibaca offline)") : RPTR("Belum ada artikel tersimpan"));
      int y = wkListY() - (int)wkScroll;
      s.setClipRect(0, wkListY() - 2, SCR_W, wkBot() - wkListY() + 2);
      for (int i = 0; i < wkSvN; i++, y += 30) if (y + 26 > wkListY() - 2 && y < wkBot()) wkRow(s, y, wkSvT[i]);
      s.clearClipRect();
    }
  } else {
    const char* src = wkMode == WKM_RESULTS ? wkQuery.c_str() : wkTitle;
    char t[128]; wkJsonStr(src, strlen(src), 0, t, sizeof(t), true, false);
    ccFitLabel(s, t, sizeof(t), SCR_W - 56);
    if (!full) {
      iosTitle(s, 10, 26, t);
      if (wkMode == WKM_ARTICLE) brwIcon(s, BI_THEME, SCR_W - 22, 39, 0.9f, T().text);
    }
    if (wkMode == WKM_RESULTS) {
      if (wkMsg[0]) { s.setTextColor(T().subtext); s.setCursor(16, 70); s.print(wkMsg); }
      for (int i = 0; i < wkResN; i++) wkRow(s, wkTop() + 4 + i * 30 - (int)wkScroll, wkRes[i]);
    } else wkDrawArticle(s);
  }
  if (!full) drawBack(s);
  drawToast(s);
}

// ---------------------------------------------------------------------
// Sentuh
// ---------------------------------------------------------------------
void wikiEnter() {
  wkMode = WKM_HOME; wkScroll = 0; wkDown = false; wkMsg[0] = 0;
  wkLoadSaved(); wkPrefs(false); wkFull = false;
  needRedraw = true;
}

void wikiExit() {
  if (kbVisible && kbTarget == &wkQuery) { kbVisible = false; kbTarget = nullptr; }
  wkFreeArticle();
  wkMode = WKM_HOME;
}

static void wkTap(int x, int y) {
  if (wkMode == WKM_IMAGE) {
    if (x < SCR_W / 3) wkView = (wkView + wkImgN - 1) % wkImgN;
    else if (x > SCR_W * 2 / 3) wkView = (wkView + 1) % wkImgN;
    else wkMode = WKM_ARTICLE;
  } else if (wkMode == WKM_HOME) {
    if (y >= 24 && y < 56) {
      if (x < 44) { wkLang ^= 1; vibTap(); }
      else if (x >= SCR_W - 12 - WKA_GO_W) { if (kbVisible) { kbVisible = false; kbTarget = nullptr; } wkSearch(); }
      else { kbTarget = &wkQuery; kbVisible = true; kbMode = KB_LOWER; }
    } else if (wkLast[0] && y >= 58 && y < 90) {
      vibTap(); wkLang = wkLastLang; wkScroll = 0; char l[128]; strlcpy(l, wkLast, sizeof l); wkOpen(l);
    } else if (y >= wkListY() - 2 && y < wkBot()) {
      int i = (y - wkListY() + (int)wkScroll) / 30;
      if (i >= 0 && i < wkSvN) { vibTap(); wkScroll = 0; wkOpenSaved(i); }
    }
  } else if (wkMode == WKM_RESULTS) {
    int i = (y - wkTop() - 4 + (int)wkScroll) / 30;
    if (y >= wkTop() && i >= 0 && i < wkResN) { vibTap(); wkOpen(wkRes[i]); }
  } else if (wkMode == WKM_ARTICLE && !wkFull && y >= 24 && y < 56 && x >= SCR_W - 40) {
    wkTheme = (wkTheme + 1) % 3; wkPrefs(true); vibTap();
  } else if (wkText && wkImgN && y >= wkTop() && y < wkTop() + wkHeroH() - (int)wkScroll) {
    wkView = 0; wkMode = WKM_IMAGE; vibTap();
  }
  needRedraw = true;
}

void wikiTouch(int x, int y, bool held, bool isNew) {
  const bool kbOn = wkMode == WKM_HOME && kbVisible && kbTarget == &wkQuery;
  if (isNew) {
    wkDown = false;
    if (kbOn && y >= kbY() - 2) { kbTouch(x, y); needRedraw = true; return; }
    if (kbOn) {
      int r = shTouch(SH_WIKI, wkQuery.c_str(), wkQuery, x, y, 58);
      if (r == 2) { kbVisible = false; kbTarget = nullptr; wkSearch(); }
      if (r) { needRedraw = true; return; }
    }
    if (!(wkFull && wkMode == WKM_ARTICLE) && isBack(x, y)) {
      if (wkMode == WKM_IMAGE) wkMode = WKM_ARTICLE;
      else if (wkMode == WKM_ARTICLE) { wkFreeArticle(); wkMode = wkResN ? WKM_RESULTS : WKM_HOME; wkMsg[0] = 0; if (wkMode == WKM_HOME) wkLoadSaved(); }
      else if (wkMode == WKM_RESULTS) { wkGen++; wkResN = 0; wkScroll = 0; wkMode = WKM_HOME; wkLoadSaved(); }
      else if (kbOn) { kbVisible = false; kbTarget = nullptr; }
      else navBack();
      needRedraw = true;
      return;
    }
    wkDown = true; wkMoved = rpCatchDrag; wkAcc = 0; wkPx0 = x; wkPy0 = y; wkLy = y;
    return;
  }
  if (held) {
    if (!wkDown) return;
    if (!wkMoved && abs(y - wkPy0) > 8) wkMoved = true;
    if (wkMoved && wkMode != WKM_IMAGE) {
      wkScroll += (float)(wkLy - y);
      int mx = wkMode == WKM_ARTICLE ? wkScrollMax()
             : max(0, (wkMode == WKM_HOME ? wkSvN : wkResN) * 30 - (wkBot() - (wkMode == WKM_HOME ? wkListY() : wkTop() + 4)));
      if (wkScroll > mx) wkScroll = mx;
      if (wkScroll < 0) wkScroll = 0;
      if (wkMode == WKM_ARTICLE) {
        const int dy = wkLy - y;
        if ((dy > 0) != (wkAcc > 0)) wkAcc = 0;
        wkAcc += dy;
        const bool was = wkFull;
        if (wkAcc > 24 && wkScroll > 40 && wkScrollMax() > 60) wkFull = true;
        else if (wkAcc < -24 || wkScroll <= 0) wkFull = false;
        if (was != wkFull) wkScroll = constrain(wkScroll + (wkFull ? -36.0f : 36.0f), 0.0f, (float)wkScrollMax());
      }
      needRedraw = true;
    }
    wkLy = y;
    return;
  }
  if (!wkDown) return;
  wkDown = false;
  if (!wkMoved) wkTap(wkPx0, wkPy0);
}

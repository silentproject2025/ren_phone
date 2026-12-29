// =====================================================================
// browser_renphone.ino -- app BROWSER teks (SCR_BROWSER)   // BROWSER_APP_V1  BRW_BACA_V1
// =====================================================================
// * Browser teks: ketik alamat web (atau kata kunci -> dicari lewat DuckDuckGo Lite), ketuk "Buka".
//   Halaman HTML diunduh lewat HTTP/HTTPS (tanpa cek sertifikat, sama seperti app jaringan lain),
//   diubah jadi teks polos (script/style dibuang, judul diambil, daftar/paragraf dirapikan), lalu
//   dibungkus per baris sesuai lebar layar. Gambar, CSS, dan JavaScript TIDAK didukung.
// * Tautan <a href> dinomori [1], [2], ... di dalam teks. Ketuk "Tautan" untuk daftar tautan halaman
//   (ada paging), ketuk satu untuk membukanya.
// * Geser jari naik/turun = gulir. Chip: "<" halaman sebelumnya (riwayat 8), "Muat" ulang, "Tautan", "Atas".
// * Teks hanya ASCII (font bawaan): tanda kutip/strip melengkung dipetakan ke ' " -, huruf beraksen dibuang.
// * Unduhan memakai task terpisah dengan stack di PSRAM (pola sama dgn app Cuaca/Gempa); buffer teks,
//   indeks baris, dan daftar tautan semua di PSRAM/EXT_RAM supaya RAM internal tidak terpakai.
// Dipasang ke phone.ino (enum SCR_BROWSER, apps[], ikon '^') dan features_renphone.ino (brwPoll()).
// ATURAN PROYEK: fungsi publik hanya bertipe primitif / LGFX_Sprite& (bug prototype arduino-cli).
// =====================================================================

#include "browser_core.h"


#define BRW_BODY_MAX   (160 * 1024)   // batas unduhan HTML mentah
#define BRW_HIST       8
#define BRW_LH         13             // tinggi baris teks (px)

static uint8_t  brwMode = 0;          // 0 = halaman, 1 = ketik alamat, 2 = daftar tautan
static String   brwInput;             // isi kotak alamat (diedit keyboard)
static char     brwUrl[BRW_URL_LEN] EXT_RAM_BSS_ATTR = "";        // alamat halaman yang sedang tampil
static char     brwReq[BRW_URL_LEN] EXT_RAM_BSS_ATTR = "";        // alamat yang diminta task
static char     brwErr[44] EXT_RAM_BSS_ATTR = "";
static volatile bool brwBusy = false;
static volatile bool brwDone = false;                // task selesai -> brwPoll() menyalakan needRedraw
#define BRW_H_PUSH 0                   // halaman baru -> masuk riwayat
#define BRW_H_KEEP 1                   // muat ulang -> riwayat tetap
#define BRW_H_FWD  3
#define BRW_H_BACK 2                   // tombol "<" -> buang halaman sekarang dari riwayat
static volatile uint8_t brwHMode = BRW_H_PUSH;
static int      brwScroll = 0;                       // px
static bool     brwDrag = false;
static int      brwLastY = 0;
static int      brwLinkPage = 0;
static char     brwHist[BRW_HIST][BRW_URL_LEN] EXT_RAM_BSS_ATTR;
static int      brwHistN = 0, brwPos = -1;   // posisi di riwayat (untuk mundur/maju)
static TaskHandle_t  brwTaskHandle = NULL;
static StackType_t*  brwTaskStack = nullptr;
static StaticTask_t* brwTaskTCB = nullptr;

// ---------------------------------------------------------------------
// Buffer (PSRAM)
// ---------------------------------------------------------------------
static bool brwAllocBufs() {
  if (!brwTxt) brwTxt = (char*)ps_malloc(BRW_TXT_CAP);
  if (!brwLnS) brwLnS = (int32_t*)ps_malloc(sizeof(int32_t) * BRW_MAX_LINES);
  if (!brwLnE) brwLnE = (int32_t*)ps_malloc(sizeof(int32_t) * BRW_MAX_LINES);
  return brwTxt && brwLnS && brwLnE;
}

// ---------------------------------------------------------------------
// Unduh (task terpisah)
// ---------------------------------------------------------------------
static uint8_t brwZoomReq = 1, brwZoom = 1;
static bool    brwHome = true, brwMenu = false;
static const int BRW_TOP = 56;
// ---- gambar (BRW_IMG_V1): diunduh sesudah teks tampil, didekode ke sprite PSRAM ----
#define BRW_IMG_MAX (300 * 1024)
static LGFX_Sprite* brwSpr[BRW_IMGS];
static volatile uint8_t brwImgSt[BRW_IMGS];          // 0 = memuat, 1 = siap, 2 = gagal
static volatile bool brwStop = false;                // pengguna pindah halaman
static char brwPend[BRW_URL_LEN] EXT_RAM_BSS_ATTR = "";
static uint8_t brwPendMode = 0;
struct BrwSink : public Stream {
  uint8_t* b; size_t n = 0;
  size_t write(const uint8_t* d, size_t l) override { if (brwStop || n + l > BRW_IMG_MAX) return 0; memcpy(b + n, d, l); n += l; return l; }
  size_t write(uint8_t c) override { return write(&c, 1); }
  int available() override { return 0; } int read() override { return -1; } int peek() override { return -1; }
};
static bool brwImgSize(const uint8_t* b, size_t n, int& w, int& h, bool& png) {
  png = n > 24 && !memcmp(b, "\x89PNG", 4);
  if (png) { w = b[18] << 8 | b[19]; h = b[22] << 8 | b[23]; return w > 0 && h > 0; }
  if (n < 4 || b[0] != 0xFF || b[1] != 0xD8) return false;
  for (size_t i = 2; i + 9 < n;) {
    if (b[i] != 0xFF) return false;
    const uint8_t m = b[i + 1];
    if (m == 0xC0 || m == 0xC1) { h = b[i + 5] << 8 | b[i + 6]; w = b[i + 7] << 8 | b[i + 8]; return w > 0 && h > 0; }   // JPEG baseline saja
    i += 2 + (b[i + 2] << 8 | b[i + 3]);
  }
  return false;
}
static void brwImgDecode(int i, const uint8_t* b, size_t n) {
  int w, h; bool png;
  if (!brwImgSize(b, n, w, h, png)) return;
  float sc = min((float)(SCR_W - 16) / w, (float)(BRW_IMG_ROWS * BRW_LH - 4) / h); if (sc > 1) sc = 1;
  const int dw = max(1, (int)(w * sc)), dh = max(1, (int)(h * sc));
  LGFX_Sprite* sp = new LGFX_Sprite(); sp->setPsram(true); sp->setColorDepth(16);
  if (sp->createSprite(dw, dh) && (png ? sp->drawPng(b, n, 0, 0, 0, 0, 0, 0, sc, sc) : sp->drawJpg(b, n, 0, 0, 0, 0, 0, 0, sc, sc))) { brwSpr[i] = sp; brwImgSt[i] = 1; }
  else delete sp;
}
static void brwImgFree() { for (int i = 0; i < BRW_IMGS; i++) { if (brwSpr[i]) delete brwSpr[i]; brwSpr[i] = nullptr; brwImgSt[i] = 0; } }
static size_t brwImgGet(const char* url, uint8_t* buf) {        // 0 = gagal / lebih besar dari batas
  if (brwStop || WiFi.status() != WL_CONNECTED) return 0;
  nasaWaitForHeap();
  WiFiClientSecure sc; WiFiClient pc;
  HTTPClient http; http.setTimeout(10000); http.setConnectTimeout(8000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setUserAgent("Mozilla/5.0 (RenPhone; ESP32-S3) TextBrowser/1.0");
  http.addHeader("Accept", "image/jpeg,image/png");
  bool began;
  if (!strncasecmp(url, "https://", 8)) { sc.setInsecure(); began = http.begin(sc, url); }
  else began = http.begin(pc, url);
  size_t n = 0;
  if (began) {
    if (http.GET() == HTTP_CODE_OK) { BrwSink sink; sink.b = buf; if (http.writeToStream(&sink) > 0) n = sink.n; }
    http.end();
  }
  return n;
}
static void brwImgFetch() {                                     // BRW_GAMBAR_V1
  uint8_t* buf = (uint8_t*)ps_malloc(BRW_IMG_MAX);
  for (int i = 0; i < brwImgN && !brwStop; i++) {
    if (buf) {
      size_t n = brwImgGet(brwImgSrc[i], buf);
      if (n) brwImgDecode(i, buf, n);
      if (brwImgSt[i] != 1) {                                   // format lain / terlalu besar -> jadi JPEG baseline
        char enc[BRW_IMG_URL * 3], px[BRW_IMG_URL * 3 + 96];
        brwEnc(brwImgSrc[i], enc, sizeof enc);
        snprintf(px, sizeof px, "https://wsrv.nl/?url=%s&w=%d&h=%d&fit=inside&we&output=jpg&q=75&bg=white",
                 enc, SCR_W - 16, BRW_IMG_ROWS * BRW_LH - 4);
        n = brwImgGet(px, buf);
        if (n) brwImgDecode(i, buf, n);
      }
    }
    if (brwImgSt[i] != 1) brwImgSt[i] = 2;
    brwDone = true;                                             // gambar ulang layar
  }
  free(buf);
}

// BRW_BACA_V1
static bool    brwFull = false, brwImgOnly = false;
static uint8_t brwTheme = 0;                          // 0 = ikut sistem, 1 = sepia, 2 = gelap
static int     brwDownX = 0, brwDownY = 0, brwAcc = 0, brwWantScroll = 0;
static bool    brwMoved = false;
extern bool    rpCatchDrag;                          // BRW_FLING_V1 (phone.ino)
static volatile bool brwRecDirty = false;
#define BRW_NREC 2
static char    brwRecU[BRW_NREC][BRW_URL_LEN] EXT_RAM_BSS_ATTR;
static char    brwRecT[BRW_NREC][44] EXT_RAM_BSS_ATTR;
static int     brwRecScroll = 0;
static int brwCols() { int c = (SCR_W - 16) / (6 * brwZoom); return (brwReader && c > 62) ? 62 : c; }
static int brwMX()   { int m = (SCR_W - brwCols() * 6 * brwZoom) / 2; return m < 8 ? 8 : m; }

static void brwTaskFunc(void* parameter) {
  if (brwImgOnly) { brwImgOnly = false; brwImgFetch(); brwTaskHandle = NULL; vTaskDelete(NULL); return; }
  bool ok = false;
  brwErr[0] = 0;
  char url[BRW_URL_LEN]; strlcpy(url, brwReq, sizeof(url));
  if (WiFi.status() == WL_CONNECTED) {
    nasaWaitForHeap();
    WiFiClientSecure sc; WiFiClient pc;                       // dibuat SEBELUM http supaya hidup lebih lama dari HTTPClient (pola app Cuaca)
    HTTPClient http; http.setTimeout(15000); http.setConnectTimeout(12000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent("Mozilla/5.0 (RenPhone; ESP32-S3) TextBrowser/1.0");
    http.addHeader(RPTR("Accept"), "text/html,text/plain;q=0.9,*/*;q=0.5");
    http.addHeader("Accept-Language", "id,en;q=0.8");
    bool began = false;
    if (!strncasecmp(url, "https://", 8)) { sc.setInsecure(); sc.setTimeout(15000); began = http.begin(sc, url); }
    else { pc.setTimeout(15000); began = http.begin(pc, url); }
    if (began) {
      int code = http.GET();
      if (code == HTTP_CODE_OK) {
        String body = rpHttpBody(http, BRW_BODY_MAX);
        if (body.length() == 0) snprintf(brwErr, sizeof(brwErr), RPTR("Halaman kosong"));
        else if (brwAllocBufs()) {
          brwImgFree(); brwImgOn = true;
          brwConvert(body.c_str(), body.length(), url);
          if (brwReader && brwTxtLen < 200) {                 // mode baca membuang terlalu banyak
            brwReader = false; brwConvert(body.c_str(), body.length(), url); brwReader = true;
          }
          brwWrap(brwCols());
          ok = true;
        } else snprintf(brwErr, sizeof(brwErr), RPTR("Memori habis"));
      } else if (code > 0) snprintf(brwErr, sizeof(brwErr), "HTTP %d", code);
      else snprintf(brwErr, sizeof(brwErr), RPTR("Gagal tersambung"));
      http.end();
    } else snprintf(brwErr, sizeof(brwErr), RPTR("Alamat tidak valid"));
  } else strlcpy(brwErr, RPTR("WiFi belum terhubung"), sizeof(brwErr));
  if (ok) {
    strlcpy(brwUrl, url, sizeof(brwUrl));
    brwScroll = 0; brwLinkPage = 0;
    if (brwHMode == BRW_H_PUSH) {
      brwHistN = brwPos + 1;                                   // buang riwayat "maju"
      if (brwHistN == BRW_HIST) { memmove(brwHist[0], brwHist[1], BRW_URL_LEN * (BRW_HIST - 1)); brwHistN--; }
      strlcpy(brwHist[brwHistN++], url, BRW_URL_LEN); brwPos = brwHistN - 1;
    } else if (brwHMode == BRW_H_BACK && brwPos > 0) brwPos--;
    else if (brwHMode == BRW_H_FWD && brwPos + 1 < brwHistN) brwPos++;
    brwRecDirty = true;
  }
  brwBusy = false;
  brwDone = true;
  if (ok) brwImgFetch();
  brwTaskHandle = NULL;
  vTaskDelete(NULL);
}

// ---- cache halaman di PSRAM: kembali/maju tanpa unduh ulang ----
#define BRW_CACHE 4
struct BrwPg {
  char url[BRW_URL_LEN], title[44]; char* txt; size_t len; int scroll, linkN, imgN; uint32_t age; bool reader;
  int32_t a[BRW_MAX_LINKS], b[BRW_MAX_LINKS];
  char href[BRW_MAX_LINKS][BRW_HREF_LEN], lbl[BRW_MAX_LINKS][BRW_LBL_LEN], img[BRW_IMGS][BRW_IMG_URL];
};
static BrwPg* brwPg[BRW_CACHE];
static float brwProgV = 0;
static uint32_t brwAge = 0;
static int brwPgFind(const char* u) { for (int i = 0; i < BRW_CACHE; i++) if (brwPg[i] && brwPg[i]->txt && !strcmp(brwPg[i]->url, u)) return i; return -1; }
static void brwPgSave() {
  if (!brwUrl[0] || brwLnN <= 0 || !brwTxt) return;
  int i = brwPgFind(brwUrl);
  if (i < 0) {
    i = 0;
    for (int k = 0; k < BRW_CACHE; k++) { if (!brwPg[k]) { i = k; break; } if (brwPg[k]->age < brwPg[i]->age) i = k; }
  }
  if (!brwPg[i]) { brwPg[i] = (BrwPg*)ps_malloc(sizeof(BrwPg)); if (!brwPg[i]) return; brwPg[i]->txt = nullptr; }
  BrwPg& g = *brwPg[i];
  free(g.txt); g.txt = (char*)ps_malloc(brwTxtLen + 1); if (!g.txt) return;
  memcpy(g.txt, brwTxt, brwTxtLen + 1); g.len = brwTxtLen;
  strlcpy(g.url, brwUrl, sizeof g.url); strlcpy(g.title, brwTitle, sizeof g.title);
  g.scroll = brwScroll; g.linkN = brwLinkN; g.imgN = brwImgN; g.age = ++brwAge; g.reader = brwReader;
  memcpy(g.a, brwLkA, sizeof g.a); memcpy(g.b, brwLkB, sizeof g.b);
  memcpy(g.href, brwLinkHref, sizeof g.href); memcpy(g.lbl, brwLinkLbl, sizeof g.lbl);
  memcpy(g.img, brwImgSrc, sizeof g.img);
}
static bool brwPgRestore(const char* u) {
  int i = brwPgFind(u);
  if (i < 0 || brwPg[i]->reader != brwReader || !brwAllocBufs()) return false;
  BrwPg& g = *brwPg[i];
  brwImgFree();
  memcpy(brwTxt, g.txt, g.len + 1); brwTxtLen = g.len; g.age = ++brwAge;
  strlcpy(brwUrl, g.url, sizeof brwUrl); strlcpy(brwTitle, g.title, sizeof brwTitle);
  brwLinkN = g.linkN; brwImgN = g.imgN;
  memcpy(brwLkA, g.a, sizeof g.a); memcpy(brwLkB, g.b, sizeof g.b);
  memcpy(brwLinkHref, g.href, sizeof g.href); memcpy(brwLinkLbl, g.lbl, sizeof g.lbl);
  memcpy(brwImgSrc, g.img, sizeof g.img);
  brwWrap(brwCols());
  brwScroll = g.scroll; brwLinkPage = 0; brwMode = 0; brwHome = false; brwErr[0] = 0; brwFull = false; brwProgV = 0;
  if (brwImgN > 0 && wifiConnected && nasaHeapReadyForTask()) {
    brwImgOnly = true; brwStop = false;
    if (createTaskPsramStack(brwTaskFunc, "brwTask", 16384, NULL, &brwTaskStack, &brwTaskTCB, &brwTaskHandle, 1) != pdPASS) { brwImgOnly = false; brwTaskHandle = NULL; }
  }
  needRedraw = true;
  return true;
}

static void brwLoad(const char* url, uint8_t hmode) {
  if (!brwBusy && brwTaskHandle != NULL && url && url[0]) {   // masih memuat gambar: hentikan, lalu buka
    brwStop = true; strlcpy(brwPend, url, sizeof(brwPend)); brwPendMode = hmode; return;
  }
  if (brwBusy || brwTaskHandle != NULL) { showToast(RPTR("Tunggu, masih memuat")); return; }
  if (!url || !url[0]) return;
  brwPgSave();
  if (hmode == BRW_H_BACK || hmode == BRW_H_FWD) {
    if (brwPgRestore(url)) {
      if (hmode == BRW_H_BACK && brwPos > 0) brwPos--;
      else if (hmode == BRW_H_FWD && brwPos + 1 < brwHistN) brwPos++;
      return;
    }
  }
  brwFull = false; brwWantScroll = 0;
  if (!wifiConnected) { showToast(RPTR("WiFi belum terhubung")); vibWarn(); return; }
  if (!nasaHeapReadyForTask()) { showToast(RPTR("Memori belum cukup")); vibWarn(); return; }
  if (!brwAllocBufs()) { showToast(RPTR("Memori habis")); vibWarn(); return; }
  strlcpy(brwReq, url, sizeof(brwReq));
  brwStop = false; brwHMode = hmode; brwErr[0] = 0; brwProgV = 8; brwBusy = true; brwMode = 0; brwHome = false; brwZoomReq = brwZoom;
  BaseType_t res = createTaskPsramStack(brwTaskFunc, "brwTask", 16384, NULL, &brwTaskStack, &brwTaskTCB, &brwTaskHandle, 1);
  if (res != pdPASS) { brwBusy = false; brwTaskHandle = NULL; strlcpy(brwErr, RPTR("Gagal memulai unduhan"), sizeof(brwErr)); }
  needRedraw = true;
}

static void brwGo(const char* typed) {
  char u[BRW_URL_LEN]; brwNormalize(typed, u, sizeof(u));
  if (!u[0]) { showToast(RPTR("Ketik alamat atau kata kunci")); vibWarn(); return; }
  brwLoad(u, BRW_H_PUSH);
}

// SEARCH_HIST_V1
#define BRW_SH_TOP 54
static const char* brwShFilter() { return brwInput == brwUrl ? "" : brwInput.c_str(); }
static void brwSubmit() { shRecord(SH_BRW, brwInput.c_str()); brwGo(brwInput.c_str()); }

static void brwProgStep() {       // merayap ke target tahap sekarang; selesai -> penuh lalu hilang
  const float target = brwBusy ? 75 : (brwTaskHandle != NULL ? 95 : 0);
  if (target > 0) brwProgV += (target - brwProgV) * 0.06f + 0.1f;
  else if (brwProgV > 0) brwProgV = brwProgV >= 100 ? 0 : min(100.0f, brwProgV + 25);
  else return;
  if (target > 0 && brwProgV > target) brwProgV = target;
  needRedraw = true;
}

static void brwRecIO(bool save) {
  Preferences p; p.begin("brw", !save);
  for (int i = 0; i < BRW_NREC; i++) {
    char k[3] = { 'r', (char)('0' + i), 0 }, t[3] = { 't', (char)('0' + i), 0 };
    if (save) { p.putString(k, brwRecU[i]); p.putString(t, brwRecT[i]); }
    else { strlcpy(brwRecU[i], p.getString(k, "").c_str(), BRW_URL_LEN); strlcpy(brwRecT[i], p.getString(t, "").c_str(), 44); }
  }
  if (save) p.putInt("rs", brwRecScroll); else brwRecScroll = p.getInt("rs", 0);
  p.end();
}
static void brwRecAdd() {
  if (strcmp(brwRecU[0], brwUrl)) {
    strlcpy(brwRecU[1], brwRecU[0], BRW_URL_LEN); strlcpy(brwRecT[1], brwRecT[0], 44);
    strlcpy(brwRecU[0], brwUrl, BRW_URL_LEN); brwRecScroll = 0;
  }
  strlcpy(brwRecT[0], brwTitle, 44);
  brwRecIO(true);
}
static int brwMaxScroll();

// dipanggil tiap putaran loop dari featuresLoopPoll()
void brwPoll() {
  static uint32_t tick = 0;
  if (millis() - tick >= 50) { tick = millis(); brwProgStep(); }
  if (brwDone) {
    brwDone = false; needRedraw = true;
    if (brwWantScroll && !brwBusy) { brwScroll = min(brwWantScroll, brwMaxScroll()); brwWantScroll = 0; }
  }
  if (brwRecDirty) { brwRecDirty = false; brwRecAdd(); }      // NVS ditulis dari loop utama, bukan dari task
  if (brwPend[0] && brwTaskHandle == NULL) { char u[BRW_URL_LEN]; strlcpy(u, brwPend, sizeof u); brwPend[0] = 0; brwLoad(u, brwPendMode); }
}

static void brwCloseKb() { if (kbVisible && kbTarget == &brwInput) { kbVisible = false; kbTarget = nullptr; } }

// ---------------------------------------------------------------------
// Geometri & UI ala browser HP   // BROWSER_UI_V2
// ---------------------------------------------------------------------
#define BRW_NBM 8
static char    brwBm[BRW_NBM][BRW_URL_LEN] EXT_RAM_BSS_ATTR;

static int brwBarY()  { return SCR_H - 42; }
static bool brwChrome() { return !brwFull || brwHome || brwBusy || brwErr[0] || brwMode != 0 || brwMenu; }
static int brwTop()   { return brwChrome() ? BRW_TOP : 22; }
static int brwBot()   { return brwChrome() ? brwBarY() - 2 : SCR_H - 2; }
static int brwLH()    { return BRW_LH * brwZoom; }
static int brwLinkRowH()    { return 26; }
static int brwLinkPerPage() { int n = (brwBot() - BRW_TOP - 20) / brwLinkRowH(); return n < 1 ? 1 : n; }
static int brwLinkPages()   { int per = brwLinkPerPage(); return brwLinkN > 0 ? (brwLinkN + per - 1) / per : 1; }
static int brwMaxScroll()   { int vis = brwBot() - brwTop(), tot = brwLnN * brwLH() + 6; return tot > vis ? tot - vis : 0; }
static void brwFit(LGFX_Sprite& s, char* buf, size_t cap, int maxW) { ccFitLabel(s, buf, cap, maxW); }
// Font halus 6x10, 4 tingkat alpha, dirender dari DejaVu Sans Mono (lisensi bebas DejaVu). WEB_AA_V1
static const uint8_t brwAA[95][60] = {
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,0,0,0,0,0,0,2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,1,2,2,1,0,0,1,2,2,1,0,0,1,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,2,1,2,1,0,0,2,0,2,0,2,3,3,3,3,3,0,1,2,1,2,0,3,3,3,3,3,2,0,2,0,2,0,0,1,2,1,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,1,1,0,0,0,2,3,3,3,0,0,3,1,1,0,0,0,2,2,2,0,0,0,0,1,2,3,1,0,0,1,2,2,1,0,3,3,3,2,0,0,0,1,1,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,1,3,2,0,0,0,2,1,2,1,0,0,1,3,2,1,2,1,0,0,2,2,0,0,1,2,1,2,3,1,0,0,1,2,1,2,0,0,0,2,3,1,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,2,3,3,1,0,0,3,1,0,0,0,0,2,2,0,0,0,1,2,2,2,0,2,2,1,0,2,2,2,2,2,0,1,3,1,0,2,3,3,2,2,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,2,1,0,0,0,1,2,0,0,0,0,2,1,0,0,0,0,3,1,0,0,0,0,3,0,0,0,0,0,3,1,0,0,0,0,2,1,0,0,0,0,1,2,0,0,0,0,0,2,1,0,0,0,0,0,0,0},
{0,0,2,0,0,0,0,0,2,1,0,0,0,0,1,2,0,0,0,0,1,3,0,0,0,0,0,3,0,0,0,0,1,3,0,0,0,0,1,2,0,0,0,0,2,1,0,0,0,0,2,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,2,1,1,2,0,0,1,3,3,1,0,0,1,3,3,1,0,0,2,1,1,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,2,0,0,0,0,2,2,0,0,2,3,3,3,3,2,0,0,2,2,0,0,0,0,2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,3,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,3,3,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,3,0,0,0,0,1,2,0,0,0,0,3,1,0,0,0,1,2,0,0,0,0,3,1,0,0,0,1,2,0,0,0,0,2,1,0,0,0,1,2,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,1,3,3,1,0,0,3,1,1,3,0,1,2,0,0,2,1,1,2,2,2,2,1,1,2,0,0,2,1,0,3,1,1,3,0,0,1,3,3,1,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,3,3,3,0,0,0,0,1,3,0,0,0,0,1,3,0,0,0,0,1,3,0,0,0,0,1,3,0,0,0,0,1,3,0,0,0,2,3,3,3,1,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,2,3,3,1,0,1,2,0,1,3,0,0,0,0,0,3,0,0,0,0,2,1,0,0,0,2,1,0,0,0,2,1,0,0,0,1,3,3,3,3,1,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,2,3,3,1,0,1,2,0,1,3,0,0,0,0,1,3,0,0,0,3,3,1,0,0,0,0,1,3,1,1,1,0,1,3,1,0,2,3,3,2,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,3,2,0,0,0,2,2,2,0,0,1,1,2,2,0,1,2,0,2,2,0,2,3,3,3,3,2,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,3,3,3,2,0,0,3,0,0,0,0,0,3,3,3,1,0,0,0,0,1,3,0,0,0,0,0,3,1,0,0,0,1,3,0,1,3,3,3,1,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,1,3,3,3,0,0,3,1,0,0,0,1,3,0,0,0,0,1,2,3,3,2,0,1,3,1,0,2,1,0,3,1,0,2,1,0,1,3,3,2,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,1,3,3,3,3,1,0,0,0,0,3,0,0,0,0,2,2,0,0,0,0,3,0,0,0,0,1,2,0,0,0,0,2,1,0,0,0,1,3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,2,3,3,2,0,1,3,1,1,3,1,0,3,1,1,3,0,0,2,3,3,2,0,1,3,0,0,3,1,1,3,0,0,3,1,0,2,3,3,2,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,2,3,3,1,0,1,2,0,1,3,0,1,2,0,1,3,1,0,2,3,3,2,1,0,0,0,0,3,1,0,0,0,2,3,0,0,3,3,3,1,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,3,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,2,2,0,1,2,2,1,0,2,3,1,0,0,0,0,1,2,2,1,0,0,0,0,1,2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,3,3,3,3,2,0,0,0,0,0,0,2,3,3,3,3,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,2,2,1,0,0,0,0,1,2,2,1,0,0,0,0,1,3,2,0,1,2,2,1,0,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,3,3,3,2,0,0,0,0,1,3,0,0,0,0,2,2,0,0,0,2,2,0,0,0,0,2,1,0,0,0,0,0,0,0,0,0,0,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,1,3,3,2,0,1,3,1,0,2,2,2,1,1,3,2,2,2,0,2,1,1,2,2,0,2,0,0,2,2,0,2,1,1,2,2,1,1,3,2,2,1,3,1,0,0,0,0,1,2,3,3,0},
{0,0,0,0,0,0,0,0,2,2,0,0,0,0,2,2,1,0,0,1,2,2,2,0,0,2,1,1,2,0,0,3,3,3,3,0,1,2,0,0,2,1,2,1,0,0,1,2,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,1,3,3,3,2,0,1,3,0,0,3,1,1,3,0,0,3,1,1,3,3,3,2,0,1,3,0,0,2,1,1,3,0,0,2,2,1,3,3,3,2,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,1,2,3,2,0,0,3,2,0,1,1,1,3,0,0,0,0,1,2,0,0,0,0,1,3,0,0,0,0,0,3,2,0,1,1,0,1,2,3,2,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,1,3,3,2,1,0,1,2,0,1,3,0,1,2,0,0,2,1,1,2,0,0,2,1,1,2,0,0,2,1,1,2,0,1,3,0,1,3,3,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,3,3,3,3,1,0,3,0,0,0,0,0,3,0,0,0,0,0,3,3,3,3,1,0,3,0,0,0,0,0,3,0,0,0,0,0,3,3,3,3,1,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,3,3,3,3,2,0,3,1,0,0,0,0,3,1,0,0,0,0,3,3,3,3,1,0,3,1,0,0,0,0,3,1,0,0,0,0,3,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,1,3,3,2,0,0,3,1,0,2,1,1,2,0,0,0,0,2,2,0,2,3,1,1,2,0,0,2,1,0,3,1,0,2,1,0,1,3,3,2,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,1,2,0,0,2,1,1,2,0,0,2,1,1,2,0,0,2,1,1,3,3,3,3,1,1,2,0,0,2,1,1,2,0,0,2,1,1,2,0,0,2,1,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,3,3,3,3,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,3,3,3,3,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,1,3,3,2,0,0,0,0,1,2,0,0,0,0,1,2,0,0,0,0,1,2,0,0,0,0,1,2,0,1,1,0,2,2,0,1,2,3,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,1,2,0,0,2,2,1,2,0,2,2,0,1,2,2,2,0,0,1,3,3,2,0,0,1,2,0,3,1,0,1,2,0,1,3,0,1,2,0,0,2,2,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,3,0,0,0,0,0,3,0,0,0,0,0,3,0,0,0,0,0,3,0,0,0,0,0,3,0,0,0,0,0,3,0,0,0,0,0,3,3,3,3,2,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,2,3,0,0,3,2,2,2,1,1,2,2,2,1,2,2,1,2,2,1,2,2,1,2,2,1,0,0,1,2,2,1,0,0,1,2,2,1,0,0,1,2,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,1,3,1,0,2,1,1,3,2,0,2,1,1,2,2,0,2,1,1,2,2,2,2,1,1,2,0,2,2,1,1,2,0,2,3,1,1,2,0,1,3,1,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,2,3,3,2,0,1,3,1,1,3,1,1,2,0,0,2,1,2,2,0,0,2,2,1,2,0,0,2,1,1,3,1,1,3,1,0,2,3,3,2,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,3,3,3,2,0,0,3,0,0,2,2,0,3,0,0,2,2,0,3,3,3,2,0,0,3,0,0,0,0,0,3,0,0,0,0,0,3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,2,3,3,2,0,1,3,1,1,3,1,1,2,0,0,2,1,2,2,0,0,2,2,1,2,0,0,2,1,1,3,1,1,3,1,0,2,3,3,2,0,0,0,0,1,2,0,0,0,0,0,0,0},
{0,0,0,0,0,0,1,3,3,3,2,0,1,2,0,1,3,1,1,2,0,1,3,0,1,3,3,3,1,0,1,2,0,2,2,0,1,2,0,0,2,1,1,2,0,0,1,2,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,2,3,3,1,0,1,3,1,1,2,0,1,2,0,0,0,0,0,1,2,2,1,0,0,0,0,0,2,1,1,2,0,1,3,1,0,2,3,3,2,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,2,3,3,3,3,3,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,1,2,0,0,2,1,1,2,0,0,2,1,1,2,0,0,2,1,1,2,0,0,2,1,1,2,0,0,2,1,1,3,1,1,3,1,0,2,3,3,2,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,2,2,0,0,2,2,1,2,0,0,2,1,0,3,0,0,3,0,0,2,1,1,2,0,0,1,2,2,1,0,0,0,3,2,0,0,0,0,2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,3,0,0,0,0,3,2,1,0,0,1,3,2,1,2,2,1,2,2,1,2,2,1,2,1,2,2,2,2,1,1,3,1,1,3,1,0,3,1,1,3,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,1,2,0,0,2,2,0,2,1,1,2,0,0,0,3,3,1,0,0,0,2,2,0,0,0,1,2,2,1,0,0,3,1,0,3,0,2,2,0,0,2,2,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,2,2,0,0,2,2,0,3,1,1,3,0,0,1,2,2,1,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,1,3,3,3,3,2,0,0,0,0,2,1,0,0,0,2,1,0,0,0,1,2,0,0,0,0,2,0,0,0,0,2,1,0,0,0,1,3,3,3,3,2,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,2,3,1,0,0,0,2,1,0,0,0,0,2,1,0,0,0,0,2,1,0,0,0,0,2,1,0,0,0,0,2,1,0,0,0,0,2,1,0,0,0,0,2,1,0,0,0,0,2,3,1,0,0,0,0,0,0,0},
{0,0,0,0,0,0,1,2,0,0,0,0,0,2,1,0,0,0,0,1,2,0,0,0,0,0,3,1,0,0,0,0,1,2,0,0,0,0,0,3,1,0,0,0,0,1,2,0,0,0,0,0,3,0,0,0,0,0,0,0},
{0,1,3,2,0,0,0,0,1,2,0,0,0,0,1,2,0,0,0,0,1,2,0,0,0,0,1,2,0,0,0,0,1,2,0,0,0,0,1,2,0,0,0,0,1,2,0,0,0,1,3,2,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,2,3,0,0,0,2,2,2,2,0,1,2,0,0,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3,3,3,3,3,3},
{0,1,2,0,0,0,0,0,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3,3,3,2,0,0,0,0,0,3,0,0,2,3,3,3,1,1,2,0,1,3,1,0,2,3,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0},
{0,3,0,0,0,0,0,3,0,0,0,0,0,3,0,0,0,0,0,3,2,3,2,0,0,3,1,0,3,1,0,3,0,0,2,2,0,3,1,0,3,1,0,3,2,3,2,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,2,3,3,1,0,3,1,0,0,0,0,3,0,0,0,0,0,3,1,0,0,0,0,1,2,3,3,1,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,3,1,0,0,0,0,3,1,0,0,0,0,3,1,0,2,3,2,3,1,1,3,0,1,3,1,1,2,0,0,3,1,1,3,0,1,3,1,0,2,3,2,3,1,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,3,3,2,0,1,3,1,0,2,1,1,3,3,3,3,2,1,2,1,0,0,0,0,2,3,3,3,1,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,1,3,3,1,0,0,2,2,0,0,0,0,2,1,0,0,0,3,3,3,3,1,0,0,2,1,0,0,0,0,2,1,0,0,0,0,2,1,0,0,0,0,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,3,2,3,1,1,3,1,1,3,1,1,2,0,0,3,1,1,3,0,1,3,1,0,2,3,2,3,0,0,0,0,1,3,0,0,3,3,3,1,0},
{0,3,0,0,0,0,0,3,0,0,0,0,0,3,0,0,0,0,0,3,2,3,2,0,0,3,1,0,3,0,0,3,0,0,2,1,0,3,0,0,2,1,0,3,0,0,2,1,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,1,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,3,2,0,0,0,0,1,2,0,0,0,0,1,2,0,0,0,0,1,2,0,0,1,3,3,3,3,1,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,3,3,0,0,0,0,0,3,0,0,0,0,0,3,0,0,0,0,0,3,0,0,0,0,0,3,0,0,0,0,1,2,0,0,1,3,3,1,0,0},
{0,3,0,0,0,0,0,3,0,0,0,0,0,3,0,0,0,0,0,3,0,1,2,1,0,3,1,2,0,0,0,3,2,3,0,0,0,3,0,2,2,0,0,3,0,0,2,2,0,0,0,0,0,0,0,0,0,0,0,0},
{1,3,3,1,0,0,0,0,3,1,0,0,0,0,3,1,0,0,0,0,3,1,0,0,0,0,3,1,0,0,0,0,2,1,0,0,0,0,2,1,0,0,0,0,1,3,3,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,2,3,2,3,1,2,2,2,2,2,2,2,1,1,2,1,2,2,1,1,2,1,2,2,1,1,2,1,2,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3,2,3,2,0,0,3,1,0,3,0,0,3,0,0,2,1,0,3,0,0,2,1,0,3,0,0,2,1,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,3,3,2,0,1,3,1,1,3,1,1,2,0,0,2,1,1,3,1,1,3,1,0,2,3,3,2,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3,2,3,2,0,0,3,1,0,3,1,0,3,0,0,2,1,0,3,1,0,3,1,0,3,2,3,2,0,0,3,0,0,0,0,0,3,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,3,2,2,1,1,3,1,1,3,1,1,2,0,0,3,1,1,3,1,1,3,1,0,2,3,2,2,1,0,0,0,0,2,1,0,0,0,0,2,1},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,2,2,3,2,0,1,3,1,0,0,0,1,2,0,0,0,0,1,2,0,0,0,0,1,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,3,3,2,0,0,3,1,0,0,0,0,1,2,2,2,0,0,0,0,1,3,0,0,3,3,3,2,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,3,0,0,0,0,0,3,0,0,0,1,3,3,3,3,0,0,0,3,0,0,0,0,0,3,0,0,0,0,0,3,1,0,0,0,0,2,3,3,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3,0,0,2,1,0,3,0,0,2,1,0,3,0,0,2,1,0,3,1,1,3,1,0,2,3,2,3,1,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,2,0,0,2,1,0,3,0,0,3,0,0,2,1,1,2,0,0,1,2,2,1,0,0,0,2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3,0,0,0,0,3,2,1,0,0,1,2,1,2,2,2,2,1,1,2,2,2,2,1,0,3,1,1,3,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,3,0,0,3,1,0,1,2,2,1,0,0,0,2,2,0,0,0,1,2,2,2,0,1,2,0,0,2,1,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,2,0,0,2,2,0,3,1,0,3,0,0,1,2,1,2,0,0,0,3,2,1,0,0,0,2,2,0,0,0,0,2,1,0,0,1,3,2,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3,3,3,3,0,0,0,0,1,1,0,0,0,1,1,0,0,0,1,1,0,0,0,0,3,3,3,3,0,0,0,0,0,0,0,0,0,0,0,0,0},
{0,0,1,3,3,0,0,0,1,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,3,3,0,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,1,2,0,0,0,0,1,3,3,0,0,0,0,0,0,0},
{0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,2,0,0},
{0,3,3,1,0,0,0,0,2,1,0,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,0,3,3,0,0,0,2,2,0,0,0,0,2,2,0,0,0,0,2,1,0,0,0,3,3,1,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,3,3,1,1,2,1,1,1,2,3,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0}
};
// teks halus: atlas 6x10 ber-alpha; zoom 2 diinterpolasi supaya tidak kotak-kotak
static void brwSmooth(LGFX_Sprite& s, int x, int y, const char* t, uint16_t fg, uint16_t bg, int z) {
  const uint16_t mix[4] = { bg, blend565(bg, fg, 85), blend565(bg, fg, 170), fg };
  for (; *t; t++, x += 6 * z) {
    const unsigned ch = (unsigned char)*t; if (ch <= 32 || ch > 126) continue;
    const uint8_t* g = brwAA[ch - 32];
    for (int oy = 0; oy < 10 * z; oy++) for (int ox = 0; ox < 6 * z; ox++) {
      int a;
      if (z == 1) a = g[oy * 6 + ox];
      else {
        const int u = ox > 0 ? (2 * ox - 1) : 0, v = oy > 0 ? (2 * oy - 1) : 0, c = u / 4, r = v / 4, fx = u % 4, fy = v % 4, c2 = c < 5 ? c + 1 : c, r2 = r < 9 ? r + 1 : r;
        a = ((g[r * 6 + c] * (4 - fx) + g[r * 6 + c2] * fx) * (4 - fy) + (g[r2 * 6 + c] * (4 - fx) + g[r2 * 6 + c2] * fx) * fy + 8) / 16;
      }
      if (a) s.drawPixel(x + ox, y + oy, mix[a]);
    }
  }
}

// teks UI: ASCII pakai font halus, teks non-ASCII (terjemahan) tetap font sistem
static void brwStr(LGFX_Sprite& s, int x, int y, const char* t, uint16_t fg, uint16_t bg) {
  for (const char* p = t; *p; p++) if ((unsigned char)*p > 126) { s.setTextColor(fg); s.setCursor(x, y); s.print(t); return; }
  brwSmooth(s, x, y, t, fg, bg, 1);
}
static void brwRing(LGFX_Sprite& s, int x, int y, int r, uint16_t col, uint16_t bg) { s.fillSmoothCircle(x, y, r, col); s.fillSmoothCircle(x, y, r - 1, bg); }

static void brwText(LGFX_Sprite& s, int cx, int y, const char* t, uint16_t c, uint16_t bg) { brwStr(s, cx - (int)s.textWidth(t) / 2, y, t, c, bg); }

// ---- bookmark (disimpan permanen) ----
static void brwBmIO(bool save) {
  Preferences p; p.begin("brw", !save);
  for (int i = 0; i < BRW_NBM; i++) {
    char k[3] = { 'b', (char)('0' + i), 0 };
    if (save) p.putString(k, brwBm[i]); else strlcpy(brwBm[i], p.getString(k, "").c_str(), BRW_URL_LEN);
  }
  if (save) { p.putBool("rd", brwReader); p.putUChar("th", brwTheme); }
  else { brwReader = p.getBool("rd", false); brwTheme = p.getUChar("th", 0); }
  p.end();
}
static int brwBmFind(const char* u) { for (int i = 0; i < BRW_NBM; i++) if (u[0] && !strcmp(brwBm[i], u)) return i; return -1; }
static void brwBmToggle() {
  if (!brwUrl[0] || brwHome) return;
  int i = brwBmFind(brwUrl);
  if (i >= 0) { brwBm[i][0] = 0; showToast(RPTR("Bookmark dihapus")); }
  else {
    for (i = 0; i < BRW_NBM && brwBm[i][0]; i++) {}
    if (i == BRW_NBM) { showToast(RPTR("Bookmark penuh")); return; }
    strlcpy(brwBm[i], brwUrl, BRW_URL_LEN); showToast(RPTR("Bookmark disimpan"));
  }
  brwBmIO(true);
}

// ---- navigasi ----
static void brwBackNav() {
  if (brwBusy) return;
  if (brwHome) { if (brwLnN > 0) brwHome = false; else navBack(); }
  else if (brwErr[0] && brwLnN > 0) brwErr[0] = 0;
  else if (brwPos > 0) brwLoad(brwHist[brwPos - 1], BRW_H_BACK);
  else brwHome = true;
}
static void brwFwdNav() { if (!brwBusy && !brwHome && brwPos + 1 < brwHistN) brwLoad(brwHist[brwPos + 1], BRW_H_FWD); }
static void brwType() { brwInput = brwHome ? "" : brwUrl; brwMode = 1; brwMenu = false; kbTarget = &brwInput; kbVisible = true; kbMode = KB_LOWER; }

// ---- halaman awal: pintasan + bookmark ----
static const char* const BRW_SC_NAME[4] = { "Wikipedia", "Cari", "Berita", "Cuaca" };
static const char* const BRW_SC_URL[4]  = { "https://id.m.wikipedia.org", "https://lite.duckduckgo.com/lite/", "https://lite.cnn.com", "https://wttr.in/?T" };
static const char* brwTileUrl(int i) { return i < 4 ? BRW_SC_URL[i] : brwBm[i - 4]; }
static void brwTileXY(int i, int& x, int& y) { int w = SCR_W / 4; x = (i % 4) * w + w / 2; y = BRW_TOP + 40 + (i / 4) * 44; }
static int brwRecY(int i) { return BRW_TOP + 172 + i * 22; }

// BRW_IKON_V1: ikon garis (ujung bulat, anti-alias) pada kisi -8..8
enum { BI_BACK, BI_FWD, BI_HOME, BI_LINK, BI_GO, BI_RELOAD, BI_LOCK, BI_WARN, BI_MARK, BI_TEXT, BI_UP, BI_BOOK, BI_THEME, BI_EXIT, BI_SEARCH, BI_NEWS, BI_CLOUD };
static const int8_t bi_BACK[] = {12,-28,-16,0,12,28};
static const int8_t bi_FWD[] = {-12,-28,16,0,-12,28};
static const int8_t bi_HOME[] = {-32,-4,0,-32,32,-4,127,0,-24,-8,-24,28,24,28,24,-8,127,0,-8,28,-8,8,8,8,8,28};
static const int8_t bi_LINK[] = {-4,-12,12,-28,28,-12,12,4,4,4,127,0,4,12,-12,28,-28,12,-12,-4,-4,-4};
static const int8_t bi_GO[] = {-24,0,24,0,127,0,4,-20,24,0,4,20};
static const int8_t bi_RELOAD[] = {26,0,25,8,21,16,16,21,8,25,0,26,-8,25,-16,21,-21,16,-25,8,-26,0,-25,-8,-21,-16,-16,-21,-8,-25,0,-26,8,-25,16,-21,127,0,4,-21,16,-21,16,-33};
static const int8_t bi_LOCK[] = {-20,-4,20,-4,20,28,-20,28,-20,-4,127,0,-12,-4,-12,-20,-4,-28,4,-28,12,-20,12,-4};
static const int8_t bi_WARN[] = {0,-28,32,28,-32,28,0,-28,127,0,0,-8,0,8,127,0,0,20,0,20};
static const int8_t bi_MARK[] = {-20,-28,20,-28,20,32,0,16,-20,32,-20,-28};
static const int8_t bi_TEXT[] = {-32,24,-16,-24,0,24,127,0,-24,8,-8,8,127,0,12,24,24,-4,32,24,127,0,16,16,28,16};
static const int8_t bi_UP[] = {0,28,0,-12,127,0,-20,4,0,-16,20,4,127,0,-24,-28,24,-28};
static const int8_t bi_BOOK[] = {0,-20,-12,-28,-32,-24,-32,24,-12,20,0,28,12,20,32,24,32,-24,12,-28,0,-20,0,28};
static const int8_t bi_THEME[] = {29,0,27,9,23,17,17,23,9,27,0,29,-9,27,-17,23,-23,17,-27,9,-29,0,-27,-9,-23,-17,-17,-23,-9,-27,0,-29,9,-27,17,-23,23,-17,27,-9,29,0,127,0,0,-29,0,29,127,0,12,-16,12,16};
static const int8_t bi_EXIT[] = {4,-28,-28,-28,-28,28,4,28,127,0,-8,0,28,0,127,0,12,-16,28,0,12,16};
static const int8_t bi_SEARCH[] = {14,-8,13,-1,10,5,5,10,-1,13,-8,14,-15,13,-21,10,-26,5,-29,-1,-30,-8,-29,-15,-26,-21,-21,-26,-15,-29,-8,-30,-1,-29,5,-26,10,-21,13,-15,14,-8,127,0,8,8,30,30};
static const int8_t bi_NEWS[] = {-28,-28,28,-28,28,28,-28,28,-28,-28,127,0,-16,-12,16,-12,127,0,-16,4,16,4,127,0,-16,16,4,16};
static const int8_t bi_CLOUD[] = {-16,24,-21,23,-25,21,-29,17,-31,13,-32,8,-31,3,-29,-1,-25,-5,-21,-7,-16,-8,-19,-10,-16,-16,-12,-20,-6,-23,0,-24,6,-23,12,-20,16,-16,19,-10,18,-4,22,-3,26,-1,29,2,31,6,32,10,31,14,29,18,26,21,22,23,18,24,-16,24};
static const int8_t* const BI_PTS[] = {bi_BACK,bi_FWD,bi_HOME,bi_LINK,bi_GO,bi_RELOAD,bi_LOCK,bi_WARN,bi_MARK,bi_TEXT,bi_UP,bi_BOOK,bi_THEME,bi_EXIT,bi_SEARCH,bi_NEWS,bi_CLOUD};
static const uint8_t BI_LEN[] = {sizeof(bi_BACK),sizeof(bi_FWD),sizeof(bi_HOME),sizeof(bi_LINK),sizeof(bi_GO),sizeof(bi_RELOAD),sizeof(bi_LOCK),sizeof(bi_WARN),sizeof(bi_MARK),sizeof(bi_TEXT),sizeof(bi_UP),sizeof(bi_BOOK),sizeof(bi_THEME),sizeof(bi_EXIT),sizeof(bi_SEARCH),sizeof(bi_NEWS),sizeof(bi_CLOUD)};
static void brwIcon(LGFX_Sprite& s, int id, int cx, int cy, float sc, uint16_t col, float r = 0.9f) {
  const int8_t* p = BI_PTS[id];
  sc *= 0.25f;
  for (int i = 0; i + 3 < BI_LEN[id]; i += 2) {
    if (p[i] == 127 || p[i + 2] == 127) continue;
    s.drawWideLine(cx + p[i] * sc, cy + p[i + 1] * sc, cx + p[i + 2] * sc, cy + p[i + 3] * sc, r, col);
  }
}

static void brwDrawHome(LGFX_Sprite& s) {
  brwText(s, SCR_W / 2, BRW_TOP + 8, RPTR("Mau buka apa?"), T().text, T().bg);
  const uint16_t tile = blend565(T().bg, T().text, 40);
  for (int i = 0; i < 4 + BRW_NBM; i++) {
    const char* u = brwTileUrl(i); if (!u[0]) continue;
    int x, y; brwTileXY(i, x, y);
    char name[24];
    if (i < 4) strlcpy(name, BRW_SC_NAME[i], sizeof name);
    else { const char* h = strstr(u, "://"); h = h ? h + 3 : u; if (!strncmp(h, "www.", 4)) h += 4; strlcpy(name, h, sizeof name); name[strcspn(name, "/")] = 0; }
    char ini[2] = { (char)toupper((unsigned char)name[0]), 0 };
    s.fillSmoothCircle(x, y, 13, tile);
    if (i == 1) brwIcon(s, BI_SEARCH, x, y, 0.8f, T().text);
    else if (i == 2) brwIcon(s, BI_NEWS, x, y, 0.8f, T().text);
    else if (i == 3) brwIcon(s, BI_CLOUD, x, y, 0.85f, T().text);
    else brwText(s, x, y - 4, ini, T().text, tile);
    brwFit(s, name, sizeof name, SCR_W / 4 - 4);
    brwText(s, x, y + 17, name, T().text, T().bg);
  }
  if (brwRecU[0][0]) brwStr(s, 12, brwRecY(0) - 14, RPTR("Lanjutkan membaca"), T().subtext, T().bg);
  for (int i = 0; i < BRW_NREC; i++) {
    if (!brwRecU[i][0] || brwRecY(i) + 20 > brwBot()) continue;
    char t[BRW_URL_LEN]; strlcpy(t, brwRecT[i][0] ? brwRecT[i] : brwRecU[i], sizeof t);
    brwFit(s, t, sizeof t, SCR_W - 28);
    nyxAaRR(s, 8, brwRecY(i), SCR_W - 16, 19, 6, tile);
    brwStr(s, 14, brwRecY(i) + 5, t, T().text, tile);
  }
}

static void brwDrawBar(LGFX_Sprite& s) {
  nyxAaRR(s, 6, 24, SCR_W - 12, 26, 13, blend565(T().bg, T().text, 28));
  const uint16_t pill = blend565(T().bg, T().text, 28);
  bool typing = brwMode == 1, page = !brwHome && brwUrl[0];
  int tx = 18, right = SCR_W - 38;
  if (page && !typing) {                                       // gembok = https, segitiga merah = http
    const bool plain = !strncasecmp(brwUrl, "http://", 7);
    brwIcon(s, plain ? BI_WARN : BI_LOCK, 20, 37, 0.65f, plain ? T().danger : T().subtext, 0.7f);
    tx = 31;
  } else { brwIcon(s, BI_SEARCH, 20, 37, 0.65f, T().subtext, 0.7f); tx = 31; }
  char q[BRW_URL_LEN];
  if (typing) { strlcpy(q, brwInput.c_str(), sizeof q); int maxc = (right - tx - 4) / 6, L = strlen(q); if (L > maxc && maxc > 3) memmove(q, q + L - maxc, maxc + 1); }
  else {
    const char* u = brwBusy ? brwReq : (page ? brwUrl : ""); const char* h = strstr(u, "://"); strlcpy(q, h ? h + 3 : u, sizeof q);
    size_t L = strlen(q); if (L && q[L - 1] == '/') q[L - 1] = 0;
    brwFit(s, q, sizeof q, right - tx);
  }
  brwStr(s, tx, 32, q[0] ? q : RPTR("Cari atau ketik alamat"), q[0] ? T().text : T().subtext, pill);
  if (typing) { int cx = tx + (q[0] ? (int)s.textWidth(q) + 1 : -3); s.fillRect(cx, 31, 1, 12, T().accent); }
  int cx = SCR_W - 22, cy = 37;                                // tombol kanan: buka / muat ulang
  if (typing) { s.fillSmoothCircle(cx, cy, 11, T().accent); brwIcon(s, BI_GO, cx, cy, 0.8f, T().bg); }
  else if (page) brwIcon(s, BI_RELOAD, cx, cy, 0.85f, T().text);
}

static void brwDrawProgress(LGFX_Sprite& s) {
  if (brwProgV > 0) nyxAaRR(s, 0, 52, max(4, (int)(SCR_W * brwProgV / 100)), 3, 1, T().accent);
}

static void brwDrawNav(LGFX_Sprite& s) {
  int y = brwBarY(), cy = y + 16, w = SCR_W / 5;
  s.fillRect(0, y, SCR_W, SCR_H - y, T().surface);
  s.drawFastHLine(0, y, SCR_W, T().divider);
  uint16_t dim = blend565(T().surface, T().text, 70);
  bool cb = true, cf = !brwHome && brwPos + 1 < brwHistN;
  for (int i = 0; i < 5; i++) {
    int x = w * i + w / 2;
    if (i < 2) brwIcon(s, i == 0 ? BI_BACK : BI_FWD, x, cy, 1.0f, (i == 0 ? cb : cf) ? T().text : dim, 1.1f);
    else if (i == 2) {
      if (brwHome) nyxAaRR(s, x - 17, cy - 13, 34, 26, 13, blend565(T().surface, T().accent, 60));
      brwIcon(s, BI_HOME, x, cy, 1.0f, brwHome ? T().accent : T().text);
    } else if (i == 3) {                                       // tautan + jumlahnya
      const uint16_t c = brwMode == 2 ? T().accent : (brwLinkN && !brwHome ? T().text : dim);
      brwIcon(s, BI_LINK, x - 4, cy, 1.0f, c);
      if (brwLinkN && !brwHome) { char n[6]; snprintf(n, sizeof n, "%d", brwLinkN > 99 ? 99 : brwLinkN); brwStr(s, x + 6, cy + 1, n, c, T().surface); }
    } else for (int k = -1; k <= 1; k++) s.fillSmoothCircle(x + k * 7, cy, 2, brwMenu ? T().accent : T().text);
  }
  nyxAaRR(s, SCR_W / 2 - 48, SCR_H - 6, 96, 4, 2, blend565(T().bg, T().text, 170));
}

// ---- menu lembar bawah (2 kolom x 3 baris) ----
static int brwSheetY() { return brwBarY() - 153; }
static void brwDrawMenu(LGFX_Sprite& s) {
  int top = brwSheetY(), cw = (SCR_W - 24) / 2;
  nyxAaRR(s, 4, top, SCR_W - 8, 149, 14, T().divider);
  nyxAaRR(s, 5, top + 1, SCR_W - 10, 147, 13, T().surface);
  const char* lab[8] = { brwBmFind(brwUrl) >= 0 && !brwHome ? "Hapus bookmark" : "Simpan bookmark",
    brwZoom == 1 ? "Perbesar teks" : "Perkecil teks", "Ke atas", "Muat ulang",
    "Halaman awal",
    brwReader ? "Mode baca: aktif" : "Mode baca: mati",
    brwTheme == 0 ? "Tema: sistem" : brwTheme == 1 ? "Tema: sepia" : "Tema: gelap",
    "Keluar" };
  for (int i = 0; i < 8; i++) {
    int x = 9 + (i % 2) * (cw + 6), y = top + 7 + (i / 2) * 35;
    nyxAaRR(s, x, y, cw, 30, 9, blend565(T().bg, T().text, 30));
    static const uint8_t ic[8] = { BI_MARK, BI_TEXT, BI_UP, BI_RELOAD, BI_HOME, BI_BOOK, BI_THEME, BI_EXIT };
    const uint16_t c = i == 7 ? T().danger : T().text;
    brwIcon(s, ic[i], x + 17, y + 15, 0.75f, c, 0.8f);
    brwStr(s, x + 32, y + 10, RPTR(lab[i]), c, blend565(T().bg, T().text, 30));
  }
}

static void brwDrawPage(LGFX_Sprite& s) {
  const int top = brwTop(), bot = brwBot(), lh = brwLH();
  const uint16_t bg = brwTheme == 1 ? 0xF75A : brwTheme == 2 ? 0x1082 : T().bg;
  const uint16_t fg = brwTheme == 1 ? 0x41A4 : brwTheme == 2 ? 0xD69A : T().text;
  const uint16_t lk = brwTheme == 1 ? 0x9A20 : brwTheme == 2 ? 0x7D7F : T().accent;
  if (brwBusy) {                                             // kerangka halaman, progres ada di atas
    static const uint8_t wd[9] = { 60, 95, 90, 75, 0, 92, 85, 96, 50 };
    for (int i = 0; i < 9; i++) if (wd[i]) nyxAaRR(s, 8, top + 6 + i * 15, (SCR_W - 16) * wd[i] / 100, i ? 7 : 10, 3, blend565(T().bg, T().text, 26));
    return;
  }
  if (brwErr[0]) {
    brwText(s, SCR_W / 2, top + 30, brwErr, T().danger, T().bg);
    brwText(s, SCR_W / 2, top + 48, RPTR("Ketuk tombol kembali"), T().subtext, T().bg);
    return;
  }
  s.fillRect(0, top, SCR_W, SCR_H - top, bg);
  s.setClipRect(0, top, SCR_W, bot - top);
  int first = brwScroll / lh, y = top + 2 - brwScroll + first * lh;
  char line[96];
  s.setTextSize(brwZoom); s.setTextColor(fg);
  for (int i = first; i < brwLnN && y < bot; i++, y += lh) {
    int a = brwLnS[i], L = brwLnE[i] - a; if (L > (int)sizeof(line) - 1) L = sizeof(line) - 1;
    if (L <= 0) continue;
    memcpy(line, brwTxt + a, L); line[L] = 0;
    if (line[0] == '\x01' && L >= 3) {                        // baris penanda gambar
      const int k = line[1] - 'A', r = line[2] - 'a';
      if (k >= 0 && k < BRW_IMGS && (r == 0 || i == first)) {   // gambar sekali per blok
        const int iy = y - r * lh, bh = BRW_IMG_ROWS * lh;
        if (brwImgSt[k] == 1) brwSpr[k]->pushSprite(&s, (SCR_W - brwSpr[k]->width()) / 2, iy + (bh - brwSpr[k]->height()) / 2);
        else { nyxAaRR(s, 8, iy + 2, SCR_W - 16, bh - 4, 8, blend565(T().bg, T().text, 22)); s.setTextSize(1); brwText(s, SCR_W / 2, iy + bh / 2 - 4, RPTR(brwImgSt[k] ? "Gambar gagal dimuat" : "Memuat gambar..."), T().subtext, blend565(T().bg, T().text, 22)); s.setTextSize(brwZoom); s.setTextColor(T().text); }
      }
      continue;
    }
    const int cw = 6 * brwZoom, mx = brwMX();
    for (int k = 0; k < L;) {                                  // potong per ruas: teks biasa / tautan
      const int off = a + k; int stop = a + L; bool isLink = false;
      for (int j = 0; j < brwLinkN; j++) {
        if (off >= brwLkA[j] && off < brwLkB[j]) { isLink = true; stop = min(a + L, (int)brwLkB[j]); break; }
        if (brwLkA[j] > off && brwLkA[j] < stop) stop = brwLkA[j];
      }
      const int m = stop - off; char seg[96]; memcpy(seg, line + k, m); seg[m] = 0;
      brwSmooth(s, mx + k * cw, y, seg, isLink ? lk : fg, bg, brwZoom);
      if (isLink) s.drawFastHLine(mx + k * cw, y + 10 * brwZoom + 1, m * cw, blend565(bg, lk, 140));
      k += m;
    }
  }
  s.setTextSize(1); s.clearClipRect();
  const int mxs = brwMaxScroll();
  if (mxs > 0) {                                               // indikator posisi
    const int view = bot - top, th = max(18, view * view / (view + mxs));
    s.fillRect(SCR_W - 3, top + (view - th) * brwScroll / mxs, 2, th, blend565(bg, fg, 110));
  }
}

static void brwDrawLinks(LGFX_Sprite& s) {
  const int top = BRW_TOP, per = brwLinkPerPage(), pages = brwLinkPages(), rh = brwLinkRowH();
  if (brwLinkPage >= pages) brwLinkPage = pages - 1;
  if (brwLinkPage < 0) brwLinkPage = 0;
  char hd[48]; snprintf(hd, sizeof hd, "%s  %d/%d", RPTR("Tautan halaman"), brwLinkPage + 1, pages);
  brwStr(s, 12, top + 5, hd, T().subtext, T().bg);
  brwText(s, SCR_W - 44, top + 5, "<", T().accent, T().bg); brwText(s, SCR_W - 16, top + 5, ">", T().accent, T().bg);
  for (int k = 0; k < per; k++) {
    int i = brwLinkPage * per + k; if (i >= brwLinkN) break;
    int ry = top + 20 + k * rh;
    char a[BRW_LBL_LEN + 8], b[BRW_HREF_LEN];
    snprintf(a, sizeof a, "%d. %s", i + 1, brwLinkLbl[i]); strlcpy(b, brwLinkHref[i], sizeof b);
    brwFit(s, a, sizeof a, SCR_W - 24); brwFit(s, b, sizeof b, SCR_W - 24);
    brwStr(s, 12, ry + 2, a, T().text, T().bg);
    brwStr(s, 12, ry + 13, b, T().subtext, T().bg);
    s.drawFastHLine(12, ry + rh - 2, SCR_W - 24, T().divider);
  }
}

// ---------------------------------------------------------------------
// Antarmuka app (dipanggil dari tabel apps[])
// ---------------------------------------------------------------------
void brwEnter() {
  brwBmIO(false); brwRecIO(false); brwFull = false;
  brwHome = !(brwLnN > 0 || brwBusy); brwMode = 0; brwMenu = false; brwDrag = false;
  needRedraw = true;
}

void brwExit() { if (!brwHome && brwUrl[0] && !strcmp(brwUrl, brwRecU[0])) { brwRecScroll = brwScroll; brwRecIO(true); }
  brwCloseKb(); brwMode = 0; brwMenu = false; brwDrag = false; }

void drawBrowser(LGFX_Sprite& s) {
  s.fillRect(0, 0, SCR_W, SCR_H, T().bg);
  drawStatusBar(s);
  s.unloadFont(); s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (brwChrome()) { brwDrawBar(s); brwDrawProgress(s); }
  if (brwMode == 2) brwDrawLinks(s);
  else if (brwHome) brwDrawHome(s);
  else brwDrawPage(s);
  if (brwMode == 1 && kbVisible && kbTarget == &brwInput) { shDraw(s, SH_BRW, brwShFilter(), BRW_SH_TOP); drawKb(s); }
  else if (brwChrome()) { brwDrawNav(s); if (brwMenu) brwDrawMenu(s); }
  drawToast(s);
}

#if RP_LFX_LINK
extern bool uiReplay;   // swipe_renphone.ino
bool brwLinksOpen() { return brwMode == 2 && !kbVisible; }
void brwSwipe(int dir) {
  int p = brwLinkPage + dir;
  if (p < 0 || p >= brwLinkPages()) return;
  brwLinkPage = p; vibTap(); needRedraw = true;
}
bool brwBackStep() {   // geser dari tepi kiri: tutup menu/daftar/ketik, lalu riwayat, baru keluar
  if (brwMenu || brwMode != 0) { brwCloseKb(); brwMode = 0; brwMenu = false; return true; }
  if (brwHome && brwLnN == 0) return false;
  brwBackNav(); return true;
}
#endif

static void brwMenuTap(int x, int y) {
  brwMenu = false;
  int top = brwSheetY(), row = (y - top - 4) / 35;
  if (y < top + 4 || y >= brwBarY() || row > 3) return;       // ketuk di luar = tutup
  int i = row * 2 + (x >= SCR_W / 2 ? 1 : 0);
  if (i == 0) brwBmToggle();
  else if (i == 1) { if (!brwBusy) { brwZoom = 3 - brwZoom; brwScroll = 0; if (brwLnN > 0) brwWrap(brwCols()); } }
  else if (i == 2) brwScroll = 0;
  else if (i == 3) { if (!brwHome && brwUrl[0]) brwLoad(brwUrl, BRW_H_KEEP); }
  else if (i == 4) { brwHome = true; brwMode = 0; }
  else if (i == 5) { brwReader = !brwReader; brwBmIO(true); if (!brwHome && brwUrl[0]) brwLoad(brwUrl, BRW_H_KEEP); }
  else if (i == 6) { brwTheme = (brwTheme + 1) % 3; brwBmIO(true); brwMenu = true; }
  else navBack();
}

// ketukan di halaman -> tautan terdekat (toleransi 1 baris)
static int brwLinkAt(int x, int y) {
  const int lh = brwLH(), row = (y - (brwTop() + 2) + brwScroll) / lh;
  const int col = (x - brwMX()) / (6 * brwZoom);
  static const int8_t d[3] = { 0, -1, 1 };
  for (int k = 0; k < 3; k++) {
    const int r = row + d[k]; if (r < 0 || r >= brwLnN) continue;
    for (int i = 0; i < brwLinkN; i++) {
      const int a = max((int)brwLkA[i], (int)brwLnS[r]), b = min((int)brwLkB[i], (int)brwLnE[r]);
      if (a < b && col >= a - brwLnS[r] - 2 && col < b - brwLnS[r] + 2) return i;
    }
  }
  return -1;
}

void browserTouch(int x, int y, bool held, bool isNew) {
  if (!isNew) {                                               // jari ditahan = gulir halaman
    if (held && brwDrag && brwMode == 0) {
      if (abs(x - brwDownX) > 6 || abs(y - brwDownY) > 6) brwMoved = true;
      if (!brwMoved) return;
      const int dy = brwLastY - y; brwLastY = y;
      brwScroll += dy;
      if ((dy > 0) != (brwAcc > 0)) brwAcc = 0;
      brwAcc += dy;
      const bool was = brwFull;
      if (brwAcc > 24 && brwScroll > 40 && brwMaxScroll() > 60) brwFull = true;
      else if (brwAcc < -24 || brwScroll <= 0) brwFull = false;
      if (was != brwFull) brwScroll += brwFull ? -(BRW_TOP - 22) : (BRW_TOP - 22);   // teks tidak melompat
      brwScroll = constrain(brwScroll, 0, brwMaxScroll());
      needRedraw = true;
    } else if (!held && brwDrag) {                            // jari dilepas
      brwDrag = false;
      if (!brwMoved && brwMode == 0) {
        const int i = brwLinkAt(brwDownX, brwDownY);
        if (i >= 0) { vibTap(); char u[BRW_HREF_LEN]; strlcpy(u, brwLinkHref[i], sizeof u); brwLoad(u, BRW_H_PUSH); }
      }
    }
    return;
  }
#if RP_LFX_LINK
  if (brwLinksOpen() && !uiReplay) return;   // GESTUR_V4
#endif
  brwDrag = false;
  bool kbOn = kbVisible && kbTarget == &brwInput;
  if (kbOn && y >= kbY() - 2) { kbTouch(x, y); needRedraw = true; return; }
  if (kbOn) {                                                 // SEARCH_HIST_V1
    int r = shTouch(SH_BRW, brwShFilter(), brwInput, x, y, BRW_SH_TOP);
    if (r == 2) { brwCloseKb(); brwMode = 0; brwSubmit(); }
    if (r) { needRedraw = true; return; }
  }
  needRedraw = true;
  if (brwMenu) { vibTap(); brwMenuTap(x, y); return; }
  if (brwChrome() && y >= 22 && y < BRW_TOP) {                // kotak alamat
    vibTap();
    if (x >= SCR_W - 38) {
      if (brwMode == 1) { brwCloseKb(); brwMode = 0; brwSubmit(); }
      else if (!brwHome && brwUrl[0]) brwLoad(brwUrl, BRW_H_KEEP);
    } else brwType();
    return;
  }
  if (brwMode == 1) { brwCloseKb(); brwMode = 0; return; }
  if (brwChrome() && y >= SCR_H - 9 && abs(x - SCR_W / 2) <= 80) { navBack(); return; }   // home indicator
  if (brwChrome() && y >= brwBarY()) {                        // toolbar bawah
    vibTap();
    int i = x / (SCR_W / 5);
    if (i == 0) { if (brwMode == 2) brwMode = 0; else brwBackNav(); }
    else if (i == 1) { brwMode = 0; brwFwdNav(); }
    else if (i == 2) { brwHome = true; brwMode = 0; }
    else if (i == 3) { if (!brwHome && brwLinkN > 0) { brwMode = brwMode == 2 ? 0 : 2; brwLinkPage = 0; } }
    else brwMenu = true;
    return;
  }
  if (brwMode == 2) {
    int top = BRW_TOP, per = brwLinkPerPage();
    if (y < top + 18) {
      if (x >= SCR_W - 60) { brwLinkPage += x >= SCR_W - 30 ? 1 : -1; vibTap(); }
      return;
    }
    int k = (y - (top + 20)) / brwLinkRowH();
    if (y >= top + 20 && k < per) {
      int i = brwLinkPage * per + k;
      if (i < brwLinkN) { vibTap(); char u[BRW_HREF_LEN]; strlcpy(u, brwLinkHref[i], sizeof u); brwMode = 0; brwLoad(u, BRW_H_PUSH); }
    }
    return;
  }
  if (brwHome) {
    for (int i = 0; i < 4 + BRW_NBM; i++) {
      int tx, ty; brwTileXY(i, tx, ty);
      if (brwTileUrl(i)[0] && abs(x - tx) < SCR_W / 8 && y >= ty - 16 && y < ty + 27) { vibTap(); brwLoad(brwTileUrl(i), BRW_H_PUSH); return; }
    }
    for (int i = 0; i < BRW_NREC; i++)
      if (brwRecU[i][0] && y >= brwRecY(i) && y < brwRecY(i) + 20 && brwRecY(i) + 20 <= brwBot()) {
        vibTap(); char u[BRW_URL_LEN]; strlcpy(u, brwRecU[i], sizeof u);
        const int sc = i == 0 ? brwRecScroll : 0;
        brwLoad(u, BRW_H_PUSH); brwWantScroll = sc; return;
      }
    return;
  }
  if (y >= brwTop() && y < brwBot()) { brwDrag = true; brwMoved = rpCatchDrag; brwAcc = 0; brwDownX = x; brwDownY = y; brwLastY = y; }
}

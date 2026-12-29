// =====================================================================
// browser_renphone.ino -- app BROWSER teks (SCR_BROWSER)   // BROWSER_APP_V1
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
#define BRW_LH         11             // tinggi baris teks (px)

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
static void brwImgFetch() {
  uint8_t* buf = (uint8_t*)ps_malloc(BRW_IMG_MAX);
  for (int i = 0; i < brwImgN && !brwStop; i++) {
    if (buf && WiFi.status() == WL_CONNECTED) {
      nasaWaitForHeap();
      WiFiClientSecure sc; WiFiClient pc;
      HTTPClient http; http.setTimeout(10000); http.setConnectTimeout(8000);
      http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
      http.setUserAgent("Mozilla/5.0 (RenPhone; ESP32-S3) TextBrowser/1.0");
      http.addHeader("Accept", "image/jpeg,image/png");
      bool began;
      if (!strncasecmp(brwImgSrc[i], "https://", 8)) { sc.setInsecure(); began = http.begin(sc, brwImgSrc[i]); }
      else began = http.begin(pc, brwImgSrc[i]);
      if (began) {
        if (http.GET() == HTTP_CODE_OK) { BrwSink sink; sink.b = buf; if (http.writeToStream(&sink) > 0) brwImgDecode(i, buf, sink.n); }
        http.end();
      }
    }
    if (!brwImgSt[i]) brwImgSt[i] = 2;
    brwDone = true;                                  // gambar ulang layar
  }
  free(buf);
}

static void brwTaskFunc(void* parameter) {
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
          brwWrap((SCR_W - 16) / (6 * brwZoomReq));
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
  }
  brwBusy = false;
  brwDone = true;
  if (ok) brwImgFetch();
  brwTaskHandle = NULL;
  vTaskDelete(NULL);
}

static void brwLoad(const char* url, uint8_t hmode) {
  if (!brwBusy && brwTaskHandle != NULL && url && url[0]) {   // masih memuat gambar: hentikan, lalu buka
    brwStop = true; strlcpy(brwPend, url, sizeof(brwPend)); brwPendMode = hmode; return;
  }
  if (brwBusy || brwTaskHandle != NULL) { showToast(RPTR("Tunggu, masih memuat")); return; }
  if (!url || !url[0]) return;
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

static float brwProgV = 0;
static void brwProgStep() {       // merayap ke target tahap sekarang; selesai -> penuh lalu hilang
  const float target = brwBusy ? 75 : (brwTaskHandle != NULL ? 95 : 0);
  if (target > 0) brwProgV += (target - brwProgV) * 0.06f + 0.1f;
  else if (brwProgV > 0) brwProgV = brwProgV >= 100 ? 0 : min(100.0f, brwProgV + 25);
  else return;
  if (target > 0 && brwProgV > target) brwProgV = target;
  needRedraw = true;
}

// dipanggil tiap putaran loop dari featuresLoopPoll()
void brwPoll() {
  static uint32_t tick = 0;
  if (millis() - tick >= 50) { tick = millis(); brwProgStep(); }
  if (brwDone) { brwDone = false; needRedraw = true; }
  if (brwPend[0] && brwTaskHandle == NULL) { char u[BRW_URL_LEN]; strlcpy(u, brwPend, sizeof u); brwPend[0] = 0; brwLoad(u, brwPendMode); }
}

static void brwCloseKb() { if (kbVisible && kbTarget == &brwInput) { kbVisible = false; kbTarget = nullptr; } }

// ---------------------------------------------------------------------
// Geometri & UI ala browser HP   // BROWSER_UI_V2
// ---------------------------------------------------------------------
#define BRW_NBM 4
static char    brwBm[BRW_NBM][BRW_URL_LEN] EXT_RAM_BSS_ATTR;

static int brwBarY()  { return SCR_H - 42; }
static int brwBot()   { return brwBarY() - 2; }
static int brwLH()    { return BRW_LH * brwZoom; }
static int brwLinkRowH()    { return 26; }
static int brwLinkPerPage() { int n = (brwBot() - BRW_TOP - 20) / brwLinkRowH(); return n < 1 ? 1 : n; }
static int brwLinkPages()   { int per = brwLinkPerPage(); return brwLinkN > 0 ? (brwLinkN + per - 1) / per : 1; }
static int brwMaxScroll()   { int vis = brwBot() - BRW_TOP, tot = brwLnN * brwLH() + 6; return tot > vis ? tot - vis : 0; }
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
static void brwTileXY(int i, int& x, int& y) { int w = SCR_W / 4; x = (i % 4) * w + w / 2; y = BRW_TOP + 52 + (i / 4) * 44; }

static void brwDrawHome(LGFX_Sprite& s) {
  brwText(s, SCR_W / 2, BRW_TOP + 14, RPTR("Mau buka apa?"), T().text, T().bg);
  static const uint16_t col[4] = { 0x632C, 0xE2A4, 0xC986, 0x2D7F };
  for (int i = 0; i < 4 + BRW_NBM; i++) {
    const char* u = brwTileUrl(i); if (!u[0]) continue;
    int x, y; brwTileXY(i, x, y);
    char name[24];
    if (i < 4) strlcpy(name, BRW_SC_NAME[i], sizeof name);
    else { const char* h = strstr(u, "://"); h = h ? h + 3 : u; if (!strncmp(h, "www.", 4)) h += 4; strlcpy(name, h, sizeof name); name[strcspn(name, "/")] = 0; }
    char ini[2] = { (char)toupper((unsigned char)name[0]), 0 };
    s.fillSmoothCircle(x, y, 13, i < 4 ? col[i] : T().accent);
    brwText(s, x, y - 4, ini, 0xFFFF, i < 4 ? col[i] : T().accent);
    brwFit(s, name, sizeof name, SCR_W / 4 - 4);
    brwText(s, x, y + 17, name, T().text, T().bg);
  }
}

static void brwDrawBar(LGFX_Sprite& s) {
  nyxAaRR(s, 6, 24, SCR_W - 12, 26, 13, blend565(T().bg, T().text, 28));
  const uint16_t pill = blend565(T().bg, T().text, 28);
  bool typing = brwMode == 1, page = !brwHome && brwUrl[0];
  int tx = 18, right = SCR_W - 38;
  if (page && !typing) {                                       // ikon situs: bola dunia; "!" merah untuk http
    if (!strncasecmp(brwUrl, "http://", 7)) brwStr(s, 17, 32, "!", T().danger, pill);
    else { brwRing(s, 19, 37, 5, T().subtext, pill); s.drawFastHLine(14, 37, 11, T().subtext); s.drawFastVLine(19, 32, 11, T().subtext); }
    tx = 31;
  }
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
  if (typing) { s.fillSmoothCircle(cx, cy, 10, T().accent); s.drawWideLine(cx - 5, cy, cx + 5, cy, 0.8f, T().bg); s.drawWideLine(cx + 1, cy - 4, cx + 5, cy, 0.8f, T().bg); s.drawWideLine(cx + 1, cy + 4, cx + 5, cy, 0.8f, T().bg); }
  else if (page) { brwRing(s, cx, cy, 7, T().text, pill); s.fillRect(cx + 2, cy - 7, 6, 6, blend565(T().bg, T().text, 28)); s.fillTriangle(cx + 2, cy - 7, cx + 7, cy - 6, cx + 4, cy - 2, T().text); }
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
    if (i < 2) {
      uint16_t c = (i == 0 ? cb : cf) ? T().text : dim; int d = i == 0 ? 1 : -1;
      s.drawWideLine(x - 4 * d, cy, x + 3 * d, cy - 7, 1.0f, c); s.drawWideLine(x - 4 * d, cy, x + 3 * d, cy + 7, 1.0f, c);
    } else if (i == 2) {
      uint16_t c = brwHome ? T().accent : T().text;
      s.drawWideLine(x - 8, cy - 1, x, cy - 8, 0.8f, c); s.drawWideLine(x, cy - 8, x + 8, cy - 1, 0.8f, c); nyxAaRRRing(s, x - 6, cy - 1, 13, 10, 2, c);
    } else if (i == 3) {                                       // jumlah tautan (seperti penghitung tab)
      uint16_t c = brwMode == 2 ? T().accent : (brwLinkN && !brwHome ? T().text : dim);
      nyxAaRR(s, x - 10, cy - 8, 21, 17, 5, c); nyxAaRR(s, x - 9, cy - 7, 19, 15, 4, T().surface);
      char n[6]; snprintf(n, sizeof n, "%d", brwHome ? 0 : (brwLinkN > 99 ? 99 : brwLinkN)); brwText(s, x, cy - 4, n, c, T().surface);
    } else for (int k = -1; k <= 1; k++) s.fillSmoothCircle(x, cy + k * 6, 2, brwMenu ? T().accent : T().text);
  }
  nyxAaRR(s, SCR_W / 2 - 48, SCR_H - 6, 96, 4, 2, blend565(T().bg, T().text, 170));
}

// ---- menu lembar bawah (2 kolom x 3 baris) ----
static int brwSheetY() { return brwBarY() - 118; }
static void brwDrawMenu(LGFX_Sprite& s) {
  int top = brwSheetY(), cw = (SCR_W - 24) / 2;
  nyxAaRR(s, 4, top, SCR_W - 8, 114, 14, T().divider);
  nyxAaRR(s, 5, top + 1, SCR_W - 10, 112, 13, T().surface);
  const char* lab[6] = { brwBmFind(brwUrl) >= 0 && !brwHome ? "Hapus bookmark" : "Simpan bookmark",
    brwZoom == 1 ? "Perbesar teks" : "Perkecil teks", "Ke atas", "Muat ulang",
    "Halaman awal",
    "Keluar" };
  for (int i = 0; i < 6; i++) {
    int x = 9 + (i % 2) * (cw + 6), y = top + 7 + (i / 2) * 35;
    nyxAaRR(s, x, y, cw, 30, 9, blend565(T().bg, T().text, 30));
    brwText(s, x + cw / 2, y + 10, RPTR(lab[i]), i == 5 ? T().danger : T().text, blend565(T().bg, T().text, 30));
  }
}

static void brwDrawPage(LGFX_Sprite& s) {
  const int top = BRW_TOP, bot = brwBot(), lh = brwLH();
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
  s.setClipRect(0, top, SCR_W, bot - top);
  int first = brwScroll / lh, y = top + 2 - brwScroll + first * lh;
  char line[96];
  s.setTextSize(brwZoom); s.setTextColor(T().text);
  for (int i = first; i < brwLnN && y < bot; i++, y += lh) {
    int a = brwLnS[i], L = brwLnE[i] - a; if (L > (int)sizeof(line) - 1) L = sizeof(line) - 1;
    if (L <= 0) continue;
    memcpy(line, brwTxt + a, L); line[L] = 0;
    if (line[0] == '\x01' && L >= 3) {                        // baris penanda gambar
      const int k = line[1] - 'A', r = line[2] - 'a';
      if (k >= 0 && k < BRW_IMGS && (r == 0 || i == first)) {   // gambar sekali per blok
        const int iy = y - r * lh, bh = BRW_IMG_ROWS * lh;
        if (brwImgSt[k] == 1) brwSpr[k]->pushSprite(&s, (SCR_W - brwSpr[k]->width()) / 2, iy + (bh - brwSpr[k]->height()) / 2);
        else { nyxAaRR(s, 8, iy + 2, SCR_W - 16, bh - 4, 8, blend565(T().bg, T().text, 22)); s.setTextSize(1); brwText(s, SCR_W / 2, iy + bh / 2 - 4, RPTR(brwImgSt[k] ? "Gambar tidak didukung" : "Memuat gambar..."), T().subtext, blend565(T().bg, T().text, 22)); s.setTextSize(brwZoom); s.setTextColor(T().text); }
      }
      continue;
    }
    brwSmooth(s, 8, y, line, T().text, T().bg, brwZoom);
  }
  s.setTextSize(1); s.clearClipRect();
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
  brwBmIO(false);
  brwHome = !(brwLnN > 0 || brwBusy); brwMode = 0; brwMenu = false; brwDrag = false;
  needRedraw = true;
}

void brwExit() { brwCloseKb(); brwMode = 0; brwMenu = false; brwDrag = false; }

void drawBrowser(LGFX_Sprite& s) {
  s.fillRect(0, 0, SCR_W, SCR_H, T().bg);
  drawStatusBar(s);
  s.unloadFont(); s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  brwDrawBar(s);
  brwDrawProgress(s);
  if (brwMode == 2) brwDrawLinks(s);
  else if (brwHome) brwDrawHome(s);
  else brwDrawPage(s);
  if (brwMode == 1 && kbVisible && kbTarget == &brwInput) { shDraw(s, SH_BRW, brwShFilter(), BRW_SH_TOP); drawKb(s); }
  else { brwDrawNav(s); if (brwMenu) brwDrawMenu(s); }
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
  if (y < top + 4 || y >= brwBarY() || row > 2) return;       // ketuk di luar = tutup
  int i = row * 2 + (x >= SCR_W / 2 ? 1 : 0);
  if (i == 0) brwBmToggle();
  else if (i == 1) { if (!brwBusy) { brwZoom = 3 - brwZoom; brwScroll = 0; if (brwLnN > 0) brwWrap((SCR_W - 16) / (6 * brwZoom)); } }
  else if (i == 2) brwScroll = 0;
  else if (i == 3) { if (!brwHome && brwUrl[0]) brwLoad(brwUrl, BRW_H_KEEP); }
  else if (i == 4) { brwHome = true; brwMode = 0; }
  else navBack();
}

void browserTouch(int x, int y, bool held, bool isNew) {
  if (!isNew) {                                               // jari ditahan = gulir halaman
    if (held && brwDrag && brwMode == 0) {
      int mx = brwMaxScroll();
      brwScroll += brwLastY - y; brwLastY = y;
      if (brwScroll > mx) brwScroll = mx;
      if (brwScroll < 0) brwScroll = 0;
      needRedraw = true;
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
  if (y >= 22 && y < BRW_TOP) {                               // kotak alamat
    vibTap();
    if (x >= SCR_W - 38) {
      if (brwMode == 1) { brwCloseKb(); brwMode = 0; brwSubmit(); }
      else if (!brwHome && brwUrl[0]) brwLoad(brwUrl, BRW_H_KEEP);
    } else brwType();
    return;
  }
  if (brwMode == 1) { brwCloseKb(); brwMode = 0; return; }
  if (y >= SCR_H - 9 && abs(x - SCR_W / 2) <= 80) { navBack(); return; }   // home indicator
  if (y >= brwBarY()) {                                       // toolbar bawah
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
    return;
  }
  if (y < brwBot()) { brwDrag = true; brwLastY = y; }
}

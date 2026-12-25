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

// WEB_S3_V1: chip ke-5 "Web uji" (hanya Accretion v3): membuka halaman yang sedang tampil di program `webview` di Luckfox;
// tanpa halaman, membuka halaman uji lokal. Fungsinya ada di doom_renphone.ino.
#if RP_LFX_LINK
#define BRW_NCHIPS 5
bool webLfxStart(const char* url);
static const uint8_t BRW_CHIP_WT[BRW_NCHIPS] = { 0, 4, 6, 4, 4 };   // lebar relatif: "<", Muat, Tautan N, Atas, Web uji
#else
#define BRW_NCHIPS 4
static const uint8_t BRW_CHIP_WT[BRW_NCHIPS] = { 1, 1, 1, 1 };
#endif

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
#define BRW_H_BACK 2                   // tombol "<" -> buang halaman sekarang dari riwayat
static volatile uint8_t brwHMode = BRW_H_PUSH;
static int      brwScroll = 0;                       // px
static bool     brwDrag = false;
static int      brwLastY = 0;
static int      brwLinkPage = 0;
static char     brwHist[BRW_HIST][BRW_URL_LEN] EXT_RAM_BSS_ATTR;
static int      brwHistN = 0;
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
          brwConvert(body.c_str(), body.length(), url);
          brwWrap((SCR_W - 16) / 6);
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
      if (brwHistN == BRW_HIST) { memmove(brwHist[0], brwHist[1], BRW_URL_LEN * (BRW_HIST - 1)); brwHistN--; }
      strlcpy(brwHist[brwHistN++], url, BRW_URL_LEN);
    } else if (brwHMode == BRW_H_BACK && brwHistN > 1) brwHistN--;
  }
  brwBusy = false;
  brwDone = true;
  brwTaskHandle = NULL;
  vTaskDelete(NULL);
}

static void brwLoad(const char* url, uint8_t hmode) {
  if (brwBusy || brwTaskHandle != NULL) { showToast(RPTR("Tunggu, masih memuat")); return; }
  if (!url || !url[0]) return;
  if (!wifiConnected) { showToast(RPTR("WiFi belum terhubung")); vibWarn(); return; }
  if (!nasaHeapReadyForTask()) { showToast(RPTR("Memori belum cukup")); vibWarn(); return; }
  if (!brwAllocBufs()) { showToast(RPTR("Memori habis")); vibWarn(); return; }
  strlcpy(brwReq, url, sizeof(brwReq));
  brwHMode = hmode; brwErr[0] = 0; brwBusy = true; brwMode = 0;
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
#define BRW_SH_TOP 58
static const char* brwShFilter() { return brwInput == brwUrl ? "" : brwInput.c_str(); }
static void brwSubmit() { shRecord(SH_BRW, brwInput.c_str()); brwGo(brwInput.c_str()); }

// dipanggil tiap putaran loop dari featuresLoopPoll()
void brwPoll() {
  if (brwDone) { brwDone = false; needRedraw = true; }
}

static void brwCloseKb() { if (kbVisible && kbTarget == &brwInput) { kbVisible = false; kbTarget = nullptr; } }

// ---------------------------------------------------------------------
// Geometri
// ---------------------------------------------------------------------
#define BRW_GO_W   52
static const int BRW_CHIP_Y = 59, BRW_CHIP_H = 20;
static const int BRW_TOP = 96;
static int  brwBot()   { return SCR_H - 18; }
static bool brwHitBox(int x, int y) { return y >= 24 && y < 54 && x >= 8 && x < SCR_W - 10 - BRW_GO_W - 4; }
static bool brwHitGo(int x, int y)  { return y >= 24 && y < 54 && x >= SCR_W - 10 - BRW_GO_W - 2 && x < SCR_W - 4; }
static int  brwChipW(int i) { int sum = 0; for (int k = 0; k < BRW_NCHIPS; k++) sum += BRW_CHIP_WT[k]; return (SCR_W - 16 - (BRW_NCHIPS - 1) * 6) * BRW_CHIP_WT[i] / sum; }
static int  brwChipX(int i) { int x = 8; for (int k = 0; k < i; k++) x += brwChipW(k) + 6; return x; }
static int  brwChipAt(int x, int y) {
  if (y < BRW_CHIP_Y - 2 || y >= BRW_CHIP_Y + BRW_CHIP_H + 3) return -1;
  for (int i = 0; i < BRW_NCHIPS; i++) if (x >= brwChipX(i) && x < brwChipX(i) + brwChipW(i)) return i;
  return -1;
}
static int  brwLinkRowH()    { return 26; }
static int  brwLinkPerPage() { int n = (brwBot() - BRW_TOP - 26) / brwLinkRowH(); return n < 1 ? 1 : n; }
static int  brwLinkPages()   { int per = brwLinkPerPage(); return brwLinkN > 0 ? (brwLinkN + per - 1) / per : 1; }
static int  brwMaxScroll()   { int vis = brwBot() - BRW_TOP; int tot = brwLnN * BRW_LH + 6; return tot > vis ? tot - vis : 0; }

static void brwFit(LGFX_Sprite& s, char* buf, size_t cap, int maxW) { ccFitLabel(s, buf, cap, maxW); }

// ---------------------------------------------------------------------
// Gambar
// ---------------------------------------------------------------------
static void brwDrawBar(LGFX_Sprite& s) {
  bool kbOn = kbVisible && kbTarget == &brwInput;
  drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  int bx = 10, bw = SCR_W - 10 - BRW_GO_W - 4 - bx;
  nyxAaRR(s, bx, 29, bw, 20, 10, blend565(T().bg, T().text, 28));
  char q[BRW_URL_LEN];
  if (brwMode == 1) strlcpy(q, brwInput.c_str(), sizeof(q));
  else strlcpy(q, brwUrl[0] ? brwUrl : "", sizeof(q));
  // tampilkan ujung kanan alamat saat mengetik (kursor selalu kelihatan), awal alamat saat membaca
  if (brwMode == 1) { int maxc = (bw - 22) / 6; int L = (int)strlen(q); if (L > maxc && maxc > 3) memmove(q, q + (L - maxc), (size_t)maxc + 1); }
  else brwFit(s, q, sizeof(q), bw - 20);
  bool empty = !q[0];
  s.setTextColor(empty ? T().subtext : T().text);
  s.setCursor(bx + 10, 35); s.print(empty ? RPTR("Alamat atau kata kunci") : q);
  if (kbOn && !empty) { int cx = bx + 11 + (int)s.textWidth(q); if (cx < bx + bw - 8) s.fillRect(cx, 33, 1, 12, T().accent); }
  nyxAaRR(s, SCR_W - 10 - BRW_GO_W, 29, BRW_GO_W, 20, 10, T().accent);
  s.setTextColor(T().bg);
  const char* g = RPTR("Buka");
  s.setCursor(SCR_W - 10 - BRW_GO_W + (BRW_GO_W - (int)s.textWidth(g)) / 2, 35); s.print(g);
}

static void brwDrawChips(LGFX_Sprite& s) {
  char lk[16]; snprintf(lk, sizeof lk, "%s %d", RPTR("Tautan"), brwLinkN);
  const char* lab[BRW_NCHIPS] = { "<", RPTR("Muat"), lk, RPTR("Atas")
#if RP_LFX_LINK
    , RPTR("Web uji")
#endif
  };
  bool on[BRW_NCHIPS] = { brwHistN > 1, brwUrl[0] != 0, brwLinkN > 0, brwLnN > 0
#if RP_LFX_LINK
    , true
#endif
  };
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  for (int i = 0; i < BRW_NCHIPS; i++) {
    int x = brwChipX(i), cw = brwChipW(i);
    if (!cw) continue;   // GESTUR_V4: "<" diganti geser dari tepi kiri
    nyxAaRR(s, x, BRW_CHIP_Y, cw, BRW_CHIP_H, 10, on[i] ? blend565(T().bg, T().accent, 90) : blend565(T().bg, T().text, 20));
    s.setTextColor(on[i] ? T().text : T().subtext);
    s.setCursor(x + (cw - (int)s.textWidth(lab[i])) / 2, BRW_CHIP_Y + 6); s.print(lab[i]);
  }
}

static void brwDrawPage(LGFX_Sprite& s) {
  const int top = BRW_TOP, bot = brwBot();
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (brwBusy) {
    blLoad(s, SCR_W / 2, (top + bot) / 2 - 8, RPTR("Memuat halaman..."), T().subtext);
    return;
  }
  if (brwErr[0] && brwLnN == 0) {
    s.setTextColor(T().danger); s.setCursor(12, top + 8); s.print(brwErr);
    return;
  }
  if (brwLnN == 0) {
    s.setTextColor(T().subtext);
    s.setCursor(12, top + 8);  s.print(RPTR("Ketuk kotak alamat di atas,"));
    s.setCursor(12, top + 20); s.print(RPTR("ketik alamat web atau kata kunci,"));
    s.setCursor(12, top + 32); s.print(RPTR("lalu ketuk Buka."));
    return;
  }
  s.setClipRect(0, top, SCR_W, bot - top);
  int y = top + 2 - brwScroll;
  int first = brwScroll / BRW_LH; if (first < 0) first = 0;
  y += first * BRW_LH;
  char line[96];
  for (int i = first; i < brwLnN && y < bot; i++, y += BRW_LH) {
    int a = brwLnS[i], b = brwLnE[i], L = b - a; if (L > (int)sizeof(line) - 1) L = (int)sizeof(line) - 1;
    if (L <= 0) continue;
    memcpy(line, brwTxt + a, (size_t)L); line[L] = 0;
    s.setTextColor(T().text);
    s.setCursor(8, y); s.print(line);
  }
  s.clearClipRect();
  int mx = brwMaxScroll();
  if (mx > 0) {                                               // penunjuk posisi gulir
    int th = bot - top - 4, bh = (int)((float)th * (float)(bot - top) / (float)(brwLnN * BRW_LH + 6)); if (bh < 14) bh = 14;
    int by = top + 2 + (int)((float)(th - bh) * (float)brwScroll / (float)mx);
    s.fillRect(SCR_W - 3, by, 2, bh, blend565(T().bg, T().subtext, 180));
  }
}

static void brwDrawLinks(LGFX_Sprite& s) {
  const int top = BRW_TOP, per = brwLinkPerPage(), pages = brwLinkPages();
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (brwLinkPage >= pages) brwLinkPage = pages - 1;
  if (brwLinkPage < 0) brwLinkPage = 0;
  char hd[40]; snprintf(hd, sizeof hd, "%s  %d/%d", RPTR("Tautan halaman"), brwLinkPage + 1, pages);
  s.setTextColor(T().subtext); s.setCursor(12, top + 2); s.print(hd);
#if !RP_LFX_LINK
  nyxAaRR(s, SCR_W - 8 - 50, top - 2, 24, 18, 9, blend565(T().bg, T().accent, 90));
  nyxAaRR(s, SCR_W - 8 - 24, top - 2, 24, 18, 9, blend565(T().bg, T().accent, 90));
  s.setTextColor(T().text);
  s.setCursor(SCR_W - 8 - 50 + 9, top + 3); s.print("<");
  s.setCursor(SCR_W - 8 - 24 + 9, top + 3); s.print(">");
#endif
  if (brwLinkN == 0) { s.setTextColor(T().subtext); s.setCursor(12, top + 24); s.print(RPTR("Tidak ada tautan")); return; }
  int rh = brwLinkRowH();
  for (int k = 0; k < per; k++) {
    int i = brwLinkPage * per + k; if (i >= brwLinkN) break;
    int ry = top + 20 + k * rh;
    drawGlassPanel(s, 8, ry, SCR_W - 16, rh - 3, 10, T().surface, 190);
    char a[BRW_LBL_LEN + 8], b[BRW_HREF_LEN];
    snprintf(a, sizeof a, "[%d] %s", i + 1, brwLinkLbl[i]); strlcpy(b, brwLinkHref[i], sizeof b);
    brwFit(s, a, sizeof a, SCR_W - 36); brwFit(s, b, sizeof b, SCR_W - 36);
    s.setTextColor(T().text);    s.setCursor(16, ry + 3);  s.print(a);
    s.setTextColor(T().subtext); s.setCursor(16, ry + 13); s.print(b);
  }
}

// ---------------------------------------------------------------------
// Antarmuka app (dipanggil dari tabel apps[])
// ---------------------------------------------------------------------
void brwEnter() {
  brwMode = (brwLnN > 0 || brwBusy) ? 0 : 1;                  // pertama kali dibuka: langsung siap mengetik
  brwDrag = false;
  if (brwMode == 1) { brwInput = ""; kbTarget = &brwInput; kbVisible = true; kbMode = KB_LOWER; }
  needRedraw = true;
}

void brwExit() {
  brwCloseKb();
  brwMode = 0; brwDrag = false;
}

void drawBrowser(LGFX_Sprite& s) {
  if (!drawBlurBackdrop(s, 150)) iosBackdrop(s);   // latar buram, tanpa wallpaper tajam
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  brwDrawBar(s);
  if (brwTitle[0] && brwMode != 1) {                          // judul halaman di atas isi (baris kecil)
    char t[48]; strlcpy(t, brwTitle, sizeof t); brwFit(s, t, sizeof t, SCR_W - 16);
    s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextColor(T().accent);
    s.setCursor(10, BRW_CHIP_Y + BRW_CHIP_H + 6); s.print(t);
  }
  if (brwMode != 1) brwDrawChips(s);
  if (brwMode == 2) brwDrawLinks(s);
  else brwDrawPage(s);
  if (brwMode == 1 && kbVisible && kbTarget == &brwInput) { shDraw(s, SH_BRW, brwShFilter(), BRW_SH_TOP); drawKb(s); }
  drawBack(s); drawToast(s);
}

#if RP_LFX_LINK
extern bool uiReplay;   // swipe_renphone.ino
bool brwLinksOpen() { return brwMode == 2 && !kbVisible; }
void brwSwipe(int dir) {
  int p = brwLinkPage + dir;
  if (p < 0 || p >= brwLinkPages()) return;
  brwLinkPage = p; vibTap(); needRedraw = true;
}
bool brwBackStep() {   // geser dari tepi kiri: tutup daftar/ketik alamat, lalu riwayat, baru keluar
  if (brwMode == 2 || (brwMode == 1 && brwLnN > 0)) { brwCloseKb(); brwMode = 0; return true; }
  if (brwHistN > 1) { char prev[BRW_URL_LEN]; strlcpy(prev, brwHist[brwHistN - 2], sizeof prev); brwLoad(prev, BRW_H_BACK); return true; }
  return false;
}
#endif
void browserTouch(int x, int y, bool held, bool isNew) {
  if (!isNew) {                                               // jari ditahan = gulir halaman
    if (held && brwDrag && brwMode == 0) {
      brwScroll += (brwLastY - y); brwLastY = y;
      int mx = brwMaxScroll();
      if (brwScroll < 0) brwScroll = 0;
      if (brwScroll > mx) brwScroll = mx;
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
    if (r == 2) { brwCloseKb(); brwSubmit(); }
    if (r) { needRedraw = true; return; }
  }
  if (isBack(x, y)) {
    if (brwMode == 1 && brwLnN > 0) { brwCloseKb(); brwMode = 0; needRedraw = true; }
    else if (brwMode == 2) { brwMode = 0; needRedraw = true; }
    else navBack();
    return;
  }
  if (brwHitGo(x, y)) {
    vibTap();
    brwCloseKb();
    if (brwMode == 1) brwSubmit();
    else if (brwUrl[0]) brwLoad(brwUrl, BRW_H_KEEP);
    return;
  }
  if (brwHitBox(x, y)) {
    vibTap();
    if (brwMode != 1) { brwInput = brwUrl; }
    brwMode = 1; kbTarget = &brwInput; kbVisible = true; kbMode = KB_LOWER;
    needRedraw = true; return;
  }
  if (brwMode == 1) { brwCloseKb(); if (brwLnN > 0) brwMode = 0; needRedraw = true; return; }
  int chip = brwChipAt(x, y);
  if (chip >= 0) {
    vibTap();
    if (chip == 0 && brwHistN > 1) { char prev[BRW_URL_LEN]; strlcpy(prev, brwHist[brwHistN - 2], sizeof prev); brwLoad(prev, BRW_H_BACK); }
    else if (chip == 1 && brwUrl[0]) brwLoad(brwUrl, BRW_H_KEEP);
    else if (chip == 2 && brwLinkN > 0) { brwMode = (brwMode == 2) ? 0 : 2; brwLinkPage = 0; needRedraw = true; }
    else if (chip == 3) { brwScroll = 0; brwMode = 0; needRedraw = true; }
#if RP_LFX_LINK
    else if (chip == 4) { webLfxStart(brwUrl[0] ? brwUrl : ""); }   // WEB_S3_V1
#endif
    return;
  }
  if (brwMode == 2) {
    int top = BRW_TOP, per = brwLinkPerPage(), pages = brwLinkPages();
#if !RP_LFX_LINK
    if (y >= top - 4 && y < top + 18) {                       // < >  ganti halaman daftar
      if (x >= SCR_W - 8 - 50 && x < SCR_W - 8 - 24) { if (brwLinkPage > 0) brwLinkPage--; vibTap(); needRedraw = true; return; }
      if (x >= SCR_W - 8 - 24)                         { if (brwLinkPage < pages - 1) brwLinkPage++; vibTap(); needRedraw = true; return; }
    }
#endif
    int k = (y - (top + 20)) / brwLinkRowH();
    if (y >= top + 20 && k >= 0 && k < per) {
      int i = brwLinkPage * per + k;
      if (i < brwLinkN) { vibTap(); char u[BRW_HREF_LEN]; strlcpy(u, brwLinkHref[i], sizeof u); brwLoad(u, BRW_H_PUSH); }
    }
    return;
  }
  if (y >= BRW_TOP && y < brwBot()) { brwDrag = true; brwLastY = y; }   // sentuh isi halaman = mulai gulir
}

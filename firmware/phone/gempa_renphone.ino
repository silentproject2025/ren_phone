// =====================================================================
// gempa_renphone.ino -- app GEMPA / info gempa bumi BMKG (SCR_GEMPA)   // GEMPA_APP_V1
// =====================================================================
// * Data dari BMKG Data Terbuka (tanpa API key): https://data.bmkg.go.id/DataMKG/TEWS/
//     Terbaru    -> autogempa.json       (gempa terbaru, 1 data)
//     M5+        -> gempaterkini.json    (15 gempa M 5.0+ terakhir)
//     Dirasakan  -> gempadirasakan.json  (15 gempa yang dirasakan terakhir)
//   Sumber data wajib dicantumkan: BMKG (tampil di bagian bawah layar).
// * Tombol tab (kiri atas) berganti Terbaru -> M5+ -> Dirasakan (disimpan di NVS "gmp"). Tombol Muat = segarkan.
//   Otomatis menyegarkan tiap 60 detik selagi app terbuka.
// * Tiap baris: magnitudo (warna menurut kekuatan; merah = berpotensi tsunami), tanggal + jam, kedalaman, wilayah.
//   Ketuk baris = buka rincian (wilayah lengkap, potensi tsunami, daerah yang merasakan, waktu, koordinat dan
//   jarak dari kota app Cuaca); ketuk lagi = tutup. Geser vertikal = gulir daftar.
// * Parser ada di gempa_core.h (teruji di PC: tests/gempa/run.sh). File ini hanya UI + jaringan.
// Dipasang ke phone.ino lewat tools/patches/apply_gempa_app.py (enum SCR_GEMPA, apps[], ikon 'e').
// ATURAN PROYEK: fungsi publik hanya bertipe primitif / LGFX_Sprite& (bug prototype arduino-cli).
// =====================================================================
#include "gempa_core.h"
#include "devreg_conf.h"   // GEMPA_PROXY_V1: RP_REG_URL / RP_REG_KEY (proyek Supabase yang sama)

#define GMP_ROW_H       28
#define GMP_SEL_EXTRA   72
#define GMP_REFRESH_MS  60000UL
#define GMP_BTN_W       50
#define GMP_TAB_W       72
#define GMP_TABS        3

static const char* const GMP_URL[GMP_TABS] = {
  "https://data.bmkg.go.id/DataMKG/TEWS/autogempa.json",
  "https://data.bmkg.go.id/DataMKG/TEWS/gempaterkini.json",
  "https://data.bmkg.go.id/DataMKG/TEWS/gempadirasakan.json"
};
static uint8_t gmpTab = 1;                           // default: M5+
// GEMPA_PROXY_V1: mbedTLS di ESP32 ditolak server BMKG (TLS alert fatal -0x7780), jadi data diambil lewat
// edge function Supabase "gempa" (supabase/functions/gempa/index.ts) yang meneruskan JSON BMKG apa adanya.
// RP_REG_URL kosong -> kembali ke alamat BMKG langsung (GMP_URL).
static String gmpUrlFor(int tab) {
  if (tab < 0 || tab >= GMP_TABS) tab = 1;
  if (sizeof(RP_REG_URL) > 1) return String(RP_REG_URL) + "/functions/v1/gempa?t=" + String(tab);
  return String(GMP_URL[tab]);
}

static GmpQuake gmpQ[GMP_MAX]   EXT_RAM_BSS_ATTR;    // yang ditampilkan (hanya diubah di loop utama)
static GmpQuake gmpTmp[GMP_MAX] EXT_RAM_BSS_ATTR;    // hasil parse task; disalin di gmpPoll()
static int   gmpN = 0;
static volatile int  gmpTmpN = 0;
static volatile bool gmpReady = false, gmpDone = false, gmpBusy = false;
static volatile uint8_t gmpErrCode = 0;              // 0 ok, 1 WiFi, 2 HTTP, 3 data, 4 konek, 5 memori
static volatile int  gmpHttp = 0;
// GMP_DIAG_V1: detail kegagalan utk layar (TLS error, DNS, sisa heap internal)
static volatile int      gmpTlsErr = 0;
static volatile int      gmpDnsOk = -1;           // -1 belum dites, 0 gagal, 1 ok
static volatile uint32_t gmpHeapBlk = 0, gmpHeapFree = 0;
static char              gmpTlsMsg[40] EXT_RAM_BSS_ATTR = {0};
static unsigned long gmpLastTry = 0, gmpLastOk = 0;
static bool  gmpAgain = false;                       // tab diganti selagi unduhan lama jalan -> ambil ulang segera
EXT_RAM_BSS_ATTR static char  gmpSelKey[32] = "";                     // "tanggal jam" gempa terpilih (bertahan antar penyegaran)
static int   gmpSel = -1;
static float gmpScroll = 0;
static bool  gmpDrag = false;
static int   gmpLastY = 0;
static int   gmpLx = 0, gmpLy = 0, gmpLw = 0, gmpLh = 0;   // tata letak (gmpLayout)
static TaskHandle_t gmpTaskHandle = NULL;
static StackType_t* gmpTaskStack = nullptr;
static StaticTask_t* gmpTaskTCB = nullptr;

static void gmpLoadTab() {
  Preferences p;
  if (!p.begin("gmp", true)) return;
  uint8_t t = p.getUChar("tab", 1);
  p.end();
  if (t < GMP_TABS) gmpTab = t;
}
static void gmpSaveTab() {
  Preferences p;
  if (!p.begin("gmp", false)) return;
  p.putUChar("tab", gmpTab);
  p.end();
}

static const char* gmpTabName(int t) {
  if (t == 0) return RPTR("Terbaru");
  if (t == 1) return "M5+";
  return RPTR("Dirasakan");
}

static void gmpKeyOf(int i, char* out, size_t cap) { snprintf(out, cap, "%s %s", gmpQ[i].tgl, gmpQ[i].jam); }   // indeks, bukan GmpQuake& (aturan prototype arduino-cli)

// ---------------------------------------------------------------------
// Jaringan (task terpisah, pola sama dengan app Pesawat / Cuaca)
// ---------------------------------------------------------------------
static void gmpTaskFunc(void* parameter) {
  (void)parameter;
  int n = -1;
  gmpErrCode = 0; gmpHttp = 0; gmpTlsErr = 0; gmpTlsMsg[0] = 0; gmpDnsOk = -1;   // GMP_DIAG_V1
  if (WiFi.status() == WL_CONNECTED) {
    nasaWaitForHeap();
    { IPAddress ip; gmpDnsOk = WiFi.hostByName("data.bmkg.go.id", ip) == 1 ? 1 : 0; }   // GMP_DIAG_V1
    for (int attempt = 0; attempt < 2 && n < 0; attempt++) {
      WiFiClientSecure client; client.setInsecure(); client.setTimeout(10000);
      HTTPClient http; http.setTimeout(10000); http.setConnectTimeout(10000);
      if (http.begin(client, gmpUrlFor(gmpTab))) {
        if (sizeof(RP_REG_URL) > 1) {   // GEMPA_PROXY_V1: kunci proyek Supabase (publik by design), pola sama dgn devreg
          http.addHeader("apikey", RP_REG_KEY);
          if (strncmp(RP_REG_KEY, "sb_", 3) != 0) http.addHeader("Authorization", String("Bearer ") + RP_REG_KEY);
        }
        http.setUserAgent("Mozilla/5.0 (compatible; RenPhone-ESP32S3)"); http.addHeader(RPTR("Accept"), "application/json");   // GMP_UA_V1: situs pemerintah sering menolak UA bawaan
        gmpHeapBlk = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);   // GMP_DIAG_V1
        gmpHeapFree = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        int code = http.GET();
        if (code <= 0) { gmpTlsErr = client.lastError(gmpTlsMsg, sizeof(gmpTlsMsg)); Serial.printf("[GMP] GET %d tls=%d '%s' dns=%d blok=%u bebas=%u\n", code, gmpTlsErr, gmpTlsMsg, (int)gmpDnsOk, (unsigned)gmpHeapBlk, (unsigned)gmpHeapFree); }
        if (code == HTTP_CODE_OK) {
          String body = rpHttpBody(http, 64 * 1024);
          n = gmpParse(body.c_str(), gmpTmp, GMP_MAX);
          if (n < 0) gmpErrCode = 3;
        } else { gmpErrCode = 2; gmpHttp = code; }
        http.end();
      } else gmpErrCode = 4;
      if (n < 0 && attempt == 0) vTaskDelay(1500 / portTICK_PERIOD_MS);
    }
  } else gmpErrCode = 1;
  if (n >= 0) { gmpErrCode = 0; gmpTmpN = n; gmpReady = true; }
  gmpDone = true;
  gmpBusy = false;
  gmpTaskHandle = NULL;
  vTaskDelete(NULL);
}

static void gmpStart() {
  if (gmpBusy || gmpTaskHandle != NULL || !wifiConnected) return;
  gmpLastTry = millis();
  if (!nasaHeapReadyForTask()) { gmpErrCode = 5; needRedraw = true; return; }
  gmpErrCode = 0; gmpDone = false; gmpBusy = true;
  BaseType_t res = createTaskPsramStack(gmpTaskFunc, "gmpTask", 12288, NULL, &gmpTaskStack, &gmpTaskTCB, &gmpTaskHandle, 1);
  if (res != pdPASS) { gmpBusy = false; gmpTaskHandle = NULL; gmpErrCode = 5; }
  needRedraw = true;
}

static void gmpReselect() {
  gmpSel = -1;
  if (gmpSelKey[0]) {
    for (int i = 0; i < gmpN; i++) {
      char k[32]; gmpKeyOf(i, k, sizeof(k));
      if (strcmp(k, gmpSelKey) == 0) { gmpSel = i; break; }
    }
    if (gmpSel < 0) gmpSelKey[0] = 0;
  }
  if (gmpSel < 0 && gmpTab == 0 && gmpN == 1) {          // tab Terbaru: satu data -> langsung terbuka
    gmpSel = 0; gmpKeyOf(0, gmpSelKey, sizeof(gmpSelKey));
  }
}

// dipanggil tiap putaran loop dari featuresLoopPoll()
void gmpPoll() {
  if (gmpReady) {
    gmpReady = false;
    int n = gmpTmpN; if (n > GMP_MAX) n = GMP_MAX;
    if (n > 0) memcpy(gmpQ, gmpTmp, sizeof(GmpQuake) * (size_t)n);
    gmpN = n; gmpLastOk = millis();
    gmpReselect();
    needRedraw = true;
  }
  if (gmpDone) { gmpDone = false; needRedraw = true; }
  if (curScreen() != SCR_GEMPA || locked || gameModeActive) return;
  if (gmpAgain && !gmpBusy && gmpTaskHandle == NULL) { gmpAgain = false; gmpLastTry = 0; }
  if (!gmpBusy && gmpTaskHandle == NULL && wifiConnected && (gmpLastTry == 0 || millis() - gmpLastTry > GMP_REFRESH_MS)) gmpStart();
}

// ---------------------------------------------------------------------
// Tata letak & daftar
// ---------------------------------------------------------------------
static void gmpLayout() {
  const int top = 60, bot = SCR_H - 18;
  gmpLx = 8; gmpLy = top; gmpLw = SCR_W - 16; gmpLh = bot - top;
}
static int gmpRowTop(int i)    { return i * GMP_ROW_H + ((gmpSel >= 0 && i > gmpSel) ? GMP_SEL_EXTRA : 0); }
static int gmpRowHeight(int i) { return GMP_ROW_H + (i == gmpSel ? GMP_SEL_EXTRA : 0); }
static float gmpMaxScroll() {
  int content = gmpN * GMP_ROW_H + (gmpSel >= 0 ? GMP_SEL_EXTRA : 0);
  float m = (float)(content - (gmpLh - 8));
  return m > 0 ? m : 0;
}
static void gmpClampScroll() {
  float mx = gmpMaxScroll();
  if (gmpScroll > mx) gmpScroll = mx;
  if (gmpScroll < 0) gmpScroll = 0;
}
static void gmpSelect(int i) {
  if (i < 0 || i >= gmpN || i == gmpSel) { gmpSel = -1; gmpSelKey[0] = 0; return; }   // ketuk lagi = tutup
  gmpSel = i;
  gmpKeyOf(i, gmpSelKey, sizeof(gmpSelKey));
}

// ---------------------------------------------------------------------
// Gambar
// ---------------------------------------------------------------------
static uint16_t gmpColor(int i) {
  const GmpQuake& q = gmpQ[i];
  if (gmpTsunami(q)) return T().danger;
  switch (gmpMagClass(q.magf)) {
    case 3:  return T().danger;
    case 2:  return T().accent;
    case 1:  return T().text;
    default: return T().good;
  }
}

// cetak teks terbungkus; mengembalikan jumlah baris yang dipakai
static int gmpPrintWrap(LGFX_Sprite& s, const char* txt, int x, int y, int cols, int maxLines, uint16_t col) {
  int st[4], ln[4];
  if (cols > 62) cols = 62;
  if (maxLines > 4) maxLines = 4;
  int k = gmpWrap(txt, cols, st, ln, maxLines);
  s.setTextColor(col);
  for (int i = 0; i < k; i++) {
    char b[64]; int l = ln[i]; if (l > 63) l = 63;
    memcpy(b, txt + st[i], (size_t)l); b[l] = 0;
    s.setCursor(x, y + i * 10); s.print(b);
  }
  return k;
}

static void gmpDrawDetail(LGFX_Sprite& s, int i, int x, int y, int cols) {
  const GmpQuake& q = gmpQ[i];
  int k = gmpPrintWrap(s, q.wil, x, y, cols, 2, T().text); y += k * 10;
  if (q.pot[0]) { k = gmpPrintWrap(s, q.pot, x, y, cols, 1, gmpTsunami(q) ? T().danger : T().good); y += k * 10; }
  if (q.fel[0]) {
    char fb[160]; snprintf(fb, sizeof(fb), "%s %s", RPTR("Dirasakan"), q.fel);
    k = gmpPrintWrap(s, fb, x, y, cols, 2, T().subtext); y += k * 10;
  }
  char wb[48]; snprintf(wb, sizeof(wb), "%s %s", q.tgl, q.jam);
  k = gmpPrintWrap(s, wb, x, y, cols, 1, T().subtext); y += k * 10;
  if (q.hasLoc) {
    char cb[72];
    int o = snprintf(cb, sizeof(cb), "%.2f, %.2f", (double)q.lat, (double)q.lon);
    if (wxLat[0] && wxLon[0] && o > 0 && o < (int)sizeof(cb)) {
      float d = gmpDistKm(atof(wxLat), atof(wxLon), (double)q.lat, (double)q.lon);
      snprintf(cb + o, sizeof(cb) - (size_t)o, " | %d km %s", (int)(d + 0.5f), wxCity[0] ? wxCity : "");
    }
    gmpPrintWrap(s, cb, x, y, cols, 1, T().subtext);
  }
}

static void gmpDrawList(LGFX_Sprite& s) {
  drawGlassPanel(s, gmpLx, gmpLy, gmpLw, gmpLh, 14, T().surface, 190);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (gmpN == 0) {
    const char* m; uint16_t col = T().subtext;
    if (!wifiConnected) m = RPTR("WiFi belum terhubung");
    else if (gmpBusy || gmpLastOk == 0) {
      if (gmpErrCode == 0) m = RPTR("Memuat gempa...");
      else if (gmpErrCode == 1) m = RPTR("WiFi belum terhubung");
      else if (gmpErrCode == 3) m = RPTR("Data tidak dikenali");
      else if (gmpErrCode == 4) m = RPTR("Gagal konek");
      else if (gmpErrCode == 5) m = RPTR("Memori belum cukup");
      else m = RPTR("Gagal memuat");
    } else m = RPTR("Tidak ada data gempa");
    if (!gmpBusy && gmpErrCode != 0 && gmpErrCode != 1) col = T().danger;
    char hb[24];
    if (gmpErrCode == 2) { snprintf(hb, sizeof(hb), "HTTP %d", (int)gmpHttp); m = hb; }
    s.setTextColor(col);
    if (gmpBusy && gmpErrCode == 0) blLoad(s, gmpLx + gmpLw / 2, gmpLy + gmpLh / 2 - 8, m, col);
    else { s.setCursor(gmpLx + (gmpLw - (int)s.textWidth(m)) / 2, gmpLy + gmpLh / 2 - 4); s.print(m); }
    if (!gmpBusy && gmpErrCode == 2) {   // GMP_DIAG_V1: sebab asli kegagalan
      char d1[48], d2[48];
      snprintf(d1, sizeof(d1), "DNS %s  TLS %d", gmpDnsOk == 1 ? "ok" : (gmpDnsOk == 0 ? RPTR("GAGAL") : "?"), (int)gmpTlsErr);
      snprintf(d2, sizeof(d2), "blok %uK  bebas %uK", (unsigned)(gmpHeapBlk / 1024), (unsigned)(gmpHeapFree / 1024));
      s.setTextColor(T().subtext);
      s.setCursor(gmpLx + (gmpLw - (int)s.textWidth(d1)) / 2, gmpLy + gmpLh / 2 + 10); s.print(d1);
      s.setCursor(gmpLx + (gmpLw - (int)s.textWidth(d2)) / 2, gmpLy + gmpLh / 2 + 22); s.print(d2);
    }
    return;
  }
  gmpClampScroll();
  const int cols = (gmpLw - 24) / 6;
  const int wcols = (gmpLw - 52 - 14) / 6;            // lebar kolom teks wilayah di baris ringkas
  s.setClipRect(gmpLx + 3, gmpLy + 3, gmpLw - 6, gmpLh - 6);
  for (int i = 0; i < gmpN; i++) {
    int top = gmpLy + 4 + gmpRowTop(i) - (int)gmpScroll, h = gmpRowHeight(i);
    if (top + h < gmpLy || top > gmpLy + gmpLh) continue;
    const bool sel = (i == gmpSel);
    if (sel) nyxAaRR(s, gmpLx + 5, top, gmpLw - 10, h - 2, 8, blend565(T().surface, T().accent, 70));
    const GmpQuake& q = gmpQ[i];
    // magnitudo besar di kiri
    s.setTextSize(2); s.setTextColor(gmpColor(i));
    s.setCursor(gmpLx + 12, top + 6); s.print(q.mag);
    s.setTextSize(1);
    // baris 1: tanggal + jam (HH:MM) kiri, kedalaman kanan
    char dt[32]; snprintf(dt, sizeof(dt), "%s %.5s", q.tgl, q.jam);
    s.setTextColor(T().subtext); s.setCursor(gmpLx + 52, top + 4); s.print(dt);
    s.setTextColor(T().accent);
    s.setCursor(gmpLx + gmpLw - 12 - (int)s.textWidth(q.dep), top + 4); s.print(q.dep);
    // baris 2: wilayah (dipotong dengan ".." kalau kepanjangan)
    const char* w = gmpShortWil(q.wil);
    char wb[64]; int wl = (int)strlen(w);
    int cap = wcols < 62 ? wcols : 62;
    if (wl > cap && cap > 3) { memcpy(wb, w, (size_t)(cap - 2)); wb[cap - 2] = '.'; wb[cap - 1] = '.'; wb[cap] = 0; }
    else { int c2 = wl < 62 ? wl : 62; memcpy(wb, w, (size_t)c2); wb[c2] = 0; }
    s.setTextColor(sel ? T().text : T().subtext); s.setCursor(gmpLx + 52, top + 15); s.print(wb);
    if (sel) gmpDrawDetail(s, i, gmpLx + 12, top + GMP_ROW_H + 2, cols);
  }
  s.clearClipRect();
  float mx = gmpMaxScroll();
  if (mx > 0) {                                                // penunjuk posisi gulir
    int th = gmpLh - 16, bh = (int)((float)th * (float)(gmpLh - 8) / (float)(gmpLh - 8 + mx));
    if (bh < 12) bh = 12;
    int by = gmpLy + 8 + (int)((float)(th - bh) * gmpScroll / mx);
    s.fillRect(gmpLx + gmpLw - 5, by, 2, bh, blend565(T().surface, T().subtext, 160));
  }
}

static int gmpBtnX2() { return SCR_W - 10 - GMP_BTN_W; }         // Muat
static int gmpBtnX1() { return gmpBtnX2() - 6 - GMP_TAB_W; }     // tab

static void gmpDrawHeader(LGFX_Sprite& s) {
  drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  iosTitle(s, 10, 26, RPTR("Gempa"));
  const char* tn = gmpTabName(gmpTab);
  nyxAaRR(s, gmpBtnX1(), 29, GMP_TAB_W, 20, 10, blend565(T().bg, T().text, 28));
  s.setTextColor(T().text);
  s.setCursor(gmpBtnX1() + (GMP_TAB_W - (int)s.textWidth(tn)) / 2, 35); s.print(tn);
  nyxAaRR(s, gmpBtnX2(), 29, GMP_BTN_W, 20, 10, T().accent);
  s.setTextColor(T().bg);
  const char* g = gmpBusy ? "..." : RPTR("Muat");
  s.setCursor(gmpBtnX2() + (GMP_BTN_W - (int)s.textWidth(g)) / 2, 35); s.print(g);
}

static void gmpDrawFooter(LGFX_Sprite& s) {
  char ft[64];
  if (gmpLastOk) snprintf(ft, sizeof(ft), "BMKG | %d %s | %ds %s", gmpN, RPTR("gempa"), (int)((millis() - gmpLastOk) / 1000UL), RPTR("lalu"));
  else           snprintf(ft, sizeof(ft), "BMKG");
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  s.setTextColor(T().subtext);
  s.setCursor((SCR_W - (int)s.textWidth(ft)) / 2, SCR_H - 12); s.print(ft);
}

// ---------------------------------------------------------------------
// Antarmuka app (dipanggil dari tabel apps[])
// ---------------------------------------------------------------------
void gmpEnter() {
  wxLoadLoc();
  gmpLoadTab();
  gmpN = 0; gmpSel = -1; gmpSelKey[0] = 0; gmpScroll = 0; gmpDrag = false;
  gmpLastTry = 0; gmpLastOk = 0; gmpErrCode = 0; gmpAgain = false;
  needRedraw = true;
}

void gmpExit() {
  gmpDrag = false;
}

void drawGmp(LGFX_Sprite& s) {
  if (!wallpaperBackdrop(s)) iosBackdrop(s);   // GLASS_PANEL_V1
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  gmpLayout();
  gmpDrawHeader(s);
  gmpDrawList(s);
  gmpDrawFooter(s);
  drawBack(s); drawToast(s);
}

void gmpTouch(int x, int y, bool held, bool isNew) {
  if (!isNew) {                                  // jari ditahan = gulir daftar
    if (held && gmpDrag) {
      gmpScroll += (float)(gmpLastY - y); gmpLastY = y;
      gmpClampScroll(); needRedraw = true;
    }
    return;
  }
  gmpDrag = false;
  if (isBack(x, y)) { navBack(); return; }
  gmpLayout();
  if (y >= 22 && y < 56) {                       // header: tombol
    if (x >= gmpBtnX2()) { vibTap(); gmpLastTry = 0; gmpStart(); }
    else if (x >= gmpBtnX1()) {
      vibTap();
      gmpTab = (uint8_t)((gmpTab + 1) % GMP_TABS); gmpSaveTab();
      gmpN = 0; gmpSel = -1; gmpSelKey[0] = 0; gmpScroll = 0; gmpLastOk = 0;
      if (gmpBusy || gmpTaskHandle != NULL) gmpAgain = true;   // unduhan lama masih jalan: gmpPoll() mengambil ulang begitu selesai
      else { gmpLastTry = 0; gmpStart(); }
      needRedraw = true;
    }
    return;
  }
  if (x >= gmpLx && x < gmpLx + gmpLw && y >= gmpLy && y < gmpLy + gmpLh) {   // daftar: pilih baris + mulai gulir
    int rel = y - (gmpLy + 4) + (int)gmpScroll;
    for (int i = 0; i < gmpN; i++) {
      if (rel >= gmpRowTop(i) && rel < gmpRowTop(i) + gmpRowHeight(i)) { vibTap(); gmpSelect(i); break; }
    }
    gmpDrag = true; gmpLastY = y;
    gmpClampScroll(); needRedraw = true;
  }
}

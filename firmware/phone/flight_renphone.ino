// =====================================================================
// flight_renphone.ino -- app PESAWAT / flight tracker (SCR_FLIGHT)   // FLIGHT_APP_V1
// =====================================================================
// * Radar pesawat di sekitar kota yang sama dengan app Cuaca (NVS "wx": lat/lon). Data ADS-B dari
//   airplanes.live (tanpa API key; batas 1 permintaan/detik, hanya non-komersial), cadangan adsb.fi.
//   Ganti kota lewat app Cuaca.
// * Radar menghadap utara: pusat = kota, cincin = 1/3, 2/3, penuh radius. Panah = arah terbang (track).
//   Merah = squawk darurat (7500/7600/7700), abu = di darat.
// * Daftar di bawah/samping radar diurutkan dari yang terdekat (maks 40). Ketuk baris atau pesawat di radar =
//   pilih (baris terbuka: registrasi, squawk, laju naik/turun, jarak km). Geser vertikal = gulir daftar.
// * Tombol radius: 25 / 50 / 100 mil laut (disimpan di NVS "flt"). Tombol Muat = segarkan. Otomatis
//   menyegarkan tiap 15 detik selagi app terbuka.
// * Parser ada di flight_core.h (teruji di PC: tests/flight/run.sh). File ini hanya UI + jaringan.
// Dipasang ke phone.ino lewat tools/patches/apply_flight_app.py (enum SCR_FLIGHT, apps[], ikon 'a').
// ATURAN PROYEK: fungsi publik hanya bertipe primitif / LGFX_Sprite& (bug prototype arduino-cli).
// =====================================================================
#include "flight_core.h"

#define FLT_ROW_H       26
#define FLT_SEL_EXTRA   12
#define FLT_REFRESH_MS  15000UL
#define FLT_BTN_W       50

static const uint8_t FLT_RAD[3] = { 25, 50, 100 };   // mil laut
static uint8_t fltRadIdx = 1;

static FltAc fltAc[FLT_MAX_AC]  EXT_RAM_BSS_ATTR;    // yang ditampilkan (hanya diubah di loop utama)
static FltAc fltTmp[FLT_MAX_AC] EXT_RAM_BSS_ATTR;    // hasil parse task; disalin di fltPoll()
static int   fltN = 0;
static volatile int  fltTmpN = 0;
static volatile bool fltReady = false, fltDone = false, fltBusy = false;
static volatile uint8_t fltErrCode = 0;              // 0 ok, 1 WiFi, 2 HTTP, 3 data, 4 konek, 5 memori
static volatile int  fltHttp = 0;
static unsigned long fltLastTry = 0, fltLastOk = 0;
static bool  fltAgain = false;                       // radius diganti selagi unduhan lama jalan -> ambil ulang segera
static char  fltSelHx[7] = "";
static int   fltSel = -1;
static float fltScroll = 0;
static bool  fltDrag = false;
static int   fltLastY = 0;
static int   fltRx = 0, fltRy = 0, fltRd = 0, fltLx = 0, fltLy = 0, fltLw = 0, fltLh = 0;   // tata letak (fltLayout)
static TaskHandle_t fltTaskHandle = NULL;
static StackType_t* fltTaskStack = nullptr;
static StaticTask_t* fltTaskTCB = nullptr;

static void fltLoadRad() {
  Preferences p;
  if (!p.begin("flt", true)) return;
  uint8_t r = p.getUChar("rad", 1);
  p.end();
  if (r < 3) fltRadIdx = r;
}
static void fltSaveRad() {
  Preferences p;
  if (!p.begin("flt", false)) return;
  p.putUChar("rad", fltRadIdx);
  p.end();
}

// ---------------------------------------------------------------------
// Jaringan (task terpisah, pola sama dengan app Cuaca)
// ---------------------------------------------------------------------
static void fltTaskFunc(void* parameter) {
  (void)parameter;
  int n = -1;
  fltErrCode = 0; fltHttp = 0;
  if (WiFi.status() == WL_CONNECTED) {
    nasaWaitForHeap();
    int rad = FLT_RAD[fltRadIdx];
    double clat = atof(wxLat), clon = atof(wxLon);
    for (int attempt = 0; attempt < 2 && n < 0; attempt++) {
      WiFiClientSecure client; client.setInsecure(); client.setTimeout(10000);
      HTTPClient http; http.setTimeout(10000); http.setConnectTimeout(10000);
      char url[144];
      if (attempt == 0) snprintf(url, sizeof(url), "https://api.airplanes.live/v2/point/%s/%s/%d", wxLat, wxLon, rad);
      else              snprintf(url, sizeof(url), "https://opendata.adsb.fi/api/v2/lat/%s/lon/%s/dist/%d", wxLat, wxLon, rad);
      if (http.begin(client, url)) {
        int code = http.GET();
        if (code == HTTP_CODE_OK) {
          String body = rpHttpBody(http, 200 * 1024);
          n = fltParse(body.c_str(), clat, clon, fltTmp, FLT_MAX_AC);
          if (n < 0) fltErrCode = 3;
        } else { fltErrCode = 2; fltHttp = code; }
        http.end();
      } else fltErrCode = 4;
      if (n < 0 && attempt == 0) vTaskDelay(1200 / portTICK_PERIOD_MS);   // batas 1 permintaan/detik
    }
  } else fltErrCode = 1;
  if (n >= 0) { fltErrCode = 0; fltTmpN = n; fltReady = true; }
  fltDone = true;
  fltBusy = false;
  fltTaskHandle = NULL;
  vTaskDelete(NULL);
}

static void fltStart() {
  if (fltBusy || fltTaskHandle != NULL || !wifiConnected) return;
  fltLastTry = millis();
  if (!nasaHeapReadyForTask()) { fltErrCode = 5; needRedraw = true; return; }
  wxLoadLoc();
  fltErrCode = 0; fltDone = false; fltBusy = true;
  BaseType_t res = createTaskPsramStack(fltTaskFunc, "fltTask", 12288, NULL, &fltTaskStack, &fltTaskTCB, &fltTaskHandle, 1);
  if (res != pdPASS) { fltBusy = false; fltTaskHandle = NULL; fltErrCode = 5; }
  needRedraw = true;
}

static void fltReselect() {
  fltSel = -1;
  if (!fltSelHx[0]) return;
  for (int i = 0; i < fltN; i++) if (strcmp(fltAc[i].hx, fltSelHx) == 0) { fltSel = i; break; }
  if (fltSel < 0) fltSelHx[0] = 0;
}

// dipanggil tiap putaran loop dari featuresLoopPoll()
void fltPoll() {
  if (fltReady) {
    fltReady = false;
    int n = fltTmpN; if (n > FLT_MAX_AC) n = FLT_MAX_AC;
    if (n > 0) memcpy(fltAc, fltTmp, sizeof(FltAc) * (size_t)n);
    fltN = n; fltLastOk = millis();
    fltReselect();
    needRedraw = true;
  }
  if (fltDone) { fltDone = false; needRedraw = true; }
  if (curScreen() != SCR_FLIGHT || locked || gameModeActive) return;
  if (fltAgain && !fltBusy && fltTaskHandle == NULL) { fltAgain = false; fltLastTry = 0; }
  if (!fltBusy && fltTaskHandle == NULL && wifiConnected && (fltLastTry == 0 || millis() - fltLastTry > FLT_REFRESH_MS)) fltStart();
}

// ---------------------------------------------------------------------
// Tata letak & daftar
// ---------------------------------------------------------------------
static void fltLayout() {
  const int top = 60, bot = SCR_H - 18;
  if (SCR_W > SCR_H) {                         // landscape: radar kiri, daftar kanan
    int rd = min(bot - top, SCR_W * 45 / 100);
    fltRd = rd; fltRx = 8; fltRy = top + ((bot - top) - rd) / 2;
    fltLx = fltRx + rd + 8; fltLy = top; fltLw = SCR_W - fltLx - 8; fltLh = bot - top;
  } else {                                     // portrait: radar atas, daftar bawah
    int rd = min(SCR_W - 16, (bot - top) * 55 / 100);
    fltRd = rd; fltRx = (SCR_W - rd) / 2; fltRy = top;
    fltLx = 8; fltLy = top + rd + 6; fltLw = SCR_W - 16; fltLh = bot - fltLy;
  }
}
static int fltRowTop(int i)    { return i * FLT_ROW_H + ((fltSel >= 0 && i > fltSel) ? FLT_SEL_EXTRA : 0); }
static int fltRowHeight(int i) { return FLT_ROW_H + (i == fltSel ? FLT_SEL_EXTRA : 0); }
static float fltMaxScroll() {
  int content = fltN * FLT_ROW_H + (fltSel >= 0 ? FLT_SEL_EXTRA : 0);
  float m = (float)(content - (fltLh - 8));
  return m > 0 ? m : 0;
}
static void fltSelect(int i) {
  if (i < 0 || i >= fltN || i == fltSel) { fltSel = -1; fltSelHx[0] = 0; return; }   // ketuk lagi = tutup
  fltSel = i;
  strlcpy(fltSelHx, fltAc[i].hx, sizeof(fltSelHx));
}
static void fltClampScroll() {
  float mx = fltMaxScroll();
  if (fltScroll > mx) fltScroll = mx;
  if (fltScroll < 0) fltScroll = 0;
}

// ---------------------------------------------------------------------
// Gambar
// ---------------------------------------------------------------------
static void fltGlyph(LGFX_Sprite& s, int px, int py, int trk, uint16_t col, int sz) {
  float t = (float)trk * 0.0174533f;
  float dx = sinf(t), dy = -cosf(t), qx = -dy, qy = dx;
  int x0 = px + (int)(dx * sz * 1.5f),                    y0 = py + (int)(dy * sz * 1.5f);
  int x1 = px + (int)(-dx * sz + qx * sz * 0.85f),        y1 = py + (int)(-dy * sz + qy * sz * 0.85f);
  int x2 = px + (int)(-dx * sz - qx * sz * 0.85f),        y2 = py + (int)(-dy * sz - qy * sz * 0.85f);
  nyxAaTri(s, x0, y0, x1, y1, x2, y2, col);
}

static uint16_t fltColor(int i) {
  if (fltEmergency(fltAc[i])) return T().danger;
  if (fltAc[i].gnd) return T().subtext;
  return T().accent;
}

static void fltPlanePos(int i, int cx, int cy, float sc, int* px, int* py) {
  *px = cx + (int)lroundf(fltAc[i].e * sc);
  *py = cy - (int)lroundf(fltAc[i].n * sc);
}

static void fltDrawRadar(LGFX_Sprite& s) {
  drawGlassPanel(s, fltRx, fltRy, fltRd, fltRd, 14, T().surface, 190);
  const int cx = fltRx + fltRd / 2, cy = fltRy + fltRd / 2, R = fltRd / 2 - 6;
  const int rad = FLT_RAD[fltRadIdx];
  uint16_t rc = blend565(T().surface, T().subtext, 90);
  s.setClipRect(fltRx + 2, fltRy + 2, fltRd - 4, fltRd - 4);
  for (int k = 1; k <= 3; k++) nyxAaCircleRing(s, cx, cy, R * k / 3, rc);
  s.drawFastHLine(cx - R, cy, 2 * R + 1, rc);
  s.drawFastVLine(cx, cy - R, 2 * R + 1, rc);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  s.setTextColor(T().subtext);
  s.setCursor(cx + 3, fltRy + 5); s.print("N");
  char rb[10]; snprintf(rb, sizeof(rb), "%d nm", rad);
  s.setCursor(fltRx + 7, fltRy + fltRd - 14); s.print(rb);
  const float sc = (float)R / (float)rad;
  for (int pass = 0; pass < 2; pass++) {                       // pass 1 = yang terpilih (di atas)
    for (int i = 0; i < fltN; i++) {
      bool isSel = (i == fltSel);
      if (isSel != (pass == 1)) continue;
      if (fltAc[i].dnm > rad * 1.08f) continue;
      int px, py; fltPlanePos(i, cx, cy, sc, &px, &py);
      uint16_t col = isSel ? T().text : fltColor(i);
      if (fltAc[i].trk >= 0 && !fltAc[i].gnd) fltGlyph(s, px, py, fltAc[i].trk, col, isSel ? 5 : 4);
      else nyxAaCircle(s, px, py, isSel ? 3 : 2, col);
      if (isSel) {
        nyxAaCircleRing(s, px, py, 9, T().accent);
        char lb[10]; strlcpy(lb, fltAc[i].cs, sizeof(lb));
        int lw = (int)s.textWidth(lb), lx = px + 12;
        if (lx + lw > fltRx + fltRd - 4) lx = px - 12 - lw;
        int ly = py - 4; if (ly < fltRy + 3) ly = fltRy + 3;
        s.setTextColor(T().text); s.setCursor(lx, ly); s.print(lb);
      }
    }
  }
  nyxAaCircle(s, cx, cy, 2, T().good);                           // titik pusat (kota)
  s.clearClipRect();
}

static void fltDrawList(LGFX_Sprite& s) {
  drawGlassPanel(s, fltLx, fltLy, fltLw, fltLh, 14, T().surface, 190);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (fltN == 0) {
    const char* m; uint16_t col = T().subtext;
    if (!wifiConnected) m = RPTR("WiFi belum terhubung");
    else if (fltBusy || fltLastOk == 0) {
      if (fltErrCode == 0) m = RPTR("Memuat pesawat...");
      else if (fltErrCode == 1) m = RPTR("WiFi belum terhubung");
      else if (fltErrCode == 3) m = RPTR("Data tidak dikenali");
      else if (fltErrCode == 4) m = RPTR("Gagal konek");
      else if (fltErrCode == 5) m = RPTR("Memori belum cukup");
      else m = RPTR("Gagal memuat");
    } else m = RPTR("Tidak ada pesawat");
    if (!fltBusy && fltErrCode != 0 && fltErrCode != 1) col = T().danger;
    char hb[24];
    if (fltErrCode == 2) { snprintf(hb, sizeof(hb), "HTTP %d", (int)fltHttp); m = hb; }   // tampilkan kode juga selagi mencoba cadangan
    s.setTextColor(col);
    if (fltBusy && fltErrCode == 0) blLoad(s, SCR_W / 2, SCR_H / 2 - 12, m, col);
    else { s.setCursor(fltLx + (fltLw - (int)s.textWidth(m)) / 2, fltLy + fltLh / 2 - 4); s.print(m); }
    return;
  }
  fltClampScroll();
  s.setClipRect(fltLx + 3, fltLy + 3, fltLw - 6, fltLh - 6);
  for (int i = 0; i < fltN; i++) {
    int top = fltLy + 4 + fltRowTop(i) - (int)fltScroll, h = fltRowHeight(i);
    if (top + h < fltLy || top > fltLy + fltLh) continue;
    const bool sel = (i == fltSel);
    if (sel) nyxAaRR(s, fltLx + 5, top, fltLw - 10, h - 2, 8, blend565(T().surface, T().accent, 70));
    const FltAc& a = fltAc[i];
    uint16_t c1 = fltEmergency(a) ? T().danger : T().text;
    char dist[12]; snprintf(dist, sizeof(dist), "%.1f nm", (double)a.dnm);
    s.setTextColor(c1);        s.setCursor(fltLx + 12, top + 3); s.print(a.cs);
    s.setTextColor(T().subtext); s.setCursor(fltLx + 66, top + 3); s.print(a.ty[0] ? a.ty : "-");
    s.setTextColor(T().accent); s.setCursor(fltLx + fltLw - 12 - (int)s.textWidth(dist), top + 3); s.print(dist);
    char at[12]; fltAltText(a, at, sizeof(at));
    char l2[40], gsb[10], hdb[8];
    if (a.gs >= 0) snprintf(gsb, sizeof(gsb), "%d kt", (int)a.gs); else strlcpy(gsb, "-", sizeof(gsb));
    if (a.trk >= 0) snprintf(hdb, sizeof(hdb), "%03d", (int)a.trk); else strlcpy(hdb, "-", sizeof(hdb));
    const char* vt = (a.vr >= 300) ? " ^" : (a.vr <= -300) ? " v" : "";
    snprintf(l2, sizeof(l2), "%s   %s   %s%s", at, gsb, hdb, vt);
    s.setTextColor(T().subtext); s.setCursor(fltLx + 12, top + 14); s.print(l2);
    if (sel) {
      char l3[56];
      snprintf(l3, sizeof(l3), "%s  Sqk %s%u  %d fpm  %.1f km",
               a.rg[0] ? a.rg : "-", a.sq ? "" : "-", a.sq ? (unsigned)a.sq : 0u, (int)a.vr, (double)(a.dnm * 1.852f));
      s.setTextColor(T().text); s.setCursor(fltLx + 12, top + 26); s.print(l3);
    }
  }
  s.clearClipRect();
  float mx = fltMaxScroll();
  if (mx > 0) {                                                // penunjuk posisi gulir
    int th = fltLh - 16, bh = (int)((float)th * (float)(fltLh - 8) / (float)(fltLh - 8 + mx));
    if (bh < 12) bh = 12;
    int by = fltLy + 8 + (int)((float)(th - bh) * fltScroll / mx);
    s.fillRect(fltLx + fltLw - 5, by, 2, bh, blend565(T().surface, T().subtext, 160));
  }
}

static int fltBtnX2() { return SCR_W - 10 - FLT_BTN_W; }         // Muat
static int fltBtnX1() { return fltBtnX2() - 6 - FLT_BTN_W; }     // radius

static void fltDrawHeader(LGFX_Sprite& s) {
  drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  iosTitle(s, 10, 26, RPTR("Pesawat"));
  char rb[10]; snprintf(rb, sizeof(rb), "%d nm", (int)FLT_RAD[fltRadIdx]);
  nyxAaRR(s, fltBtnX1(), 29, FLT_BTN_W, 20, 10, blend565(T().bg, T().text, 28));
  s.setTextColor(T().text);
  s.setCursor(fltBtnX1() + (FLT_BTN_W - (int)s.textWidth(rb)) / 2, 35); s.print(rb);
  nyxAaRR(s, fltBtnX2(), 29, FLT_BTN_W, 20, 10, T().accent);
  s.setTextColor(T().bg);
  const char* g = fltBusy ? "..." : RPTR("Muat");
  s.setCursor(fltBtnX2() + (FLT_BTN_W - (int)s.textWidth(g)) / 2, 35); s.print(g);
}

static void fltDrawFooter(LGFX_Sprite& s) {
  char ft[64];
  if (fltLastOk) snprintf(ft, sizeof(ft), "airplanes.live | %d %s | %ds %s", fltN, RPTR("pesawat"), (int)((millis() - fltLastOk) / 1000UL), RPTR("lalu"));
  else           snprintf(ft, sizeof(ft), "airplanes.live");
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  s.setTextColor(T().subtext);
  s.setCursor((SCR_W - (int)s.textWidth(ft)) / 2, SCR_H - 12); s.print(ft);
}

// ---------------------------------------------------------------------
// Antarmuka app (dipanggil dari tabel apps[])
// ---------------------------------------------------------------------
void fltEnter() {
  wxLoadLoc();
  fltLoadRad();
  fltN = 0; fltSel = -1; fltSelHx[0] = 0; fltScroll = 0; fltDrag = false;
  fltLastTry = 0; fltLastOk = 0; fltErrCode = 0; fltAgain = false;
  needRedraw = true;
}

void fltExit() {
  fltDrag = false;
}

void drawFlt(LGFX_Sprite& s) {
  if (!wallpaperBackdrop(s)) iosBackdrop(s);   // GLASS_PANEL_V1
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  fltLayout();
  fltDrawHeader(s);
  fltDrawRadar(s);
  fltDrawList(s);
  fltDrawFooter(s);
  drawBack(s); drawToast(s);
}

void fltTouch(int x, int y, bool held, bool isNew) {
  if (!isNew) {                                  // jari ditahan = gulir daftar
    if (held && fltDrag) {
      fltScroll += (float)(fltLastY - y); fltLastY = y;
      fltClampScroll(); needRedraw = true;
    }
    return;
  }
  fltDrag = false;
  if (isBack(x, y)) { navBack(); return; }
  fltLayout();
  if (y >= 22 && y < 56) {                       // header: tombol
    if (x >= fltBtnX2()) { vibTap(); fltLastTry = 0; fltStart(); }
    else if (x >= fltBtnX1()) {
      vibTap();
      fltRadIdx = (uint8_t)((fltRadIdx + 1) % 3); fltSaveRad();
      fltN = 0; fltSel = -1; fltSelHx[0] = 0; fltScroll = 0; fltLastOk = 0;
      if (fltBusy || fltTaskHandle != NULL) fltAgain = true;   // unduhan lama masih jalan: fltPoll() mengambil ulang begitu selesai
      else { fltLastTry = 0; fltStart(); }
      needRedraw = true;
    }
    return;
  }
  if (x >= fltRx && x < fltRx + fltRd && y >= fltRy && y < fltRy + fltRd) {   // radar: pilih pesawat terdekat dari jari
    const int cx = fltRx + fltRd / 2, cy = fltRy + fltRd / 2, R = fltRd / 2 - 6;
    const float sc = (float)R / (float)FLT_RAD[fltRadIdx];
    int best = -1; long bd = 18L * 18L;
    for (int i = 0; i < fltN; i++) {
      int px, py; fltPlanePos(i, cx, cy, sc, &px, &py);
      long d = (long)(px - x) * (px - x) + (long)(py - y) * (py - y);
      if (d < bd) { bd = d; best = i; }
    }
    if (best >= 0) {
      vibTap(); fltSelect(best);
      if (fltSel >= 0) fltScroll = (float)fltRowTop(fltSel);
      fltClampScroll(); needRedraw = true;
    }
    return;
  }
  if (x >= fltLx && x < fltLx + fltLw && y >= fltLy && y < fltLy + fltLh) {   // daftar: pilih baris + mulai gulir
    int rel = y - (fltLy + 4) + (int)fltScroll;
    for (int i = 0; i < fltN; i++) {
      if (rel >= fltRowTop(i) && rel < fltRowTop(i) + fltRowHeight(i)) { vibTap(); fltSelect(i); break; }
    }
    fltDrag = true; fltLastY = y;
    fltClampScroll(); needRedraw = true;
  }
}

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
// * FLIGHT_CITY_V1: kota bisa dipilih sendiri -- ketuk nama kota di kiri atas, ketik >= 3 huruf, ketuk Cari (Open-Meteo\n//   Geocoding). Baris pertama \"Ikut kota Cuaca\" mengembalikan ke kota app Cuaca (bawaan). Disimpan di NVS \"flt\".\n//   Titik pesawat diwarnai menurut ketinggian (oranye < 5000 ft, hijau < FL200, biru >= FL200).\n// * Parser ada di flight_core.h (teruji di PC: tests/flight/run.sh). File ini hanya UI + jaringan.
// Dipasang ke phone.ino lewat tools/patches/apply_flight_app.py (enum SCR_FLIGHT, apps[], ikon 'a').
// ATURAN PROYEK: fungsi publik hanya bertipe primitif / LGFX_Sprite& (bug prototype arduino-cli).
// =====================================================================
#include "flight_core.h"

#define FLT_ROW_H       26
#define FLT_SEL_EXTRA   12
#define FLT_REFRESH_MS  15000UL
#define FLT_BTN_W       44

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
static volatile uint8_t fltTmpSrc = 0, fltTaskGen = 0;
static uint8_t fltSrc = 0, fltGen = 0;               // 0 = airplanes.live, 1 = adsb.fi; fltGen naik tiap ganti kota/radius (buang hasil lama)
static char  fltQLat[16] = "", fltQLon[16] = "";     // salinan koordinat yang dipakai task unduhan
// FLIGHT_CITY_V1: kota sendiri
static uint8_t fltMode = 0;                          // 0 = radar, 1 = pilih kota
static bool  fltOwn = false;                         // true = kota pilihan sendiri; false = ikut app Cuaca
static char  fltOLat[16] = "", fltOLon[16] = "", fltOCity[32] = "";
static String fltQuery;
static char  fltQBuf[48] = "";
static FltCity fltCities[FLT_MAX_CITY];
static volatile int  fltCN = 0;
static volatile bool fltCBusy = false, fltCSearched = false;
static char  fltCErr[40] = "";
static TaskHandle_t fltCTaskHandle = NULL;
static StackType_t* fltCTaskStack = nullptr;
static StaticTask_t fltCTaskTCB;
#define FLT_CROW_H 34
static TaskHandle_t fltTaskHandle = NULL;
static StackType_t* fltTaskStack = nullptr;
static StaticTask_t fltTaskTCB;

static void fltLoadRad() {
  Preferences p;
  if (!p.begin("flt", true)) return;
  uint8_t r = p.getUChar("rad", 1);
  uint8_t own = p.getUChar("own", 0);
  String la = p.getString("lat", ""), lo = p.getString("lon", ""), c = p.getString("city", "");
  p.end();
  if (r < 3) fltRadIdx = r;
  fltOwn = false;
  if (own && la.length() > 0 && la.length() < 16 && lo.length() > 0 && lo.length() < 16) {
    la.toCharArray(fltOLat, sizeof(fltOLat)); lo.toCharArray(fltOLon, sizeof(fltOLon)); c.toCharArray(fltOCity, sizeof(fltOCity));
    fltOwn = true;
  }
}
static void fltSaveRad() {
  Preferences p;
  if (!p.begin("flt", false)) return;
  p.putUChar("rad", fltRadIdx);
  p.putUChar("own", fltOwn ? 1 : 0);
  p.putString("lat", fltOLat); p.putString("lon", fltOLon); p.putString("city", fltOCity);
  p.end();
}
// koordinat yang dipakai sekarang: kota sendiri, atau kota app Cuaca
static void fltCoords(const char** la, const char** lo, const char** city) {
  if (fltOwn && fltOLat[0] && fltOLon[0]) { *la = fltOLat; *lo = fltOLon; *city = fltOCity; }
  else { wxLoadLoc(); *la = wxLat; *lo = wxLon; *city = wxCity; }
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
    double clat = atof(fltQLat), clon = atof(fltQLon);
    for (int attempt = 0; attempt < 2 && n < 0; attempt++) {
      WiFiClientSecure client; client.setInsecure(); client.setTimeout(10000);
      HTTPClient http; http.setTimeout(10000); http.setConnectTimeout(10000);
      char url[144];
      if (attempt == 0) snprintf(url, sizeof(url), "https://api.airplanes.live/v2/point/%s/%s/%d", fltQLat, fltQLon, rad);
      else              snprintf(url, sizeof(url), "https://opendata.adsb.fi/api/v2/lat/%s/lon/%s/dist/%d", fltQLat, fltQLon, rad);
      if (http.begin(client, url)) {
        int code = http.GET();
        if (code == HTTP_CODE_OK) {
          String body = rpHttpBody(http, 200 * 1024);
          n = fltParse(body.c_str(), clat, clon, fltTmp, FLT_MAX_AC);
          if (n < 0) fltErrCode = 3; else fltTmpSrc = (uint8_t)attempt;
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
  { const char *la, *lo, *ci; fltCoords(&la, &lo, &ci); strlcpy(fltQLat, la, sizeof(fltQLat)); strlcpy(fltQLon, lo, sizeof(fltQLon)); }
  fltTaskGen = fltGen;
  fltErrCode = 0; fltDone = false; fltBusy = true;
  BaseType_t res = createTaskPsramStack(fltTaskFunc, "fltTask", 12288, NULL, &fltTaskStack, &fltTaskTCB, &fltTaskHandle, 1);
  if (res != pdPASS) { fltBusy = false; fltTaskHandle = NULL; fltErrCode = 5; }
  needRedraw = true;
}

// ganti kota / radius: buang data lama, ambil ulang
static void fltRefetch() {
  fltGen++;
  fltN = 0; fltSel = -1; fltSelHx[0] = 0; fltScroll = 0; fltLastOk = 0; fltErrCode = 0;
  if (fltBusy || fltTaskHandle != NULL) fltAgain = true;      // unduhan lama masih jalan: fltPoll() mengambil ulang begitu selesai
  else { fltLastTry = 0; fltStart(); }
  needRedraw = true;
}

// ---------------------------------------------------------------------
// FLIGHT_CITY_V1: pencarian kota (Open-Meteo Geocoding; task terpisah)
// ---------------------------------------------------------------------
static void fltCityTaskFunc(void* parameter) {
  (void)parameter;
  bool ok = false;
  fltCErr[0] = 0;
  if (WiFi.status() == WL_CONNECTED) {
    nasaWaitForHeap();
    WiFiClientSecure client; client.setInsecure(); client.setTimeout(12000);
    HTTPClient http; http.setTimeout(12000); http.setConnectTimeout(12000);
    char enc[160]; fltUrlEnc(fltQBuf, enc, sizeof(enc));
    char url[256]; snprintf(url, sizeof(url), "https://geocoding-api.open-meteo.com/v1/search?count=5&language=id&format=json&name=%s", enc);
    if (http.begin(client, url)) {
      int code = http.GET();
      if (code == HTTP_CODE_OK) {
        String body = rpHttpBody(http, 48 * 1024);
        int n = fltParseCities(body.c_str(), fltCities, FLT_MAX_CITY);
        if (n >= 0) { fltCN = n; ok = true; } else strlcpy(fltCErr, "Data tidak dikenali", sizeof(fltCErr));
      } else snprintf(fltCErr, sizeof(fltCErr), "HTTP %d", code);
      http.end();
    } else strlcpy(fltCErr, "Gagal konek", sizeof(fltCErr));
  } else strlcpy(fltCErr, "WiFi belum terhubung", sizeof(fltCErr));
  if (!ok && !fltCErr[0]) strlcpy(fltCErr, "Gagal memuat", sizeof(fltCErr));
  fltCSearched = true;
  fltCBusy = false;
  fltDone = true;                                              // fltPoll() menyalakan needRedraw
  fltCTaskHandle = NULL;
  vTaskDelete(NULL);
}

static void fltCitySearch() {
  if (fltCBusy || fltCTaskHandle != NULL) return;
  if (!wifiConnected) { showToast(RPTR("WiFi belum terhubung")); vibWarn(); return; }
  String q = fltQuery; q.trim();
  if (q.length() < 3) { showToast(RPTR("Ketik minimal 3 huruf")); vibWarn(); return; }
  if (!nasaHeapReadyForTask()) { showToast(RPTR("Memori belum cukup")); vibWarn(); return; }
  strlcpy(fltQBuf, q.c_str(), sizeof(fltQBuf));
  fltCN = 0; fltCSearched = false; fltCErr[0] = 0; fltCBusy = true;
  BaseType_t res = createTaskPsramStack(fltCityTaskFunc, "fltCity", 12288, NULL, &fltCTaskStack, &fltCTaskTCB, &fltCTaskHandle, 1);
  if (res != pdPASS) { fltCBusy = false; fltCTaskHandle = NULL; fltCSearched = true; strlcpy(fltCErr, "Memori belum cukup", sizeof(fltCErr)); }
  needRedraw = true;
}

static void fltCloseKb() { if (kbVisible && kbTarget == &fltQuery) { kbVisible = false; kbTarget = nullptr; } }

static void fltOpenPicker() {
  fltMode = 1; fltCN = 0; fltCSearched = false; fltCErr[0] = 0; fltQuery = "";
  kbTarget = &fltQuery; kbVisible = true; kbMode = KB_LOWER;
  needRedraw = true;
}
static void fltClosePicker() { fltCloseKb(); fltMode = 0; needRedraw = true; }

static void fltPickCity(int i) {
  if (i < 0 || i >= fltCN) return;
  strlcpy(fltOCity, fltCities[i].name, sizeof(fltOCity));
  strlcpy(fltOLat, fltCities[i].lat, sizeof(fltOLat));
  strlcpy(fltOLon, fltCities[i].lon, sizeof(fltOLon));
  fltOwn = true; fltSaveRad();
  fltClosePicker();
  showToast(fltOCity);
  fltRefetch();
}
static void fltUseWeatherCity() {
  fltOwn = false; fltSaveRad();
  fltClosePicker();
  wxLoadLoc();
  showToast(wxCity[0] ? wxCity : RPTR("Ikut kota Cuaca"));
  fltRefetch();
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
    if (fltTaskGen == fltGen) {                                // hasil kota/radius lama dibuang
      int n = fltTmpN; if (n > FLT_MAX_AC) n = FLT_MAX_AC;
      if (n > 0) memcpy(fltAc, fltTmp, sizeof(FltAc) * (size_t)n);
      fltN = n; fltLastOk = millis(); fltSrc = fltTmpSrc;
      fltReselect();
    }
    needRedraw = true;
  }
  if (fltDone) { fltDone = false; needRedraw = true; }
  if (curScreen() != SCR_FLIGHT || locked || gameModeActive || fltMode != 0) return;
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
  s.fillTriangle(x0, y0, x1, y1, x2, y2, col);
}

static uint16_t fltColor(int i) {
  if (fltEmergency(fltAc[i])) return T().danger;
  if (fltAc[i].gnd) return T().subtext;
  return fltAltRgb(fltAltBand(fltAc[i]));                      // oranye rendah / hijau menengah / biru tinggi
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
  for (int k = 1; k <= 3; k++) s.drawCircle(cx, cy, R * k / 3, rc);
  s.drawFastHLine(cx - R, cy, 2 * R + 1, rc);
  s.drawFastVLine(cx, cy - R, 2 * R + 1, rc);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  s.setTextColor(T().subtext);
  s.setCursor(cx + 3, fltRy + 5); s.print("N");
  char rb[10]; snprintf(rb, sizeof(rb), "%d nm", rad);
  s.setCursor(fltRx + 7, fltRy + fltRd - 14); s.print(rb);
  s.setCursor(fltRx + fltRd - 12, cy - 10); s.print("E");
  s.setCursor(cx + 3, fltRy + fltRd - 14);  s.print("S");
  s.setCursor(fltRx + 6, cy - 10);          s.print("W");
  s.setTextColor(blend565(T().surface, T().subtext, 200));    // legenda warna ketinggian
  { int lgx = fltRx + fltRd - 10; for (int k = 2; k >= 0; k--) { s.fillCircle(lgx, fltRy + fltRd - 9, 2, fltAltRgb(k)); lgx -= 8; } }
  const float sc = (float)R / (float)rad;
  for (int pass = 0; pass < 2; pass++) {                       // pass 1 = yang terpilih (di atas)
    for (int i = 0; i < fltN; i++) {
      bool isSel = (i == fltSel);
      if (isSel != (pass == 1)) continue;
      if (fltAc[i].dnm > rad * 1.08f) continue;
      int px, py; fltPlanePos(i, cx, cy, sc, &px, &py);
      uint16_t col = isSel ? T().text : fltColor(i);
      if (fltAc[i].trk >= 0 && !fltAc[i].gnd) fltGlyph(s, px, py, fltAc[i].trk, col, isSel ? 5 : 4);
      else s.fillCircle(px, py, isSel ? 3 : 2, col);
      if (isSel) {
        s.drawCircle(px, py, 9, T().accent);
        char lb[10]; strlcpy(lb, fltAc[i].cs, sizeof(lb));
        int lw = (int)s.textWidth(lb), lx = px + 12;
        if (lx + lw > fltRx + fltRd - 4) lx = px - 12 - lw;
        int ly = py - 4; if (ly < fltRy + 3) ly = fltRy + 3;
        s.setTextColor(T().text); s.setCursor(lx, ly); s.print(lb);
      }
    }
  }
  s.fillCircle(cx, cy, 2, T().good);                           // titik pusat (kota)
  if (fltN > 0) {                                              // status kecil di sudut radar
    if (fltBusy) { s.setTextColor(T().accent); s.setCursor(fltRx + 8, fltRy + 5); s.print("..."); }
    else if (fltErrCode != 0) { s.setTextColor(T().danger); s.setCursor(fltRx + 8, fltRy + 5); s.print("!"); }
  }
  s.clearClipRect();
}

static void fltErrText(char* o, size_t cap) {
  switch (fltErrCode) {
    case 1: snprintf(o, cap, "%s", RPTR("WiFi belum terhubung")); break;
    case 2: snprintf(o, cap, "HTTP %d", (int)fltHttp); break;
    case 3: snprintf(o, cap, "%s", RPTR("Data tidak dikenali")); break;
    case 4: snprintf(o, cap, "%s", RPTR("Gagal konek")); break;
    case 5: snprintf(o, cap, "%s", RPTR("Memori belum cukup")); break;
    default: snprintf(o, cap, "%s", RPTR("Gagal memuat")); break;
  }
}

static void fltDrawList(LGFX_Sprite& s) {
  drawGlassPanel(s, fltLx, fltLy, fltLw, fltLh, 14, T().surface, 190);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (fltN == 0) {
    char eb[28]; const char* m; const char* hint = nullptr; uint16_t col = T().subtext;
    if (!wifiConnected) m = RPTR("WiFi belum terhubung");
    else if (fltBusy || (fltLastOk == 0 && fltErrCode == 0)) m = RPTR("Memuat pesawat...");
    else if (fltErrCode != 0) { fltErrText(eb, sizeof(eb)); m = eb; hint = RPTR("Ketuk untuk coba lagi"); col = T().danger; }
    else { m = RPTR("Tidak ada pesawat"); hint = RPTR("Coba radius lebih besar"); }
    int my = fltLy + fltLh / 2 - (hint ? 10 : 4);
    s.setTextColor(col);
    s.setCursor(fltLx + (fltLw - (int)s.textWidth(m)) / 2, my); s.print(m);
    if (hint) {
      s.setTextColor(T().subtext);
      s.setCursor(fltLx + (fltLw - (int)s.textWidth(hint)) / 2, my + 14); s.print(hint);
    }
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
    s.fillCircle(fltLx + 12, top + 7, 3, fltColor(i));                   // titik warna = ketinggian
    s.setTextColor(c1);        s.setCursor(fltLx + 19, top + 3); s.print(a.cs);
    s.setTextColor(T().subtext); s.setCursor(fltLx + 70, top + 3); s.print(a.ty[0] ? a.ty : "-");
    s.setTextColor(T().accent); s.setCursor(fltLx + fltLw - 12 - (int)s.textWidth(dist), top + 3); s.print(dist);
    char at[12]; fltAltText(a, at, sizeof(at));
    char l2[40], gsb[10], hdb[8];
    if (a.gs >= 0) snprintf(gsb, sizeof(gsb), "%d kt", (int)a.gs); else strlcpy(gsb, "-", sizeof(gsb));
    if (a.trk >= 0) snprintf(hdb, sizeof(hdb), "%03d", (int)a.trk); else strlcpy(hdb, "-", sizeof(hdb));
    const char* vt = (a.vr >= 300) ? " ^" : (a.vr <= -300) ? " v" : "";
    snprintf(l2, sizeof(l2), "%s   %s   %s%s", at, gsb, hdb, vt);
    s.setTextColor(T().subtext); s.setCursor(fltLx + 19, top + 14); s.print(l2);
    if (sel) {
      char l3[56];
      snprintf(l3, sizeof(l3), "%s  Sqk %s%u  %d fpm  %.1f km",
               a.rg[0] ? a.rg : "-", a.sq ? "" : "-", a.sq ? (unsigned)a.sq : 0u, (int)a.vr, (double)(a.dnm * 1.852f));
      s.setTextColor(T().text); s.setCursor(fltLx + 19, top + 26); s.print(l3);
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
  const char *la, *lo, *city; fltCoords(&la, &lo, &city);
  s.fillCircle(18, 34, 4, T().accent);                         // ikon pin: ketuk nama kota = ganti kota
  s.fillTriangle(14, 36, 22, 36, 18, 44, T().accent);
  s.fillCircle(18, 34, 1, T().bg);
  char title[32]; strlcpy(title, city[0] ? city : RPTR("Pesawat"), sizeof(title));
  ccFitLabel(s, title, sizeof(title), fltBtnX1() - 4 - 30 - 10);
  iosTitle(s, 30, 26, title);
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
  char ft[64]; uint16_t col = T().subtext;
  const char* src = (fltSrc == 1) ? "adsb.fi" : "airplanes.live";
  if (fltN > 0 && !fltBusy && fltErrCode != 0) {               // data lama masih tampil, tapi pembaruan gagal
    char eb[28]; fltErrText(eb, sizeof(eb));
    snprintf(ft, sizeof(ft), "%s | %s", RPTR("Gagal memperbarui"), eb); col = T().danger;
  } else if (fltLastOk) snprintf(ft, sizeof(ft), "%s | %d %s | %ds %s", src, fltN, RPTR("pesawat"), (int)((millis() - fltLastOk) / 1000UL), RPTR("lalu"));
  else snprintf(ft, sizeof(ft), "%s", src);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  s.setTextColor(col);
  s.setCursor((SCR_W - (int)s.textWidth(ft)) / 2, SCR_H - 12); s.print(ft);
}

// ---------------------------------------------------------------------
// FLIGHT_CITY_V1: layar pilih kota
// ---------------------------------------------------------------------
#define FLT_GO_W 52
static bool fltHitGo(int x, int y)  { return y >= 24 && y < 54 && x >= SCR_W - 10 - FLT_GO_W - 2 && x < SCR_W - 4; }
static bool fltHitBox(int x, int y) { return y >= 24 && y < 54 && x >= 8 && x < SCR_W - 10 - FLT_GO_W - 4; }
static int  fltCRows() {                                       // baris yang muat: 1 (ikut Cuaca) + hasil
  int fit = (SCR_H - 18 - 62) / FLT_CROW_H; if (fit < 1) fit = 1;
  int n = 1 + (int)fltCN; return n < fit ? n : fit;
}
static int fltCRowAt(int x, int y) {
  if (x < 8 || x >= SCR_W - 8 || y < 62) return -1;
  int i = (y - 62) / FLT_CROW_H;
  return (i >= 0 && i < fltCRows()) ? i : -1;
}

static void fltDrawPicker(LGFX_Sprite& s) {
  bool kbOn = kbVisible && kbTarget == &fltQuery;
  drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  int bx = 10, bw = SCR_W - 10 - FLT_GO_W - 4 - bx;
  nyxAaRR(s, bx, 29, bw, 20, 10, blend565(T().bg, T().text, 28));
  char q[44]; strlcpy(q, fltQuery.c_str(), sizeof(q));
  ccFitLabel(s, q, sizeof(q), bw - 20);
  s.setTextColor(q[0] ? T().text : T().subtext);
  s.setCursor(bx + 10, 35); s.print(q[0] ? q : RPTR("Cari kota"));
  if (kbOn && q[0]) { int cx = bx + 11 + (int)s.textWidth(q); if (cx < bx + bw - 8) s.fillRect(cx, 33, 1, 12, T().accent); }
  nyxAaRR(s, SCR_W - 10 - FLT_GO_W, 29, FLT_GO_W, 20, 10, T().accent);
  s.setTextColor(T().bg);
  const char* g = RPTR("Cari");
  s.setCursor(SCR_W - 10 - FLT_GO_W + (FLT_GO_W - (int)s.textWidth(g)) / 2, 35); s.print(g);

  const int rh = FLT_CROW_H, nrow = fltCRows();
  for (int i = 0; i < nrow; i++) {
    int ry = 62 + i * rh;
    drawGlassPanel(s, 8, ry, SCR_W - 16, rh - 4, 12, T().surface, 190);
    char a[32], b[52]; bool cur;
    if (i == 0) {
      wxLoadLoc();
      strlcpy(a, RPTR("Ikut kota Cuaca"), sizeof(a));
      strlcpy(b, wxCity[0] ? wxCity : RPTR("Kota bawaan"), sizeof(b));
      cur = !fltOwn;
    } else {
      strlcpy(a, fltCities[i - 1].name, sizeof(a)); strlcpy(b, fltCities[i - 1].reg, sizeof(b));
      cur = fltOwn && strcmp(fltOCity, fltCities[i - 1].name) == 0 && strcmp(fltOLat, fltCities[i - 1].lat) == 0;
    }
    ccFitLabel(s, a, sizeof(a), SCR_W - 56); ccFitLabel(s, b, sizeof(b), SCR_W - 56);
    s.setTextColor(T().text);    s.setCursor(18, ry + 5);  s.print(a);
    s.setTextColor(T().subtext); s.setCursor(18, ry + 18); s.print(b);
    if (cur) { s.fillCircle(SCR_W - 26, ry + (rh - 4) / 2, 4, T().accent); }   // penanda pilihan aktif
  }
  int sy = 62 + nrow * rh + 6;                                  // status pencarian di bawah daftar
  if (fltCBusy) { s.setTextColor(T().accent); s.setCursor(16, sy); s.print(RPTR("Mencari...")); }
  else if (fltCSearched && fltCN == 0) {
    s.setTextColor(fltCErr[0] ? T().danger : T().subtext); s.setCursor(16, sy);
    s.print(fltCErr[0] ? fltCErr : RPTR("Tidak ada hasil"));
  }
  if (kbOn) drawKb(s);
}

// ---------------------------------------------------------------------
// Antarmuka app (dipanggil dari tabel apps[])
// ---------------------------------------------------------------------
void fltEnter() {
  wxLoadLoc();
  fltLoadRad();
  fltMode = 0; fltCN = 0; fltCSearched = false; fltCErr[0] = 0;
  fltN = 0; fltSel = -1; fltSelHx[0] = 0; fltScroll = 0; fltDrag = false;
  fltLastTry = 0; fltLastOk = 0; fltErrCode = 0; fltAgain = false; fltGen++;
  needRedraw = true;
}

void fltExit() {
  fltDrag = false;
  fltCloseKb();
  fltMode = 0;
}

void drawFlt(LGFX_Sprite& s) {
  if (wallpaperReady) wallpaperImg.pushSprite(&s, 0, 0); else iosBackdrop(s);
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  if (fltMode == 1) fltDrawPicker(s);
  else {
    fltLayout();
    fltDrawHeader(s);
    fltDrawRadar(s);
    fltDrawList(s);
    fltDrawFooter(s);
  }
  drawBack(s); drawToast(s);
}

void fltTouch(int x, int y, bool held, bool isNew) {
  if (!isNew) {                                  // jari ditahan = gulir daftar
    if (held && fltDrag && fltMode == 0) {
      fltScroll += (float)(fltLastY - y); fltLastY = y;
      fltClampScroll(); needRedraw = true;
    }
    return;
  }
  fltDrag = false;
  bool kbOn = kbVisible && kbTarget == &fltQuery;
  if (kbOn && y >= kbY() - 2) { kbTouch(x, y); needRedraw = true; return; }
  if (isBack(x, y)) { if (fltMode == 1) fltClosePicker(); else navBack(); return; }
  if (fltMode == 1) {                            // pilih kota
    if (fltHitGo(x, y)) { fltCloseKb(); vibTap(); fltCitySearch(); needRedraw = true; return; }
    if (fltHitBox(x, y)) { kbTarget = &fltQuery; kbVisible = true; kbMode = KB_LOWER; needRedraw = true; return; }
    int r = fltCRowAt(x, y);
    if (r == 0) { vibTap(); fltUseWeatherCity(); return; }
    if (r > 0)  { vibTap(); fltPickCity(r - 1); return; }
    if (kbOn) { fltCloseKb(); needRedraw = true; }
    return;
  }
  fltLayout();
  if (y >= 22 && y < 56) {                       // header: tombol
    if (x >= fltBtnX2()) { vibTap(); fltLastTry = 0; fltStart(); }
    else if (x >= fltBtnX1()) {
      vibTap();
      fltRadIdx = (uint8_t)((fltRadIdx + 1) % 3); fltSaveRad();
      fltRefetch();
    }
    else if (x < fltBtnX1() - 4) { vibTap(); fltOpenPicker(); }   // ketuk nama kota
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
    if (fltN == 0) {                             // kosong/error: ketuk = coba lagi
      if (!fltBusy && fltTaskHandle == NULL) { vibTap(); fltLastTry = 0; fltStart(); }
      return;
    }
    int rel = y - (fltLy + 4) + (int)fltScroll;
    for (int i = 0; i < fltN; i++) {
      if (rel >= fltRowTop(i) && rel < fltRowTop(i) + fltRowHeight(i)) { vibTap(); fltSelect(i); break; }
    }
    fltDrag = true; fltLastY = y;
    fltClampScroll(); needRedraw = true;
  }
}

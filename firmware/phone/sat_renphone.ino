// =====================================================================
// sat_renphone.ino -- app SATELIT / satellite tracker (SCR_SAT)   // SAT_APP_V1
// =====================================================================
// * Data orbit (TLE) dari CelesTrak (https://celestrak.org/NORAD/elements/gp.php?GROUP=...&FORMAT=tle, tanpa API key),
//   disimpan di NVS "sat" supaya posisi tetap bisa dihitung tanpa internet. Jangan diunduh lebih sering dari 2 jam
//   (aturan CelesTrak) -- tombol Muat menolak kalau data < 2 jam. Otomatis diperbarui kalau TLE tertua > 3 hari.
// * Posisi dihitung DI PERANGKAT dengan SGP4 (sat_core.h, teruji di PC: tests/sat/run.sh) memakai jam NTP.
//   Hanya orbit rendah (periode < 225 menit); satelit orbit tinggi (GPS/GEO) otomatis disaring.
// * Lokasi pengamat = kota app Cuaca (NVS "wx"). Tiga kelompok: Stasiun, Cuaca, Sains (ketuk pill kelompok).
// * Daftar -> ketuk satelit -> detail: radar langit (azimut/elevasi) atau peta dunia + jejak orbit, serta 6 lintasan
//   berikutnya di atas kota (dihitung di task terpisah). Ketukan diproses saat jari DILEPAS (geser = gulir daftar).
// Dipasang ke phone.ino lewat tools/patches/apply_sat_app.py (enum SCR_SAT, apps[], ikon 's', event lepas jari).
// ATURAN PROYEK: fungsi publik hanya bertipe primitif / LGFX_Sprite& (bug prototype arduino-cli).
// =====================================================================
#include <time.h>
#include <sys/time.h>
#include "sat_core.h"

#define SAT_PARSE_MAX   48
#define SAT_ROW_H       34
#define SAT_TICK_MS     1000UL
#define SAT_MIN_FETCH_S 7200UL            // aturan CelesTrak: jangan unduh data yang sama < 2 jam
#define SAT_STALE_DAYS  3.0
#define SAT_PILL_G      58                // lebar pill kelompok
#define SAT_PILL_B      46                // lebar tombol Muat
#define SAT_PILL_V      58                // lebar pill tampilan (Langit/Peta)

static const char* const SAT_GRP[3]      = { "stations", "weather", "science" };
static const char* const SAT_GRP_NAME[3] = { "Stasiun", "Cuaca", "Sains" };

static SatTle satTle[SAT_MAX]       EXT_RAM_BSS_ATTR;      // daftar yang dipakai (hanya diubah di loop utama)
static SatRec satRec[SAT_MAX]       EXT_RAM_BSS_ATTR;
static SatTle satTmp[SAT_PARSE_MAX] EXT_RAM_BSS_ATTR;      // hasil unduhan (diisi task, disalin di satPoll)
static SatNow satLive[SAT_MAX] EXT_RAM_BSS_ATTR;   // PSRAM_MOVE_V1
static bool   satLiveOk[SAT_MAX] EXT_RAM_BSS_ATTR;
static int    satN = 0;
static uint8_t satGrp = 0;
static volatile int satTmpN = 0;
static uint32_t satTs = 0;                                  // waktu unduh terakhir (detik UNIX; 0 = tidak tahu)

static int   satSel = -1;                                   // >= 0: layar detail
static uint8_t satView = 0;                                 // 0 = radar langit, 1 = peta
static float satScroll = 0;
static bool  satDown = false, satMoved = false;
static int   satPx = 0, satPy = 0, satLy = 0;

static SatPass satPass[SAT_MAX_PASS] EXT_RAM_BSS_ATTR;
static SatPass satPassTmp[SAT_MAX_PASS] EXT_RAM_BSS_ATTR;
static int   satPassN = 0, satPassFor = -1;
static double satPassAt = 0;
static volatile int satPassTmpN = 0, satPassIdx = -1;
static volatile bool satPassReady = false;

static volatile uint8_t satJob = 0;                         // 1 = unduh TLE, 2 = hitung lintasan
static volatile bool satBusy = false, satReady = false, satDone = false;
static volatile uint8_t satErr = 0;                         // 0 ok, 1 WiFi, 2 HTTP, 3 data, 4 konek, 5 memori, 6 jam
static volatile int satHttp = 0;
static unsigned long satTick = 0, satLastTry = 0;
static double satObsLat = 0, satObsLon = 0, satJobT0 = 0;
EXT_RAM_BSS_ATTR static char  satCity[32] = "";
static TaskHandle_t satTaskHandle = NULL;
static StackType_t* satTaskStack = nullptr;
static StaticTask_t* satTaskTCB = nullptr;

// ---------------------------------------------------------------------
// Waktu, lokasi, penyimpanan
// ---------------------------------------------------------------------
static double satNowT() { struct timeval tv; gettimeofday(&tv, NULL); return (double)tv.tv_sec + (double)tv.tv_usec * 1e-6; }
static bool   satTimeOk() { return ntpSynced && time(nullptr) > 1700000000; }

static void satLoc() {
  wxLoadLoc();
  satObsLat = atof(wxLat); satObsLon = atof(wxLon);
  strlcpy(satCity, wxCity, sizeof(satCity));
}

static void satRebuild() {                                  // siapkan SGP4; buang yang tidak didukung
  int k = 0;
  for (int i = 0; i < satN; i++) {
    SatRec r;
    if (satInit(satTle[i].l1, satTle[i].l2, &r)) { if (k != i) satTle[k] = satTle[i]; satRec[k] = r; k++; }
  }
  satN = k;
}

static void satSave() {
  Preferences p;
  if (!p.begin("sat", false)) return;
  p.putUChar("grp", satGrp); p.putUInt("ts", satTs); p.putUChar("n", (uint8_t)satN);
  if (satN > 0) p.putBytes("tle", satTle, (size_t)satN * sizeof(SatTle)); else p.remove("tle");
  p.end();
}

static void satLoad() {
  Preferences p;
  satN = 0;
  if (!p.begin("sat", true)) return;
  uint8_t g = p.getUChar("grp", 0); satGrp = g < 3 ? g : 0;
  satTs = p.getUInt("ts", 0);
  int n = p.getUChar("n", 0);
  size_t len = p.getBytesLength("tle");
  if (n > 0 && n <= SAT_MAX && len == (size_t)n * sizeof(SatTle)) { p.getBytes("tle", satTle, len); satN = n; }
  p.end();
  satRebuild();
}

static void satErrText(char* o, size_t cap) {
  switch (satErr) {
    case 1: snprintf(o, cap, "%s", RPTR("WiFi belum terhubung")); break;
    case 2: snprintf(o, cap, "HTTP %d", (int)satHttp); break;
    case 3: snprintf(o, cap, "%s", RPTR("Data tidak dikenali")); break;
    case 4: snprintf(o, cap, "%s", RPTR("Gagal konek")); break;
    case 5: snprintf(o, cap, "%s", RPTR("Memori belum cukup")); break;
    case 6: snprintf(o, cap, "%s", RPTR("Menunggu jam (NTP)")); break;
    default: snprintf(o, cap, "%s", RPTR("Gagal memuat")); break;
  }
}

// ---------------------------------------------------------------------
// Task (unduh TLE / hitung lintasan)
// ---------------------------------------------------------------------
static void satTaskFunc(void* parameter) {
  (void)parameter;
  if (satJob == 1) {
    int n = -1;
    if (WiFi.status() == WL_CONNECTED) {
      nasaWaitForHeap();
      WiFiClientSecure client; client.setInsecure(); client.setTimeout(15000);
      HTTPClient http; http.setTimeout(15000); http.setConnectTimeout(12000);
      http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
      char url[128];
      snprintf(url, sizeof(url), "https://celestrak.org/NORAD/elements/gp.php?GROUP=%s&FORMAT=tle", SAT_GRP[satGrp]);
      if (http.begin(client, url)) {
        int code = http.GET();
        if (code == HTTP_CODE_OK) {
          String body = rpHttpBody(http, 48 * 1024);
          if (body.length() == 0) satErr = 5;
          else {
            int m = satParseTleSet(body.c_str(), satTmp, SAT_PARSE_MAX), k = 0;
            for (int i = 0; i < m && k < SAT_MAX; i++) {            // buang orbit tinggi / TLE tak valid
              SatRec r;
              if (satInit(satTmp[i].l1, satTmp[i].l2, &r)) { if (k != i) satTmp[k] = satTmp[i]; k++; }
            }
            if (k > 0) n = k; else satErr = 3;
          }
        } else { satErr = 2; satHttp = code; }
        http.end();
      } else satErr = 4;
    } else satErr = 1;
    if (n > 0) { satTmpN = n; satErr = 0; satReady = true; }
    else if (satErr == 0) satErr = 3;
  } else if (satJob == 2) {
    int idx = satPassIdx;
    int np = 0;
    if (idx >= 0 && idx < satN) np = satPredict(satRec[idx], satObsLat, satObsLon, 0.0, satJobT0, 24.0, 10.0, satPassTmp, SAT_MAX_PASS);
    satPassTmpN = np;
    satPassReady = true;
  }
  satBusy = false;
  satDone = true;
  satTaskHandle = NULL;
  vTaskDelete(NULL);
}

static bool satStartTask(uint8_t job) {
  if (satBusy || satTaskHandle != NULL) return false;
  if (!nasaHeapReadyForTask()) { satErr = 5; needRedraw = true; return false; }
  satJob = job; satDone = false; satBusy = true;
  BaseType_t res = createTaskPsramStack(satTaskFunc, "satTask", 14336, NULL, &satTaskStack, &satTaskTCB, &satTaskHandle, 1);
  if (res != pdPASS) { satBusy = false; satTaskHandle = NULL; satErr = 5; return false; }
  needRedraw = true;
  return true;
}

static void satStartFetch() {
  if (!wifiConnected) { satErr = 1; needRedraw = true; return; }
  satLastTry = millis(); if (satLastTry == 0) satLastTry = 1;
  satErr = 0;
  satStartTask(1);
}

static void satUpdateLive() {
  if (!satTimeOk()) return;
  double t = satNowT();
  satLoc();
  int a = 0, b = satN;
  if (satSel >= 0 && satSel < satN) { a = satSel; b = satSel + 1; }
  for (int i = a; i < b; i++) satLiveOk[i] = satState(satRec[i], t, satObsLat, satObsLon, 0.0, &satLive[i]);
}

static double satMaxAgeDays() {
  double t = satNowT(), mx = 0;
  for (int i = 0; i < satN; i++) { double a = satTleAgeDays(satRec[i], t); if (a > mx) mx = a; }
  return mx;
}

// ---------------------------------------------------------------------
// Polling (dipanggil featuresLoopPoll)
// ---------------------------------------------------------------------
void satPoll() {
  if (satDone) { satDone = false; needRedraw = true; }
  if (satReady) {                                           // unduhan selesai: pakai hasilnya
    satReady = false;
    int n = satTmpN; if (n > SAT_MAX) n = SAT_MAX;
    memcpy(satTle, satTmp, sizeof(SatTle) * (size_t)n);
    satN = n; satRebuild();
    satTs = satTimeOk() ? (uint32_t)time(nullptr) : 0;
    satSave();
    satSel = -1; satScroll = 0; satPassFor = -1; satPassN = 0; satTick = 0;
    needRedraw = true;
  }
  if (satPassReady) {
    satPassReady = false;
    if (satPassIdx == satSel) {
      satPassN = satPassTmpN; if (satPassN > SAT_MAX_PASS) satPassN = SAT_MAX_PASS;
      if (satPassN > 0) memcpy(satPass, satPassTmp, sizeof(SatPass) * (size_t)satPassN);
      satPassFor = satPassIdx; satPassAt = satJobT0;
    }
    needRedraw = true;
  }
  if (curScreen() != SCR_SAT || locked || gameModeActive) return;
  unsigned long now = millis();

  if (!satBusy && satTaskHandle == NULL && wifiConnected && satTimeOk() && (satLastTry == 0 || now - satLastTry > 120000UL)) {
    bool fresh = satN > 0 && satTs != 0 && (uint32_t)time(nullptr) - satTs < SAT_MIN_FETCH_S;
    if (!fresh && (satN == 0 || satMaxAgeDays() > SAT_STALE_DAYS)) satStartFetch();     // otomatis: belum ada data / TLE sudah basi
  }
  if (satSel >= 0 && satSel < satN && !satBusy && satTaskHandle == NULL && satTimeOk()) {   // lintasan satelit terpilih
    double tn = satNowT();
    bool need = satPassFor != satSel || (satPassN > 0 && (double)satPass[0].los < tn) || tn - satPassAt > 3600.0;
    if (need) {
      satLoc();
      satPassIdx = satSel; satJobT0 = tn;
      if (!satStartTask(2)) { satPassFor = satSel; satPassAt = tn; }   // gagal start: jangan diulang tiap detik
    }
  }
  if (now - satTick >= SAT_TICK_MS) { satTick = now; satUpdateLive(); needRedraw = true; }
}

// ---------------------------------------------------------------------
// Tampilan
// ---------------------------------------------------------------------
static int satBtnX2() { return SCR_W - 10 - SAT_PILL_B; }               // Muat
static int satBtnX1() { return satBtnX2() - 6 - SAT_PILL_G; }           // kelompok
static int satViewX()  { return SCR_W - 10 - SAT_PILL_V; }              // Langit / Peta
static int satListTop() { return 62; }
static int satListBot() { return SCR_H - 18; }

static float satMaxScroll() {
  float m = (float)(satN * SAT_ROW_H - (satListBot() - satListTop()));
  return m > 0 ? m : 0;
}
static void satClampScroll() { float m = satMaxScroll(); if (satScroll < 0) satScroll = 0; if (satScroll > m) satScroll = m; }

static void satPill(LGFX_Sprite& s, int x, int w, const char* t, uint16_t bg, uint16_t fg) {
  nyxAaRR(s, x, 29, w, 20, 10, bg);
  s.setTextColor(fg);
  s.setCursor(x + (w - (int)s.textWidth(t)) / 2, 35); s.print(t);
}

static void satDrawHeader(LGFX_Sprite& s, const char* title, bool detail) {
  drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  char tb[32]; strlcpy(tb, title, sizeof(tb));
  int right = detail ? satViewX() : satBtnX1();
  ccFitLabel(s, tb, sizeof(tb), right - 14 - 10);
  iosTitle(s, 10, 26, tb);
  if (detail) {
    satPill(s, satViewX(), SAT_PILL_V, satView ? RPTR("Langit") : RPTR("Peta"), blend565(T().bg, T().text, 28), T().text);
  } else {
    satPill(s, satBtnX1(), SAT_PILL_G, RPTR(SAT_GRP_NAME[satGrp]), blend565(T().bg, T().text, 28), T().text);
    satPill(s, satBtnX2(), SAT_PILL_B, satBusy ? "..." : RPTR("Muat"), T().accent, T().bg);
  }
}

static void satDrawFooter(LGFX_Sprite& s) {
  char ft[72]; uint16_t col = T().subtext;
  if (satErr != 0 && !satBusy) { char eb[28]; satErrText(eb, sizeof(eb)); snprintf(ft, sizeof(ft), "%s", eb); col = T().danger; }
  else if (satN > 0 && satTimeOk()) {
    int i = (satSel >= 0 && satSel < satN) ? satSel : 0;
    snprintf(ft, sizeof(ft), "CelesTrak | %d sat | TLE %.1f %s%s%s", satN, satTleAgeDays(satRec[i], satNowT()), RPTR("hari"),
             satCity[0] ? " | " : "", satCity);
  } else snprintf(ft, sizeof(ft), "CelesTrak");
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  ccFitLabel(s, ft, sizeof(ft), SCR_W - 12);
  s.setTextColor(col);
  s.setCursor((SCR_W - (int)s.textWidth(ft)) / 2, SCR_H - 12); s.print(ft);
}

static void satDrawList(LGFX_Sprite& s) {
  const int top = satListTop(), bot = satListBot();
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (satN == 0) {
    char eb[28]; const char* m; const char* hint = nullptr; uint16_t col = T().subtext;
    if (!wifiConnected) m = RPTR("WiFi belum terhubung");
    else if (!satTimeOk()) m = RPTR("Menunggu jam (NTP)");
    else if (satBusy) m = RPTR("Memuat satelit...");
    else if (satErr != 0) { satErrText(eb, sizeof(eb)); m = eb; hint = RPTR("Ketuk Muat untuk coba lagi"); col = T().danger; }
    else m = RPTR("Memuat satelit...");
    int my = (top + bot) / 2 - (hint ? 10 : 4);
    if (satBusy) blLoad(s, SCR_W / 2, my - 16, m, col);
    else { s.setTextColor(col); s.setCursor((SCR_W - (int)s.textWidth(m)) / 2, my); s.print(m); }
    if (hint) { s.setTextColor(T().subtext); s.setCursor((SCR_W - (int)s.textWidth(hint)) / 2, my + 14); s.print(hint); }
    return;
  }
  satClampScroll();
  s.setClipRect(0, top, SCR_W, bot - top);
  for (int i = 0; i < satN; i++) {
    int ry = top + i * SAT_ROW_H - (int)satScroll;
    if (ry + SAT_ROW_H < top || ry > bot) continue;
    drawGlassPanel(s, 8, ry, SCR_W - 16, SAT_ROW_H - 4, 12, T().surface, 190);
    bool ok = satLiveOk[i];
    bool up = ok && satLive[i].el > 0.0;
    char nm[28]; strlcpy(nm, satTle[i].name, sizeof(nm));
    ccFitLabel(s, nm, sizeof(nm), SCR_W - 16 - 96);
    nyxAaCircle(s, 19, ry + 12, 3, up ? T().good : T().subtext);
    s.setTextColor(T().text); s.setCursor(28, ry + 5); s.print(nm);
    char l2[40], r1[24];
    if (ok) {
      snprintf(l2, sizeof(l2), "%s %d km", RPTR("Tinggi"), (int)(satLive[i].alt + 0.5));
      snprintf(r1, sizeof(r1), "el %d %s", (int)lround(satLive[i].el), satCompass(satLive[i].az));
    } else { snprintf(l2, sizeof(l2), "-"); snprintf(r1, sizeof(r1), "-"); }
    s.setTextColor(T().subtext); s.setCursor(28, ry + 18); s.print(l2);
    s.setTextColor(up ? T().good : T().subtext);
    s.setCursor(SCR_W - 20 - (int)s.textWidth(r1), ry + 11); s.print(r1);
  }
  s.clearClipRect();
}

// ---- detail ----
static void satSkyXY(double az, double el, int cx, int cy, int R, int* x, int* y) {   // N atas, E kiri (melihat ke langit)
  double r = (double)R * (1.0 - el / 90.0), a = az * SAT_D2R;
  *x = cx - (int)lround(r * sin(a));
  *y = cy - (int)lround(r * cos(a));
}

static void satDrawSky(LGFX_Sprite& s, int px, int py, int pw, int ph) {
  int d = (pw < ph ? pw : ph) - 12, R = d / 2, cx = px + pw / 2, cy = py + ph / 2;
  uint16_t dim = blend565(T().surface, T().subtext, 110);
  nyxAaCircle(s, cx, cy, R, blend565(T().bg, T().surface, 140));
  nyxAaCircleRing(s, cx, cy, R, T().subtext);
  nyxAaCircleRing(s, cx, cy, R * 2 / 3, dim); nyxAaCircleRing(s, cx, cy, R / 3, dim);
  s.drawFastHLine(cx - R, cy, 2 * R, dim); s.drawFastVLine(cx, cy - R, 2 * R, dim);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1); s.setTextColor(T().subtext);
  s.setCursor(cx - 2, cy - R + 2); s.print("N");
  s.setCursor(cx - 2, cy + R - 10); s.print("S");
  s.setCursor(cx - R + 3, cy - 4); s.print("T");                 // timur di kiri
  s.setCursor(cx + R - 9, cy - 4); s.print("B");                 // barat di kanan
  if (satSel < 0 || satSel >= satN) return;
  if (satPassFor == satSel && satPassN > 0) {                    // jalur lintasan berikutnya
    const SatPass& p = satPass[0];
    int lx = 0, ly = 0; bool have = false;
    for (int k = 0; k <= 20; k++) {
      double t = (double)p.aos + (double)(p.los - p.aos) * k / 20.0, az, el, rg;
      if (!satLook(satRec[satSel], t, satObsLat, satObsLon, 0.0, &az, &el, &rg) || el < 0) { have = false; continue; }
      int x, y; satSkyXY(az, el, cx, cy, R, &x, &y);
      if (have) s.drawLine(lx, ly, x, y, T().accent);
      else nyxAaCircle(s, x, y, 2, T().good);                      // awal lintasan
      lx = x; ly = y; have = true;
    }
    if (have) nyxAaCircle(s, lx, ly, 2, T().danger);               // akhir lintasan
  }
  if (satLiveOk[satSel] && satLive[satSel].el > 0.0) {
    int x, y; satSkyXY(satLive[satSel].az, satLive[satSel].el, cx, cy, R, &x, &y);
    nyxAaCircle(s, x, y, 4, T().text); nyxAaCircleRing(s, x, y, 7, T().accent);
  } else {
    const char* m = RPTR("di bawah horizon");
    s.setTextColor(T().subtext); s.setCursor(cx - (int)s.textWidth(m) / 2, cy + R / 3); s.print(m);
  }
}

static void satMapXY(double lat, double lon, int mx, int my, int mw, int mh, int* x, int* y) {
  *x = mx + (int)lround((lon + 180.0) / 360.0 * mw);
  *y = my + (int)lround((90.0 - lat) / 180.0 * mh);
}

static void satDrawMap(LGFX_Sprite& s, int px, int py, int pw, int ph) {
  int mw = pw - 4, mh = mw / 2;
  if (mh > ph - 4) { mh = ph - 4; mw = mh * 2; }
  int mx = px + (pw - mw) / 2, my = py + (ph - mh) / 2;
  uint16_t dim = blend565(T().surface, T().subtext, 90), land = blend565(T().surface, T().text, 150);
  s.fillRect(mx, my, mw, mh, blend565(T().bg, T().surface, 140));
  s.setClipRect(mx, my, mw, mh);
  for (int g = -150; g <= 150; g += 30) { int x, y; satMapXY(0, g, mx, my, mw, mh, &x, &y); s.drawFastVLine(x, my, mh, dim); }
  for (int g = -60; g <= 60; g += 30)  { int x, y; satMapXY(g, 0, mx, my, mw, mh, &x, &y); s.drawFastHLine(mx, y, mw, g == 0 ? land : dim); }
  for (const int16_t* q = SAT_COAST; *q;) {                       // garis pantai kasar
    int cnt = *q++, lx = 0, ly = 0;
    for (int i = 0; i < cnt; i++, q += 2) {
      int x, y; satMapXY(q[1], q[0], mx, my, mw, mh, &x, &y);
      if (i) s.drawLine(lx, ly, x, y, land);
      lx = x; ly = y;
    }
  }
  if (satSel >= 0 && satSel < satN && satLiveOk[satSel]) {
    double t = satNowT(), la, lo, al;
    int lx = 0, ly = 0; bool have = false;
    for (int k = -5; k <= 45; k++) {                             // jejak orbit: 10 menit lalu .. 90 menit ke depan
      if (!satSubpoint(satRec[satSel], t + k * 120.0, &la, &lo, &al)) { have = false; continue; }
      int x, y; satMapXY(la, lo, mx, my, mw, mh, &x, &y);
      if (have && abs(x - lx) < mw / 2) s.drawLine(lx, ly, x, y, k <= 0 ? dim : T().accent);
      lx = x; ly = y; have = true;
    }
    const SatNow& n = satLive[satSel];
    double beta = acos(SAT_RE / (SAT_RE + n.alt));               // jangkauan pandang (footprint)
    double sl = sin(n.lat * SAT_D2R), cl = cos(n.lat * SAT_D2R), sb = sin(beta), cb = cos(beta);
    have = false;
    for (int k = 0; k <= 36; k++) {
      double th = k * (SAT_TWOPI / 36.0);
      double la2 = asin(sl * cb + cl * sb * cos(th));
      double lo2 = n.lon * SAT_D2R + atan2(sin(th) * sb * cl, cb - sl * sin(la2));
      double lod = fmod(lo2 * SAT_R2D + 540.0, 360.0) - 180.0;
      int x, y; satMapXY(la2 * SAT_R2D, lod, mx, my, mw, mh, &x, &y);
      if (have && abs(x - lx) < mw / 2) s.drawLine(lx, ly, x, y, T().subtext);
      lx = x; ly = y; have = true;
    }
    int ox, oy; satMapXY(satObsLat, satObsLon, mx, my, mw, mh, &ox, &oy);
    nyxAaCircle(s, ox, oy, 3, T().good);                           // kota pengamat
    int sx, sy; satMapXY(n.lat, n.lon, mx, my, mw, mh, &sx, &sy);
    nyxAaCircle(s, sx, sy, 3, T().text); nyxAaCircleRing(s, sx, sy, 6, T().accent);
  }
  s.clearClipRect();
  s.drawRect(mx, my, mw, mh, T().subtext);
}

static void satFmtTime(uint32_t t, char* o, size_t cap) {
  time_t tt = (time_t)t, nw = time(nullptr);
  struct tm a, b; localtime_r(&tt, &a); localtime_r(&nw, &b);
  if (a.tm_yday == b.tm_yday && a.tm_year == b.tm_year) snprintf(o, cap, "%02d:%02d", a.tm_hour, a.tm_min);
  else snprintf(o, cap, "%02d/%02d %02d:%02d", a.tm_mday, a.tm_mon + 1, a.tm_hour, a.tm_min);
}

static void satDrawDetail(LGFX_Sprite& s) {
  const int top = 62, bot = SCR_H - 18;
  bool land = SCR_W > SCR_H;
  int px = 8, py = top, pw, ph, ix, iy, iw, ih;
  if (land) { pw = SCR_W * 50 / 100 - 8; ph = bot - top; ix = px + pw + 8; iy = top; iw = SCR_W - ix - 8; ih = ph; }
  else      { pw = SCR_W - 16; ph = (bot - top) * 52 / 100; if (ph > pw) ph = pw; ix = 8; iy = py + ph + 6; iw = pw; ih = bot - iy; }
  drawGlassPanel(s, px, py, pw, ph, 12, T().surface, 190);
  if (satView == 0) satDrawSky(s, px, py, pw, ph); else satDrawMap(s, px, py, pw, ph);

  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  drawGlassPanel(s, ix, iy, iw, ih, 12, T().surface, 190);
  int x = ix + 8, y = iy + 6;
  char ln[64];
  if (satSel >= 0 && satSel < satN && satLiveOk[satSel]) {
    const SatNow& n = satLive[satSel];
    bool up = n.el > 0.0;
    snprintf(ln, sizeof(ln), "el %d  az %d %s", (int)lround(n.el), (int)lround(n.az), satCompass(n.az));
    s.setTextColor(up ? T().good : T().text); s.setCursor(x, y); s.print(ln); y += 13;
    s.setTextColor(T().subtext);
    snprintf(ln, sizeof(ln), "%s %d km", RPTR("Jarak"), (int)(n.range + 0.5)); s.setCursor(x, y); s.print(ln); y += 12;
    snprintf(ln, sizeof(ln), "%s %d km  %.2f km/s", RPTR("Tinggi"), (int)(n.alt + 0.5), n.spd); ccFitLabel(s, ln, sizeof(ln), iw - 12);
    s.setCursor(x, y); s.print(ln); y += 12;
    snprintf(ln, sizeof(ln), "%.1f, %.1f", n.lat, n.lon); s.setCursor(x, y); s.print(ln); y += 16;
  } else {
    s.setTextColor(T().subtext); s.setCursor(x, y); s.print(satTimeOk() ? "-" : RPTR("Menunggu jam (NTP)")); y += 16;
  }
  s.setTextColor(T().text); s.setCursor(x, y); s.print(RPTR("Lintasan berikutnya")); y += 14;
  if (satPassFor != satSel) {
    s.setTextColor(T().accent); s.setCursor(x, y); s.print(RPTR("Menghitung...")); return;
  }
  if (satPassN == 0) {
    s.setTextColor(T().subtext); s.setCursor(x, y); s.print(RPTR("Tidak ada lintasan 24 jam")); return;
  }
  double tn = satNowT();
  for (int i = 0; i < satPassN && y + 11 <= iy + ih - 2; i++) {
    const SatPass& p = satPass[i];
    char tm[16]; satFmtTime(p.aos, tm, sizeof(tm));
    int dur = (int)((p.los - p.aos + 30) / 60);
    bool nowUp = (double)p.aos <= tn && tn <= (double)p.los;
    if (nowUp) snprintf(ln, sizeof(ln), "%s %dm el%d %s>%s", RPTR("Kini"), dur, (int)(p.maxEl + 0.5f), satCompass(p.aosAz), satCompass(p.losAz));
    else       snprintf(ln, sizeof(ln), "%s %dm el%d %s>%s", tm, dur, (int)(p.maxEl + 0.5f), satCompass(p.aosAz), satCompass(p.losAz));
    ccFitLabel(s, ln, sizeof(ln), iw - 12);
    s.setTextColor(nowUp ? T().good : (p.maxEl >= 40.0f ? T().text : T().subtext));
    s.setCursor(x, y); s.print(ln); y += 12;
  }
}

// ---------------------------------------------------------------------
// Antarmuka app (dipanggil dari tabel apps[])
// ---------------------------------------------------------------------
void satEnter() {
  satLoad();
  satLoc();
  satSel = -1; satView = 0; satScroll = 0; satDown = false; satMoved = false;
  satPassFor = -1; satPassN = 0; satErr = 0; satTick = 0; satLastTry = 0;
  memset(satLiveOk, 0, sizeof(satLiveOk));
  satUpdateLive();
  needRedraw = true;
}

void satExit() { satDown = false; }

void drawSat(LGFX_Sprite& s) {
  if (!wallpaperBackdrop(s)) iosBackdrop(s);   // GLASS_PANEL_V1
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  if (satSel >= 0 && satSel < satN) {
    satDrawHeader(s, satTle[satSel].name, true);
    satDrawDetail(s);
  } else {
    satDrawHeader(s, RPTR("Satelit"), false);
    satDrawList(s);
  }
  satDrawFooter(s);
  drawBack(s); drawToast(s);
}

static void satManualRefresh() {
  if (!wifiConnected) { showToast(RPTR("WiFi belum terhubung")); vibWarn(); return; }
  if (!satTimeOk()) { showToast(RPTR("Menunggu jam (NTP)")); vibWarn(); return; }
  if (satN > 0 && satTs != 0 && (uint32_t)time(nullptr) - satTs < SAT_MIN_FETCH_S) {      // aturan CelesTrak: >= 2 jam
    showToast(RPTR("Data masih baru")); vibWarn(); return;
  }
  vibTap();
  satStartFetch();
}

static void satTap(int x, int y) {
  if (satSel >= 0) {                                              // detail
    if (y >= 22 && y < 56 && x >= satViewX()) { vibTap(); satView ^= 1; needRedraw = true; }
    return;
  }
  if (y >= 22 && y < 56) {                                        // header daftar
    if (x >= satBtnX2()) satManualRefresh();
    else if (x >= satBtnX1()) {                                   // ganti kelompok
      if (satBusy || satTaskHandle != NULL) return;
      vibTap();
      satGrp = (uint8_t)((satGrp + 1) % 3);
      satN = 0; satScroll = 0; satTs = 0; satErr = 0; satSave();
      satLastTry = 0;
      if (wifiConnected && satTimeOk()) satStartFetch();
      needRedraw = true;
    }
    return;
  }
  if (satN > 0 && y >= satListTop() && y < satListBot()) {        // pilih satelit
    int i = (y - satListTop() + (int)satScroll) / SAT_ROW_H;
    if (i >= 0 && i < satN) {
      vibTap();
      satSel = i; satView = 0; satPassFor = -1; satPassN = 0; satTick = 0;
      satUpdateLive();
      needRedraw = true;
    }
  }
}

void satTouch(int x, int y, bool held, bool isNew) {
  if (isNew) {
    if (isBack(x, y)) {
      satDown = false;
      if (satSel >= 0) { satSel = -1; satTick = 0; needRedraw = true; } else navBack();
      return;
    }
    satDown = true; satMoved = false; satPx = x; satPy = y; satLy = y;
    return;
  }
  if (held) {                                                     // jari ditahan: gulir daftar
    if (!satDown) return;
    if (!satMoved && (abs(x - satPx) > 8 || abs(y - satPy) > 8)) satMoved = true;
    if (satMoved && satSel < 0) { satScroll += (float)(satLy - y); satClampScroll(); needRedraw = true; }
    satLy = y;
    return;
  }
  if (!satDown) return;                                           // jari dilepas
  satDown = false;
  if (!satMoved) satTap(satPx, satPy);
}

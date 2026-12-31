// =====================================================================
// weather_renphone.ino -- app CUACA (SCR_WEATHER)   // WEATHER_APP_V1
// =====================================================================
// * Cuaca sekarang + prakiraan 5 hari (Open-Meteo, tanpa API key). Data diambil oleh kode widget Home
//   di features_renphone.ino (wxStartFetch), jadi widget Home, baris cuaca Lock Screen, dan app ini
//   selalu memakai kota yang sama.
// * Ganti kota: ketuk "Ganti", ketik minimal 3 huruf, ketuk "Cari". Pencarian memakai Open-Meteo Geocoding
//   (geocoding-api.open-meteo.com/v1/search, 5 hasil). Pilihan disimpan di NVS ("wx": city/lat/lon).
// * Ketuk di mana saja pada layar cuaca = segarkan.
// * WX_HOURLY_V1: strip prakiraan PER JAM (24 jam ke depan) -- geser kiri-kanan dengan jari. Data diambil bersama
//   cuaca sekarang (hourly=... & forecast_hours=24 di wxTaskFunc), di-parse di wxParse().
// Dipasang ke phone.ino lewat tools/patches/apply_weather_app.py (enum SCR_WEATHER, apps[], ikon 'x').
// ATURAN PROYEK: fungsi publik hanya bertipe primitif / LGFX_Sprite& (bug prototype arduino-cli).
// =====================================================================

#define WXA_MAXRES 5
#define WXA_GO_W   52

static uint8_t  wxaMode = 0;                 // 0 = cuaca, 1 = cari kota
static String   wxaQuery;
static volatile bool wxaBusy = false;
static bool     wxaSearched = false;
static bool     wxaPending = false;          // kota baru dipilih saat unduhan lama masih jalan -> ambil ulang
static char     wxaErr[40] EXT_RAM_BSS_ATTR = "";
EXT_RAM_BSS_ATTR static char     wxaQBuf[48] = "";
static int      wxaN = 0;
static char     wxaRName[WXA_MAXRES][32] EXT_RAM_BSS_ATTR;
static char     wxaRReg[WXA_MAXRES][44] EXT_RAM_BSS_ATTR;
static char     wxaRLat[WXA_MAXRES][16] EXT_RAM_BSS_ATTR;
static char     wxaRLon[WXA_MAXRES][16] EXT_RAM_BSS_ATTR;
static TaskHandle_t wxaTaskHandle = NULL;
static StackType_t* wxaTaskStack = nullptr;
static StaticTask_t* wxaTaskTCB = nullptr;

// WX_HOURLY_V1: strip per jam, bisa digeser horizontal
#define WXA_HCW 46                                // lebar satu kolom jam (px)
#define WXA_HH  70                                // tinggi strip (px)
static bool  wxaHOn = false;                      // strip sedang tampil (dipakai wxaTouch utk hit-test)
static int   wxaHx = 0, wxaHy = 0, wxaHw = 0, wxaHh = 0;
static float wxaHScroll = 0;
static bool  wxaHDrag = false;
static int   wxaHLastX = 0;

// ---------------------------------------------------------------------
// JSON mini (hanya yang dibutuhkan)
// ---------------------------------------------------------------------
static bool wxaStr(const String& seg, const char* key, char* out, size_t cap) {
  out[0] = 0;
  String k = String("\"") + key + "\":\"";
  int p = seg.indexOf(k);
  if (p < 0) return false;
  p += k.length();
  size_t w = 0; int L = (int)seg.length();
  while (p < L) {
    char c = seg.charAt(p++);
    if (c == '"') break;
    if (c == '\\') { if (p < L) { if (seg.charAt(p) == 'u') p += 5; else p++; } continue; }   // \uXXXX dan \" dilewati
    unsigned char u = (unsigned char)c;
    if (u >= 32 && u < 127 && w + 1 < cap) out[w++] = c;     // font bawaan hanya ASCII: huruf beraksen dibuang
  }
  out[w] = 0;
  return w > 0;
}

static bool wxaNumRaw(const String& seg, const char* key, char* out, size_t cap) {
  out[0] = 0;
  String k = String("\"") + key + "\":";
  int p = seg.indexOf(k);
  if (p < 0) return false;
  p += k.length();
  size_t w = 0; int L = (int)seg.length();
  while (p < L && w + 1 < cap) {
    char c = seg.charAt(p++);
    if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E') out[w++] = c;
    else break;
  }
  out[w] = 0;
  return w > 0;
}

static void wxaEnc(const char* in, char* out, size_t cap) {
  static const char* HEXD = "0123456789ABCDEF";
  size_t w = 0;
  for (; *in && w + 4 < cap; in++) {
    unsigned char c = (unsigned char)*in;
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_' || c == '.') out[w++] = (char)c;
    else { out[w++] = '%'; out[w++] = HEXD[c >> 4]; out[w++] = HEXD[c & 15]; }
  }
  out[w] = 0;
}

static void wxaParse(const String& js) {
  wxaN = 0;
  int p = js.indexOf("\"results\":[");
  if (p < 0) return;
  while (wxaN < WXA_MAXRES) {
    int a = js.indexOf("{\"id\":", p);
    if (a < 0) break;
    int b = js.indexOf("{\"id\":", a + 6);
    String seg = (b < 0) ? js.substring(a) : js.substring(a, b);
    p = (b < 0) ? (int)js.length() : b;
    char nm[32], ad[24], co[24], la[16], lo[16];
    if (!wxaStr(seg, "name", nm, sizeof(nm))) continue;
    if (!wxaNumRaw(seg, "latitude", la, sizeof(la)) || !wxaNumRaw(seg, "longitude", lo, sizeof(lo))) continue;
    wxaStr(seg, "admin1", ad, sizeof(ad));
    wxaStr(seg, "country", co, sizeof(co));
    strlcpy(wxaRName[wxaN], nm, sizeof(wxaRName[0]));
    strlcpy(wxaRLat[wxaN], la, sizeof(wxaRLat[0]));
    strlcpy(wxaRLon[wxaN], lo, sizeof(wxaRLon[0]));
    if (ad[0] && co[0]) snprintf(wxaRReg[wxaN], sizeof(wxaRReg[0]), "%s, %s", ad, co);
    else snprintf(wxaRReg[wxaN], sizeof(wxaRReg[0]), "%s", ad[0] ? ad : co);
    wxaN++;
  }
}

// ---------------------------------------------------------------------
// Pencarian kota (task terpisah, pola sama dgn wxTaskFunc)
// ---------------------------------------------------------------------
static void wxaTaskFunc(void* parameter) {
  bool ok = false;
  wxaErr[0] = 0;
  if (WiFi.status() == WL_CONNECTED) {
    nasaWaitForHeap();
    WiFiClientSecure client; client.setInsecure(); client.setTimeout(12000);
    HTTPClient http; http.setTimeout(12000); http.setConnectTimeout(12000);
    char enc[160]; wxaEnc(wxaQBuf, enc, sizeof(enc));
    String url = String("https://geocoding-api.open-meteo.com/v1/search?count=5&language=id&format=json&name=") + enc;
    if (http.begin(client, url)) {
      int code = http.GET();
      if (code == HTTP_CODE_OK) { String body = rpHttpBody(http); wxaParse(body); ok = true; }
      else snprintf(wxaErr, sizeof(wxaErr), "HTTP %d", code);
      http.end();
    }
  } else strlcpy(wxaErr, RPTR("WiFi belum terhubung"), sizeof(wxaErr));
  if (!ok && !wxaErr[0]) strlcpy(wxaErr, RPTR("Gagal memuat cuaca"), sizeof(wxaErr));
  wxaSearched = true;
  wxaBusy = false;
  wxDirty = true;                      // weatherPoll() menyalakan needRedraw
  wxaTaskHandle = NULL;
  vTaskDelete(NULL);
}

static void wxaSearch() {
  if (wxaBusy || wxaTaskHandle != NULL) return;
  if (!wifiConnected) { showToast(RPTR("WiFi belum terhubung")); vibWarn(); return; }
  String q = wxaQuery; q.trim();
  if (q.length() < 3) { showToast(RPTR("Ketik minimal 3 huruf")); vibWarn(); return; }
  if (!nasaHeapReadyForTask()) { showToast(RPTR("Memori belum cukup")); vibWarn(); return; }
  strlcpy(wxaQBuf, q.c_str(), sizeof(wxaQBuf));
  shRecord(SH_WXA, wxaQBuf);   // SEARCH_HIST_V1
  wxaN = 0; wxaSearched = false; wxaErr[0] = 0; wxaBusy = true;
  BaseType_t res = createTaskPsramStack(wxaTaskFunc, "wxaTask", 12288, NULL, &wxaTaskStack, &wxaTaskTCB, &wxaTaskHandle, 1);
  if (res != pdPASS) { wxaBusy = false; wxaTaskHandle = NULL; wxaSearched = true; strlcpy(wxaErr, RPTR("Gagal memuat cuaca"), sizeof(wxaErr)); }
  needRedraw = true;
}

static void wxaCloseKb() { if (kbVisible && kbTarget == &wxaQuery) { kbVisible = false; kbTarget = nullptr; } }

static void wxaPick(int i) {
  if (i < 0 || i >= wxaN) return;
  strlcpy(wxCity, wxaRName[i], sizeof(wxCity));
  strlcpy(wxLat, wxaRLat[i], sizeof(wxLat));
  strlcpy(wxLon, wxaRLon[i], sizeof(wxLon));
  wxSaveLoc();
  wxValid = false; wxDValid = false; wxHValid = false; wxaHScroll = 0; wxLastTryMs = 0;   // WX_HOURLY_V1
  wxaCloseKb();
  wxaMode = 0;
  if (wxFetching || wxTaskHandle != NULL) wxaPending = true; else wxStartFetch();
  showToast(wxCity);
  needRedraw = true;
}

// ---------------------------------------------------------------------
// Geometri
// ---------------------------------------------------------------------
static bool wxaHitBox(int x, int y)    { return y >= 24 && y < 54 && x >= 8 && x < SCR_W - 10 - WXA_GO_W - 4; }
static bool wxaHitGo(int x, int y)     { return y >= 24 && y < 54 && x >= SCR_W - 10 - WXA_GO_W - 2 && x < SCR_W - 4; }
static bool wxaHitChange(int x, int y) { return y >= 22 && y < 56 && x >= SCR_W - 10 - WXA_GO_W - 6; }
static int  wxaRowH()                  { return 38; }
static int  wxaRowAt(int x, int y) {
  if (x < 8 || x >= SCR_W - 8 || y < 62) return -1;
  int i = (y - 62) / wxaRowH();
  return (i >= 0 && i < wxaN) ? i : -1;
}

static void wxaFit(LGFX_Sprite& s, char* buf, size_t cap, int maxW) {
  ccFitLabel(s, buf, cap, maxW);
}

// ---------------------------------------------------------------------
// Gambar: cuaca
// ---------------------------------------------------------------------
static void wxaDrawHero(LGFX_Sprite& s, int hx, int hy, int hw, int hh) {
  drawGlassPanel(s, hx, hy, hw, hh, 14, T().surface, 190);
  bool valid = wxValid && !wxaPending;
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (!valid) {
    const char* m;
    if (wxFetching || wxaPending || wxTaskHandle != NULL) m = RPTR("Memuat cuaca...");
    else if (!wifiConnected) m = RPTR("WiFi belum terhubung");
    else m = RPTR("Gagal memuat cuaca");
    if (wxFetching || wxaPending || wxTaskHandle != NULL) blLoad(s, hx + hw / 2, hy + hh / 2 - 8, m, T().subtext);
    else { s.setTextColor(T().subtext); s.setCursor(hx + (hw - (int)s.textWidth(m)) / 2, hy + hh / 2 - 4); s.print(m); }
    return;
  }
  bool wide = hw >= 200;
  int icx, icy, ir = 22, tx, ty;
  int tsz = (SCR_W >= 400) ? 3 : 2;
  char tb[12]; snprintf(tb, sizeof(tb), "%d C", (int)lroundf(wxTemp));
  s.setFont(emjF(&lgfx::fonts::FreeSansBold9pt7b)); s.setTextSize(tsz);
  int tw = (int)s.textWidth(tb), fh = (int)s.fontHeight();
  if (wide) { icx = hx + 14 + ir + 4; icy = hy + 14 + ir + 2; tx = icx + ir + 18; ty = hy + 12; }
  else      { icx = hx + hw / 2;      icy = hy + 14 + ir;     tx = hx + (hw - tw) / 2; ty = icy + ir + 6; }
  wxIcon(s, icx, icy, ir, wxCode, wxIsDay != 0);
  s.setTextColor(T().text); s.setCursor(tx, ty); s.print(tb);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  char ds[40]; snprintf(ds, sizeof(ds), "%s", wxDesc(wxCode));
  wxaFit(s, ds, sizeof(ds), hw - 20);
  s.setTextColor(T().accent);
  int dx = wide ? tx : hx + (hw - (int)s.textWidth(ds)) / 2;
  s.setCursor(dx, ty + fh + 2); s.print(ds);
  // detail
  char l1[48], l2[48];
  snprintf(l1, sizeof(l1), "%s %d C   %s %d%%", RPTR("Terasa"), (int)lroundf(wxFeels), RPTR("Lembap"), wxHum);
  snprintf(l2, sizeof(l2), "%s %d km/h   %s %d%%", RPTR("Angin"), (int)lroundf(wxWind), RPTR("Hujan"), wxRain);
  s.setTextColor(T().subtext);
  if (wide) {
    int y1 = hy + hh - 30;
    s.setCursor(hx + 14, y1);      s.print(l1);
    s.setCursor(hx + 14, y1 + 13); s.print(l2);
  } else {
    char a[24], b[24], c[24], d[24];
    snprintf(a, sizeof(a), "%s %d C", RPTR("Terasa"), (int)lroundf(wxFeels));
    snprintf(b, sizeof(b), "%s %d%%", RPTR("Lembap"), wxHum);
    snprintf(c, sizeof(c), "%s %d km/h", RPTR("Angin"), (int)lroundf(wxWind));
    snprintf(d, sizeof(d), "%s %d%%", RPTR("Hujan"), wxRain);
    int y1 = hy + hh - 54;
    const char* ls[4] = { a, b, c, d };
    for (int k = 0; k < 4; k++) { s.setCursor(hx + 14, y1 + k * 12); s.print(ls[k]); }
  }
}

static void wxaDrawForecast(LGFX_Sprite& s, int fx, int fy, int fw, int fh) {
  drawGlassPanel(s, fx, fy, fw, fh, 14, T().surface, 190);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (!wxDValid || wxaPending) return;
  const char* dn[7] = { RPTR("Minggu"), RPTR("Senin"), RPTR("Selasa"), RPTR("Rabu"), RPTR("Kamis"), RPTR("Jumat"), RPTR("Sabtu") };
  struct tm t; bool ok = ntpSynced && getLocalTime(&t);
  int rowH = (fh - 8) / 5; if (rowH < 14) rowH = 14;
  for (int i = 0; i < 5; i++) {
    int ry = fy + 4 + i * rowH, cy = ry + rowH / 2;
    char nm[16];
    if (i == 0) snprintf(nm, sizeof(nm), "%s", RPTR("Hari ini"));
    else if (ok) snprintf(nm, sizeof(nm), "%s", dn[(t.tm_wday + i) % 7]);
    else snprintf(nm, sizeof(nm), "+%d", i);
    s.setTextColor(i == 0 ? T().text : T().subtext);
    s.setCursor(fx + 12, cy - 4); s.print(nm);
    int ix = fx + fw * 44 / 100;
    wxIcon(s, ix, cy, 7, wxDCode[i], true);
    char rn[8]; snprintf(rn, sizeof(rn), "%d%%", wxDRain[i]);
    s.setTextColor(wxDRain[i] >= 50 ? T().accent : T().subtext);
    s.setCursor(ix + 14, cy - 4); s.print(rn);
    char mm[16]; snprintf(mm, sizeof(mm), "%d/%d", (int)lroundf(wxDMax[i]), (int)lroundf(wxDMin[i]));
    s.setTextColor(T().text);
    s.setCursor(fx + fw - 10 - (int)s.textWidth(mm), cy - 4); s.print(mm);
    if (i < 4) s.drawFastHLine(fx + 10, ry + rowH, fw - 20, T().divider);
  }
}

// WX_HOURLY_V1 ---------------------------------------------------------
static float wxaHMax() {
  float m = (float)(wxHN * WXA_HCW) - (float)(wxaHw - 8);
  return m > 0 ? m : 0;
}

static void wxaDrawHourly(LGFX_Sprite& s, int fx, int fy, int fw, int fh) {
  drawGlassPanel(s, fx, fy, fw, fh, 14, T().surface, 190);
  wxaHx = fx; wxaHy = fy; wxaHw = fw; wxaHh = fh; wxaHOn = true;
  float mx = wxaHMax();
  if (wxaHScroll > mx) wxaHScroll = mx;
  if (wxaHScroll < 0) wxaHScroll = 0;
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  s.setClipRect(fx + 3, fy + 2, fw - 6, fh - 4);         // isi tidak keluar dari panel saat digeser
  for (int i = 0; i < wxHN; i++) {
    int cx = fx + 4 + i * WXA_HCW + WXA_HCW / 2 - (int)wxaHScroll;
    if (cx + WXA_HCW / 2 < fx || cx - WXA_HCW / 2 > fx + fw) continue;
    if (i > 0 && wxHHr[i] == 0) s.drawFastVLine(cx - WXA_HCW / 2, fy + 8, fh - 22, T().divider);   // pergantian hari
    char hb[8];
    if (i == 0) strlcpy(hb, RPTR("Kini"), sizeof(hb)); else snprintf(hb, sizeof(hb), "%02d", (int)wxHHr[i]);
    s.setTextColor(i == 0 ? T().accent : T().subtext);
    s.setCursor(cx - (int)s.textWidth(hb) / 2, fy + 7); s.print(hb);
    wxIcon(s, cx, fy + 29, 8, (int)wxHC[i], wxHD[i] != 0);
    char tb[10]; snprintf(tb, sizeof(tb), "%d C", (int)wxHT[i]);
    s.setTextColor(T().text);
    s.setCursor(cx - (int)s.textWidth(tb) / 2, fy + 43); s.print(tb);
    if (wxHR[i] >= 20) {
      char rb[8]; snprintf(rb, sizeof(rb), "%d%%", (int)wxHR[i]);
      s.setTextColor(T().accent);
      s.setCursor(cx - (int)s.textWidth(rb) / 2, fy + 55); s.print(rb);
    }
  }
  s.clearClipRect();
  if (mx > 0) {                                           // penunjuk posisi geser
    int tw = fw - 28, bw = (int)((float)tw * (float)(fw - 8) / (float)(wxHN * WXA_HCW));
    if (bw < 12) bw = 12;
    int bx = fx + 14 + (int)((float)(tw - bw) * wxaHScroll / mx);
    s.fillRect(bx, fy + fh - 6, bw, 2, blend565(T().surface, T().subtext, 160));
  }
}

static void wxaDrawView(LGFX_Sprite& s) {
  // kepala: nama kota + tombol Ganti
  drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  char title[32]; strlcpy(title, wxCity[0] ? wxCity : RPTR("Cuaca"), sizeof(title));
  wxaFit(s, title, sizeof(title), SCR_W - 10 - WXA_GO_W - 40);
  iosTitle(s, 10, 26, title);
  nyxAaRR(s, SCR_W - 10 - WXA_GO_W, 29, WXA_GO_W, 20, 10, T().accent);
  s.setTextColor(T().bg);
  const char* g = RPTR("Ganti");
  s.setCursor(SCR_W - 10 - WXA_GO_W + (WXA_GO_W - (int)s.textWidth(g)) / 2, 35); s.print(g);
  const int top = 60, bot = SCR_H - 18;
  const bool hrOn = wxHValid && !wxaPending;   // WX_HOURLY_V1: strip per jam hanya kalau datanya ada
  wxaHOn = false;
  if (SCR_W > SCR_H) {                      // landscape: kiri hero, kanan prakiraan, strip per jam di bawah (selebar layar)
    int cb = hrOn ? bot - WXA_HH - 6 : bot;
    int hw = SCR_W / 2 - 12;
    wxaDrawHero(s, 8, top, hw, cb - top);
    wxaDrawForecast(s, SCR_W / 2 + 4, top, SCR_W / 2 - 12, cb - top);
    if (hrOn) wxaDrawHourly(s, 8, cb + 6, SCR_W - 16, WXA_HH);
  } else {                                  // portrait: hero, strip per jam, lalu prakiraan 5 hari
    int hh = 100;
    int y2 = top + hh + 6;
    wxaDrawHero(s, 8, top, SCR_W - 16, hh);
    if (hrOn) { wxaDrawHourly(s, 8, y2, SCR_W - 16, WXA_HH); y2 += WXA_HH + 6; }
    wxaDrawForecast(s, 8, y2, SCR_W - 16, bot - y2);
  }
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  s.setTextColor(T().subtext);
  const char* cr = "Open-Meteo.com";
  s.setCursor((SCR_W - (int)s.textWidth(cr)) / 2, SCR_H - 12); s.print(cr);
}

// ---------------------------------------------------------------------
// Gambar: cari kota
// ---------------------------------------------------------------------
static void wxaDrawSearch(LGFX_Sprite& s) {
  bool kbOn = kbVisible && kbTarget == &wxaQuery;
  drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  int bx = 10, bw = SCR_W - 10 - WXA_GO_W - 4 - bx;
  nyxAaRR(s, bx, 29, bw, 20, 10, blend565(T().bg, T().text, 28));
  char q[44]; strlcpy(q, wxaQuery.c_str(), sizeof(q));
  wxaFit(s, q, sizeof(q), bw - 20);
  s.setTextColor(q[0] ? T().text : T().subtext);
  s.setCursor(bx + 10, 35); s.print(q[0] ? q : RPTR("Cari kota"));
  if (kbOn && q[0]) { int cx = bx + 11 + (int)s.textWidth(q); if (cx < bx + bw - 8) s.fillRect(cx, 33, 1, 12, T().accent); }
  nyxAaRR(s, SCR_W - 10 - WXA_GO_W, 29, WXA_GO_W, 20, 10, T().accent);
  s.setTextColor(T().bg);
  const char* g = RPTR("Cari");
  s.setCursor(SCR_W - 10 - WXA_GO_W + (WXA_GO_W - (int)s.textWidth(g)) / 2, 35); s.print(g);

  if (wxaBusy) {
    s.setTextColor(T().accent); s.setCursor(16, 70); s.print(RPTR("Mencari..."));
  } else if (wxaSearched && wxaN == 0) {
    s.setTextColor(wxaErr[0] ? T().danger : T().subtext); s.setCursor(16, 70);
    s.print(wxaErr[0] ? wxaErr : RPTR("Tidak ada hasil"));
  }
  int rh = wxaRowH();
  for (int i = 0; i < wxaN; i++) {
    int ry = 62 + i * rh;
    drawGlassPanel(s, 8, ry, SCR_W - 16, rh - 4, 12, T().surface, 190);
    char a[32], b[44];
    strlcpy(a, wxaRName[i], sizeof(a)); strlcpy(b, wxaRReg[i], sizeof(b));
    wxaFit(s, a, sizeof(a), SCR_W - 40); wxaFit(s, b, sizeof(b), SCR_W - 40);
    s.setTextColor(T().text);    s.setCursor(18, ry + 6);  s.print(a);
    s.setTextColor(T().subtext); s.setCursor(18, ry + 19); s.print(b);
  }
  if (kbOn) { shDraw(s, SH_WXA, wxaQuery.c_str(), 58); drawKb(s); }
}

// ---------------------------------------------------------------------
// Antarmuka app (dipanggil dari tabel apps[])
// ---------------------------------------------------------------------
void wxaEnter() {
  wxLoadLoc();
  wxaMode = 0; wxaN = 0; wxaSearched = false; wxaErr[0] = 0;
  wxaHScroll = 0; wxaHDrag = false; wxaHOn = false;   // WX_HOURLY_V1
  needRedraw = true;
}

void wxaExit() {
  wxaCloseKb();
  wxaMode = 0;
}

void drawWxa(LGFX_Sprite& s) {
  if (lvaOn(SCR_WEATHER) && lvtCompose(s, SCR_WEATHER)) return;   // LVAPPS_V1
  wxLoadLoc();
  // ambil ulang kalau data basi, atau setelah ganti kota selagi unduhan lama masih jalan
  if (!wxFetching && wxTaskHandle == NULL && wifiConnected) {
    unsigned long now = millis();
    bool stale = wxaPending || !wxValid || (now - wxLastOkMs) > WX_REFRESH_MS;
    bool retryOk = wxaPending || (wxLastTryMs == 0) || (now - wxLastTryMs) > (wxFailed ? WX_RETRY_MS : 10000UL);
    if (stale && retryOk) { wxaPending = false; wxStartFetch(); }
  }
  if (!wallpaperBackdrop(s)) iosBackdrop(s);   // GLASS_PANEL_V1
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  if (wxaMode == 1) wxaDrawSearch(s); else wxaDrawView(s);
  drawBack(s); drawToast(s);
}

void wxaTouch(int x, int y, bool held, bool isNew) {
  if (lvaOn(SCR_WEATHER) && lvtUse()) return;   // LVAPPS_V1
  if (!isNew) {                             // WX_HOURLY_V1: jari ditahan = geser strip per jam
    if (held && wxaHDrag && wxaMode == 0) {
      wxaHScroll += (float)(wxaHLastX - x); wxaHLastX = x;
      float mx = wxaHMax();
      if (wxaHScroll < 0) wxaHScroll = 0;
      if (wxaHScroll > mx) wxaHScroll = mx;
      needRedraw = true;
    }
    return;
  }
  wxaHDrag = false;
  bool kbOn = kbVisible && kbTarget == &wxaQuery;
  if (kbOn && y >= kbY() - 2) { kbTouch(x, y); needRedraw = true; return; }
  if (kbOn && wxaMode == 1) {                                 // SEARCH_HIST_V1
    int r = shTouch(SH_WXA, wxaQuery.c_str(), wxaQuery, x, y, 58);
    if (r == 2) { wxaCloseKb(); wxaSearch(); }
    if (r) { needRedraw = true; return; }
  }
  if (isBack(x, y)) {
    if (wxaMode == 1) { wxaCloseKb(); wxaMode = 0; needRedraw = true; } else navBack();
    return;
  }
  if (wxaMode == 1) {
    if (wxaHitGo(x, y)) { wxaCloseKb(); vibTap(); wxaSearch(); needRedraw = true; return; }
    if (wxaHitBox(x, y)) { kbTarget = &wxaQuery; kbVisible = true; kbMode = KB_LOWER; needRedraw = true; return; }
    int i = wxaRowAt(x, y);
    if (i >= 0) { vibTap(); wxaPick(i); return; }
    if (kbOn) { wxaCloseKb(); needRedraw = true; }
    return;
  }
  if (wxaHitChange(x, y)) {
    vibTap();
    wxaMode = 1; wxaN = 0; wxaSearched = false; wxaErr[0] = 0; wxaQuery = "";
    kbTarget = &wxaQuery; kbVisible = true; kbMode = KB_LOWER;
    needRedraw = true;
    return;
  }
  if (wxaHOn && x >= wxaHx && x < wxaHx + wxaHw && y >= wxaHy && y < wxaHy + wxaHh) {   // WX_HOURLY_V1: sentuh strip = mulai geser (bukan segarkan)
    wxaHDrag = true; wxaHLastX = x;
    return;
  }
  weatherRefreshNow();                      // ketuk di luar strip = segarkan
}

// LVAPPS_V1: jembatan data untuk layar LVGL
#if defined(RP_BOARD_ACCRETION_V3)
bool wxaLvWant() { return wxaMode == 0; }
void wxaLvPoll() {   // sama dengan drawWxa: ambil ulang kalau data basi
  wxLoadLoc();
  if (!wxFetching && wxTaskHandle == NULL && wifiConnected) {
    const unsigned long now = millis();
    const bool stale = wxaPending || !wxValid || (now - wxLastOkMs) > WX_REFRESH_MS;
    const bool retryOk = wxaPending || wxLastTryMs == 0 || (now - wxLastTryMs) > (wxFailed ? WX_RETRY_MS : 10000UL);
    if (stale && retryOk) { wxaPending = false; wxStartFetch(); }
  }
}
void wxaLvGet(LvaWeather& w) {
  memset(&w, 0, sizeof(w));
  w.valid = wxValid && !wxaPending;
  strlcpy(w.city, wxCity, sizeof(w.city));
  strlcpy(w.status, (wxFetching || wxaPending) ? RPTR("Memuat cuaca...") : !wifiConnected ? RPTR("WiFi belum terhubung") : RPTR("Gagal memuat cuaca"), sizeof(w.status));
  if (!w.valid) return;
  w.desc = wxDesc(wxCode);
  w.temp = wxTemp; w.feels = wxFeels; w.tmax = wxMax; w.tmin = wxMin; w.wind = wxWind;
  w.hum = wxHum; w.rain = wxRain; w.code = wxCode; w.isDay = wxIsDay;
  w.hn = wxHValid ? min(wxHN, 24) : 0;
  for (int i = 0; i < w.hn; i++) { w.ht[i] = wxHT[i]; w.hh[i] = wxHHr[i]; w.hc[i] = wxHC[i]; }
  w.dn = wxDValid ? 5 : 0;
  struct tm t; const bool clk = ntpSynced && getLocalTime(&t, 0);
  static const char* hari[7] = { "Minggu", "Senin", "Selasa", "Rabu", "Kamis", "Jumat", "Sabtu" };
  static const char* day[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
  for (int i = 0; i < w.dn; i++) {
    w.dmax[i] = wxDMax[i]; w.dmin[i] = wxDMin[i]; w.dcode[i] = wxDCode[i]; w.drain[i] = wxDRain[i];
    if (i == 0) strlcpy(w.dname[i], uiLang == LANG_ID ? "Hari ini" : "Today", sizeof(w.dname[i]));
    else if (clk) strlcpy(w.dname[i], (uiLang == LANG_ID ? hari : day)[(t.tm_wday + i) % 7], sizeof(w.dname[i]));
    else snprintf(w.dname[i], sizeof(w.dname[i]), "+%d", i);
  }
}
void wxaLvAct(int a) {
  if (a == LVA_CITY) {
    wxaMode = 1; wxaN = 0; wxaSearched = false; wxaErr[0] = 0; wxaQuery = "";
    kbTarget = &wxaQuery; kbVisible = true; kbMode = KB_LOWER;
  } else if (a == LVA_REFRESH) { wxLastTryMs = 0; wxaPending = true; }
}
#endif

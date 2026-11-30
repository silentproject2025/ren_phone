#!/usr/bin/env python3
# apply_weather_app.py -- WEATHER_APP_V1
# Jalankan dari root repo:  python3 tools/patches/apply_weather_app.py
#
#   1. Kota cuaca bisa dipilih (dulu koordinat tetap di kode). Disimpan di NVS ("wx": city/lat/lon).
#      Widget Home, baris cuaca Lock Screen, dan app Cuaca memakai kota yang sama. Zona waktu
#      sekarang "auto" (dulu Asia/Jakarta tetap).
#   2. App baru "Cuaca" (SCR_WEATHER, ikon 'x'): cuaca sekarang, prakiraan 5 hari, tombol Ganti ->
#      cari kota lewat Open-Meteo Geocoding (5 hasil). File baru: firmware/phone/weather_renphone.ino
#   3. build-firmware.yml: baris `cp` untuk file baru. Kamus bahasa: 9 pasangan baru. CHANGELOG + docs.
# Aman dijalankan ulang (cek penanda). Jika satu pola tidak cocok, TIDAK ADA berkas yang diubah.
import os, re, sys, subprocess

MARK = "WEATHER_APP_V1"
PH   = os.path.join("firmware", "phone", "phone.ino")
FT   = os.path.join("firmware", "phone", "features_renphone.ino")
WX   = os.path.join("firmware", "phone", "weather_renphone.ino")
WF   = os.path.join(".github", "workflows", "build-firmware.yml")
CL   = "CHANGELOG.md"
DOC  = os.path.join("docs", "features", "system-ui.md")
PAIRS = os.path.join("tools", "i18n_pairs.txt")

WEATHER_INO = r"""// =====================================================================
// weather_renphone.ino -- app CUACA (SCR_WEATHER)   // WEATHER_APP_V1
// =====================================================================
// * Cuaca sekarang + prakiraan 5 hari (Open-Meteo, tanpa API key). Data diambil oleh kode widget Home
//   di features_renphone.ino (wxStartFetch), jadi widget Home, baris cuaca Lock Screen, dan app ini
//   selalu memakai kota yang sama.
// * Ganti kota: ketuk "Ganti", ketik minimal 3 huruf, ketuk "Cari". Pencarian memakai Open-Meteo Geocoding
//   (geocoding-api.open-meteo.com/v1/search, 5 hasil). Pilihan disimpan di NVS ("wx": city/lat/lon).
// * Ketuk di mana saja pada layar cuaca = segarkan.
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
static char     wxaErr[40] = "";
static char     wxaQBuf[48] = "";
static int      wxaN = 0;
static char     wxaRName[WXA_MAXRES][32];
static char     wxaRReg[WXA_MAXRES][44];
static char     wxaRLat[WXA_MAXRES][16];
static char     wxaRLon[WXA_MAXRES][16];
static TaskHandle_t wxaTaskHandle = NULL;
static StackType_t* wxaTaskStack = nullptr;
static StaticTask_t wxaTaskTCB;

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
  static const char* HEX = "0123456789ABCDEF";
  size_t w = 0;
  for (; *in && w + 4 < cap; in++) {
    unsigned char c = (unsigned char)*in;
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_' || c == '.') out[w++] = (char)c;
    else { out[w++] = '%'; out[w++] = HEX[c >> 4]; out[w++] = HEX[c & 15]; }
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
  } else strlcpy(wxaErr, "WiFi belum terhubung", sizeof(wxaErr));
  if (!ok && !wxaErr[0]) strlcpy(wxaErr, "Gagal memuat cuaca", sizeof(wxaErr));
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
  wxaN = 0; wxaSearched = false; wxaErr[0] = 0; wxaBusy = true;
  BaseType_t res = createTaskPsramStack(wxaTaskFunc, "wxaTask", 12288, NULL, &wxaTaskStack, &wxaTaskTCB, &wxaTaskHandle, 1);
  if (res != pdPASS) { wxaBusy = false; wxaTaskHandle = NULL; wxaSearched = true; strlcpy(wxaErr, "Gagal memuat cuaca", sizeof(wxaErr)); }
  needRedraw = true;
}

static void wxaCloseKb() { if (kbVisible && kbTarget == &wxaQuery) { kbVisible = false; kbTarget = nullptr; } }

static void wxaPick(int i) {
  if (i < 0 || i >= wxaN) return;
  strlcpy(wxCity, wxaRName[i], sizeof(wxCity));
  strlcpy(wxLat, wxaRLat[i], sizeof(wxLat));
  strlcpy(wxLon, wxaRLon[i], sizeof(wxLon));
  wxSaveLoc();
  wxValid = false; wxDValid = false; wxLastTryMs = 0;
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
    s.setTextColor(T().subtext);
    s.setCursor(hx + (hw - (int)s.textWidth(m)) / 2, hy + hh / 2 - 4); s.print(m);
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
  if (SCR_W > SCR_H) {                      // landscape: kiri hero, kanan prakiraan
    int hw = SCR_W / 2 - 12;
    wxaDrawHero(s, 8, top, hw, bot - top);
    wxaDrawForecast(s, SCR_W / 2 + 4, top, SCR_W / 2 - 12, bot - top);
  } else {                                  // portrait: hero di atas, prakiraan di bawah
    int hh = 100;
    wxaDrawHero(s, 8, top, SCR_W - 16, hh);
    wxaDrawForecast(s, 8, top + hh + 6, SCR_W - 16, bot - (top + hh + 6));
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
  if (kbOn) drawKb(s);
}

// ---------------------------------------------------------------------
// Antarmuka app (dipanggil dari tabel apps[])
// ---------------------------------------------------------------------
void wxaEnter() {
  wxLoadLoc();
  wxaMode = 0; wxaN = 0; wxaSearched = false; wxaErr[0] = 0;
  needRedraw = true;
}

void wxaExit() {
  wxaCloseKb();
  wxaMode = 0;
}

void drawWxa(LGFX_Sprite& s) {
  wxLoadLoc();
  // ambil ulang kalau data basi, atau setelah ganti kota selagi unduhan lama masih jalan
  if (!wxFetching && wxTaskHandle == NULL && wifiConnected) {
    unsigned long now = millis();
    bool stale = wxaPending || !wxValid || (now - wxLastOkMs) > WX_REFRESH_MS;
    bool retryOk = wxaPending || (wxLastTryMs == 0) || (now - wxLastTryMs) > (wxFailed ? WX_RETRY_MS : 10000UL);
    if (stale && retryOk) { wxaPending = false; wxStartFetch(); }
  }
  if (wallpaperReady) wallpaperImg.pushSprite(&s, 0, 0); else iosBackdrop(s);
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  if (wxaMode == 1) wxaDrawSearch(s); else wxaDrawView(s);
  drawBack(s); drawToast(s);
}

void wxaTouch(int x, int y, bool held, bool isNew) {
  (void)held;
  if (!isNew) return;
  bool kbOn = kbVisible && kbTarget == &wxaQuery;
  if (kbOn && y >= kbY() - 2) { kbTouch(x, y); needRedraw = true; return; }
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
  weatherRefreshNow();                      // ketuk di mana saja = segarkan
}
"""

def rd(p):
    with open(p, encoding="utf-8", newline="") as f:
        return f.read()

def wr(p, s):
    with open(p, "w", encoding="utf-8", newline="") as f:
        f.write(s)

def sub(s, old, new, label):
    n = s.count(old)
    if n != 1:
        sys.exit("GAGAL: pola '%s' cocok %d kali (harus 1). Tidak ada berkas diubah." % (label, n))
    return s.replace(old, new)

def norm(s):
    nl = "\r\n" if "\r\n" in s else "\n"
    return s.replace("\r\n", "\n"), nl

def main():
    if os.path.exists(WX) and MARK in rd(PH):
        print("Sudah diterapkan (%s)." % MARK); return
    for p in (PH, FT, WF, CL, DOC, PAIRS):
        if not os.path.exists(p):
            sys.exit("GAGAL: %s tidak ada. Jalankan dari root repo." % p)

    # ---------- features_renphone.ino: kota dinamis + prakiraan 5 hari
    f, fnl = norm(rd(FT))
    f = sub(f,
        '#define WX_LAT_STR "-0.2254951"\n#define WX_LON_STR "100.6161293"\n',
        '#define WX_LAT_DEF "-0.2254951"   // WEATHER_APP_V1: kota bawaan; kota pilihan dibaca dari NVS ("wx")\n'
        '#define WX_LON_DEF "100.6161293"\n', "WX_LAT/LON")
    f = sub(f,
        "static StaticTask_t wxTaskTCB;\n",
        "static StaticTask_t wxTaskTCB;\n"
        "// WEATHER_APP_V1: prakiraan 5 hari + kota pilihan\n"
        "static float wxDMax[5], wxDMin[5];\n"
        "static int   wxDCode[5], wxDRain[5];\n"
        "static bool  wxDValid = false;\n"
        "static char  wxLat[16] = WX_LAT_DEF, wxLon[16] = WX_LON_DEF, wxCity[32] = \"\";\n"
        "static bool  wxLocLoaded = false;\n"
        "static void wxLoadLoc() {\n"
        "  if (wxLocLoaded) return;\n"
        "  wxLocLoaded = true;\n"
        "  Preferences p;\n"
        "  if (!p.begin(\"wx\", true)) return;\n"
        "  String la = p.getString(\"lat\", \"\"), lo = p.getString(\"lon\", \"\"), c = p.getString(\"city\", \"\");\n"
        "  p.end();\n"
        "  if (la.length() > 0 && la.length() < 16 && lo.length() > 0 && lo.length() < 16) {\n"
        "    la.toCharArray(wxLat, sizeof(wxLat)); lo.toCharArray(wxLon, sizeof(wxLon)); c.toCharArray(wxCity, sizeof(wxCity));\n"
        "  }\n"
        "}\n"
        "static void wxSaveLoc() {\n"
        "  Preferences p;\n"
        "  if (!p.begin(\"wx\", false)) return;\n"
        "  p.putString(\"city\", wxCity); p.putString(\"lat\", wxLat); p.putString(\"lon\", wxLon);\n"
        "  p.end();\n"
        "}\n", "wxTaskTCB")
    f = sub(f,
        "static bool wxParse(const String& body) {\n",
        "static int wxArrN(const String& js, int from, const char* key, float* out, int n) {   // WEATHER_APP_V1\n"
        "  String k = String(\"\\\"\") + key + \"\\\":[\";\n"
        "  int p = js.indexOf(k, from);\n"
        "  if (p < 0) return 0;\n"
        "  p += k.length();\n"
        "  int L = (int)js.length(), cnt = 0;\n"
        "  while (cnt < n && p < L) {\n"
        "    int e = p;\n"
        "    while (e < L) { char c = js.charAt(e); if (c == ',' || c == ']') break; e++; }\n"
        "    if (e <= p) break;\n"
        "    out[cnt++] = js.substring(p, e).toFloat();\n"
        "    if (e >= L || js.charAt(e) == ']') break;\n"
        "    p = e + 1;\n"
        "  }\n"
        "  return cnt;\n"
        "}\n\n"
        "static bool wxParse(const String& body) {\n", "wxParse")
    f = sub(f,
        '  if (wxNum(body, day, "precipitation_probability_max", true, &v)) wxRain = (int)(v + 0.5f);\n  return true;\n',
        '  if (wxNum(body, day, "precipitation_probability_max", true, &v)) wxRain = (int)(v + 0.5f);\n'
        '  {   // WEATHER_APP_V1: prakiraan 5 hari\n'
        '    float mx[5], mn[5], cd[5], rn[5] = {0, 0, 0, 0, 0};\n'
        '    int a = wxArrN(body, day, "temperature_2m_max", mx, 5);\n'
        '    int b = wxArrN(body, day, "temperature_2m_min", mn, 5);\n'
        '    int c = wxArrN(body, day, "weather_code", cd, 5);\n'
        '    wxArrN(body, day, "precipitation_probability_max", rn, 5);\n'
        '    wxDValid = (a >= 5 && b >= 5 && c >= 5);\n'
        '    if (wxDValid) for (int i = 0; i < 5; i++) { wxDMax[i] = mx[i]; wxDMin[i] = mn[i]; wxDCode[i] = (int)(cd[i] + 0.5f); wxDRain[i] = (int)(rn[i] + 0.5f); }\n'
        '  }\n'
        '  return true;\n', "wxParse akhir")
    f = sub(f,
        '    String url = String("https://api.open-meteo.com/v1/forecast?latitude=" WX_LAT_STR "&longitude=" WX_LON_STR\n',
        '    String url = String("https://api.open-meteo.com/v1/forecast?latitude=") + wxLat + "&longitude=" + wxLon +\n', "url 1")
    f = sub(f,
        '"&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max"\n',
        '"&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max,weather_code"\n', "url daily")
    f = sub(f,
        '"&timezone=Asia%2FJakarta&forecast_days=1");\n',
        '"&timezone=auto&forecast_days=5";\n', "url tz")
    f = sub(f,
        "static void wxStartFetch() {\n  if (wxTaskHandle != NULL || wxFetching) return;\n",
        "static void wxStartFetch() {\n  wxLoadLoc();   // WEATHER_APP_V1\n  if (wxTaskHandle != NULL || wxFetching) return;\n", "wxStartFetch")

    # ---------- phone.ino: enum, prototipe, apps[], ikon
    p, pnl = norm(rd(PH))
    p = sub(p, "              SCR_THEME };\n",
        "              SCR_THEME,\n"
        "              // Cuaca: prakiraan 5 hari + pilih kota -- lihat weather_renphone.ino  // WEATHER_APP_V1\n"
        "              SCR_WEATHER };\n", "enum")
    p = sub(p,
        "void thEnter(); void thExit(); void drawTheme(LGFX_Sprite&); void themeTouch(int,int,bool,bool); void thLoopTick();\n",
        "void thEnter(); void thExit(); void drawTheme(LGFX_Sprite&); void themeTouch(int,int,bool,bool); void thLoopTick();\n"
        "void wxaEnter(); void wxaExit(); void drawWxa(LGFX_Sprite&); void wxaTouch(int,int,bool,bool);   // WEATHER_APP_V1\n", "proto")
    p = sub(p,
        "  { \"Wallpaper\", 'W', 0, thEnter, thExit, drawTheme, themeTouch, SCR_THEME },\n};\n",
        "  { \"Wallpaper\", 'W', 0, thEnter, thExit, drawTheme, themeTouch, SCR_THEME },\n"
        "  // ---- Cuaca: cuaca sekarang + prakiraan 5 hari, kota bisa dipilih ----  // WEATHER_APP_V1\n"
        "  { \"Cuaca\", 'x', 0, wxaEnter, wxaExit, drawWxa, wxaTouch, SCR_WEATHER },\n};\n", "apps[]")
    p = sub(p, "#define APP_COUNT (47 - RP_NASA_N)", "#define APP_COUNT (48 - RP_NASA_N)", "APP_COUNT")
    p = sub(p, "    case 'b': { // Buku: dua halaman terbuka + garis teks\n",
        "    case 'x': { // WEATHER_APP_V1: Cuaca: matahari di belakang awan\n"
        "      int rr=max(8,r-6);\n"
        "      nyxAaCircle(s, cx+rr/3, cy-rr/3, rr*2/3, ic);\n"
        "      for(int pass=0;pass<2;pass++){\n"
        "        int g=(pass==0)?2:0; uint16_t col=(pass==0)?bgCircle:ic;\n"
        "        nyxAaCircle(s, cx-rr/2, cy+rr/4, rr/2+g, col);\n"
        "        nyxAaCircle(s, cx+rr/6, cy,      rr*3/5+g, col);\n"
        "        s.fillRect(cx-rr/2, cy+rr/4-g, rr*5/4, rr/2+2*g, col);\n"
        "      }\n"
        "      break;\n"
        "    }\n"
        "    case 'b': { // Buku: dua halaman terbuka + garis teks\n", "ikon")

    # ---------- workflow
    w, wnl = norm(rd(WF))
    m = re.search(r"^( *)cp firmware/phone/factory_renphone\.ino build_sketch/.*$", w, re.M)
    if not m:
        sys.exit("GAGAL: baris cp factory_renphone.ino tidak ketemu di %s. Tidak ada berkas diubah." % WF)
    if "weather_renphone.ino" in w:
        sys.exit("GAGAL: weather_renphone.ino sudah ada di workflow tapi penanda belum. Periksa manual.")
    w = w[:m.end()] + "\n" + m.group(1) + "cp firmware/phone/weather_renphone.ino build_sketch/   # WEATHER_APP_V1: app Cuaca" + w[m.end():]

    # ---------- kamus bahasa
    pr, prnl = norm(rd(PAIRS))
    new_pairs = [("Terasa", "Feels like"), ("Lembap", "Humidity"), ("Angin", "Wind"), ("Hujan", "Rain"),
                 ("Cari kota", "Search city"), ("Ketik minimal 3 huruf", "Type at least 3 letters"),
                 ("Memori belum cukup", "Not enough memory"), ("Gagal memuat cuaca", "Failed to load weather"),
                 ("Cuaca", "Weather")]
    add = ["# --- Cuaca (WEATHER_APP_V1) ---"]
    have = set(l.split(" ::: ")[0] for l in pr.split("\n") if " ::: " in l and not l.startswith("#"))
    for k, v in new_pairs:
        if k not in have:
            add.append("%s ::: %s" % (k, v))
    pr = pr.rstrip("\n") + "\n" + "\n".join(add) + "\n"

    # ---------- changelog + docs
    c, cnl = norm(rd(CL))
    c = sub(c, "## Unreleased\n",
        "## Unreleased\n"
        "- New: Weather app and a city you can choose (WEATHER_APP_V1). Before, the weather location was fixed in the code. Now *Cuaca* "
        "shows the current weather and a 5-day forecast; *Ganti* searches a city by name (Open-Meteo Geocoding, 5 results, type at least 3 letters) "
        "and the choice is saved in NVS (`wx`: city, lat, lon). The Home weather card and the Lock Screen weather line use the same city. "
        "The forecast timezone is now `auto` (was `Asia/Jakarta`). New file `weather_renphone.ino` (registered in `build-firmware.yml`), "
        "new `SCR_WEATHER` and `apps[]` entry (`APP_COUNT` 47 -> 48), icon symbol `x`, 9 new translation pairs. "
        "Not yet compiled or tested on a device.\n", "changelog")
    d, dnl = norm(rd(DOC))
    d = d.rstrip("\n") + (
        "\n\n## Weather app and city (WEATHER_APP_V1) `BETA`\n\n"
        "Not yet compiled on the real build or tested on a device.\n\n"
        "The **Cuaca** app shows the current weather (temperature, condition, feels-like, humidity, wind, rain chance) and a 5-day forecast "
        "(Open-Meteo, no API key). Tap anywhere to refresh. **Ganti** opens a city search: type at least 3 letters, tap **Cari**, then tap a "
        "result. The city is saved in NVS (`wx`: `city`, `lat`, `lon`) and is also used by the Home weather card and the Lock Screen weather "
        "line. Without a saved city the old default coordinates are used. Names are shown in plain ASCII (accented letters are dropped).\n")

    # ---------- tulis semua (hanya setelah semua pola cocok)
    wr(WX, WEATHER_INO.replace("\r\n", "\n"))
    wr(FT, f.replace("\n", fnl)); wr(PH, p.replace("\n", pnl)); wr(WF, w.replace("\n", wnl))
    wr(PAIRS, pr.replace("\n", prnl)); wr(CL, c.replace("\n", cnl)); wr(DOC, d.replace("\n", dnl))
    gen = os.path.join("tools", "gen_i18n.py")
    if os.path.exists(gen):
        subprocess.run([sys.executable, gen], check=False)
    print("OK: %s diterapkan." % MARK)

main()

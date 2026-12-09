// =====================================================================
// langit_renphone.ino -- app LANGIT MALAM (SCR_LANGIT, ikon '%').   // LANGIT_V1
// Peta langit di atas kota pilihanmu (lokasi app Cuaca): bintang terang, garis rasi, Matahari, Bulan, dan planet.
// Tanpa internet; semua dihitung di perangkat dari jam NTP (langit_core.h, teruji di PC: tests/langit/run.sh).
//   * Utara di atas, TIMUR DI KIRI (seperti memandang ke atas). Pusat lingkaran = tepat di atas kepala, tepi = cakrawala.
//   * Ketuk bintang/planet untuk melihat namanya, tinggi, dan arahnya. Tombol di bawah menggeser waktu (jam) untuk melihat
//     langit nanti atau tadi; "Sekarang" kembali ke waktu nyata.
//   * Ketelitian ~1 derajat untuk planet & Bulan (lihat langit_core.h). Cocok untuk menemukan "bintang terang itu apa?", bukan navigasi.
// ATURAN PROYEK: fungsi publik hanya bertipe primitif; layout dari SCR_W/SCR_H (landscape & portrait).
// =====================================================================
#include "langit_core.h"

#define LNG_NBTN 5

static int    lngOffMin = 0;                       // geser waktu (menit)
static int    lngSelKind = -1, lngSelIdx = -1;     // 0 bintang | 1 benda tata surya
static unsigned long lngTickMs = 0;
static int    lngCx = 0, lngCy = 0, lngR = 0;      // lingkaran langit
static int    lngColX = 0, lngColW = 0, lngInfoY = 0, lngBtnY = 0;
static int    lngSx[LG_NSTARS], lngSy[LG_NSTARS];
static bool   lngSv[LG_NSTARS];
static double lngStAlt[LG_NSTARS], lngStAz[LG_NSTARS];
static int    lngBx[LG_NBODY], lngBy[LG_NBODY];
static bool   lngBv[LG_NBODY];
static double lngBAlt[LG_NBODY], lngBAz[LG_NBODY];
static double lngLat = -6.2, lngLon = 106.8;

static uint16_t lngRgb(int r, int g, int b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }
static uint16_t lngMix(uint16_t a, uint16_t b, int t255) { return blend565(a, b, (uint8_t)(t255 < 0 ? 0 : (t255 > 255 ? 255 : t255))); }

static uint32_t lngNow() {
  if (!ntpSynced) return 0;
  time_t t = time(nullptr);
  return t > 1600000000 ? (uint32_t)t : 0;
}

static void lngLayout() {
  const bool land = SCR_W > SCR_H;
  const int y0 = 62, y1 = backY() - 4;
  lngBtnY = backY() - 34;
  if (land) {
    lngR = (y1 - y0 - 20) / 2;
    if (lngR > (SCR_W / 2 - 150)) lngR = SCR_W / 2 - 150;
    if (lngR < 40) lngR = 40;
    lngCx = 14 + lngR; lngCy = (y0 + y1) / 2;
    lngColX = lngCx + lngR + 18; lngColW = SCR_W - 8 - lngColX; lngInfoY = y0 + 6;
  } else {
    lngInfoY = lngBtnY - 52;
    int availH = (lngInfoY - 4) - y0;
    lngR = availH / 2 - 10;
    if (lngR > (SCR_W - 28) / 2) lngR = (SCR_W - 28) / 2;
    if (lngR < 40) lngR = 40;
    lngCx = SCR_W / 2; lngCy = y0 + availH / 2;
    lngColX = 8; lngColW = SCR_W - 16;
  }
}
static void lngBtnRect(int i, int* x, int* y, int* w, int* h) {
  int gap = 4, bw = (lngColW - gap * (LNG_NBTN - 1)) / LNG_NBTN;
  *x = lngColX + i * (bw + gap); *y = lngBtnY; *w = bw; *h = 26;
}
static const char* lngBtnLabel(int i) {
  switch (i) {
    case 0:  return "<<";
    case 1:  return "<";
    case 2:  return RPTR("Sekarang");
    case 3:  return ">";
    default: return ">>";
  }
}
static int lngBtnDelta(int i) { static const int d[LNG_NBTN] = { -360, -60, 0, 60, 360 }; return d[i]; }

static uint16_t lngBodyColor(int id) {
  switch (id) {
    case LG_SUN:     return lngRgb(255, 220, 90);
    case LG_MOON:    return lngRgb(235, 235, 220);
    case LG_MERCURY: return lngRgb(200, 195, 185);
    case LG_VENUS:   return lngRgb(255, 250, 215);
    case LG_MARS:    return lngRgb(255, 120, 80);
    case LG_JUPITER: return lngRgb(255, 220, 170);
    default:         return lngRgb(235, 215, 150);
  }
}
static const char* lngBodyName(int id) {
  switch (id) {
    case LG_SUN:     return RPTR("Matahari");
    case LG_MOON:    return RPTR("Bulan");
    case LG_MERCURY: return RPTR("Merkurius");
    case LG_VENUS:   return "Venus";
    case LG_MARS:    return "Mars";
    case LG_JUPITER: return "Jupiter";
    default:         return RPTR("Saturnus");
  }
}

// Hitung posisi semua objek untuk waktu t (epoch UTC) dan simpan titik layarnya.
static double lngCompute(int64_t t) {
  double jd = lgJd(t);
  for (int i = 0; i < LG_NSTARS; i++) {
    double ra, dec;
    lgPrecess(LG_STARS[i].ra, LG_STARS[i].dec, jd, &ra, &dec);
    lgAltAz(ra, dec, lngLat, lngLon, jd, &lngStAlt[i], &lngStAz[i]);
    lngSv[i] = lgProject(lngStAlt[i], lngStAz[i], 0.0, lngR, lngCx, lngCy, &lngSx[i], &lngSy[i]);
  }
  for (int b = 0; b < LG_NBODY; b++) {
    double ra, dec, dist;
    lgBody(b, jd, &ra, &dec, &dist);
    lgAltAz(ra, dec, lngLat, lngLon, jd, &lngBAlt[b], &lngBAz[b]);
    if (b == LG_MOON) lngBAlt[b] -= lgMoonParallaxDeg(dist, lngBAlt[b]);
    lngBv[b] = lgProject(lngBAlt[b], lngBAz[b], -0.5, lngR, lngCx, lngCy, &lngBx[b], &lngBy[b]);
  }
  return jd;
}

static void lngDrawSky(LGFX_Sprite& s, double jd) {
  double sunAlt = lngBAlt[LG_SUN];
  double f = (sunAlt + 12.0) / 18.0; if (f < 0) f = 0; if (f > 1) f = 1;           // 0 malam .. 1 siang
  uint16_t night = lngRgb(4, 7, 22), twi = lngRgb(30, 50, 110), day = lngRgb(70, 130, 200);
  uint16_t sky = (f < 0.5) ? lngMix(night, twi, (int)(f * 2 * 255)) : lngMix(twi, day, (int)((f - 0.5) * 2 * 255));
  s.fillCircle(lngCx, lngCy, lngR, sky);
  uint16_t ring = lngMix(sky, lngRgb(160, 180, 220), 70);
  s.drawCircle(lngCx, lngCy, lngR * 2 / 3, ring);                                    // tinggi 30 derajat
  s.drawCircle(lngCx, lngCy, lngR / 3, ring);                                        // tinggi 60 derajat
  s.drawFastHLine(lngCx - lngR, lngCy, 2 * lngR, ring);
  s.drawFastVLine(lngCx, lngCy - lngR, 2 * lngR, ring);
  s.drawCircle(lngCx, lngCy, lngR, lngMix(sky, lngRgb(200, 215, 255), 150));
  s.drawCircle(lngCx, lngCy, lngR + 1, T().divider);
  // arah mata angin (Timur di kiri)
  s.setTextColor(T().subtext);
  s.setCursor(lngCx - 3, lngCy - lngR - 11); s.print("N");
  s.setCursor(lngCx - 3, lngCy + lngR + 4);  s.print("S");
  s.setCursor(lngCx - lngR - 10, lngCy - 3); s.print("E");
  s.setCursor(lngCx + lngR + 5, lngCy - 3);  s.print("W");
  if (f > 0.9) return;                                                               // siang: bintang tak terlihat
  uint16_t lineC = lngMix(sky, lngRgb(120, 150, 220), 90);
  for (int i = 0; i < LG_NLINES; i++) {
    int a = LG_LINES[i][0], b = LG_LINES[i][1];
    if (lngSv[a] && lngSv[b]) s.drawLine(lngSx[a], lngSy[a], lngSx[b], lngSy[b], lineC);
  }
  double fade = f > 0.5 ? (1.5 - (f - 0.5) * 2) : 9.0;                               // senja: hanya bintang terang
  for (int i = 0; i < LG_NSTARS; i++) {
    if (!lngSv[i] || LG_STARS[i].mag > fade + 1.5) continue;
    float m = LG_STARS[i].mag;
    int inten = 255 - (int)((m + 1.5f) * 28); if (inten < 120) inten = 120;
    uint16_t c = lngRgb(inten, inten, inten > 235 ? 255 : inten + 15);
    if (i == 14 || i == 9) c = lngRgb(255, 170, 130);                                // Antares, Betelgeuse: kemerahan
    int x = lngSx[i], y = lngSy[i];
    if (m < 0.5f) { s.fillCircle(x, y, 3, c); s.drawCircle(x, y, 4, lngMix(sky, c, 90)); }
    else if (m < 1.5f) s.fillCircle(x, y, 2, c);
    else if (m < 2.5f) s.fillCircle(x, y, 1, c);
    else s.drawPixel(x, y, c);
    if (m < 1.3f) { s.setTextColor(lngMix(sky, lngRgb(200, 215, 255), 190)); s.setCursor(x + 5, y - 3); s.print(LG_STARS[i].name); }
  }
}
static void lngDrawBodies(LGFX_Sprite& s) {
  for (int b = 0; b < LG_NBODY; b++) {
    if (!lngBv[b]) continue;
    int x = lngBx[b], y = lngBy[b]; uint16_t c = lngBodyColor(b);
    if (b == LG_SUN)       { s.fillCircle(x, y, 6, c); s.drawCircle(x, y, 8, lngMix(T().bg, c, 120)); }
    else if (b == LG_MOON) { s.fillCircle(x, y, 5, c); s.drawCircle(x, y, 6, lngMix(T().bg, c, 100)); }
    else if (b == LG_MERCURY) s.fillCircle(x, y, 2, c);
    else                   s.fillCircle(x, y, 3, c);
    s.setTextColor(c); s.setCursor(x + 9, y - 3); s.print(lngBodyName(b));
  }
  if (lngSelKind >= 0) {
    int x = 0, y = 0; bool ok = false;
    if (lngSelKind == 0 && lngSelIdx >= 0 && lngSelIdx < LG_NSTARS && lngSv[lngSelIdx]) { x = lngSx[lngSelIdx]; y = lngSy[lngSelIdx]; ok = true; }
    if (lngSelKind == 1 && lngSelIdx >= 0 && lngSelIdx < LG_NBODY && lngBv[lngSelIdx]) { x = lngBx[lngSelIdx]; y = lngBy[lngSelIdx]; ok = true; }
    if (ok) s.drawCircle(x, y, 10, T().accent);
  }
}

static void lngDrawInfo(LGFX_Sprite& s, double jd, int64_t t) {
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  int x = lngColX + 2, y = lngInfoY; char b[96];
  // baris 1: objek terpilih
  if (lngSelKind == 0 && lngSelIdx >= 0 && lngSelIdx < LG_NSTARS) {
    snprintf(b, sizeof(b), "%s  mag %.1f", LG_STARS[lngSelIdx].name, (double)LG_STARS[lngSelIdx].mag);
    s.setTextColor(T().text); s.setCursor(x, y); s.print(b);
    snprintf(b, sizeof(b), "%s %d  %s %d", RPTR("tinggi"), (int)lround(lngStAlt[lngSelIdx]), RPTR("azimut"), (int)lround(lngStAz[lngSelIdx]));
    s.setTextColor(lngStAlt[lngSelIdx] >= 0 ? T().accent : T().subtext); s.setCursor(x, y + 11); s.print(b);
  } else if (lngSelKind == 1 && lngSelIdx >= 0 && lngSelIdx < LG_NBODY) {
    s.setTextColor(T().text); s.setCursor(x, y); s.print(lngBodyName(lngSelIdx));
    snprintf(b, sizeof(b), "%s %d  %s %d", RPTR("tinggi"), (int)lround(lngBAlt[lngSelIdx]), RPTR("azimut"), (int)lround(lngBAz[lngSelIdx]));
    s.setTextColor(lngBAlt[lngSelIdx] >= 0 ? T().accent : T().subtext); s.setCursor(x, y + 11); s.print(b);
  } else {
    s.setTextColor(T().text); s.setCursor(x, y); s.print(RPTR("Ketuk bintang atau planet"));
    double sa = lngBAlt[LG_SUN];
    s.setTextColor(T().subtext); s.setCursor(x, y + 11);
    s.print(sa > 0 ? RPTR("Siang hari: bintang tidak terlihat") : (sa > -12 ? RPTR("Senja: hanya yang terang terlihat") : RPTR("Malam: langit gelap")));
  }
  // baris 3: Bulan; baris 4: waktu & tagline
  snprintf(b, sizeof(b), "%s %d%% %s", RPTR("Bulan"), (int)lround(lgMoonLit(jd) * 100.0), RPTR("terang"));
  s.setTextColor(T().subtext); s.setCursor(x, y + 22); s.print(b);
  s.setCursor(x, y + 33); s.print(RPTR("Langit yang sama di atas semua orang."));
  (void)t;
}

void lngEnter() {
  wxLoadLoc();
  lngOffMin = 0; lngSelKind = -1; lngSelIdx = -1;
  needRedraw = true;
}
void lngExit() {}

void drawLng(LGFX_Sprite& s) {
  if (wallpaperReady) wallpaperImg.pushSprite(&s, 0, 0); else iosBackdrop(s);
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  lngLayout();
  // header
  drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  iosTitle(s, 10, 26, RPTR("Langit Malam"));
  uint32_t now = lngNow();
  if (!now) {
    s.setTextColor(T().danger);
    const char* m = RPTR("Menunggu jam sinkron (WiFi)...");
    s.setCursor((SCR_W - (int)s.textWidth(m)) / 2, SCR_H / 2 - 4); s.print(m);
    drawBack(s); drawToast(s);
    return;
  }
  lngLat = atof(wxLat); lngLon = atof(wxLon);
  int64_t t = (int64_t)now + (int64_t)lngOffMin * 60;
  double jd = lngCompute(t);
  { // kota + jam lokal di kanan header
    int64_t loc = t + GMT_OFFSET + DST_OFFSET; int32_t day = dcDayOf(loc); int sec = (int)(loc - (int64_t)day * 86400);
    char hb[48], dd[12]; dcFmtDate(day, dd, sizeof(dd));
    if (lngOffMin) snprintf(hb, sizeof(hb), "%s %02d:%02d %+dh", wxCity[0] ? wxCity : "", sec / 3600, (sec / 60) % 60, lngOffMin / 60);
    else snprintf(hb, sizeof(hb), "%s %02d:%02d", wxCity[0] ? wxCity : "", sec / 3600, (sec / 60) % 60);
    s.setTextColor(T().subtext); s.setCursor(SCR_W - 10 - (int)s.textWidth(hb), 28); s.print(hb);
    s.setCursor(SCR_W - 10 - (int)s.textWidth(dd), 40); s.print(dd);
  }
  lngDrawSky(s, jd);
  lngDrawBodies(s);
  lngDrawInfo(s, jd, t);
  for (int i = 0; i < LNG_NBTN; i++) {
    int x, y, w, h; lngBtnRect(i, &x, &y, &w, &h);
    bool on = (i == 2 && lngOffMin == 0);
    nyxAaRR(s, x, y, w, h, 13, on ? T().accent : blend565(T().bg, T().text, 28));
    const char* l = lngBtnLabel(i);
    s.setTextColor(on ? T().bg : T().text);
    s.setCursor(x + (w - (int)s.textWidth(l)) / 2, y + 9); s.print(l);
  }
  drawBack(s); drawToast(s);
}

void lngTouch(int x, int y, bool held, bool isNew) {
  (void)held;
  if (!isNew) return;
  if (isBack(x, y)) { navBack(); return; }
  lngLayout();
  for (int i = 0; i < LNG_NBTN; i++) {
    int bx, by, bw, bh; lngBtnRect(i, &bx, &by, &bw, &bh);
    if (x >= bx && x < bx + bw && y >= by && y < by + bh) {
      vibTap();
      if (i == 2) lngOffMin = 0; else lngOffMin += lngBtnDelta(i);
      if (lngOffMin > 60 * 24 * 30) lngOffMin = 60 * 24 * 30;
      if (lngOffMin < -60 * 24 * 30) lngOffMin = -60 * 24 * 30;
      needRedraw = true;
      return;
    }
  }
  int dx = x - lngCx, dy = y - lngCy;
  if (dx * dx + dy * dy <= (lngR + 10) * (lngR + 10)) {                      // ketuk di langit: pilih objek terdekat
    int bestKind = -1, bestIdx = -1; int bestD = 15 * 15;
    for (int b = 0; b < LG_NBODY; b++) if (lngBv[b]) { int ex = x - lngBx[b], ey = y - lngBy[b], d = ex * ex + ey * ey; if (d < bestD) { bestD = d; bestKind = 1; bestIdx = b; } }
    if (bestKind < 0) {
      bestD = 12 * 12;
      for (int i = 0; i < LG_NSTARS; i++) if (lngSv[i]) { int ex = x - lngSx[i], ey = y - lngSy[i], d = ex * ex + ey * ey; if (d < bestD) { bestD = d; bestKind = 0; bestIdx = i; } }
    }
    lngSelKind = bestKind; lngSelIdx = bestIdx;
    if (bestKind >= 0) vibTap();
    needRedraw = true;
  }
}

// dipanggil tiap putaran loop dari featuresLoopPoll(): langit bergerak pelan, cukup segarkan tiap 15 detik saat app terbuka
void lngPoll() {
  if (curScreen() != SCR_LANGIT || locked || gameModeActive || lngOffMin != 0) return;
  unsigned long ms = millis();
  if (ms - lngTickMs >= 15000UL) { lngTickMs = ms; needRedraw = true; }
}

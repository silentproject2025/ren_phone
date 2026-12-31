// =====================================================================
// langit_renphone.ino -- app LANGIT MALAM (SCR_LANGIT, ikon '%').   // LANGIT_V1 + LANGIT_V2
// Peta langit di atas kota pilihanmu (lokasi app Cuaca): ~90 bintang terang, garis rasi, Matahari, Bulan, Merkurius..Saturnus, pita Bima Sakti.
// Tanpa internet; semua dihitung di perangkat dari jam NTP (langit_core.h, teruji di PC: tests/langit/run.sh).
//   * Tiga tampilan (tombol di bilah bawah, ketuk "=" di pojok kanan bawah):
//       Arahkan : layar penuh, peta mengikuti arah HP lewat sensor gerak (akselerometer + giro). Angkat HP ke langit sungguhan.
//                 Naik/turun dan miring tepat dari gravitasi. Arah mata angin hanya dari giro (tak ada kompas) jadi pelan-pelan hanyut:
//                 geser jari kiri/kanan untuk mengoreksi, atau pilih sebuah benda lalu arahkan tengah layar ke sana dan ketuk "Sejajar".
//       Geser   : layar penuh, digeser dengan jari (tanpa sensor).
//       Peta    : seluruh langit satu lingkaran: Utara di atas, TIMUR DI KIRI, pusat = tepat di atas kepala.
//   * Langit hidup: bintang berkelip (mati saat Hemat Baterai), bintang jatuh sesekali, pita Bima Sakti, warna cakrawala berubah saat senja,
//     Bulan digambar sesuai fasenya.
//   * Ketuk benda: kartu kecil berisi jarak, rasi, terbit/terbenam, dan satu fakta. "Malam ini" merangkum apa yang terlihat.
//   * Bilah bawah juga menggeser waktu (jam) untuk melihat langit nanti atau tadi; "Sekarang" kembali ke waktu nyata.
//   * Ketelitian ~1 derajat untuk planet & Bulan (lihat langit_core.h). Cocok untuk "bintang terang itu apa?", bukan navigasi.
// Auto-rotate dimatikan selama app terbuka (mendongak ke langit akan memutar layar) dan dikembalikan saat keluar.
// ATURAN PROYEK: fungsi publik hanya bertipe primitif; tanda tangan fungsi tidak memakai tipe struct sendiri (pembuat prototipe Arduino);
// layout dari SCR_W/SCR_H (landscape & portrait).
// =====================================================================
#include "daycal_core.h"
#include "langit_core.h"

extern bool mpuReady;                                  // phone.ino
extern float mpuAx, mpuAy, mpuAz, mpuGx, mpuGy, mpuGz;
extern uint32_t mpuSeq, mpuSeqMs;                      // LANGIT_V2: nomor & waktu sampel sensor terakhir (diisi mpuUpdate)
extern bool autoRotateEnabled;
extern bool batSaverOn;

#define LNG_MW_N     72
#define LNG_M_AIM    0
#define LNG_M_PAN    1
#define LNG_M_MAP    2
#define LNG_CARD_NONE 0
#define LNG_CARD_OBJ  1
#define LNG_CARD_TON  2
#define LNG_CARD_LST  4                                  // daftar "Cari objek"
#define LNG_LST_ROW   24

// ---- keadaan tampilan
static int      lngMode = LNG_M_MAP;
static LgAhrs   lngAhrs;
static bool     lngAutoOn = false;                             // LANGIT_AUTOALIGN_V1: menunggu HP diam menghadap benda terpilih
static int      lngAutoSteady = 0;
static uint32_t lngAutoSeq = 0;
static unsigned long lngAutoMs = 0;
static LgMap    lngMapS;
static bool     lngMapLand = false, lngAhrsLive = false, lngMapOkSeen = false, lngMapFrozen = false;
static uint32_t lngSeen = 0, lngSampMs = 0;
static float    lngPanAz = 0, lngPanAlt = 35, lngFov = 65;
static int      lngOffMin = 0;
static int      lngSelKind = -1, lngSelIdx = -1;               // 0 bintang | 1 benda tata surya
static bool     lngLines = true, lngBar = false, lngRotHeld = false, lngRotSaved = true;
static uint8_t  lngCard = LNG_CARD_NONE;
static unsigned long lngTickMs = 0, lngEnterMs = 0;
static LgCam    lngCam;                                        // kamera frame ini (mode Arahkan/Geser)
static LgAhrs   lngViewA;                                      // orientasi yang digambar: prediksi + diredam dari lngAhrs (gerak halus)
static bool     lngViewLive = false;
static float    lngW[3] = { 0, 0, 0 };                         // laju sudut terkoreksi sampel terakhir (rad/s, sistem layar)
static float    lngLstScroll = 0;
static int      lngCx = 0, lngCy = 0, lngR = 0;                // lingkaran langit (mode Peta)

// ---- posisi (dihitung ulang tiap ~1,5 detik atau saat waktu digeser; per frame hanya proyeksi)
static LgV3   lngStV[LG_NSTARS] EXT_RAM_BSS_ATTR;
static float  lngStAlt[LG_NSTARS] EXT_RAM_BSS_ATTR, lngStAz[LG_NSTARS] EXT_RAM_BSS_ATTR;
static double lngStRa[LG_NSTARS] EXT_RAM_BSS_ATTR, lngStDec[LG_NSTARS] EXT_RAM_BSS_ATTR;
static double lngPrecJd = 0;
EXT_RAM_BSS_ATTR static LgV3   lngBV[LG_NBODY];
EXT_RAM_BSS_ATTR static float  lngBAlt[LG_NBODY], lngBAz[LG_NBODY], lngBDist[LG_NBODY];
static LgV3   lngMwV[LNG_MW_N] EXT_RAM_BSS_ATTR;
static float  lngMwAlt[LNG_MW_N] EXT_RAM_BSS_ATTR, lngMwAz[LNG_MW_N] EXT_RAM_BSS_ATTR, lngMwB[LNG_MW_N] EXT_RAM_BSS_ATTR;
static double lngMwRa[LNG_MW_N] EXT_RAM_BSS_ATTR, lngMwDec[LNG_MW_N] EXT_RAM_BSS_ATTR;
static bool   lngMwOk = false;
static double lngJd = 0, lngLat = -6.2, lngLon = 106.8;
static int    lngCompOff = 0x7fffffff;
static unsigned long lngCompMs = 0;
static int32_t lngTodayDay = 0;

// ---- titik layar frame ini (untuk memilih dengan ketukan)
static int    lngSx[LG_NSTARS] EXT_RAM_BSS_ATTR, lngSy[LG_NSTARS] EXT_RAM_BSS_ATTR;
static bool   lngSv[LG_NSTARS] EXT_RAM_BSS_ATTR;
EXT_RAM_BSS_ATTR static int    lngBx[LG_NBODY], lngBy[LG_NBODY];
static bool   lngBv[LG_NBODY];

// ---- warna langit frame ini
static float    lngDay = 0;                                    // 0 malam .. 1 siang
static uint16_t lngSkyC = 0;

// ---- terbit/terbenam benda terpilih (cache)
static int      lngRsKind = -1, lngRsIdx = -1, lngRsState = 0;
static int64_t  lngRsKey = -1;
static double   lngRsRise = 0, lngRsSet = 0;

// ---- ringkasan "Malam ini"
static char     lngTn[5][76] EXT_RAM_BSS_ATTR;   // PSRAM_MOVE_V2
static int64_t  lngTnKey = -1;
static char     lngTnWhen[16];

// ---- bintang jatuh
static bool     lngMetOn = false;
static unsigned long lngMetT0 = 0, lngMetNext = 0;
static float    lngMetX = 0, lngMetY = 0, lngMetDx = 0, lngMetDy = 0, lngMetLen = 0;

// ---- sentuhan
static bool     lngDown = false, lngMoved = false, lngDragOk = false;
static int      lngP0x = 0, lngP0y = 0;                                // LANGIT_PINCH_V1: posisi jari pertama
static bool     lngPinch = false;                                      // LANGIT_PINCH_V1: sedang cubit 2 jari
static float    lngPinchD0 = 1, lngPinchFov0 = 65;                     // LANGIT_PINCH_V1: jarak & FOV saat cubit mulai
static int      lngX0 = 0, lngY0 = 0, lngLx = 0, lngLy = 0;

static uint16_t lngRgb(int r, int g, int b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }
static uint16_t lngMix(uint16_t a, uint16_t b, int t255) { return blend565(a, b, (uint8_t)(t255 < 0 ? 0 : (t255 > 255 ? 255 : t255))); }

// ---------------------------------------------------------------- LANGIT_AA_V1 / LANGIT_SMOOTH_V1: anti-alias & gerak halus
// LANGIT_AA_V1 helpers begin
bool mpuReadRaw();                                                     // phone.ino
static float    lngCost = 0.0f;                                        // rata-rata ms menggambar satu frame (tanpa pushSprite)
static bool     lngLite = false;                                       // frame terlalu berat: AA garis & cahaya lembut dimatikan sementara
static float    lngStXf[LG_NSTARS] EXT_RAM_BSS_ATTR, lngStYf[LG_NSTARS] EXT_RAM_BSS_ATTR;                // posisi bintang sub-piksel frame ini
EXT_RAM_BSS_ATTR static float    lngBXf[LG_NBODY], lngBYf[LG_NBODY];                    // posisi benda tata surya sub-piksel frame ini
static float    lngFovT = 65.0f;                                       // FOV tujuan: zoom tombol +/- berlari halus menuju nilai ini
static bool     lngInOn = false;                                       // inersia geser (mode Geser)
static float    lngInVx = 0, lngInVy = 0, lngDVx = 0, lngDVy = 0;      // kecepatan jari (px/detik)
static unsigned long lngDragMs = 0;

// campur satu piksel dengan alpha a (0..255) di atas isi sprite
static inline void lngPx(LGFX_Sprite& s, int x, int y, uint16_t c, int a) {
  if (a <= 0 || x < 0 || y < 0 || x >= SCR_W || y >= SCR_H) return;
  if (a >= 255) { s.drawPixel(x, y, c); return; }
  s.drawPixel(x, y, blend565((uint16_t)s.readPixel(x, y), c, (uint8_t)a));
}
// piringan dengan tepi halus di titik desimal (cx,cy); a = kepekatan maksimum
static void lngDisc(LGFX_Sprite& s, float cx, float cy, float r, uint16_t c, int a) {
  if (a <= 0 || r <= 0.0f) return;
  int x0 = (int)floorf(cx - r - 1.0f), x1 = (int)ceilf(cx + r + 1.0f);
  int y0 = (int)floorf(cy - r - 1.0f), y1 = (int)ceilf(cy + r + 1.0f);
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 >= SCR_W) x1 = SCR_W - 1;
  if (y1 >= SCR_H) y1 = SCR_H - 1;
  float rin = r - 0.5f, rin2 = rin > 0.0f ? rin * rin : -1.0f;
  for (int y = y0; y <= y1; y++) {
    float dy = (float)y - cy, dy2 = dy * dy;
    for (int x = x0; x <= x1; x++) {
      float dx = (float)x - cx, d2 = dx * dx + dy2;
      if (d2 <= rin2) { lngPx(s, x, y, c, a); continue; }
      float cov = r + 0.5f - sqrtf(d2);
      if (cov <= 0.0f) continue;
      if (cov > 1.0f) cov = 1.0f;
      lngPx(s, x, y, c, (int)(cov * (float)a));
    }
  }
}
// titik kecil sub-piksel: cahayanya dibagi ke 4 piksel sekitar (gerak mengalir, tidak melompat per piksel)
static void lngDot(LGFX_Sprite& s, float x, float y, uint16_t c, float k) {
  int ix = (int)floorf(x), iy = (int)floorf(y);
  float fx = x - (float)ix, fy = y - (float)iy;
  float w[4] = { (1.0f - fx) * (1.0f - fy), fx * (1.0f - fy), (1.0f - fx) * fy, fx * fy };
  for (int j = 0; j < 4; j++) { int a = (int)(w[j] * k * 255.0f); lngPx(s, ix + (j & 1), iy + (j >> 1), c, a > 255 ? 255 : a); }
}
// cincin halus (tebal w) di titik desimal
static void lngRing(LGFX_Sprite& s, float cx, float cy, float r, float w, uint16_t c) {
  float ro = r + w * 0.5f + 1.0f;
  int x0 = (int)floorf(cx - ro), x1 = (int)ceilf(cx + ro), y0 = (int)floorf(cy - ro), y1 = (int)ceilf(cy + ro);
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 >= SCR_W) x1 = SCR_W - 1;
  if (y1 >= SCR_H) y1 = SCR_H - 1;
  for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
    float dx = (float)x - cx, dy = (float)y - cy;
    float cov = w * 0.5f + 0.5f - fabsf(sqrtf(dx * dx + dy * dy) - r);
    if (cov <= 0.0f) continue;
    if (cov > 1.0f) cov = 1.0f;
    lngPx(s, x, y, c, (int)(cov * 255.0f));
  }
}
// garis anti-alias (Wu) dengan titik ujung desimal, dipotong ke layar; mode ringan = drawLine biasa
static void lngLineAA(LGFX_Sprite& s, float x0, float y0, float x1, float y1, uint16_t c, int a) {
  if (lngLite) { s.drawLine((int)lroundf(x0), (int)lroundf(y0), (int)lroundf(x1), (int)lroundf(y1), c); return; }
  float dx = x1 - x0, dy = y1 - y0, t0 = 0.0f, t1 = 1.0f;
  const float p[4] = { -dx, dx, -dy, dy };
  const float q[4] = { x0, (float)(SCR_W - 1) - x0, y0, (float)(SCR_H - 1) - y0 };
  for (int i = 0; i < 4; i++) {
    if (p[i] == 0.0f) { if (q[i] < 0.0f) return; }
    else {
      float r = q[i] / p[i];
      if (p[i] < 0.0f) { if (r > t1) return; if (r > t0) t0 = r; }
      else { if (r < t0) return; if (r < t1) t1 = r; }
    }
  }
  float ax = x0 + t0 * dx, ay = y0 + t0 * dy, bx = x0 + t1 * dx, by = y0 + t1 * dy, tmp;
  bool steep = fabsf(by - ay) > fabsf(bx - ax);
  if (steep) { tmp = ax; ax = ay; ay = tmp; tmp = bx; bx = by; by = tmp; }
  if (ax > bx) { tmp = ax; ax = bx; bx = tmp; tmp = ay; ay = by; by = tmp; }
  float gdx = bx - ax, grad = gdx < 1e-4f ? 0.0f : (by - ay) / gdx;
  int xs = (int)lroundf(ax), xe = (int)lroundf(bx);
  float yy = ay + grad * ((float)xs - ax);
  for (int x = xs; x <= xe; x++) {
    int iy = (int)floorf(yy); float f = yy - (float)iy;
    int a0 = (int)((1.0f - f) * (float)a), a1 = (int)(f * (float)a);
    if (steep) { lngPx(s, iy, x, c, a0); lngPx(s, iy + 1, x, c, a1); }
    else       { lngPx(s, x, iy, c, a0); lngPx(s, x, iy + 1, c, a1); }
    yy += grad;
  }
}
// proyeksi dengan hasil desimal (sama seperti lngProj, tanpa pembulatan)
static bool lngProjF(float vx, float vy, float vz, float alt, float az, double minAlt, float* x, float* y) {
  if (lngMode == LNG_M_MAP) {
    if (alt < minAlt) return false;
    double r = (90.0 - alt) / 90.0 * lngR, a = az * LG_D2R;
    *x = (float)(lngCx - r * sin(a)); *y = (float)(lngCy - r * cos(a));
    return true;
  }
  LgV3 p = lgV3(vx, vy, vz);
  float d = lgDot(p, lngCam.f);
  if (d < 0.08f) return false;
  float sx = lgDot(p, lngCam.r) / d, sy = lgDot(p, lngCam.u) / d;
  if (sx > 12.0f || sx < -12.0f || sy > 12.0f || sy < -12.0f) return false;
  *x = (float)lngCam.cx + lngCam.focal * sx; *y = (float)lngCam.cy - lngCam.focal * sy;
  return true;
}
// LANGIT_AA_V1 helpers end

static uint32_t lngNow() {
  if (!ntpSynced) return 0;
  time_t t = time(nullptr);
  return t > 1600000000 ? (uint32_t)t : 0;
}
static int lngMinSide() { return SCR_W < SCR_H ? SCR_W : SCR_H; }

// ---------------------------------------------------------------- nama & warna benda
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
// 0 putih, 1 kemerahan/oranye, 2 kebiruan (tebakan kasar, hanya untuk tampilan)
static int lngStarTint(int i) {
  switch (i) {
    case 2: case 9: case 13: case 14: case 23: case 53: return 1;
    case 4: case 6: case 15: case 19: case 21: case 25: case 28: case 30: case 44: case 66: case 68: case 69: return 2;
    default: return 0;
  }
}

// ---------------------------------------------------------------- hitung posisi
static void lngCompute(int64_t t) {
  double jd = lgJd(t); lngJd = jd;
  if (fabs(jd - lngPrecJd) > 20.0) {                                  // presesi berubah sangat pelan: hitung ulang tiap ~20 hari
    for (int i = 0; i < LG_NSTARS; i++) lgPrecess(LG_STARS[i].ra, LG_STARS[i].dec, jd, &lngStRa[i], &lngStDec[i]);
    lngPrecJd = jd;
  }
  for (int i = 0; i < LG_NSTARS; i++) {
    double alt, az; lgAltAz(lngStRa[i], lngStDec[i], lngLat, lngLon, jd, &alt, &az);
    lngStAlt[i] = (float)alt; lngStAz[i] = (float)az; lngStV[i] = lgAltAzVec(alt, az);
  }
  for (int b = 0; b < LG_NBODY; b++) {
    double ra, dec, dist, alt, az;
    lgBody(b, jd, &ra, &dec, &dist);
    lgAltAz(ra, dec, lngLat, lngLon, jd, &alt, &az);
    if (b == LG_MOON) alt -= lgMoonParallaxDeg(dist, alt);
    lngBAlt[b] = (float)alt; lngBAz[b] = (float)az; lngBDist[b] = (float)dist; lngBV[b] = lgAltAzVec(alt, az);
  }
  if (!lngMwOk) {
    for (int k = 0; k < LNG_MW_N; k++) {
      double l = k * (360.0 / LNG_MW_N);
      lgGalToEq(l, 0.0, &lngMwRa[k], &lngMwDec[k]);
      lngMwB[k] = lgMwBright(l);
    }
    lngMwOk = true;
  }
  for (int k = 0; k < LNG_MW_N; k++) {
    double alt, az; lgAltAz(lngMwRa[k], lngMwDec[k], lngLat, lngLon, jd, &alt, &az);
    lngMwAlt[k] = (float)alt; lngMwAz[k] = (float)az; lngMwV[k] = lgAltAzVec(alt, az);
  }
  { int64_t loc = t + GMT_OFFSET + DST_OFFSET; lngTodayDay = dcDayOf(loc); }
}

// ---------------------------------------------------------------- proyeksi
static void lngSetCam() {
  int cx = SCR_W / 2, cy = SCR_H / 2;
  float focal = lgFocalForFov(lngMinSide(), lngFov);
  if (!lngAhrsLive) lngViewLive = false;
  if (lngMode == LNG_M_AIM && lngAhrsLive) {
    LgAhrs tmp = lngAhrs;                                                // maju sedikit mengikuti laju sudut sejak sampel terakhir (sensor 20 Hz, gambar lebih jarang)
    float e = (float)(millis() - (unsigned long)mpuSeqMs) * 0.001f;
    if (e < 0.0f) e = 0.0f;
    if (e > 0.08f) e = 0.08f;
    lgAhrsRotate(&tmp, lngW[0] * e, lngW[1] * e, lngW[2] * e);
    if (!lngViewLive) { lngViewA = tmp; lngViewLive = true; }
    else {                                                               // peredam getar ringan
      static unsigned long vMs = 0;                                      // LANGIT_SMOOTH_V1: redaman berbasis waktu (sama halusnya di fps berapa pun)
      unsigned long nowV = millis(); float dtv = (float)(nowV - vMs) * 0.001f; vMs = nowV;
      if (dtv < 0.005f) dtv = 0.005f;
      if (dtv > 0.2f) dtv = 0.2f;
      float al = 1.0f - expf(-dtv / 0.030f);
      for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) lngViewA.m[i][j] += (tmp.m[i][j] - lngViewA.m[i][j]) * al;
      lgAhrsOrtho(&lngViewA);
    }
    lngCam = lgAhrsCam(&lngViewA, focal, cx, cy);
  } else lngCam = lgCamFromAzAlt(lngPanAz, lngPanAlt, 0, focal, cx, cy);
}
static void lngLayoutMap() {
  lngR = lngMinSide() / 2 - 14;
  lngCx = SCR_W / 2; lngCy = SCR_H / 2;
}
// v = vektor satuan (E,N,U); alt/az (derajat) dipakai mode Peta
static bool lngProj(float vx, float vy, float vz, float alt, float az, double minAlt, int* x, int* y) {
  if (lngMode == LNG_M_MAP) return lgProject(alt, az, minAlt, lngR, lngCx, lngCy, x, y);
  return lgCamProject(lngCam, lgV3(vx, vy, vz), x, y);
}

// ---------------------------------------------------------------- teks
static void lngText(LGFX_Sprite& s, int x, int y, const char* t, uint16_t c) {       // teks dengan bayangan (terbaca di langit terang)
  s.setTextColor(0x0000); s.setCursor(x + 1, y + 1); s.print(t);
  s.setTextColor(c); s.setCursor(x, y); s.print(t);
}
static int lngWrap(LGFX_Sprite& s, const char* text, int x, int y, int w, int maxLines, int lh, uint16_t col) {
  s.setTextColor(col);
  const char* p = text; int lines = 0;
  while (*p && lines < maxLines) {
    while (*p == ' ') p++;
    if (!*p) break;
    char line[84]; int n = 0, lastSp = -1, cut = -1;
    for (; p[n] && n < 80; n++) {
      line[n] = p[n]; line[n + 1] = 0;
      if (p[n] == ' ') lastSp = n;
      if ((int)s.textWidth(line) > w) { cut = (lastSp > 0) ? lastSp : (n > 0 ? n : 1); break; }
    }
    if (cut < 0) cut = n;
    line[cut] = 0;
    if (lines == maxLines - 1 && p[cut] && cut > 3) { line[cut - 2] = '.'; line[cut - 1] = '.'; line[cut] = 0; }
    s.setCursor(x, y + lines * lh); s.print(line);
    p += cut; lines++;
  }
  return lines;
}
static void lngFmtClock(double jd, char* out, size_t cap) {          // jam lokal; "+1" bila jatuh di hari berikutnya
  int64_t epoch = (int64_t)floor((jd - 2440587.5) * 86400.0 + 0.5);
  int64_t loc = epoch + GMT_OFFSET + DST_OFFSET;
  int32_t day = dcDayOf(loc); int sec = (int)(loc - (int64_t)day * 86400);
  snprintf(out, cap, "%02d:%02d%s", sec / 3600, (sec / 60) % 60, day > lngTodayDay ? "+1" : "");
}

// ---------------------------------------------------------------- warna langit
static void lngSkyBase(double sunAlt) {
  double f = (sunAlt + 12.0) / 18.0; if (f < 0) f = 0; if (f > 1) f = 1;
  lngDay = (float)f;
  uint16_t night = lngRgb(4, 7, 22), twi = lngRgb(30, 50, 110), day = lngRgb(70, 130, 200);
  lngSkyC = (f < 0.5) ? lngMix(night, twi, (int)(f * 2 * 255)) : lngMix(twi, day, (int)((f - 0.5) * 2 * 255));
}
static uint16_t lngGroundColor() { return lngMix(lngRgb(3, 5, 9), lngRgb(34, 40, 34), (int)(lngDay * 255)); }
// warna langit di arah dengan tinggi alt (derajat) dan cos sudut ke Matahari
static uint16_t lngSkyColorAt(float alt, float cosSun, float sunAlt) {
  float tw = 1.0f - fabsf(sunAlt + 3.0f) / 12.0f;                         // cahaya senja terkuat saat Matahari ~3 derajat di bawah horizon
  if (tw < 0) tw = 0;
  if (alt < 0) {
    uint16_t g = lngGroundColor();
    float hb = expf(alt * 0.35f);
    return lngMix(g, lngRgb(150, 90, 60), (int)(tw * hb * 90));
  }
  float hb = expf(-alt * 0.07f);                                          // kabut terang dekat cakrawala
  uint16_t c = lngMix(lngSkyC, lngRgb(120, 150, 200), (int)(hb * (30 + 90 * lngDay)));
  if (tw > 0) {
    float g = cosSun * 0.5f + 0.5f; g = g * g; g = g * g;
    c = lngMix(c, lngRgb(255, 130, 70), (int)(tw * g * hb * 235));
  }
  return c;
}
// LANGIT_AA_V1: warna langit di satu titik layar (simpul gradasi)
static uint16_t lngSkyNode(int px, int py, float F, int cx, int cy, float sunAlt) {
  float u = (float)(px - cx) / F, v = -((float)(py - cy) / F);
  float dx = lngCam.f.x + u * lngCam.r.x + v * lngCam.u.x, dy = lngCam.f.y + u * lngCam.r.y + v * lngCam.u.y, dz = lngCam.f.z + u * lngCam.r.z + v * lngCam.u.z;
  float inv = 1.0f / sqrtf(dx * dx + dy * dy + dz * dz);
  dx *= inv; dy *= inv; dz *= inv;
  float alt = asinf(dz > 1 ? 1 : (dz < -1 ? -1 : dz)) * 57.29578f;
  float cs = dx * lngBV[LG_SUN].x + dy * lngBV[LG_SUN].y + dz * lngBV[LG_SUN].z;
  return lngSkyColorAt(alt, cs, sunAlt);
}
static void lngPaintCamSky(LGFX_Sprite& s) {
  const float F = lngCam.focal; const int cx = lngCam.cx, cy = lngCam.cy;
  const float sunAlt = lngBAlt[LG_SUN];
  if (sunAlt < -18.0f) {                                                 // malam: satu warna + bidang tanah (cepat)
    s.fillRect(0, 0, SCR_W, SCR_H, lngSkyC);
    uint16_t gc = lngGroundColor();
    const float B = lngCam.r.z / F;
    for (int py = 0; py < SCR_H; py += 2) {
      float A = lngCam.f.z - ((py + 1 - cy) / F) * lngCam.u.z;           // komponen Z dunia sinar pada kolom cx
      if (fabsf(B) < 1e-6f) { if (A < 0) s.fillRect(0, py, SCR_W, 2, gc); continue; }
      float x0 = cx - A / B;
      if (B > 0) { int w = (int)x0; if (w > SCR_W) w = SCR_W; if (w > 0) s.fillRect(0, py, w, 2, gc); }
      else { int xs = (int)x0; if (xs < 0) xs = 0; if (xs < SCR_W) s.fillRect(xs, py, SCR_W - xs, 2, gc); }
    }
    return;
  }
  const bool aim = (lngMode == LNG_M_AIM);                               // senja/siang: gradasi
  if (lngLite) {                                                         // beban berat: petak datar seperti dulu
    const int BS = aim ? 12 : 8;
    for (int by = 0; by < SCR_H; by += BS) for (int bx = 0; bx < SCR_W; bx += BS)
      s.fillRect(bx, by, BS, BS, lngSkyNode(bx + BS / 2, by + BS / 2, F, cx, cy, sunAlt));
    return;
  }
  const int BX = aim ? 14 : 10, BY = aim ? 14 : 10, SH = aim ? 3 : 2;   // simpul tiap BX x BY; ke bawah diinterpolasi per SH piksel
  const int nc = SCR_W / BX + 2;
  uint16_t rowA[96], rowB[96];
  if (nc > 96) return;
  for (int i = 0; i < nc; i++) rowA[i] = lngSkyNode(i * BX, 0, F, cx, cy, sunAlt);
  for (int by = 0; by < SCR_H; by += BY) {
    for (int i = 0; i < nc; i++) rowB[i] = lngSkyNode(i * BX, by + BY, F, cx, cy, sunAlt);
    for (int i = 0; i * BX < SCR_W; i++) {
      int x = i * BX, w = (SCR_W - x < BX) ? (SCR_W - x) : BX;
      for (int yy = 0; yy < BY && by + yy < SCR_H; yy += SH) {
        int h = (BY - yy < SH) ? (BY - yy) : SH;
        if (by + yy + h > SCR_H) h = SCR_H - by - yy;
        int tt = ((2 * yy + h) * 255) / (2 * BY);
        uint16_t l = lngMix(rowA[i], rowB[i], tt), r = lngMix(rowA[i + 1], rowB[i + 1], tt);
        s.fillRect(x, by + yy, w, h, lngMix(l, r, 128));
      }
    }
    for (int i = 0; i < nc; i++) rowA[i] = rowB[i];
  }
}

static void lngPaintMapSky(LGFX_Sprite& s) {
  s.fillRect(0, 0, SCR_W, SCR_H, lngGroundColor());
  nyxAaCircle(s, lngCx, lngCy, lngR, lngSkyC);
  uint16_t ring = lngMix(lngSkyC, lngRgb(160, 180, 220), 70);
  nyxAaCircleRing(s, lngCx, lngCy, lngR * 2 / 3, ring);                        // tinggi 30 derajat
  nyxAaCircleRing(s, lngCx, lngCy, lngR / 3, ring);                            // tinggi 60 derajat
  s.drawFastHLine(lngCx - lngR, lngCy, 2 * lngR, ring);
  s.drawFastVLine(lngCx, lngCy - lngR, 2 * lngR, ring);
  nyxAaCircleRing(s, lngCx, lngCy, lngR, lngMix(lngSkyC, lngRgb(200, 215, 255), 150));
  nyxAaCircleRing(s, lngCx, lngCy, lngR + 1, T().divider);
  s.setTextColor(T().subtext);
  s.setCursor(lngCx - 3, lngCy - lngR - 11); s.print("N");
  s.setCursor(lngCx - 3, lngCy + lngR + 4);  s.print("S");
  s.setCursor(lngCx - lngR - 10, lngCy - 3); s.print("E");
  s.setCursor(lngCx + lngR + 5, lngCy - 3);  s.print("W");
}
// garis cakrawala + arah mata angin (mode kamera)
static void lngDrawHorizon(LGFX_Sprite& s) {
  uint16_t lc = lngMix(lngSkyC, lngRgb(190, 205, 240), 140);
  float px = 0, py = 0; bool pv = false;
  const int step = lngFov < 35.0f ? 3 : 6;
  for (int a = 0; a <= 360; a += step) {
    float x = 0, y = 0; LgV3 v = lgAltAzVec(0.0, a);
    bool vis = lngProjF(v.x, v.y, v.z, 0.0f, 0.0f, 0.0, &x, &y);
    if (vis && pv) lngLineAA(s, px, py, x, y, lc, 255);
    int xi = (int)lroundf(x), yi = (int)lroundf(y);
    if (vis && a % 90 == 0 && a < 360 && xi > 8 && xi < SCR_W - 14 && yi > 8 && yi < SCR_H - 24) {
      const char* nm = a == 0 ? "N" : (a == 90 ? "E" : (a == 180 ? "S" : "W"));
      lngText(s, xi - 2, yi - 12, nm, lngRgb(255, 225, 140));
    } else if (vis && a % 45 == 0 && a % 90 != 0) lngDisc(s, x, y, 1.3f, lc, 255);
    px = x; py = y; pv = vis;
  }
}

// ---------------------------------------------------------------- Bima Sakti
static void lngDrawMilkyWay(LGFX_Sprite& s) {
  float sunAlt = lngBAlt[LG_SUN];
  float vis = (-sunAlt - 14.0f) / 8.0f; if (vis > 1.0f) vis = 1.0f;
  if (vis <= 0.0f) return;
  float rpx = (lngMode == LNG_M_MAP) ? lngR * 0.075f : lngCam.focal * 0.095f;
  if (rpx < 3.0f) rpx = 3.0f;
  if (rpx > 56.0f) rpx = 56.0f;
  uint16_t hi = lngRgb(150, 165, 215);
  int px[LNG_MW_N], py[LNG_MW_N]; bool pv[LNG_MW_N];
  for (int k = 0; k < LNG_MW_N; k++) { px[k] = py[k] = 0; pv[k] = lngMwAlt[k] > 3.0f && lngProj(lngMwV[k].x, lngMwV[k].y, lngMwV[k].z, lngMwAlt[k], lngMwAz[k], 3.0, &px[k], &py[k]); }
  for (int pass = 0; pass < 3; pass++) {
    float rr = pass == 0 ? rpx : (pass == 1 ? rpx * 0.62f : rpx * 0.3f);
    int al = pass == 0 ? 16 : (pass == 1 ? 26 : 36);
    for (int k = 0; k < LNG_MW_N; k++) {
      if (!pv[k]) continue;
      s.fillCircle(px[k], py[k], (int)rr, lngMix(lngSkyC, hi, (int)(al * vis * lngMwB[k])));
    }
  }
  int span = (int)(rpx * 2) + 1;
  for (int k = 0; k < LNG_MW_N; k++) {                                     // bintik halus di sepanjang pita
    if (!pv[k]) continue;
    for (int j = 0; j < 3; j++) {
      uint32_t h = (uint32_t)k * 2654435761u + (uint32_t)j * 40503u;
      int ox = (int)((h >> 3) % (uint32_t)span) - (int)rpx, oy = (int)((h >> 13) % (uint32_t)span) - (int)rpx;
      if (ox * ox + oy * oy > rpx * rpx) continue;
      s.drawPixel(px[k] + ox, py[k] + oy, lngMix(lngSkyC, hi, (int)(120 * vis * lngMwB[k])));
    }
  }
}

// ---------------------------------------------------------------- bintang
static void lngDrawStars(LGFX_Sprite& s) {
  if (lngDay > 0.9f) return;                                              // siang: bintang tak terlihat
  uint16_t lineC = lngMix(lngSkyC, lngRgb(120, 150, 220), 120);
  if (lngLines) {
    for (int i = 0; i < LG_NLINES; i++) {
      int a = LG_LINES[i][0], b = LG_LINES[i][1];
      if (lngSv[a] && lngSv[b]) lngLineAA(s, lngStXf[a], lngStYf[a], lngStXf[b], lngStYf[b], lineC, 255);
    }
  }
  float fade = lngDay > 0.5f ? (1.5f - (lngDay - 0.5f) * 2.0f) : 9.0f;     // senja: hanya bintang terang
  float labelMag = lngMode == LNG_M_MAP ? 1.3f : (lngFov >= 80 ? 0.9f : (lngFov >= 45 ? 1.4f : 2.1f));
  bool twinkle = !batSaverOn;
  unsigned long ms = millis();
  float bump = (lngMode != LNG_M_MAP && lngFov < 40) ? 1.0f : 0.0f;
  for (int i = 0; i < LG_NSTARS; i++) {
    if (!lngSv[i] || LG_STARS[i].mag > fade + 1.5f) continue;
    float m = LG_STARS[i].mag;
    float tw = 1.0f;
    if (twinkle) {
      float ph = ms * 0.0013f * (1.0f + (i % 5) * 0.37f) + i * 2.1f;
      float amp = lngStAlt[i] < 20.0f ? 0.30f : 0.16f;
      tw = 1.0f - amp * 0.5f * (1.0f + sinf(ph));
    }
    int inten = 255 - (int)((m + 1.5f) * 26.0f); if (inten < 110) inten = 110;
    inten = (int)(inten * tw);
    int tint = lngStarTint(i);
    uint16_t c = tint == 1 ? lngRgb(inten, (int)(inten * 0.72f), (int)(inten * 0.55f))
               : (tint == 2 ? lngRgb((int)(inten * 0.82f), (int)(inten * 0.9f), inten) : lngRgb(inten, inten, inten > 235 ? 255 : inten + 15));
    float x = lngStXf[i], y = lngStYf[i];
    if (m < 0.3f)      { if (!lngLite) lngDisc(s, x, y, 6.0f + bump, c, 40); lngDisc(s, x, y, 3.0f + bump, c, 255); }
    else if (m < 1.5f) { if (!lngLite) lngDisc(s, x, y, 4.0f + bump, c, 28); lngDisc(s, x, y, 2.0f + bump, c, 255); }
    else if (m < 2.5f) lngDisc(s, x, y, 1.2f + bump, c, 255);
    else               lngDot(s, x, y, c, 1.6f);
    if (m < labelMag) lngText(s, (int)lroundf(x) + 5, (int)lroundf(y) - 3, LG_STARS[i].name, lngMix(lngSkyC, lngRgb(200, 215, 255), 190));
  }
}

// ---------------------------------------------------------------- Matahari, Bulan, planet
// piringan Bulan dengan fase: lit = bagian terang (0..1); (bx,by) = arah sisi terang di layar (vektor satuan, y ke bawah)
static void lngDrawMoonDisc(LGFX_Sprite& s, float cx, float cy, float r, float lit, float bx, float by) {
  uint16_t bright = lngRgb(242, 240, 224), dark = lngMix(lngSkyC, lngRgb(70, 78, 100), 150);
  float k = 1.0f - 2.0f * lit;
  int x0 = (int)floorf(cx - r - 1.0f), x1 = (int)ceilf(cx + r + 1.0f), y0 = (int)floorf(cy - r - 1.0f), y1 = (int)ceilf(cy + r + 1.0f);
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 >= SCR_W) x1 = SCR_W - 1;
  if (y1 >= SCR_H) y1 = SCR_H - 1;
  for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
    float dx = (float)x - cx, dy = (float)y - cy;
    float cov = r + 0.5f - sqrtf(dx * dx + dy * dy);                      // tepi piringan halus
    if (cov <= 0.0f) continue;
    if (cov > 1.0f) cov = 1.0f;
    float xl = dx * bx + dy * by, yl = -dx * by + dy * bx;
    float w2 = r * r - yl * yl, w = w2 > 0.0f ? sqrtf(w2) : 0.0f;
    float tt = (xl - k * w) * 0.6f + 0.5f;                                // terminator lembut (~2 px)
    if (tt < 0.0f) tt = 0.0f;
    if (tt > 1.0f) tt = 1.0f;
    lngPx(s, x, y, lngMix(dark, bright, (int)(tt * 255.0f)), (int)(cov * 255.0f));
  }
}
static void lngMoonLimbDir(float mx, float my, float* bx, float* by) {       // arah sisi terang di layar: ke arah Matahari sepanjang lingkaran besar
  const LgV3 M = lngBV[LG_MOON], S = lngBV[LG_SUN];
  float d = lgDot(S, M);
  LgV3 t = lgNorm(lgV3(S.x - d * M.x, S.y - d * M.y, S.z - d * M.z));
  LgV3 M2 = lgNorm(lgV3(M.x + 0.03f * t.x, M.y + 0.03f * t.y, M.z + 0.03f * t.z));
  double alt, az; lgVecAltAz(M2, &alt, &az);
  float x2 = 0, y2 = 0;
  *bx = 0; *by = -1;
  if (lngProjF(M2.x, M2.y, M2.z, (float)alt, (float)az, -90.0, &x2, &y2)) {
    float dx = x2 - mx, dy = y2 - my, n = sqrtf(dx * dx + dy * dy);
    if (n > 0.01f) { *bx = dx / n; *by = dy / n; }
  }
}
static void lngDrawBodies(LGFX_Sprite& s) {
  for (int b = 0; b < LG_NBODY; b++) {
    lngBx[b] = lngBy[b] = 0; lngBXf[b] = lngBYf[b] = 0.0f;
    lngBv[b] = lngBAlt[b] >= -0.5f && lngProjF(lngBV[b].x, lngBV[b].y, lngBV[b].z, lngBAlt[b], lngBAz[b], -0.5, &lngBXf[b], &lngBYf[b]);
    if (!lngBv[b]) continue;
    float fx = lngBXf[b], fy = lngBYf[b];
    int x = (int)lroundf(fx), y = (int)lroundf(fy); lngBx[b] = x; lngBy[b] = y;
    uint16_t c = lngBodyColor(b);
    if (b == LG_SUN) { if (!lngLite) lngDisc(s, fx, fy, 15.0f, c, 22); lngDisc(s, fx, fy, 9.0f, c, 70); lngDisc(s, fx, fy, 6.0f, c, 255); }
    else if (b == LG_MOON) {
      float bx, by; lngMoonLimbDir(fx, fy, &bx, &by);
      if (!lngLite) lngDisc(s, fx, fy, 11.0f, lngRgb(242, 240, 224), 22);
      lngDrawMoonDisc(s, fx, fy, 7.0f, (float)lgMoonLit(lngJd), bx, by);
    }
    else if (b == LG_MERCURY) lngDisc(s, fx, fy, 2.0f, c, 255);
    else { if (!lngLite) lngDisc(s, fx, fy, 6.0f, c, 40); lngDisc(s, fx, fy, 3.0f, c, 255); }
    lngText(s, x + 10, y - 3, lngBodyName(b), c);
  }
}
static void lngDrawSelection(LGFX_Sprite& s) {
  if (lngSelKind < 0) return;
  float x = 0, y = 0; bool ok = false;
  if (lngSelKind == 0 && lngSelIdx >= 0 && lngSelIdx < LG_NSTARS && lngSv[lngSelIdx]) { x = lngStXf[lngSelIdx]; y = lngStYf[lngSelIdx]; ok = true; }
  if (lngSelKind == 1 && lngSelIdx >= 0 && lngSelIdx < LG_NBODY && lngBv[lngSelIdx]) { x = lngBXf[lngSelIdx]; y = lngBYf[lngSelIdx]; ok = true; }
  if (ok) { lngRing(s, x, y, 12.5f, 2.0f, T().accent); return; }
  if (lngMode == LNG_M_MAP || lngSelIdx < 0) return;
  // benda terpilih di luar layar / di bawah horizon: panah di tepi menunjuk arahnya
  LgV3 p = lngSelKind == 0 ? lngStV[lngSelIdx] : lngBV[lngSelIdx];
  float dr = lgDot(p, lngCam.r), du = lgDot(p, lngCam.u);
  float n = sqrtf(dr * dr + du * du); if (n < 1e-4f) return;
  dr /= n; du /= n;
  float ex = SCR_W / 2 + dr * (SCR_W / 2 - 18), ey = SCR_H / 2 - du * (SCR_H / 2 - 40);
  float ang = atan2f(-du, dr);
  int ax = (int)ex, ay = (int)ey;
  nyxAaTri(s, ax + (int)(10 * cosf(ang)), ay + (int)(10 * sinf(ang)),
                 ax + (int)(7 * cosf(ang + 2.4f)), ay + (int)(7 * sinf(ang + 2.4f)),
                 ax + (int)(7 * cosf(ang - 2.4f)), ay + (int)(7 * sinf(ang - 2.4f)), T().accent);
}

// ---------------------------------------------------------------- bintang jatuh
static void lngMeteor(LGFX_Sprite& s) {
  unsigned long ms = millis();
  if (!lngMetOn && !batSaverOn && lngOffMin == 0 && lngBAlt[LG_SUN] < -14.0f && ms >= lngMetNext) {
    float ang = (25 + (int)random(40)) * 0.0174533f;
    lngMetDx = cosf(ang) * (random(2) ? 1.0f : -1.0f); lngMetDy = sinf(ang);
    lngMetLen = 70.0f + (float)random(70);
    lngMetX = (float)random(SCR_W); lngMetY = (float)random(SCR_H / 2 > 8 ? SCR_H / 2 : 8);
    lngMetT0 = ms; lngMetOn = true;
    lngMetNext = ms + 18000UL + (unsigned long)random(45000);
  }
  if (!lngMetOn) return;
  float e = (ms - lngMetT0) / 550.0f;
  if (e >= 1.0f) { lngMetOn = false; return; }
  float hx = lngMetX + lngMetDx * lngMetLen * e, hy = lngMetY + lngMetDy * lngMetLen * e;
  float tl = lngMetLen * 0.35f; if (tl > lngMetLen * e) tl = lngMetLen * e;
  float tx = hx - lngMetDx * tl, ty = hy - lngMetDy * tl;
  float mx1 = tx + (hx - tx) * 0.5f, my1 = ty + (hy - ty) * 0.5f, mx2 = tx + (hx - tx) * 0.8f, my2 = ty + (hy - ty) * 0.8f;
  lngLineAA(s, tx, ty, mx1, my1, lngRgb(80, 90, 130), 255);
  lngLineAA(s, mx1, my1, mx2, my2, lngRgb(170, 180, 220), 255);
  lngLineAA(s, mx2, my2, hx, hy, lngRgb(255, 255, 255), 255);
  if (!lngLite) lngDisc(s, hx, hy, 3.2f, lngRgb(255, 255, 255), 60);
  lngDisc(s, hx, hy, 1.4f, lngRgb(255, 255, 255), 255);
}

// ---------------------------------------------------------------- terbit/terbenam & kartu
static void lngRiseSetFor(int kind, int idx) {
  int64_t key = (int64_t)(lngJd * 48.0);                                  // setengah jam
  if (kind == lngRsKind && idx == lngRsIdx && key == lngRsKey) return;
  LgTarget t; t.kind = kind; t.idx = idx; t.ra = t.dec = 0;
  if (kind == 0) { t.ra = lngStRa[idx]; t.dec = lngStDec[idx]; }
  double h0 = (kind == 1 && (idx == LG_SUN || idx == LG_MOON)) ? LG_H0_LIMB : LG_H0_STAR;
  lngRsState = lgRiseSet(t, lngJd, lngLat, lngLon, h0, &lngRsRise, &lngRsSet);
  lngRsKind = kind; lngRsIdx = idx; lngRsKey = key;
}
static void lngRsLine(char* out, size_t cap) {
  if (lngRsState == 1) { snprintf(out, cap, "%s", RPTR("Selalu di atas horizon")); return; }
  if (lngRsState == -1) { snprintf(out, cap, "%s", RPTR("Tidak terbit hari ini")); return; }
  char a[14] = "--", b[14] = "--";
  if (lngRsRise > 0) lngFmtClock(lngRsRise, a, sizeof(a));
  if (lngRsSet > 0) lngFmtClock(lngRsSet, b, sizeof(b));
  snprintf(out, cap, "%s %s   %s %s", RPTR("Terbit"), a, RPTR("Terbenam"), b);
}
static void lngDrawCardFrame(LGFX_Sprite& s, int y, int h) {
  drawGlassPanel(s, 4, y, SCR_W - 8, h, 14, T().surface, 225);
  int bx = SCR_W - 4 - 26, by = y + 4;                                     // tombol tutup (x)
  s.drawLine(bx + 8, by + 8, bx + 16, by + 16, T().subtext); s.drawLine(bx + 16, by + 8, bx + 8, by + 16, T().subtext);
}
static int lngCardH() {
  if (lngCard == LNG_CARD_TON) return 118;
  if (lngCard == LNG_CARD_OBJ) return 112;
  return 0;
}
static int lngCardY() { return SCR_H - 34 - lngCardH(); }

static void lngDrawObjCard(LGFX_Sprite& s) {
  if (lngSelKind < 0 || lngSelIdx < 0) return;
  lngRiseSetFor(lngSelKind, lngSelIdx);
  int h = lngCardH(), y = lngCardY(), x = 14, w = SCR_W - 28; char b[96], c[40], d[40];
  lngDrawCardFrame(s, y, h);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  float alt, az; const char* title; const char* fact = nullptr; char factBuf[96]; char l2[96];
  if (lngSelKind == 0) {
    int i = lngSelIdx; alt = lngStAlt[i]; az = lngStAz[i]; title = LG_STARS[i].name;
    float ly = LG_STAR_LY[i];
    if (ly < 20.0f) lgFmtNum(c, sizeof(c), ly, 1); else snprintf(c, sizeof(c), "%d", (int)(ly + 0.5f));
    lgFmtNum(d, sizeof(d), LG_STARS[i].mag, 1);
    snprintf(l2, sizeof(l2), "%s | %s %s | mag %s", RPTR(LG_CON_NAME[LG_STAR_CON[i]]), c, RPTR("tahun cahaya"), d);
    const char* f = lgStarFact(i);
    if (f) fact = RPTR(f);
    else {
      int yr = lgYearOf(lngJd) - (int)(ly + 0.5f);
      if (yr >= 1) snprintf(factBuf, sizeof(factBuf), RPTR("Cahaya yang kamu lihat berangkat sekitar tahun %d."), yr);
      else snprintf(factBuf, sizeof(factBuf), RPTR("Cahaya yang kamu lihat berangkat sekitar tahun %d SM."), 1 - yr);
      fact = factBuf;
    }
  } else {
    int b2 = lngSelIdx; alt = lngBAlt[b2]; az = lngBAz[b2]; title = lngBodyName(b2);
    fact = RPTR(LG_BODY_FACT[b2]);
    if (b2 == LG_MOON) {
      int pi = lgMoonPhaseIdx(lngJd);
      snprintf(l2, sizeof(l2), "%s %d%% %s | %d km", RPTR(LG_PHASE_NAME[pi]), (int)lround(lgMoonLit(lngJd) * 100.0), RPTR("terang"), (int)(lngBDist[b2] * 6371.0f));
    } else {
      float lm = lngBDist[b2] * 8.317f;
      lgFmtNum(c, sizeof(c), lngBDist[b2], 2); lgFmtNum(d, sizeof(d), lm, 1);
      snprintf(l2, sizeof(l2), "%s AU | %s %s", c, d, RPTR("menit cahaya"));
    }
  }
  s.setFont(emjF(&lgfx::fonts::FreeSansBold9pt7b)); s.setTextColor(T().text); s.setCursor(x, y + 8); s.print(title);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  s.setTextColor(T().accent); s.setCursor(x, y + 30); s.print(l2);
  lngRsLine(b, sizeof(b)); s.setTextColor(T().subtext); s.setCursor(x, y + 43); s.print(b);
  snprintf(b, sizeof(b), "%s %d  %s %d (%s)", RPTR("tinggi"), (int)lround(alt), RPTR("azimut"), (int)lround(az), lgCompass8(az));
  s.setTextColor(alt >= 0 ? T().text : T().subtext); s.setCursor(x, y + 56); s.print(b);
  lngWrap(s, fact, x, y + 71, w, 2, 11, T().subtext);
}

// ringkasan "Malam ini"
static void lngTonight() {
  int64_t key = (int64_t)(lngJd * 48.0);
  if (key == lngTnKey) return;
  lngTnKey = key;
  for (int i = 0; i < 5; i++) lngTn[i][0] = 0;
  char a[14], c[14];
  LgTarget sun; sun.kind = 1; sun.idx = LG_SUN; sun.ra = sun.dec = 0;
  double sr, ss; lgRiseSet(sun, lngJd, lngLat, lngLon, LG_H0_LIMB, &sr, &ss);
  if (ss > 0) lngFmtClock(ss, a, sizeof(a)); else strcpy(a, "--");
  if (sr > 0) lngFmtClock(sr, c, sizeof(c)); else strcpy(c, "--");
  snprintf(lngTn[0], sizeof(lngTn[0]), "%s %s   %s %s", RPTR("Matahari terbenam"), a, RPTR("terbit"), c);
  double tEval = lngJd;                                                    // siang/senja: pengamatan 1,5 jam setelah Matahari terbenam
  if (lngBAlt[LG_SUN] > -6.0f && ss > 0) tEval = ss + 1.5 / 24.0;
  lngFmtClock(tEval, lngTnWhen, sizeof(lngTnWhen));
  int pi = lgMoonPhaseIdx(lngJd);
  snprintf(lngTn[1], sizeof(lngTn[1]), "%s: %s, %d%% %s", RPTR("Bulan"), RPTR(LG_PHASE_NAME[pi]), (int)lround(lgMoonLit(lngJd) * 100.0), RPTR("terang"));
  LgTarget mn; mn.kind = 1; mn.idx = LG_MOON; mn.ra = mn.dec = 0; double mr, ms2;
  int mst = lgRiseSet(mn, lngJd, lngLat, lngLon, LG_H0_LIMB, &mr, &ms2);
  if (mst == 0) {
    if (mr > 0) lngFmtClock(mr, a, sizeof(a)); else strcpy(a, "--");
    if (ms2 > 0) lngFmtClock(ms2, c, sizeof(c)); else strcpy(c, "--");
    snprintf(lngTn[2], sizeof(lngTn[2]), "%s %s   %s %s", RPTR("Bulan terbit"), a, RPTR("terbenam"), c);
  } else snprintf(lngTn[2], sizeof(lngTn[2]), "%s", mst > 0 ? RPTR("Bulan di atas horizon seharian") : RPTR("Bulan tidak terbit hari ini"));
  { char pl[76]; pl[0] = 0; int np = 0;                                    // planet yang cukup tinggi pada waktu pengamatan
    for (int p = LG_MERCURY; p <= LG_SATURN; p++) {
      double ra, dec, dist, alt, az; lgBody(p, tEval, &ra, &dec, &dist); lgAltAz(ra, dec, lngLat, lngLon, tEval, &alt, &az);
      if (alt < 8.0) continue;
      char one[28]; snprintf(one, sizeof(one), "%s%s (%s)", np ? ", " : "", lngBodyName(p), lgCompass8(az));
      if (strlen(pl) + strlen(one) < sizeof(pl) - 1) strcat(pl, one);
      np++;
    }
    snprintf(lngTn[3], sizeof(lngTn[3]), "%s: %s", RPTR("Planet"), np ? pl : RPTR("tidak ada yang tinggi"));
  }
  { char st[76]; st[0] = 0; int ns = 0;                                    // tiga bintang paling terang di atas 12 derajat (tabel kira-kira urut terang)
    for (int i = 0; i < LG_NSTARS && ns < 3; i++) {
      double alt, az; lgAltAz(lngStRa[i], lngStDec[i], lngLat, lngLon, tEval, &alt, &az);
      if (alt < 12.0) continue;
      char one[28]; snprintf(one, sizeof(one), "%s%s", ns ? ", " : "", LG_STARS[i].name);
      if (strlen(st) + strlen(one) < sizeof(st) - 1) strcat(st, one);
      ns++;
    }
    snprintf(lngTn[4], sizeof(lngTn[4]), "%s: %s", RPTR("Bintang terang"), ns ? st : RPTR("tidak ada"));
  }
}
static void lngDrawTonightCard(LGFX_Sprite& s) {
  lngTonight();
  int h = lngCardH(), y = lngCardY(), x = 14, w = SCR_W - 28;
  lngDrawCardFrame(s, y, h);
  s.setFont(emjF(&lgfx::fonts::FreeSansBold9pt7b)); s.setTextColor(T().text); s.setCursor(x, y + 8); s.print(RPTR("Malam ini"));
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  char b[40]; snprintf(b, sizeof(b), "%s %s", RPTR("pukul"), lngTnWhen);
  s.setTextColor(T().subtext); s.setCursor(x + 100, y + 12); s.print(b);
  for (int i = 0; i < 5; i++) { s.setClipRect(x, y + 28 + i * 18 - 1, w, 18); lngWrap(s, lngTn[i], x, y + 28 + i * 18, w, 1, 11, i == 0 ? T().accent : T().text); s.clearClipRect(); }
}

// ---------------------------------------------------------------- LANGIT_AUTOALIGN_V1: benda terpilih
static const char* lngSelName() {
  if (lngSelKind == 0 && lngSelIdx >= 0 && lngSelIdx < LG_NSTARS) return LG_STARS[lngSelIdx].name;
  if (lngSelKind == 1 && lngSelIdx >= 0 && lngSelIdx < LG_NBODY) return lngBodyName(lngSelIdx);
  return "";
}
static bool lngSelAltAz(float* alt, float* az) {                         // tinggi & azimut benda terpilih (derajat)
  if (lngSelKind == 0 && lngSelIdx >= 0 && lngSelIdx < LG_NSTARS) { *alt = lngStAlt[lngSelIdx]; *az = lngStAz[lngSelIdx]; return true; }
  if (lngSelKind == 1 && lngSelIdx >= 0 && lngSelIdx < LG_NBODY) { *alt = lngBAlt[lngSelIdx]; *az = lngBAz[lngSelIdx]; return true; }
  return false;
}

// ---------------------------------------------------------------- bilah, tombol, HUD
#define LNG_BAR_ROWS 3
static int lngBarCols(int row) { return row == 0 ? 4 : (row == 1 ? 2 : 5); }
static int lngBarY() { return SCR_H - 36 - LNG_BAR_ROWS * 30 - 6; }
static void lngBarRect(int row, int i, int* x, int* y, int* w, int* h) {
  int n = lngBarCols(row), gap = 4, bw = (SCR_W - 20 - gap * (n - 1)) / n;
  *x = 10 + i * (bw + gap); *y = lngBarY() + 6 + row * 30; *w = bw; *h = 26;
}
static void lngHandleRect(int* x, int* y, int* w, int* h) { *w = 28; *h = 28; *x = SCR_W - 34; *y = SCR_H - 36; }
static void lngZoomRect(int i, int* x, int* y, int* w, int* h) { *w = 26; *h = 26; *x = SCR_W - 32; *y = SCR_H / 2 - 30 + i * 32; }
static const char* lngModeName() { return lngMode == LNG_M_AIM ? RPTR("Arah") : (lngMode == LNG_M_PAN ? RPTR("Geser") : RPTR("Peta")); }
static const char* lngBarLabel(int row, int i) {
  if (row == 0) { switch (i) { case 0: return lngModeName(); case 1: return lngAutoOn ? RPTR("Batal kunci") : (lngSelKind >= 0 ? RPTR("Kunci auto") : RPTR("Sejajar")); case 2: return RPTR("Balik"); default: return RPTR("Garis"); } }
  if (row == 1) return i == 0 ? RPTR("Cari objek") : RPTR("Malam ini");
  switch (i) { case 0: return "<<"; case 1: return "<"; case 2: return RPTR("Sekarang"); case 3: return ">"; default: return ">>"; }
}
static int lngBarDelta(int i) { static const int d[5] = { -360, -60, 0, 60, 360 }; return d[i]; }

static void lngDrawBar(LGFX_Sprite& s) {
  int hx, hy, hw, hh; lngHandleRect(&hx, &hy, &hw, &hh);
  nyxAaCircle(s, hx + hw / 2, hy + hh / 2, hw / 2, lngBar ? T().accent : blend565(T().bg, T().text, 50));
  uint16_t gc = lngBar ? T().bg : T().text;
  for (int k = -1; k <= 1; k++) s.drawFastHLine(hx + 8, hy + hh / 2 + k * 5, 12, gc);
  if (lngMode != LNG_M_MAP) {                                                // tombol zoom
    for (int i = 0; i < 2; i++) {
      int zx, zy, zw, zh; lngZoomRect(i, &zx, &zy, &zw, &zh);
      nyxAaCircle(s, zx + zw / 2, zy + zh / 2, zw / 2, blend565(T().bg, T().text, 50));
      s.drawFastHLine(zx + 7, zy + zh / 2, 12, T().text);
      if (i == 0) s.drawFastVLine(zx + zw / 2, zy + 7, 12, T().text);
    }
  }
  if (!lngBar) return;
  drawGlassPanel(s, 4, lngBarY(), SCR_W - 8, LNG_BAR_ROWS * 30 + 10, 14, T().surface, 225);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  for (int row = 0; row < LNG_BAR_ROWS; row++) for (int i = 0; i < lngBarCols(row); i++) {
    int x, y, w, h; lngBarRect(row, i, &x, &y, &w, &h);
    bool on = (row == 2 && i == 2 && lngOffMin == 0) || (row == 0 && i == 3 && lngLines) || (row == 0 && i == 0);
    bool dis = (row == 0 && (i == 1 || i == 2) && lngMode != LNG_M_AIM);
    nyxAaRR(s, x, y, w, h, 13, on ? T().accent : blend565(T().bg, T().text, 28));
    const char* l = lngBarLabel(row, i);
    s.setTextColor(on ? T().bg : (dis ? T().subtext : T().text));
    s.setCursor(x + (w - (int)s.textWidth(l)) / 2, y + 9); s.print(l);
  }
}
static void lngDrawHud(LGFX_Sprite& s, int64_t t) {
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  uint16_t hc = lngRgb(215, 225, 250);
  char b[64];
  if (lngMode == LNG_M_MAP) lngText(s, 6, 6, RPTR("Langit Malam"), hc);
  else {
    double fa, faz; lgVecAltAz(lngCam.f, &fa, &faz);
    snprintf(b, sizeof(b), "%s %d  %s %+d", lgCompass8(faz), (int)lround(faz), RPTR("tinggi"), (int)lround(fa));
    lngText(s, 6, 6, b, hc);
    lngText(s, 6, 17, lngModeName(), lngMix(lngSkyC, hc, 150));
    uint16_t xc = lngMix(lngSkyC, hc, 110);
    nyxAaCircleRing(s, SCR_W / 2, SCR_H / 2, 7, xc);                              // pusat bidik
    s.drawFastHLine(SCR_W / 2 - 3, SCR_H / 2, 7, xc); s.drawFastVLine(SCR_W / 2, SCR_H / 2 - 3, 7, xc);
  }
  int64_t loc = t + GMT_OFFSET + DST_OFFSET; int32_t day = dcDayOf(loc); int sec = (int)(loc - (int64_t)day * 86400);
  char hb[48], dd[12]; dcFmtDate(day, dd, sizeof(dd));
  if (lngOffMin) snprintf(hb, sizeof(hb), "%s %02d:%02d %+dh", wxCity[0] ? wxCity : "", sec / 3600, (sec / 60) % 60, lngOffMin / 60);
  else snprintf(hb, sizeof(hb), "%s %02d:%02d", wxCity[0] ? wxCity : "", sec / 3600, (sec / 60) % 60);
  lngText(s, SCR_W - 6 - (int)s.textWidth(hb), 6, hb, hc);
  lngText(s, SCR_W - 6 - (int)s.textWidth(dd), 17, dd, lngMix(lngSkyC, hc, 150));
  if (lngMode == LNG_M_AIM && !lngBar && lngCard == LNG_CARD_NONE) {         // petunjuk
    const char* h1 = nullptr; const char* h2 = nullptr; char ah[56];
    if (lngAutoOn) { snprintf(ah, sizeof(ah), "%s %s", RPTR("Bidik di langit asli:"), lngSelName()); h1 = ah; h2 = RPTR("Tengah layar ke benda itu, tahan diam"); }
    else if (!lngMapS.ok) h1 = RPTR("Tegakkan HP sebentar untuk kalibrasi arah");
    else if (millis() - lngEnterMs < 9000UL) { h1 = RPTR("Geser jari kiri/kanan untuk koreksi arah"); h2 = RPTR("atau pilih benda, ketuk Kunci auto lalu bidik"); }
    if (h1) lngText(s, (SCR_W - (int)s.textWidth(h1)) / 2, SCR_H - 66, h1, lngRgb(255, 225, 140));
    if (h2) lngText(s, (SCR_W - (int)s.textWidth(h2)) / 2, SCR_H - 54, h2, lngRgb(255, 225, 140));
  }
}

// ---------------------------------------------------------------- daftar "Cari objek"
#define LNG_LST_N (LG_NBODY + LG_NSTARS)
static int lngLstTop() { return 46; }
static int lngLstBot() { return SCR_H - 34; }
static float lngLstMax() { float m = (float)(LNG_LST_N * LNG_LST_ROW - (lngLstBot() - lngLstTop())); return m > 0 ? m : 0; }
static void lngDrawList(LGFX_Sprite& s) {
  s.fillRect(0, 0, SCR_W, SCR_H, lngRgb(4, 7, 22));
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  drawGlassPanel(s, 4, 6, SCR_W - 8, 34, 12, T().surface, 200);
  iosTitle(s, 10, 10, RPTR("Cari objek"));
  const char* cl = RPTR("Tutup"); int cw0 = (int)s.textWidth(cl) + 20;
  nyxAaRR(s, SCR_W - 10 - cw0, 13, cw0, 20, 10, T().accent);
  s.setTextColor(T().bg); s.setCursor(SCR_W - 10 - cw0 + 10, 19); s.print(cl);
  float mx = lngLstMax(); if (lngLstScroll > mx) lngLstScroll = mx; if (lngLstScroll < 0) lngLstScroll = 0;
  int top = lngLstTop(), bot = lngLstBot();
  s.setClipRect(4, top, SCR_W - 8, bot - top);
  for (int k = 0; k < LNG_LST_N; k++) {
    int y = top + k * LNG_LST_ROW - (int)lngLstScroll;
    if (y + LNG_LST_ROW < top || y > bot) continue;
    bool body = k < LG_NBODY; int idx = body ? k : k - LG_NBODY;
    float alt = body ? lngBAlt[idx] : lngStAlt[idx];
    const char* nm = body ? lngBodyName(idx) : LG_STARS[idx].name;
    bool sel = (lngSelKind == (body ? 1 : 0) && lngSelIdx == idx);
    drawGlassPanel(s, 8, y + 1, SCR_W - 16, LNG_LST_ROW - 3, 8, sel ? T().accent : T().surface, sel ? 120 : 170);
    uint16_t tc = alt >= 0 ? T().text : T().subtext;
    s.setTextColor(tc); s.setCursor(16, y + 8); s.print(nm);
    if (!body) { s.setTextColor(T().subtext); s.setCursor(16 + (int)s.textWidth(nm) + 8, y + 8); s.print(RPTR(LG_CON_NAME[LG_STAR_CON[idx]])); }
    char b[24];
    if (alt >= 0) snprintf(b, sizeof(b), "%s %d (%s)", RPTR("tinggi"), (int)lround(alt), lgCompass8(body ? lngBAz[idx] : lngStAz[idx])); else snprintf(b, sizeof(b), "%s", RPTR("di bawah horizon"));
    s.setTextColor(alt >= 0 ? T().accent : T().subtext); s.setCursor(SCR_W - 16 - (int)s.textWidth(b), y + 8); s.print(b);
  }
  s.clearClipRect();
}
static void lngListTap(int x, int y) {
  if (y < 40) { if (x >= SCR_W / 2) { vibTap(); lngCard = LNG_CARD_NONE; needRedraw = true; } return; }
  if (y < lngLstTop() || y >= lngLstBot()) return;
  int k = (y - lngLstTop() + (int)lngLstScroll) / LNG_LST_ROW;
  if (k < 0 || k >= LNG_LST_N) return;
  vibTap();
  bool body = k < LG_NBODY; int idx = body ? k : k - LG_NBODY;
  lngSelKind = body ? 1 : 0; lngSelIdx = idx; lngRsKind = -1; lngCard = LNG_CARD_OBJ;
  float alt = body ? lngBAlt[idx] : lngStAlt[idx];
  if (alt < 0) showToast(RPTR("Sedang di bawah horizon"), 1500);
  else if (lngMode != LNG_M_MAP) showToast(RPTR("Ikuti tanda panah di layar"), 1500);
  needRedraw = true;
}

// ---------------------------------------------------------------- sensor gerak
static void lngImuStep() {
  uint32_t seq = mpuSeq;
  if (seq == lngSeen) return;
  lngSeen = seq;
  float dt = (float)(mpuSeqMs - lngSampMs) * 0.001f; lngSampMs = mpuSeqMs;
  if (dt <= 0.0f || dt > 0.3f) dt = 0.05f;
  bool land = SCR_W > SCR_H;
  if (land != lngMapLand) { lngMapLand = land; lgMapReset(&lngMapS, land); lngMapFrozen = false; lngMapOkSeen = false; lngAhrsLive = false; }
  if (!lngMapFrozen) lgMapLearn(&lngMapS, mpuAx, mpuAy, mpuAz);
  if (lngMapS.ok && !lngMapOkSeen) { lngMapOkSeen = true; lngAhrsLive = false; }   // pemetaan baru dipelajari: mulai ulang dari sini
  float ax, ay, az, gx, gy, gz;
  lgMapToDisplay(lngMapS, mpuAx, mpuAy, mpuAz, &ax, &ay, &az);
  lgMapToDisplay(lngMapS, mpuGx * 0.0174533f, mpuGy * 0.0174533f, mpuGz * 0.0174533f, &gx, &gy, &gz);
  if (!lngAhrsLive) { lgAhrsReset(&lngAhrs); lgAhrsInitFromAccel(&lngAhrs, ax, ay, az, 0.0); lngAhrsLive = true; return; }
  lgAhrsUpdate(&lngAhrs, gx, gy, gz, ax, ay, az, dt);
  if (lngAhrs.still > 3) { lngW[0] = lngW[1] = lngW[2] = 0; }
  else { lngW[0] = gx - lngAhrs.bx; lngW[1] = gy - lngAhrs.by; lngW[2] = gz - lngAhrs.bz; }
}
static void lngAlign() {
  if (lngMode != LNG_M_AIM || !lngAhrsLive) { showToast(RPTR("Sejajar hanya untuk tampilan Arah")); return; }
  double cur;
  if (!lgAhrsHeading(&lngAhrs, &cur)) { showToast(RPTR("Arahkan HP lebih rendah dulu")); return; }
  double target = 0.0; const char* nm = RPTR("Utara");
  if (lngSelKind == 0 && lngSelIdx >= 0 && lngSelIdx < LG_NSTARS && lngStAlt[lngSelIdx] > -5.0f) { target = lngStAz[lngSelIdx]; nm = LG_STARS[lngSelIdx].name; }
  if (lngSelKind == 1 && lngSelIdx >= 0 && lngSelIdx < LG_NBODY && lngBAlt[lngSelIdx] > -5.0f) { target = lngBAz[lngSelIdx]; nm = lngBodyName(lngSelIdx); }
  lgAhrsTurn(&lngAhrs, target - cur);
  char b[48]; snprintf(b, sizeof(b), "%s: %s", RPTR("Disejajarkan ke"), nm);
  showToast(b);
}
// LANGIT_AUTOALIGN_V1: Kunci auto. Tinggi arah pandang tepat (gravitasi); azimut dikunci ke benda terpilih begitu HP diam & tinggi cocok.
static void lngAutoToggle() {
  if (lngAutoOn) { lngAutoOn = false; showToast(RPTR("Kunci otomatis dibatalkan"), 1200); return; }
  float alt, az;
  if (!lngSelAltAz(&alt, &az)) { lngAlign(); return; }                    // tak ada benda terpilih: seperti dulu (sejajar ke Utara)
  if (lngMode != LNG_M_AIM || !lngAhrsLive) { showToast(RPTR("Sejajar hanya untuk tampilan Arah")); return; }
  if (alt < 2.0f) { showToast(RPTR("Benda belum terbit atau terlalu rendah")); return; }
  if (alt > 65.0f) { showToast(RPTR("Benda terlalu tinggi, pilih yang lebih rendah")); return; }
  lngAutoOn = true; lngAutoMs = millis(); lngAutoSteady = 0; lngAutoSeq = mpuSeq;
  lngBar = false; lngCard = LNG_CARD_NONE;
  showToast(RPTR("Bidik benda aslinya, tahan diam"), 2500);
}
static void lngAutoStep() {
  if (!lngAutoOn) return;
  float alt, az;
  if (lngMode != LNG_M_AIM || !lngAhrsLive || !lngSelAltAz(&alt, &az)) { lngAutoOn = false; needRedraw = true; return; }
  if (millis() - lngAutoMs > 60000UL) { lngAutoOn = false; needRedraw = true; showToast(RPTR("Kunci otomatis habis waktu"), 1500); return; }
  if (mpuSeq == lngAutoSeq) return;                                        // satu hitungan per sampel sensor
  lngAutoSeq = mpuSeq;
  float w = sqrtf(lngW[0] * lngW[0] + lngW[1] * lngW[1] + lngW[2] * lngW[2]);   // laju sudut (rad/s), 0 bila diam
  if (w < 0.07f) { if (lngAutoSteady < 1000) lngAutoSteady++; } else lngAutoSteady = 0;
  if (lngAutoSteady < 20) return;                                          // ~0,5 dtk diam
  float sf = -lngAhrs.m[2][2]; if (sf > 1.0f) sf = 1.0f; if (sf < -1.0f) sf = -1.0f;
  float fa = asinf(sf) * 57.29578f;                                        // tinggi arah pandang (tepat, dari gravitasi)
  if (fabsf(fa - alt) > 8.0f) return;                                      // belum menghadap benda itu
  double cur;
  if (!lgAhrsHeading(&lngAhrs, &cur)) return;
  lgAhrsTurn(&lngAhrs, (double)az - cur);
  lngAutoOn = false; lngAutoSteady = 0; needRedraw = true; vibTap();
  char b[48]; snprintf(b, sizeof(b), "%s: %s", RPTR("Terkunci ke"), lngSelName());
  showToast(b);
}
static void lngCycleMode() {
  lngInOn = false;
  if (lngMode == LNG_M_AIM) {
    double fa, faz; lgVecAltAz(lngCam.f, &fa, &faz); lngPanAz = (float)faz; lngPanAlt = (float)(fa > 85 ? 85 : (fa < -5 ? -5 : fa)); lngMode = LNG_M_PAN;
  } else if (lngMode == LNG_M_PAN) lngMode = LNG_M_MAP;
  else if (mpuReady) { lngMode = LNG_M_AIM; lngAhrsLive = false; lngSeen = mpuSeq; lngSampMs = mpuSeqMs; lngEnterMs = millis(); }
  else lngMode = LNG_M_PAN;
  showToast(lngModeName(), 900);
}

// ---------------------------------------------------------------- siklus app
void lngEnter() {
  wxLoadLoc();
  lngOffMin = 0; lngSelKind = -1; lngSelIdx = -1; lngCard = LNG_CARD_NONE; lngBar = false;
  lngMapLand = SCR_W > SCR_H; lgMapReset(&lngMapS, lngMapLand); lngMapFrozen = false; lngMapOkSeen = false;
  lngAhrsLive = false; lngSeen = mpuSeq; lngSampMs = mpuSeqMs;
  lngMode = mpuReady ? LNG_M_AIM : LNG_M_MAP;
  lngPanAz = 0; lngPanAlt = 35; lngFov = 65; lngFovT = 65.0f; lngInOn = false;
  lngEnterMs = millis(); lngCompOff = 0x7fffffff; lngTnKey = -1; lngRsKind = -1;
  lngDown = false; lngMetOn = false; lngMetNext = lngEnterMs + 8000UL + (unsigned long)random(20000);
  if (!lngRotHeld) { lngRotSaved = autoRotateEnabled; lngRotHeld = true; }
  autoRotateEnabled = false;                                               // mendongak ke langit tidak boleh memutar layar
  needRedraw = true;
}
void lngExit() {
  if (lngRotHeld) { autoRotateEnabled = lngRotSaved; lngRotHeld = false; }
  kbVisible = false; kbTarget = nullptr; lngDown = false;
}

static void lngDrawImpl(LGFX_Sprite& s) {
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  uint32_t now = lngNow();
  if (!now) {
    if (wallpaperReady) wallpaperImg.pushSprite(&s, 0, 0); else iosBackdrop(s);
    drawStatusBar(s);
    s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
    drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
    iosTitle(s, 10, 26, RPTR("Langit Malam"));
    s.setTextColor(T().danger);
    const char* m = RPTR("Menunggu jam sinkron (WiFi)...");
    s.setCursor((SCR_W - (int)s.textWidth(m)) / 2, SCR_H / 2 - 4); s.print(m);
    drawBack(s); drawToast(s);
    return;
  }
  lngLat = atof(wxLat); lngLon = atof(wxLon);
  int64_t t = (int64_t)now + (int64_t)lngOffMin * 60;
  unsigned long ms = millis();
  if (lngCompOff != lngOffMin || ms - lngCompMs > 1500UL) { lngCompute(t); lngCompOff = lngOffMin; lngCompMs = ms; }
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (lngCard == LNG_CARD_LST) { lngDrawList(s); drawBack(s); drawToast(s); return; }

  lngSkyBase(lngBAlt[LG_SUN]);
  if (lngMode == LNG_M_MAP) { lngLayoutMap(); lngPaintMapSky(s); }
  else { lngSetCam(); lngPaintCamSky(s); lngDrawHorizon(s); }
  for (int i = 0; i < LG_NSTARS; i++) {
    lngSx[i] = lngSy[i] = 0; lngStXf[i] = lngStYf[i] = 0.0f;
    lngSv[i] = lngStAlt[i] >= 0.0f && lngProjF(lngStV[i].x, lngStV[i].y, lngStV[i].z, lngStAlt[i], lngStAz[i], 0.0, &lngStXf[i], &lngStYf[i]);
    if (lngSv[i]) { lngSx[i] = (int)lroundf(lngStXf[i]); lngSy[i] = (int)lroundf(lngStYf[i]); }
  }
  lngDrawMilkyWay(s);
  lngDrawStars(s);
  lngDrawBodies(s);
  lngMeteor(s);
  lngDrawSelection(s);
  lngDrawHud(s, t);
  lngDrawBar(s);
  if (lngCard == LNG_CARD_OBJ) lngDrawObjCard(s);
  else if (lngCard == LNG_CARD_TON) lngDrawTonightCard(s);
  drawBack(s); drawToast(s);
}

void drawLng(LGFX_Sprite& s) {                                          // LANGIT_SMOOTH_V1: ukur beban menggambar, matikan AA berat bila perlu
  unsigned long t0 = millis();
  lngDrawImpl(s);
  float c = (float)(millis() - t0);
  lngCost += (c - lngCost) * 0.2f;
  lngLite = lngLite ? (lngCost > 32.0f) : (lngCost > 48.0f);
}

// ---------------------------------------------------------------- sentuhan
static bool lngInRect(int x, int y, int rx, int ry, int rw, int rh) { return x >= rx && x < rx + rw && y >= ry && y < ry + rh; }
static bool lngOnUi(int x, int y) {
  int hx, hy, hw, hh; lngHandleRect(&hx, &hy, &hw, &hh);
  if (lngInRect(x, y, hx - 4, hy - 4, hw + 8, hh + 8)) return true;
  if (lngBar && y >= lngBarY()) return true;
  if ((lngCard == LNG_CARD_OBJ || lngCard == LNG_CARD_TON) && y >= lngCardY()) return true;
  if (lngMode != LNG_M_MAP) for (int i = 0; i < 2; i++) { int zx, zy, zw, zh; lngZoomRect(i, &zx, &zy, &zw, &zh); if (lngInRect(x, y, zx - 4, zy - 4, zw + 8, zh + 8)) return true; }
  return false;
}
static void lngPick(int x, int y) {
  int bestKind = -1, bestIdx = -1, bestD = 18 * 18;
  for (int b = 0; b < LG_NBODY; b++) if (lngBv[b]) { int ex = x - lngBx[b], ey = y - lngBy[b], d = ex * ex + ey * ey; if (d < bestD) { bestD = d; bestKind = 1; bestIdx = b; } }
  if (bestKind < 0) {
    bestD = 14 * 14;
    for (int i = 0; i < LG_NSTARS; i++) if (lngSv[i]) { int ex = x - lngSx[i], ey = y - lngSy[i], d = ex * ex + ey * ey; if (d < bestD) { bestD = d; bestKind = 0; bestIdx = i; } }
  }
  if (bestKind >= 0) { lngSelKind = bestKind; lngSelIdx = bestIdx; lngCard = LNG_CARD_OBJ; lngBar = false; lngRsKind = -1; vibTap(); }
  else if (lngCard != LNG_CARD_NONE || lngSelKind >= 0) { lngCard = LNG_CARD_NONE; lngSelKind = -1; lngSelIdx = -1; }
  else if (lngBar) lngBar = false;
  needRedraw = true;
}
static void lngTap(int x, int y) {
  int hx, hy, hw, hh; lngHandleRect(&hx, &hy, &hw, &hh);
  if (lngInRect(x, y, hx - 4, hy - 4, hw + 8, hh + 8)) { vibTap(); lngBar = !lngBar; if (lngBar) lngCard = LNG_CARD_NONE; needRedraw = true; return; }
  if (lngMode != LNG_M_MAP) for (int i = 0; i < 2; i++) {
    int zx, zy, zw, zh; lngZoomRect(i, &zx, &zy, &zw, &zh);
    if (lngInRect(x, y, zx - 4, zy - 4, zw + 8, zh + 8)) {
      vibTap(); lngFovT = i == 0 ? lngFovT / 1.25f : lngFovT * 1.25f;                // LANGIT_SMOOTH_V1: zoom berlari halus ke tujuan (lngPoll)
      if (lngFovT < 15.0f) lngFovT = 15.0f;
      if (lngFovT > 110.0f) lngFovT = 110.0f;
      needRedraw = true; return;
    }
  }
  if (lngBar && y >= lngBarY()) {
    for (int row = 0; row < LNG_BAR_ROWS; row++) for (int i = 0; i < lngBarCols(row); i++) {
      int bx, by, bw, bh; lngBarRect(row, i, &bx, &by, &bw, &bh);
      if (!lngInRect(x, y, bx, by, bw, bh)) continue;
      vibTap();
      if (row == 1) {
        if (i == 0) { lngCard = LNG_CARD_LST; lngBar = false; lngLstScroll = 0; }
        else { lngCard = LNG_CARD_TON; lngBar = false; lngTnKey = -1; }
      } else if (row == 2) {
        if (i == 2) lngOffMin = 0; else lngOffMin += lngBarDelta(i);
        if (lngOffMin > 60 * 24 * 30) lngOffMin = 60 * 24 * 30;
        if (lngOffMin < -60 * 24 * 30) lngOffMin = -60 * 24 * 30;
        lngRsKind = -1; lngTnKey = -1;
      } else if (i == 0) lngCycleMode();
      else if (i == 1) lngAutoToggle();
      else if (i == 2) {
        if (lngMode == LNG_M_AIM) { lngMapS.ux = -lngMapS.ux; lngMapS.uy = -lngMapS.uy; lngMapFrozen = true; lngAhrsLive = false; showToast(RPTR("Arah dibalik"), 900); }
      } else if (i == 3) lngLines = !lngLines;
      needRedraw = true; return;
    }
    return;
  }
  if ((lngCard == LNG_CARD_OBJ || lngCard == LNG_CARD_TON) && y >= lngCardY()) {
    int cy0 = lngCardY();
    if (x >= SCR_W - 34 && y < cy0 + 30) { vibTap(); lngCard = LNG_CARD_NONE; needRedraw = true; return; }       // tutup
    return;
  }
  lngPick(x, y);
}
static void lngPanPx(float dx, float dy) {                                // geser tampilan Geser sebesar (dx,dy) piksel
  float dpp = 57.29578f / lngCam.focal;                                    // derajat per piksel di tengah layar
  float ca = cosf(lngPanAlt * 0.0174533f); if (ca < 0.25f) ca = 0.25f;
  lngPanAz = (float)lgRev(lngPanAz - dx * dpp / ca);
  lngPanAlt += dy * dpp;
  if (lngPanAlt > 90.0f) lngPanAlt = 90.0f;
  if (lngPanAlt < -10.0f) lngPanAlt = -10.0f;
  needRedraw = true;
}
static void lngDrag(int dx, int dy) {
  float dpp = 57.29578f / lngCam.focal;                                    // derajat per piksel di tengah layar
  if (lngMode == LNG_M_AIM && lngAhrsLive) { lgAhrsTurn(&lngAhrs, -dx * dpp); needRedraw = true; }
  else if (lngMode == LNG_M_PAN) {
    unsigned long ms = millis(); float dts = (float)(ms - lngDragMs) * 0.001f;   // kecepatan jari (rata-rata bergerak) untuk inersia
    if (lngDragMs && dts > 0.004f && dts < 0.2f) { lngDVx = lngDVx * 0.5f + ((float)dx / dts) * 0.5f; lngDVy = lngDVy * 0.5f + ((float)dy / dts) * 0.5f; }
    lngDragMs = ms;
    lngPanPx((float)dx, (float)dy);
  }
}

void lngTouch(int x, int y, bool held, bool isNew) {
  lngP0x = x; lngP0y = y;                                                  // LANGIT_PINCH_V1: posisi jari pertama, dipakai handler jari kedua
  if (lngCard == LNG_CARD_LST) {                                           // daftar Cari objek: geser = gulir, ketuk = pilih
    if (isNew) {
      if (isBack(x, y)) { lngCard = LNG_CARD_NONE; needRedraw = true; return; }
      lngDown = true; lngMoved = false; lngX0 = lngLx = x; lngY0 = lngLy = y; return;
    }
    if (held) {
      if (!lngDown) return;
      if (!lngMoved && abs(y - lngY0) > 8) lngMoved = true;
      if (lngMoved) { lngLstScroll -= (float)(y - lngLy); lngLy = y; needRedraw = true; }
      return;
    }
    if (lngDown && !lngMoved) lngListTap(lngX0, lngY0);
    lngDown = false; return;
  }
  if (isNew) {
    if (isBack(x, y)) { navBack(); return; }
    lngDown = true; lngMoved = false; lngX0 = lngLx = x; lngY0 = lngLy = y; lngDragOk = !lngOnUi(x, y);
    lngInOn = false; lngDVx = lngDVy = 0.0f; lngDragMs = 0;                  // LANGIT_SMOOTH_V1: sentuhan baru menghentikan inersia
    return;
  }
  if (held) {
    if (!lngDown) return;
    if (!lngMoved && abs(x - lngX0) + abs(y - lngY0) > 10) lngMoved = true;
    if (lngMoved && lngDragOk) { int dx = x - lngLx, dy = y - lngLy; lngLx = x; lngLy = y; lngDrag(dx, dy); }
    return;
  }
  // jari dilepas: ketukan bila tidak menggeser (butuh event lepas, lihat phone.ino)
  if (lngDown && lngMoved && lngDragOk && !lngPinch && lngMode == LNG_M_PAN && millis() - lngDragMs < 90UL && fabsf(lngDVx) + fabsf(lngDVy) > 60.0f) {
    float sp = fabsf(lngDVx) + fabsf(lngDVy), kk = sp > 2500.0f ? 2500.0f / sp : 1.0f;   // lepas jari sambil bergerak: lanjut meluncur
    lngInVx = lngDVx * kk; lngInVy = lngDVy * kk; lngInOn = true;
  }
  if (lngDown && !lngMoved) lngTap(lngX0, lngY0);
  lngDown = false; lngPinch = false;                                       // LANGIT_PINCH_V1
}

// LANGIT_PINCH_V1: cubit 2 jari = zoom (FOV). Jari kedua dikirim phone.ino tiap loop (juga saat tidak menyentuh).
// Jari menjauh -> FOV mengecil (zoom in). Hanya tampilan Arah/Geser (Peta tidak memakai FOV) dan hanya saat tidak ada kartu input.
void lngTouch2(int x2, int y2, bool held2, bool new2) {
  if (curScreen() != SCR_LANGIT) { lngPinch = false; return; }
  bool okCard = (lngCard == LNG_CARD_NONE || lngCard == LNG_CARD_OBJ || lngCard == LNG_CARD_TON);
  if (lngMode == LNG_M_MAP || !okCard || !lngDown || (!held2 && !new2)) { lngPinch = false; return; }
  float dx = (float)(x2 - lngP0x), dy = (float)(y2 - lngP0y);
  float d = sqrtf(dx * dx + dy * dy); if (d < 1.0f) d = 1.0f;
  if (!lngPinch) {                                                         // awal cubit: simpan jarak & FOV awal, batalkan geser/ketuk jari pertama
    lngPinch = true; lngPinchD0 = d; lngPinchFov0 = lngFov; lngFovT = lngFov;
    lngMoved = true; lngDragOk = false;
    return;
  }
  float f = lngPinchFov0 * lngPinchD0 / d;
  if (f < 15.0f) f = 15.0f;
  if (f > 110.0f) f = 110.0f;
  if (fabsf(f - lngFov) > 0.1f) { lngFov = f; lngFovT = f; needRedraw = true; }
}

// dipanggil tiap putaran loop dari featuresLoopPoll()
void lngPoll() {
  if (curScreen() != SCR_LANGIT || locked || gameModeActive) return;
  unsigned long ms = millis(), iv;
  if (lngMode == LNG_M_AIM && mpuReady) {
    if (ms - (unsigned long)mpuSeqMs >= 24UL && mpuReadRaw()) { mpuSeq++; mpuSeqMs = ms; }   // LANGIT_SMOOTH_V1: sampel ekstra, ~40 Hz (loop utama hanya 20 Hz)
    lngImuStep();
    lngAutoStep();
  }
  bool easing = lngMode != LNG_M_MAP && fabsf(lngFovT - lngFov) > 0.05f;
  bool moving = lngInOn || easing || lngMetOn;
  if (lngCard == LNG_CARD_LST) iv = 60000UL;     // memilih: tak perlu animasi
  else if (lngMode == LNG_M_AIM && mpuReady) iv = (lngAhrs.still > 12 && !moving) ? (batSaverOn ? 250UL : 120UL) : (batSaverOn ? 66UL : 33UL);
  else if (moving) iv = 33UL;
  else if (batSaverOn) iv = 15000UL;
  else iv = 140UL;
  if (iv < 1000UL && lngCost > (float)iv - 4.0f) iv = (unsigned long)lngCost + 4UL;   // frame berat: jangan menumpuk
  if (ms - lngTickMs >= iv) {
    float dt = (float)(ms - lngTickMs) * 0.001f; if (dt > 0.25f) dt = 0.25f;
    lngTickMs = ms; needRedraw = true;
    if (easing) {                                                           // zoom tombol: mendekati tujuan secara eksponensial
      lngFov += (lngFovT - lngFov) * (1.0f - expf(-dt / 0.09f));
      if (fabsf(lngFovT - lngFov) < 0.05f) lngFov = lngFovT;
    }
    if (lngInOn) {                                                          // inersia geser
      if (lngMode != LNG_M_PAN || lngDown) lngInOn = false;
      else {
        lngPanPx(lngInVx * dt, lngInVy * dt);
        float kd = expf(-3.0f * dt); lngInVx *= kd; lngInVy *= kd;
        if (fabsf(lngInVx) + fabsf(lngInVy) < 12.0f) lngInOn = false;
      }
    }
  }
}

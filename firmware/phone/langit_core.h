// =====================================================================
// langit_core.h -- inti app LANGIT MALAM (C++ murni, tanpa Arduino; diuji di PC: tests/langit/run.sh)   // LANGIT_V1
// Peta langit di atas kota (lokasi app Cuaca): ~90 bintang terang (katalog J2000, tabel di bawah), garis rasi bintang,
// Matahari, Bulan, dan planet Merkurius..Saturnus. Tanpa internet.
//   * Bintang: koordinat J2000 -> dipresesi ke tanggal -> tinggi/azimut. Ketelitian ~0.1 derajat (cukup utk peta layar).
//   * Matahari/Bulan/planet: elemen orbit sederhana (Paul Schlyter, "How to compute planetary positions") + gangguan
//     utama Bulan, Jupiter dan Saturnus. Ketelitian sekitar 0.3-1 derajat; BUKAN untuk navigasi/astrofotografi.
//   * Azimut diukur dari Utara ke Timur. Peta menghadap ke atas: Utara di atas, TIMUR DI KIRI.
// =====================================================================
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

#define LG_PI   3.14159265358979323846
#define LG_D2R  (LG_PI / 180.0)
#define LG_R2D  (180.0 / LG_PI)

struct LgStar { const char* name; float ra; float dec; float mag; };   // ra jam desimal, dec derajat (J2000)
#define LG_HMS(h, m, s)   ((h) + (m) / 60.0f + (s) / 3600.0f)
#define LG_DN(d, m, s)    ((d) + (m) / 60.0f + (s) / 3600.0f)
#define LG_DS(d, m, s)    (-((d) + (m) / 60.0f + (s) / 3600.0f))
static const LgStar LG_STARS[] = {
  /*  0*/ {"Sirius",         LG_HMS( 6,45, 8.9f), LG_DS(16,42,58), -1.46f}, {"Canopus",   LG_HMS( 6,23,57.1f), LG_DS(52,41,45), -0.74f},
  /*  2*/ {"Arcturus",       LG_HMS(14,15,39.7f), LG_DN(19,10,57), -0.05f}, {"Rigil Kentaurus", LG_HMS(14,39,36.5f), LG_DS(60,50, 2), -0.01f},
  /*  4*/ {"Vega",           LG_HMS(18,36,56.3f), LG_DN(38,47, 1),  0.03f}, {"Capella",   LG_HMS( 5,16,41.4f), LG_DN(45,59,53),  0.08f},
  /*  6*/ {"Rigel",          LG_HMS( 5,14,32.3f), LG_DS( 8,12, 6),  0.13f}, {"Procyon",   LG_HMS( 7,39,18.1f), LG_DN( 5,13,30),  0.34f},
  /*  8*/ {"Achernar",       LG_HMS( 1,37,42.8f), LG_DS(57,14,12),  0.46f}, {"Betelgeuse",LG_HMS( 5,55,10.3f), LG_DN( 7,24,25),  0.50f},
  /* 10*/ {"Hadar",          LG_HMS(14, 3,49.4f), LG_DS(60,22,23),  0.61f}, {"Altair",    LG_HMS(19,50,47.0f), LG_DN( 8,52, 6),  0.76f},
  /* 12*/ {"Acrux",          LG_HMS(12,26,35.9f), LG_DS(63, 5,56),  0.76f}, {"Aldebaran", LG_HMS( 4,35,55.2f), LG_DN(16,30,33),  0.86f},
  /* 14*/ {"Antares",        LG_HMS(16,29,24.5f), LG_DS(26,25,55),  0.96f}, {"Spica",     LG_HMS(13,25,11.6f), LG_DS(11, 9,41),  0.97f},
  /* 16*/ {"Pollux",         LG_HMS( 7,45,18.9f), LG_DN(28, 1,34),  1.14f}, {"Fomalhaut", LG_HMS(22,57,39.0f), LG_DS(29,37,20),  1.16f},
  /* 18*/ {"Deneb",          LG_HMS(20,41,25.9f), LG_DN(45,16,49),  1.25f}, {"Mimosa",    LG_HMS(12,47,43.3f), LG_DS(59,41,19),  1.25f},
  /* 20*/ {"Regulus",        LG_HMS(10, 8,22.3f), LG_DN(11,58, 2),  1.35f}, {"Adhara",    LG_HMS( 6,58,37.5f), LG_DS(28,58,20),  1.50f},
  /* 22*/ {"Castor",         LG_HMS( 7,34,36.0f), LG_DN(31,53,18),  1.58f}, {"Gacrux",    LG_HMS(12,31, 9.9f), LG_DS(57, 6,48),  1.64f},
  /* 24*/ {"Shaula",         LG_HMS(17,33,36.5f), LG_DS(37, 6,14),  1.62f}, {"Bellatrix", LG_HMS( 5,25, 7.9f), LG_DN( 6,20,59),  1.64f},
  /* 26*/ {"Elnath",         LG_HMS( 5,26,17.5f), LG_DN(28,36,27),  1.65f}, {"Miaplacidus",LG_HMS( 9,13,12.2f),LG_DS(69,43, 2),  1.67f},
  /* 28*/ {"Alnilam",        LG_HMS( 5,36,12.8f), LG_DS( 1,12, 7),  1.69f}, {"Alnair",    LG_HMS(22, 8,14.0f), LG_DS(46,57,40),  1.74f},
  /* 30*/ {"Alnitak",        LG_HMS( 5,40,45.5f), LG_DS( 1,56,34),  1.77f}, {"Alioth",    LG_HMS(12,54, 1.7f), LG_DN(55,57,35),  1.76f},
  /* 32*/ {"Dubhe",          LG_HMS(11, 3,43.7f), LG_DN(61,45, 3),  1.79f}, {"Mirfak",    LG_HMS( 3,24,19.4f), LG_DN(49,51,40),  1.79f},
  /* 34*/ {"Wezen",          LG_HMS( 7, 8,23.5f), LG_DS(26,23,36),  1.84f}, {"Sargas",    LG_HMS(17,37,19.1f), LG_DS(42,59,52),  1.87f},
  /* 36*/ {"Kaus Australis", LG_HMS(18,24,10.3f), LG_DS(34,23, 5),  1.85f}, {"Avior",     LG_HMS( 8,22,30.8f), LG_DS(59,30,34),  1.86f},
  /* 38*/ {"Alkaid",         LG_HMS(13,47,32.4f), LG_DN(49,18,48),  1.86f}, {"Menkalinan",LG_HMS( 5,59,31.7f), LG_DN(44,56,51),  1.90f},
  /* 40*/ {"Atria",          LG_HMS(16,48,39.9f), LG_DS(69, 1,40),  1.92f}, {"Alhena",    LG_HMS( 6,37,42.7f), LG_DN(16,23,57),  1.93f},
  /* 42*/ {"Peacock",        LG_HMS(20,25,38.9f), LG_DS(56,44, 6),  1.94f}, {"Polaris",   LG_HMS( 2,31,49.1f), LG_DN(89,15,51),  1.98f},
  /* 44*/ {"Mirzam",         LG_HMS( 6,22,41.9f), LG_DS(17,57,22),  1.98f}, {"Alphard",   LG_HMS( 9,27,35.2f), LG_DS( 8,39,31),  1.98f},
  /* 46*/ {"Hamal",          LG_HMS( 2, 7,10.4f), LG_DN(23,27,45),  2.00f}, {"Diphda",    LG_HMS( 0,43,35.4f), LG_DS(17,59,12),  2.04f},
  /* 48*/ {"Nunki",          LG_HMS(18,55,15.9f), LG_DS(26,17,48),  2.05f}, {"Menkent",   LG_HMS(14, 6,40.9f), LG_DS(36,22,12),  2.06f},
  /* 50*/ {"Mirach",         LG_HMS( 1, 9,43.9f), LG_DN(35,37,14),  2.05f}, {"Alpheratz", LG_HMS( 0, 8,23.3f), LG_DN(29, 5,26),  2.06f},
  /* 52*/ {"Rasalhague",     LG_HMS(17,34,56.1f), LG_DN(12,33,36),  2.08f}, {"Kochab",    LG_HMS(14,50,42.3f), LG_DN(74, 9,20),  2.08f},
  /* 54*/ {"Saiph",          LG_HMS( 5,47,45.4f), LG_DS( 9,40,11),  2.06f}, {"Denebola",  LG_HMS(11,49, 3.6f), LG_DN(14,34,19),  2.14f},
  /* 56*/ {"Algieba",        LG_HMS(10,19,58.4f), LG_DN(19,50,30),  2.28f}, {"Merak",     LG_HMS(11, 1,50.5f), LG_DN(56,22,56),  2.37f},
  /* 58*/ {"Eltanin",        LG_HMS(17,56,36.4f), LG_DN(51,29,20),  2.23f}, {"Larawag",   LG_HMS(16,50, 9.8f), LG_DS(34,17,36),  2.29f},
  /* 60*/ {"Sadr",           LG_HMS(20,22,13.7f), LG_DN(40,15,24),  2.23f}, {"Schedar",   LG_HMS( 0,40,30.4f), LG_DN(56,32,14),  2.24f},
  /* 62*/ {"Mizar",          LG_HMS(13,23,55.5f), LG_DN(54,55,31),  2.23f}, {"Phecda",    LG_HMS(11,53,49.8f), LG_DN(53,41,41),  2.44f},
  /* 64*/ {"Megrez",         LG_HMS(12,15,25.6f), LG_DN(57, 1,57),  3.31f}, {"Imai",      LG_HMS(12,15, 8.7f), LG_DS(58,44,56),  2.80f},
  /* 66*/ {"Dschubba",       LG_HMS(16, 0,20.0f), LG_DS(22,37,18),  2.32f}, {"Acrab",     LG_HMS(16, 5,26.2f), LG_DS(19,48,19),  2.62f},
  /* 68*/ {"Mintaka",        LG_HMS( 5,32, 0.4f), LG_DS( 0,17,57),  2.23f}, {"Aludra",    LG_HMS( 7,24, 5.7f), LG_DS(29,18,11),  2.45f},
  /* 70*/ {"Zubenelgenubi",  LG_HMS(14,50,41.2f), LG_DS(15,59,50),  2.75f}, {"Kaus Media",LG_HMS(18,21,18.6f), LG_DS(29,49,41),  2.70f},
  /* 72*/ {"Kaus Borealis",  LG_HMS(18,27,58.2f), LG_DS(25,25,18),  2.81f}, {"Ascella",   LG_HMS(19, 2,36.7f), LG_DS(29,52,49),  2.60f},
  /* 74*/ {"Tau Sgr",        LG_HMS(19, 6,56.4f), LG_DS(27,40,14),  3.32f}, {"Lesath",    LG_HMS(17,30,45.8f), LG_DS(37,17,45),  2.69f},
  /* 76*/ {"Eta Sco",        LG_HMS(17,12, 9.2f), LG_DS(43,14,22),  3.33f}, {"Zeta Sco",  LG_HMS(16,53,59.7f), LG_DS(42,21,43),  3.62f},
  /* 78*/ {"Mu Sco",         LG_HMS(16,51,52.2f), LG_DS(38, 2,51),  3.04f}, {"Alphecca",  LG_HMS(15,34,41.3f), LG_DN(26,42,53),  2.23f},
  /* 80*/ {"Algol",          LG_HMS( 3, 8,10.1f), LG_DN(40,57,20),  2.10f}, {"Alderamin", LG_HMS(21,18,34.8f), LG_DN(62,35, 8),  2.51f},
  /* 82*/ {"Enif",           LG_HMS(21,44,11.2f), LG_DN( 9,52,30),  2.39f}, {"Markab",    LG_HMS(23, 4,45.7f), LG_DN(15,12,19),  2.49f},
  /* 84*/ {"Scheat",         LG_HMS(23, 3,46.5f), LG_DN(28, 4,58),  2.42f}, {"Algenib",   LG_HMS( 0,13,14.2f), LG_DN(15,11, 1),  2.83f},
  /* 86*/ {"Albireo",        LG_HMS(19,30,43.3f), LG_DN(27,57,35),  3.18f}, {"Gienah",    LG_HMS(20,46,12.7f), LG_DN(33,58,13),  2.48f},
  /* 88*/ {"Fawaris",        LG_HMS(19,44,58.5f), LG_DN(45, 7,51),  2.87f}, {"Tarazed",   LG_HMS(19,46,15.6f), LG_DN(10,36,48),  2.72f},
  /* 90*/ {"Alshain",        LG_HMS(19,55,18.8f), LG_DN( 6,24,24),  3.71f}, {"Zosma",     LG_HMS(11,14, 6.5f), LG_DN(20,31,25),  2.56f},
};
#undef LG_HMS
#undef LG_DN
#undef LG_DS
#define LG_NSTARS ((int)(sizeof(LG_STARS) / sizeof(LG_STARS[0])))
// Garis rasi bintang (pasangan indeks ke LG_STARS)
static const uint8_t LG_LINES[][2] = {
  {9,30},{25,68},{30,28},{28,68},{30,54},{68,6},{9,25},                         // Orion
  {12,23},{19,65},                                                              // Crux (Salib Selatan)
  {32,57},{57,63},{63,64},{64,32},{64,31},{31,62},{62,38},                      // Biduk
  {67,66},{66,14},{14,59},{59,78},{78,77},{77,76},{76,35},{35,24},{24,75},      // Scorpius
  {36,71},{71,72},{72,48},{48,73},{73,71},{73,74},{74,48},                      // Sagitarius
  {18,60},{60,86},{87,60},{60,88},                                              // Cygnus
  {83,84},{84,51},{51,85},{85,83},{51,50},                                      // Pegasus & Andromeda
  {20,56},{56,91},{91,55},                                                      // Leo
  {4,18},{18,11},{11,4},                                                        // Segitiga Musim Panas
  {22,16},{0,21},{21,34},{34,69},{0,44},{10,3},{89,11},{11,90},                 // Gemini, Canis Major, penunjuk Centaurus, Aquila
};
#define LG_NLINES ((int)(sizeof(LG_LINES) / sizeof(LG_LINES[0])))

// ---------------------------------------------------------------- waktu & koordinat
static inline double lgRev(double x) { x = fmod(x, 360.0); if (x < 0) x += 360.0; return x; }
static inline double lgJd(int64_t unixSec) { return (double)unixSec / 86400.0 + 2440587.5; }
static inline double lgGmstDeg(double jd) { return lgRev(280.46061837 + 360.98564736629 * (jd - 2451545.0)); }

// Presesi J2000 -> tanggal jd. ra jam, dec derajat (masuk & keluar).
static inline void lgPrecess(double raH, double decD, double jd, double* raOut, double* decOut) {
  double T = (jd - 2451545.0) / 36525.0, as = LG_D2R / 3600.0;
  double zeta = (2306.2181 * T + 0.30188 * T * T + 0.017998 * T * T * T) * as;
  double z    = (2306.2181 * T + 1.09468 * T * T + 0.018203 * T * T * T) * as;
  double th   = (2004.3109 * T - 0.42665 * T * T - 0.041833 * T * T * T) * as;
  double a = raH * 15.0 * LG_D2R, d = decD * LG_D2R;
  double A = cos(d) * sin(a + zeta);
  double B = cos(th) * cos(d) * cos(a + zeta) - sin(th) * sin(d);
  double C = sin(th) * cos(d) * cos(a + zeta) + cos(th) * sin(d);
  double ra2 = atan2(A, B) + z;
  *raOut = lgRev(ra2 * LG_R2D) / 15.0;
  *decOut = asin(C > 1 ? 1 : (C < -1 ? -1 : C)) * LG_R2D;
}
// Tinggi & azimut (Utara=0, Timur=90) dari RA/Dec tanggal-ini dan waktu bintang lokal (derajat).
static inline void lgAltAzLst(double raH, double decD, double latD, double lstDeg, double* alt, double* az) {
  double ha = (lstDeg - raH * 15.0) * LG_D2R, d = decD * LG_D2R, la = latD * LG_D2R;
  double sa = sin(d) * sin(la) + cos(d) * cos(la) * cos(ha);
  if (sa > 1) sa = 1;
  if (sa < -1) sa = -1;
  *alt = asin(sa) * LG_R2D;
  double y = -cos(d) * sin(ha), x = sin(d) * cos(la) - cos(d) * sin(la) * cos(ha);
  *az = lgRev(atan2(y, x) * LG_R2D);
}
static inline void lgAltAz(double raH, double decD, double latD, double lonEastD, double jd, double* alt, double* az) {
  lgAltAzLst(raH, decD, latD, lgRev(lgGmstDeg(jd) + lonEastD), alt, az);
}
// Proyeksi langit-penuh (equidistant): pusat = zenit, tepi lingkaran radius R = horizon. false bila di bawah horizon (alt < minAlt).
static inline bool lgProject(double alt, double az, double minAlt, int R, int cx, int cy, int* x, int* y) {
  if (alt < minAlt) return false;
  double r = (90.0 - alt) / 90.0 * R, a = az * LG_D2R;
  *x = cx - (int)lround(r * sin(a));          // timur di kiri
  *y = cy - (int)lround(r * cos(a));
  return true;
}
static inline double lgSep(double ra1H, double dec1D, double ra2H, double dec2D) {   // jarak sudut (derajat)
  double a1 = ra1H * 15.0 * LG_D2R, a2 = ra2H * 15.0 * LG_D2R, d1 = dec1D * LG_D2R, d2 = dec2D * LG_D2R;
  double c = sin(d1) * sin(d2) + cos(d1) * cos(d2) * cos(a1 - a2);
  if (c > 1) c = 1;
  if (c < -1) c = -1;
  return acos(c) * LG_R2D;
}

// ---------------------------------------------------------------- Matahari, Bulan, planet
enum { LG_SUN = 0, LG_MOON = 1, LG_MERCURY = 2, LG_VENUS = 3, LG_MARS = 4, LG_JUPITER = 5, LG_SATURN = 6, LG_NBODY = 7 };
static const char* const LG_BODY_NAME[LG_NBODY] = { "Matahari", "Bulan", "Merkurius", "Venus", "Mars", "Jupiter", "Saturnus" };

static inline double lgSinD(double d) { return sin(d * LG_D2R); }
static inline double lgCosD(double d) { return cos(d * LG_D2R); }
static inline double lgKepler(double Mdeg, double e) {   // anomali eksentrik (derajat)
  double E = Mdeg + e * LG_R2D * lgSinD(Mdeg) * (1.0 + e * lgCosD(Mdeg));
  for (int i = 0; i < 12; i++) {
    double dE = (E - e * LG_R2D * lgSinD(E) - Mdeg) / (1.0 - e * lgCosD(E));
    E -= dE; if (fabs(dE) < 1e-6) break;
  }
  return E;
}
struct LgSunState { double xs, ys, r, lon, M, w; };
static inline LgSunState lgSunState(double d) {
  LgSunState s;
  s.w = 282.9404 + 4.70935e-5 * d; double e = 0.016709 - 1.151e-9 * d; s.M = lgRev(356.0470 + 0.9856002585 * d);
  double E = lgKepler(s.M, e);
  double xv = lgCosD(E) - e, yv = sqrt(1.0 - e * e) * lgSinD(E);
  double v = atan2(yv, xv) * LG_R2D; s.r = sqrt(xv * xv + yv * yv);
  s.lon = lgRev(v + s.w);
  s.xs = s.r * lgCosD(s.lon); s.ys = s.r * lgSinD(s.lon);
  return s;
}
static inline void lgEclToEq(double x, double y, double z, double ecl, double* raH, double* decD) {
  double ye = y * lgCosD(ecl) - z * lgSinD(ecl), ze = y * lgSinD(ecl) + z * lgCosD(ecl);
  *raH = lgRev(atan2(ye, x) * LG_R2D) / 15.0;
  *decD = atan2(ze, sqrt(x * x + ye * ye)) * LG_R2D;
}
// id = LG_*. ra jam / dec derajat (tanggal-ini, geosentris). distOut: AU (planet, Matahari) atau radius Bumi (Bulan).
static inline void lgBody(int id, double jd, double* raH, double* decD, double* distOut) {
  double tmpRa, tmpDec;
  if (!raH) raH = &tmpRa;
  if (!decD) decD = &tmpDec;
  double d = jd - 2451543.5;                      // hari sejak 1999-12-31 0h UT
  double ecl = 23.4393 - 3.563e-7 * d;
  LgSunState sun = lgSunState(d);
  if (id == LG_SUN) { lgEclToEq(sun.xs, sun.ys, 0.0, ecl, raH, decD); if (distOut) *distOut = sun.r; return; }

  if (id == LG_MOON) {
    double N = lgRev(125.1228 - 0.0529538083 * d), i = 5.1454, w = lgRev(318.0634 + 0.1643573223 * d);
    double a = 60.2666, e = 0.054900, M = lgRev(115.3654 + 13.0649929509 * d);
    double E = lgKepler(M, e);
    double xv = a * (lgCosD(E) - e), yv = a * sqrt(1.0 - e * e) * lgSinD(E);
    double v = atan2(yv, xv) * LG_R2D, r = sqrt(xv * xv + yv * yv);
    double xh = r * (lgCosD(N) * lgCosD(v + w) - lgSinD(N) * lgSinD(v + w) * lgCosD(i));
    double yh = r * (lgSinD(N) * lgCosD(v + w) + lgCosD(N) * lgSinD(v + w) * lgCosD(i));
    double zh = r * lgSinD(v + w) * lgSinD(i);
    double lon = atan2(yh, xh) * LG_R2D, lat = atan2(zh, sqrt(xh * xh + yh * yh)) * LG_R2D;
    double Ms = sun.M, Mm = M, Lm = N + w + M, Ls = sun.w + sun.M, D = Lm - Ls, F = Lm - N;
    lon += -1.274 * lgSinD(Mm - 2 * D) + 0.658 * lgSinD(2 * D) - 0.186 * lgSinD(Ms) - 0.059 * lgSinD(2 * Mm - 2 * D)
           - 0.057 * lgSinD(Mm - 2 * D + Ms) + 0.053 * lgSinD(Mm + 2 * D) + 0.046 * lgSinD(2 * D - Ms) + 0.041 * lgSinD(Mm - Ms)
           - 0.035 * lgSinD(D) - 0.031 * lgSinD(Mm + Ms) - 0.015 * lgSinD(2 * F - 2 * D) + 0.011 * lgSinD(Mm - 4 * D);
    lat += -0.173 * lgSinD(F - 2 * D) - 0.055 * lgSinD(Mm - F - 2 * D) - 0.046 * lgSinD(Mm + F - 2 * D) + 0.033 * lgSinD(F + 2 * D) + 0.017 * lgSinD(2 * Mm + F);
    double xg = r * lgCosD(lat) * lgCosD(lon), yg = r * lgCosD(lat) * lgSinD(lon), zg = r * lgSinD(lat);
    lgEclToEq(xg, yg, zg, ecl, raH, decD);
    if (distOut) *distOut = r;
    return;
  }

  double N, i, w, a, e, M;
  switch (id) {
    case LG_MERCURY: N = 48.3313 + 3.24587e-5 * d;  i = 7.0047 + 5.00e-8 * d;   w = 29.1241 + 1.01444e-5 * d;  a = 0.387098; e = 0.205635 + 5.59e-10 * d;  M = 168.6562 + 4.0923344368 * d; break;
    case LG_VENUS:   N = 76.6799 + 2.46590e-5 * d;  i = 3.3946 + 2.75e-8 * d;   w = 54.8910 + 1.38374e-5 * d;  a = 0.723330; e = 0.006773 - 1.302e-9 * d;  M = 48.0052 + 1.6021302244 * d;  break;
    case LG_MARS:    N = 49.5574 + 2.11081e-5 * d;  i = 1.8497 - 1.78e-8 * d;   w = 286.5016 + 2.92961e-5 * d; a = 1.523688; e = 0.093405 + 2.516e-9 * d;  M = 18.6021 + 0.5240207766 * d;  break;
    case LG_JUPITER: N = 100.4542 + 2.76854e-5 * d; i = 1.3030 - 1.557e-7 * d;  w = 273.8777 + 1.64505e-5 * d; a = 5.20256;  e = 0.048498 + 4.469e-9 * d;  M = 19.8950 + 0.0830853001 * d;  break;
    default:         N = 113.6634 + 2.38980e-5 * d; i = 2.4886 - 1.081e-7 * d;  w = 339.3939 + 2.97661e-5 * d; a = 9.55475;  e = 0.055546 - 9.499e-9 * d;  M = 316.9670 + 0.0334442282 * d; break;
  }
  N = lgRev(N); w = lgRev(w); M = lgRev(M);
  double E = lgKepler(M, e);
  double xv = a * (lgCosD(E) - e), yv = a * sqrt(1.0 - e * e) * lgSinD(E);
  double v = atan2(yv, xv) * LG_R2D, r = sqrt(xv * xv + yv * yv);
  double xh = r * (lgCosD(N) * lgCosD(v + w) - lgSinD(N) * lgSinD(v + w) * lgCosD(i));
  double yh = r * (lgSinD(N) * lgCosD(v + w) + lgCosD(N) * lgSinD(v + w) * lgCosD(i));
  double zh = r * lgSinD(v + w) * lgSinD(i);
  if (id == LG_JUPITER || id == LG_SATURN) {      // gangguan timbal-balik Jupiter-Saturnus
    double Mj = lgRev(19.8950 + 0.0830853001 * d), Ms = lgRev(316.9670 + 0.0334442282 * d);
    double lon = atan2(yh, xh) * LG_R2D, lat = atan2(zh, sqrt(xh * xh + yh * yh)) * LG_R2D, rr = sqrt(xh * xh + yh * yh + zh * zh);
    if (id == LG_JUPITER) {
      lon += -0.332 * lgSinD(2 * Mj - 5 * Ms - 67.6) - 0.056 * lgSinD(2 * Mj - 2 * Ms + 21) + 0.042 * lgSinD(3 * Mj - 5 * Ms + 21)
             - 0.036 * lgSinD(Mj - 2 * Ms) + 0.022 * lgCosD(Mj - Ms) + 0.023 * lgSinD(2 * Mj - 3 * Ms + 52) - 0.016 * lgSinD(Mj - 5 * Ms - 69);
    } else {
      lon += 0.812 * lgSinD(2 * Mj - 5 * Ms - 67.6) - 0.229 * lgCosD(2 * Mj - 4 * Ms - 2) + 0.119 * lgSinD(Mj - 2 * Ms - 3)
             + 0.046 * lgSinD(2 * Mj - 6 * Ms - 69) + 0.014 * lgSinD(Mj - 3 * Ms + 32);
      lat += -0.020 * lgCosD(2 * Mj - 4 * Ms - 2) + 0.018 * lgSinD(2 * Mj - 6 * Ms - 49);
    }
    xh = rr * lgCosD(lat) * lgCosD(lon); yh = rr * lgCosD(lat) * lgSinD(lon); zh = rr * lgSinD(lat);
  }
  double xg = xh + sun.xs, yg = yh + sun.ys, zg = zh;
  lgEclToEq(xg, yg, zg, ecl, raH, decD);
  if (distOut) *distOut = sqrt(xg * xg + yg * yg + zg * zg);
}
// Fraksi piringan Bulan yang terang (0..1) dari elongasi Matahari-Bulan.
static inline double lgMoonLit(double jd) {
  double rs, ds, rm, dm; lgBody(LG_SUN, jd, &rs, &ds, 0); lgBody(LG_MOON, jd, &rm, &dm, 0);
  double el = lgSep(rs, ds, rm, dm) * LG_D2R;
  return (1.0 - cos(el)) / 2.0;
}
// Paralaks Bulan (tinggi tampak dari permukaan Bumi lebih rendah ~1 derajat). distEr = jarak dalam radius Bumi.
static inline double lgMoonParallaxDeg(double distEr, double altDeg) { return asin(1.0 / distEr) * LG_R2D * cos(altDeg * LG_D2R); }

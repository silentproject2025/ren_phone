// =====================================================================
// langit_core.h -- inti app LANGIT MALAM (C++ murni, tanpa Arduino; diuji di PC: tests/langit/run.sh)   // LANGIT_V1 + LANGIT_V2
// Peta langit di atas kota (lokasi app Cuaca): ~90 bintang terang (katalog J2000, tabel di bawah), garis rasi bintang,
// Matahari, Bulan, dan planet Merkurius..Saturnus. Tanpa internet.
//   * Bintang: koordinat J2000 -> dipresesi ke tanggal -> tinggi/azimut. Ketelitian ~0.1 derajat (cukup utk peta layar).
//   * Matahari/Bulan/planet: elemen orbit sederhana (Paul Schlyter, "How to compute planetary positions") + gangguan
//     utama Bulan, Jupiter dan Saturnus. Ketelitian sekitar 0.3-1 derajat; BUKAN untuk navigasi/astrofotografi.
//   * Azimut diukur dari Utara ke Timur. Peta menghadap ke atas: Utara di atas, TIMUR DI KIRI.
//   * LANGIT_V2 (bagian bawah berkas): vektor & kamera (mode Arahkan/Geser), filter arah HP dari akselerometer+giro (LgAhrs),
//     pemetaan sumbu sensor ke layar (LgMap), terbit/terbenam, Bima Sakti, fase Bulan, data kartu (jarak, rasi, fakta).
// =====================================================================
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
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

// =====================================================================
// LANGIT_V2 -- arahkan HP ke langit, kartu objek, Bima Sakti, terbit/terbenam
// =====================================================================

// ---------------------------------------------------------------- vektor 3D (E, N, U)
struct LgV3 { float x, y, z; };
static inline LgV3 lgV3(float x, float y, float z) { LgV3 v; v.x = x; v.y = y; v.z = z; return v; }
static inline float lgDot(const LgV3& a, const LgV3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline LgV3 lgCross(const LgV3& a, const LgV3& b) { return lgV3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline LgV3 lgNorm(const LgV3& a) {
  float n = sqrtf(a.x * a.x + a.y * a.y + a.z * a.z);
  return n > 1e-9f ? lgV3(a.x / n, a.y / n, a.z / n) : lgV3(0, 0, 1);
}
// tinggi/azimut (derajat) -> vektor satuan (x = Timur, y = Utara, z = Atas)
static inline LgV3 lgAltAzVec(double altD, double azD) {
  double ca = cos(altD * LG_D2R);
  return lgV3((float)(ca * sin(azD * LG_D2R)), (float)(ca * cos(azD * LG_D2R)), (float)sin(altD * LG_D2R));
}
static inline void lgVecAltAz(const LgV3& v, double* alt, double* az) {
  double z = v.z; if (z > 1) z = 1; if (z < -1) z = -1;
  *alt = asin(z) * LG_R2D;
  *az = lgRev(atan2((double)v.x, (double)v.y) * LG_R2D);
}

// ---------------------------------------------------------------- kamera (pinhole, proyeksi gnomonik)
// r = kanan layar, u = atas layar, f = arah pandang (semuanya vektor satuan di sistem E,N,U); focal dalam piksel.
struct LgCam { LgV3 r, u, f; float focal; int cx, cy; };
static inline LgCam lgCamFromAzAlt(double az0, double alt0, double rollD, float focal, int cx, int cy) {
  LgCam c;
  LgV3 F = lgAltAzVec(alt0, az0);
  LgV3 R0 = lgV3((float)cos(az0 * LG_D2R), (float)-sin(az0 * LG_D2R), 0.0f);
  LgV3 U0 = lgCross(R0, F);
  float cr = (float)cos(rollD * LG_D2R), sr = (float)sin(rollD * LG_D2R);
  c.r = lgV3(R0.x * cr + U0.x * sr, R0.y * cr + U0.y * sr, R0.z * cr + U0.z * sr);
  c.u = lgV3(U0.x * cr - R0.x * sr, U0.y * cr - R0.y * sr, U0.z * cr - R0.z * sr);
  c.f = F; c.focal = focal; c.cx = cx; c.cy = cy;
  return c;
}
// false bila titik di belakang kamera / terlalu jauh dari layar
static inline bool lgCamProject(const LgCam& c, const LgV3& p, int* x, int* y) {
  float d = lgDot(p, c.f);
  if (d < 0.08f) return false;
  float sx = lgDot(p, c.r) / d, sy = lgDot(p, c.u) / d;
  if (sx > 12.0f || sx < -12.0f || sy > 12.0f || sy < -12.0f) return false;
  *x = c.cx + (int)lroundf(c.focal * sx);
  *y = c.cy - (int)lroundf(c.focal * sy);
  return true;
}
// fokus (piksel) agar sisi terpendek layar (minSide piksel) mencakup fovDeg derajat
static inline float lgFocalForFov(int minSide, double fovDeg) { return (float)((minSide / 2.0) / tan(fovDeg * 0.5 * LG_D2R)); }

// ---------------------------------------------------------------- pemetaan sumbu sensor -> layar
// Sensor gerak terpasang beda-beda tiap papan. Dipelajari dari gravitasi: saat HP ditegakkan (layar menghadap kita, atas layar ke atas)
// gravitasi di bidang layar menunjuk ke "atas layar". (ux, uy) = arah atas layar di sumbu sensor; kanan layar = (uy, -ux); sumbu Z = keluar layar.
struct LgMap { float ux, uy; bool ok; };
static inline void lgMapReset(LgMap* m, bool landscape) { m->ux = landscape ? 0.0f : 1.0f; m->uy = landscape ? 1.0f : 0.0f; m->ok = false; }
// true bila contoh dipakai (HP cukup tegak).
static inline bool lgMapLearn(LgMap* m, float ax, float ay, float az) {
  float h = sqrtf(ax * ax + ay * ay);
  if (h < 0.7f || fabsf(az) > 0.72f) return false;
  float cx = ax / h, cy = ay / h;
  if (!m->ok) { m->ux = cx; m->uy = cy; m->ok = true; return true; }
  float nx = m->ux * 0.85f + cx * 0.15f, ny = m->uy * 0.85f + cy * 0.15f, n = sqrtf(nx * nx + ny * ny);
  if (n > 0.2f) { m->ux = nx / n; m->uy = ny / n; }
  else { m->ux = cx; m->uy = cy; }
  return true;
}
static inline void lgMapToDisplay(const LgMap& m, float sx, float sy, float sz, float* dx, float* dy, float* dz) {
  *dx = sx * m.uy - sy * m.ux;
  *dy = sx * m.ux + sy * m.uy;
  *dz = sz;
}

// ---------------------------------------------------------------- filter arah HP (akselerometer + giro, tanpa kompas)
// m[baris][kolom] memetakan vektor sistem LAYAR (kanan, atas, keluar) ke sistem DUNIA (Timur, Utara, Atas).
// Kolom 0 = kanan layar di dunia, kolom 1 = atas layar, kolom 2 = keluar layar (arah pandang kamera belakang = -kolom 2).
// Kemiringan (naik/turun, miring) tepat dari gravitasi; arah mata angin (azimut) hanya dari giro, jadi hanyut pelan dan perlu "Sejajarkan".
struct LgAhrs {
  float m[3][3];
  float bx, by, bz;       // bias giro (rad/s) dipelajari saat HP diam
  int   still;            // jumlah sampel berturut-turut yang diam
  bool  ok;
};
static inline void lgAhrsReset(LgAhrs* a) {
  memset(a, 0, sizeof(*a));
  a->m[0][0] = 1; a->m[1][1] = 1; a->m[2][2] = 1;
}
static inline void lgAhrsOrtho(LgAhrs* a) {      // Gram-Schmidt pada kolom
  LgV3 c0 = lgV3(a->m[0][0], a->m[1][0], a->m[2][0]);
  LgV3 c1 = lgV3(a->m[0][1], a->m[1][1], a->m[2][1]);
  c0 = lgNorm(c0);
  float d = lgDot(c0, c1);
  c1 = lgNorm(lgV3(c1.x - d * c0.x, c1.y - d * c0.y, c1.z - d * c0.z));
  LgV3 c2 = lgCross(c0, c1);
  a->m[0][0] = c0.x; a->m[1][0] = c0.y; a->m[2][0] = c0.z;
  a->m[0][1] = c1.x; a->m[1][1] = c1.y; a->m[2][1] = c1.z;
  a->m[0][2] = c2.x; a->m[1][2] = c2.y; a->m[2][2] = c2.z;
}
// arah "atas dunia" dilihat dari sistem layar = baris ke-3 matriks
static inline LgV3 lgAhrsUpInDisplay(const LgAhrs* a) { return lgV3(a->m[2][0], a->m[2][1], a->m[2][2]); }
static inline LgCam lgAhrsCam(const LgAhrs* a, float focal, int cx, int cy) {
  LgCam c;
  c.r = lgV3(a->m[0][0], a->m[1][0], a->m[2][0]);
  c.u = lgV3(a->m[0][1], a->m[1][1], a->m[2][1]);
  c.f = lgV3(-a->m[0][2], -a->m[1][2], -a->m[2][2]);
  c.focal = focal; c.cx = cx; c.cy = cy;
  return c;
}
// Mulai dari satu pembacaan akselerometer (sistem layar, satuan g). Azimut awal: atas layar menghadap Utara (atau arah pandang bila condong).
static inline void lgAhrsInitFromAccel(LgAhrs* a, float dx, float dy, float dz, double headingDeg) {
  LgV3 up = lgNorm(lgV3(dx, dy, dz));
  LgV3 t = fabsf(up.y) < 0.9f ? lgV3(0, 1, 0) : lgV3(0, 0, -1);
  float d = lgDot(t, up);
  LgV3 north = lgNorm(lgV3(t.x - d * up.x, t.y - d * up.y, t.z - d * up.z));
  LgV3 east = lgCross(north, up);
  // baris dunia: Timur, Utara, Atas (masing-masing dalam koordinat layar)
  a->m[0][0] = east.x;  a->m[0][1] = east.y;  a->m[0][2] = east.z;
  a->m[1][0] = north.x; a->m[1][1] = north.y; a->m[1][2] = north.z;
  a->m[2][0] = up.x;    a->m[2][1] = up.y;    a->m[2][2] = up.z;
  lgAhrsOrtho(a);
  a->ok = true; a->still = 0;
  (void)headingDeg;
}
// geser semua azimut dunia sebesar dAzDeg (positif = searah jarum jam dilihat dari atas)
static inline void lgAhrsTurn(LgAhrs* a, double dAzDeg) {
  double c = cos(dAzDeg * LG_D2R), s = sin(dAzDeg * LG_D2R);
  for (int j = 0; j < 3; j++) {
    double e = a->m[0][j], n = a->m[1][j];
    a->m[0][j] = (float)(e * c + n * s);
    a->m[1][j] = (float)(n * c - e * s);
  }
}
// azimut arah pandang (derajat); false bila terlalu mendekati zenit/nadir
static inline bool lgAhrsHeading(const LgAhrs* a, double* azDeg) {
  float fx = -a->m[0][2], fy = -a->m[1][2];
  if (sqrtf(fx * fx + fy * fy) < 0.3f) return false;
  *azDeg = lgRev(atan2((double)fx, (double)fy) * LG_R2D);
  return true;
}
// rotasi kecil mengikuti sumbu layar: M <- M * exp([t]x), t = vektor putar (rad)
static inline void lgAhrsRotate(LgAhrs* a, float tx, float ty, float tz) {
  float th = sqrtf(tx * tx + ty * ty + tz * tz);
  if (th < 1e-7f) return;
  float kx = tx / th, ky = ty / th, kz = tz / th, c = cosf(th), s = sinf(th), v = 1.0f - c;
  float Rm[3][3] = {
    { c + kx * kx * v,      kx * ky * v - kz * s,  kx * kz * v + ky * s },
    { ky * kx * v + kz * s, c + ky * ky * v,       ky * kz * v - kx * s },
    { kz * kx * v - ky * s, kz * ky * v + kx * s,  c + kz * kz * v }
  };
  float n[3][3];
  for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) n[i][j] = a->m[i][0] * Rm[0][j] + a->m[i][1] * Rm[1][j] + a->m[i][2] * Rm[2][j];
  memcpy(a->m, n, sizeof(n));
  lgAhrsOrtho(a);
}
// Satu langkah: gx..gz = laju sudut sistem layar (rad/s), ax..az = akselerometer sistem layar (g), dt detik.
static inline void lgAhrsUpdate(LgAhrs* a, float gx, float gy, float gz, float ax, float ay, float az, float dt) {
  if (!a->ok) return;
  if (dt < 0.002f) dt = 0.002f;
  if (dt > 0.25f) dt = 0.25f;
  float gm = sqrtf(ax * ax + ay * ay + az * az);
  bool gOk = gm > 0.75f && gm < 1.25f;
  // bias giro: dipelajari saat diam (laju sudut < ~1.5 derajat/detik)
  float rawMag = sqrtf(gx * gx + gy * gy + gz * gz);
  if (rawMag < 0.026f && gOk) {
    if (a->still < 1000) a->still++;
    if (a->still > 6) {
      a->bx += (gx - a->bx) * 0.04f; a->by += (gy - a->by) * 0.04f; a->bz += (gz - a->bz) * 0.04f;
      const float L = 0.0175f;
      a->bx = a->bx > L ? L : (a->bx < -L ? -L : a->bx);
      a->by = a->by > L ? L : (a->by < -L ? -L : a->by);
      a->bz = a->bz > L ? L : (a->bz < -L ? -L : a->bz);
    }
  } else a->still = 0;
  float wx = gx - a->bx, wy = gy - a->by, wz = gz - a->bz;
  if (a->still > 3) { wx = 0; wy = 0; wz = 0; }            // diam: jangan integrasikan derau (hanyut azimut)
  lgAhrsRotate(a, wx * dt, wy * dt, wz * dt);
  if (gOk) {                                               // koreksi kemiringan dari gravitasi (setelah giro, supaya tidak ketinggalan)
    LgV3 meas = lgNorm(lgV3(ax, ay, az));
    LgV3 pred = lgAhrsUpInDisplay(a);
    LgV3 e = lgCross(meas, pred);
    const float kp = 1.6f;
    lgAhrsRotate(a, kp * e.x * dt, kp * e.y * dt, kp * e.z * dt);
  }
}

// ---------------------------------------------------------------- Bima Sakti: bidang galaksi (l, b) -> RA/Dec J2000
static inline void lgGalToEq(double lDeg, double bDeg, double* raH, double* decD) {
  const double raG = 192.85948 * LG_D2R, decG = 27.12825 * LG_D2R, lN = 122.93192 * LG_D2R;
  double l = lDeg * LG_D2R, b = bDeg * LG_D2R;
  double sd = sin(b) * sin(decG) + cos(b) * cos(decG) * cos(lN - l);
  sd = sd > 1 ? 1 : (sd < -1 ? -1 : sd);
  double dec = asin(sd);
  double y = cos(b) * sin(lN - l), x = sin(b) * cos(decG) - cos(b) * sin(decG) * cos(lN - l);
  *raH = lgRev((raG + atan2(y, x)) * LG_R2D) / 15.0;
  *decD = dec * LG_R2D;
}
// terang relatif pita pada bujur galaksi l (puncak di inti, l = 0)
static inline float lgMwBright(double lDeg) {
  double d = lDeg; while (d > 180) d -= 360; while (d < -180) d += 360;
  double w = 0.35 + 0.65 * exp(-(d * d) / (2.0 * 55.0 * 55.0));
  return (float)w;
}

// ---------------------------------------------------------------- terbit / terbenam
struct LgTarget { int kind; int idx; double ra, dec; };            // kind 0 = bintang (ra/dec sudah dipresesi), 1 = benda tata surya (idx = LG_*)
static inline double lgTargetAlt(const LgTarget& t, double jd, double latD, double lonD) {
  double ra = t.ra, dec = t.dec, dist = 1.0, alt, az;
  if (t.kind == 1) lgBody(t.idx, jd, &ra, &dec, &dist);
  lgAltAz(ra, dec, latD, lonD, jd, &alt, &az);
  if (t.kind == 1 && t.idx == LG_MOON) alt -= lgMoonParallaxDeg(dist, alt);
  return alt;
}
// Cari kejadian pertama terbit & terbenam dalam 24 jam dari jd0. riseJd/setJd = 0 bila tak ada.
// Hasil: +1 = sepanjang jendela di atas ambang h0, -1 = di bawah, 0 = biasa.
static inline int lgRiseSet(const LgTarget& t, double jd0, double latD, double lonD, double h0, double* riseJd, double* setJd) {
  *riseJd = 0; *setJd = 0;
  const int N = 144; const double step = 1.0 / 144.0;
  double pj = jd0, pa = lgTargetAlt(t, pj, latD, lonD);
  bool above0 = pa >= h0, anyAbove = above0, anyBelow = !above0;
  for (int i = 1; i <= N; i++) {
    double j = jd0 + i * step, a = lgTargetAlt(t, j, latD, lonD);
    bool ab = a >= h0;
    if (ab) anyAbove = true; else anyBelow = true;
    if (ab != (pa >= h0)) {
      double lo = pj, hi = j;
      for (int k = 0; k < 9; k++) {
        double mid = (lo + hi) * 0.5, am = lgTargetAlt(t, mid, latD, lonD);
        if ((am >= h0) == (pa >= h0)) lo = mid; else hi = mid;
      }
      double ev = (lo + hi) * 0.5;
      if (ab) { if (*riseJd == 0) *riseJd = ev; } else { if (*setJd == 0) *setJd = ev; }
    }
    pj = j; pa = a;
  }
  if (!anyBelow) return 1;
  if (!anyAbove) return -1;
  return 0;
}
#define LG_H0_STAR  (-0.567)
#define LG_H0_LIMB  (-0.833)

// ---------------------------------------------------------------- fase Bulan
static const char* const LG_PHASE_NAME[8] = { "Bulan baru", "Sabit awal", "Separuh awal", "Cembung awal", "Purnama", "Cembung akhir", "Separuh akhir", "Sabit akhir" };
static inline int lgMoonPhaseIdx(double jd) {
  double rs, ds, rm, dm; lgBody(LG_SUN, jd, &rs, &ds, 0); lgBody(LG_MOON, jd, &rm, &dm, 0);
  double D = lgRev((rm - rs) * 15.0);
  return ((int)floor((D + 22.5) / 45.0)) % 8;
}
static inline bool lgMoonWaxing(double jd) {
  double rs, ds, rm, dm; lgBody(LG_SUN, jd, &rs, &ds, 0); lgBody(LG_MOON, jd, &rm, &dm, 0);
  return lgRev((rm - rs) * 15.0) < 180.0;
}

// ---------------------------------------------------------------- format angka & tahun
static inline void lgFmtNum(char* out, size_t cap, double v, int dec) {     // koma desimal ala Indonesia
  snprintf(out, cap, "%.*f", dec, v);
  for (char* p = out; *p; p++) if (*p == '.') *p = ',';
}
static inline int lgYearOf(double jd) { return (int)floor(2000.0 + (jd - 2451545.0) / 365.2425); }
// kompas 8 arah (huruf Indonesia): U TL T TG S BD B BL
static inline const char* lgCompass8(double azDeg) {
  static const char* const n[8] = { "U", "TL", "T", "TG", "S", "BD", "B", "BL" };
  return n[((int)floor((lgRev(azDeg) + 22.5) / 45.0)) & 7];
}

// ---------------------------------------------------------------- data kartu: jarak, rasi, fakta (urutan = LG_STARS)
static const float LG_STAR_LY[] = {
  /*  0*/ 8.6f, 310, 37, 4.4f, 25, 43, 860, 11.5f, 139, 550, 390, 17, 320, 65, 550, 250, 34, 25, 2600, 280,
  /* 20*/ 79, 430, 51, 88, 570, 250, 130, 111, 2000, 101, 1260, 83, 123, 510, 1800, 270, 143, 630, 104, 82,
  /* 40*/ 415, 109, 180, 433, 500, 177, 66, 96, 228, 59, 197, 97, 49, 130, 650, 36, 130, 79, 154, 65,
  /* 60*/ 1800, 228, 83, 84, 81, 345, 400, 530, 1200, 2000, 75, 306, 78, 89, 120, 580, 72, 150, 500, 75,
  /* 80*/ 90, 49, 690, 133, 200, 390, 430, 72, 165, 460, 45, 58
};
#define LG_NCON 36
static const char* const LG_CON_NAME[LG_NCON] = {
  "Orion", "Anjing Besar", "Anjing Kecil", "Carina", "Bootes", "Centaurus", "Lyra", "Auriga", "Eridanus", "Elang",
  "Banteng", "Virgo", "Si Kembar", "Ikan Selatan", "Angsa", "Salib Selatan", "Singa", "Kalajengking", "Pemanah", "Biduk",
  "Perseus", "Hydra", "Domba", "Paus", "Andromeda", "Pegasus", "Cepheus", "Beruang Kecil", "Segitiga Selatan", "Merak",
  "Bangau", "Pawang Ular", "Naga", "Cassiopeia", "Timbangan", "Mahkota Utara"
};
static const uint8_t LG_STAR_CON[] = {
  /*  0*/ 1, 3, 4, 5, 6, 7, 0, 2, 8, 0, 5, 9, 15, 10, 17, 11, 12, 13, 14, 15,
  /* 20*/ 16, 1, 12, 15, 17, 0, 10, 3, 0, 30, 0, 19, 19, 20, 1, 17, 18, 3, 19, 7,
  /* 40*/ 28, 12, 29, 27, 1, 21, 22, 23, 18, 5, 24, 24, 31, 27, 0, 16, 16, 19, 32, 17,
  /* 60*/ 14, 33, 19, 19, 19, 15, 17, 17, 0, 1, 34, 18, 18, 18, 18, 17, 17, 17, 17, 35,
  /* 80*/ 20, 26, 25, 25, 25, 25, 14, 14, 14, 9, 9, 16
};
static_assert(sizeof(LG_STAR_LY) / sizeof(LG_STAR_LY[0]) == LG_NSTARS, "LG_STAR_LY harus sebanyak LG_STARS");
static_assert(sizeof(LG_STAR_CON) / sizeof(LG_STAR_CON[0]) == LG_NSTARS, "LG_STAR_CON harus sebanyak LG_STARS");
// satu fakta singkat per bintang terkenal (pasangan indeks LG_STARS + teks); bintang lain memakai baris "cahaya berangkat tahun ..."
struct LgFact { uint8_t star; const char* text; };
static const LgFact LG_FACTS[] = {
  {  0, "Bintang paling terang di langit malam; kawannya, Sirius B, adalah katai putih." },
  {  1, "Terang nomor dua di langit; dipakai wahana antariksa untuk mencari arah." },
  {  2, "Raksasa oranye. Ikuti lengkung gagang Biduk untuk menemukannya." },
  {  3, "Bagian dari Alpha Centauri, sistem bintang terdekat dari Matahari." },
  {  4, "Sekitar tahun 13.700 Vega akan menjadi bintang kutub utara." },
  {  5, "Ternyata sistem empat bintang; dua raksasa kuning saling mengorbit." },
  {  6, "Supergiant biru-putih, lebih dari 100.000 kali lebih terang dari Matahari." },
  {  7, "Namanya berarti 'sebelum anjing': terbit sebelum Sirius." },
  {  9, "Raksasa merah di bahu Orion; suatu hari akan meledak sebagai supernova." },
  { 10, "Bersama Rigil Kentaurus, jadi 'penunjuk' ke Salib Selatan." },
  { 11, "Berputar sangat cepat: satu putaran kurang dari 10 jam, jadi agak gepeng." },
  { 12, "Bintang paling selatan di Salib Selatan; sebenarnya beberapa bintang." },
  { 13, "Mata merah Banteng; tampak di depan gugus Hyades tetapi bukan anggotanya." },
  { 14, "Raksasa merah; namanya berarti 'tandingan Mars' karena warnanya." },
  { 15, "Sepasang bintang biru yang begitu dekat hingga bentuknya agak lonjong." },
  { 16, "Punya planet raksasa yang mengorbitnya." },
  { 17, "Dikelilingi cakram debu yang terlihat di foto Teleskop Hubble." },
  { 18, "Sangat jauh tetapi tetap terang, karena cahayanya luar biasa kuat." },
  { 20, "Berputar cepat dan dekat jalur Matahari, jadi kadang tertutup Bulan." },
  { 22, "Ternyata sistem enam bintang." },
  { 24, "Ujung 'ekor' Kalajengking; namanya berarti 'ekor yang terangkat'." },
  { 28, "Bintang tengah sabuk Orion; sangat jauh dan sangat terang." },
  { 30, "Di ujung sabuk Orion, dekat Nebula Kepala Kuda." },
  { 31, "Bintang paling terang di Biduk." },
  { 32, "Bersama Merak, 'penunjuk' ke Polaris." },
  { 36, "Bintang paling terang di Pemanah." },
  { 38, "Ujung gagang Biduk." },
  { 39, "Dua bintang yang saling menggerhanai tiap sekitar 4 hari." },
  { 43, "Bintang kutub utara: nyaris diam, sementara bintang lain berputar." },
  { 45, "Namanya berarti 'yang menyendiri' karena sepi di sekitarnya." },
  { 50, "Penunjuk jalan ke Galaksi Andromeda." },
  { 53, "Sekitar 3.000 tahun lalu, Kochab dekat dengan kutub utara langit." },
  { 57, "Bersama Dubhe, 'penunjuk' ke Polaris." },
  { 60, "Pusat Salib Utara (Angsa), dikelilingi awan gas bercahaya." },
  { 62, "Mizar dan Alcor di gagang Biduk dulu dipakai menguji ketajaman mata." },
  { 68, "Bintang barat sabuk Orion, hampir tepat di ekuator langit." },
  { 79, "Permata di Mahkota Utara." },
  { 80, "'Bintang Iblis': cahayanya meredup tiap sekitar 2,9 hari." },
  { 81, "Sekitar tahun 7500 Alderamin akan menjadi bintang kutub utara." },
  { 86, "Lewat teleskop kecil tampak ganda: emas dan biru." },
};
#define LG_NFACTS ((int)(sizeof(LG_FACTS) / sizeof(LG_FACTS[0])))
static inline const char* lgStarFact(int star) {
  for (int i = 0; i < LG_NFACTS; i++) if (LG_FACTS[i].star == star) return LG_FACTS[i].text;
  return nullptr;
}
// fakta Matahari, Bulan, planet (urutan LG_SUN..LG_SATURN)
static const char* const LG_BODY_FACT[LG_NBODY] = {
  "Bintang kita sendiri; cahayanya perlu sekitar 8 menit untuk sampai ke Bumi.",
  "Selalu menghadapkan wajah yang sama ke Bumi.",
  "Planet terkecil, paling dekat Matahari; sulit terlihat karena selalu dekat Matahari.",
  "Planet terpanas; sering disebut Bintang Kejora saat pagi dan bintang senja saat petang.",
  "Warna merahnya berasal dari karat (oksida besi) di permukaannya.",
  "Planet terbesar; Bintik Merah Besarnya adalah badai raksasa.",
  "Cincinnya terbuat dari es dan batu, dan tampak miring berbeda tiap tahun."
};

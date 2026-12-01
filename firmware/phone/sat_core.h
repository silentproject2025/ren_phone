// =====================================================================
// sat_core.h -- logika murni app SATELIT (satellite tracker)   // SAT_APP_V1
// =====================================================================
// Tanpa Arduino / String / FreeRTOS -> bisa dites di PC (tests/sat/run.sh).
//  * Parser TLE (CelesTrak gp.php?FORMAT=TLE): 3 baris per satelit (nama, baris 1, baris 2), checksum diperiksa.
//  * SGP4 near-earth (periode < 225 menit: ISS, Hubble, Tiangong, Starlink, NOAA, dst), model WGS-72, mengikuti
//    Vallado "Revisiting Spacetrack Report #3". Satelit orbit tinggi (GPS, GEO, Molniya) memerlukan SDP4 (deep space):
//    TIDAK didukung -> satInit() mengembalikan false.
//  * TEME -> ECEF (GMST), posisi geodetik (lintang/bujur/tinggi), sudut pandang pengamat (azimut/elevasi/jarak).
//  * Prediksi lintasan di atas kota (AOS / puncak / LOS), jejak orbit, garis pantai kasar untuk peta mini.
// Waktu = detik UNIX (UTC). Posisi dalam km, sudut dalam derajat di antarmuka publik (satLook / satSubpoint).
// =====================================================================
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

#define SAT_MAX      20            // satelit yang disimpan
#define SAT_MAX_PASS 6

struct SatTle {
  char name[24];
  char l1[70];
  char l2[70];
};

struct SatRec {                    // keadaan SGP4 hasil satInit()
  bool   ok;
  double epochJd;                  // JD UTC epoch TLE
  double no, ecco, inclo, nodeo, argpo, mo, bstar;
  double aycof, con41, cc1, cc4, cc5, d2, d3, d4, delmo, eta, argpdot, omgcof, sinmao;
  double t2cof, t3cof, t4cof, t5cof, x1mth2, x7thm1, mdot, nodedot, xlcof, xmcof, nodecf;
  int    isimp;
  double periodMin;                // periode orbit (menit)
  double incDeg;                   // inklinasi (derajat)
};

struct SatPass {
  uint32_t aos, tca, los;          // detik UNIX
  float    maxEl;                  // derajat
  int16_t  aosAz, maxAz, losAz;    // derajat 0..359
  bool     ongoing;                // sudah di atas horizon saat prediksi dimulai
};

// ---- konstanta WGS-72 ----
#define SAT_RE      6378.135
#define SAT_MU      398600.8
#define SAT_XKE     0.0743669161331734132
#define SAT_J2      0.001082616
#define SAT_J3      (-0.00000253881)
#define SAT_J4      (-0.00000165597)
#define SAT_TWOPI   6.28318530717958647692
#define SAT_D2R     0.017453292519943295
#define SAT_R2D     57.29577951308232

// ---------------------------------------------------------------------
// TLE
// ---------------------------------------------------------------------
static inline int satChecksum(const char* line) {
  int sum = 0;
  for (int i = 0; i < 68 && line[i]; i++) {
    char c = line[i];
    if (c >= '0' && c <= '9') sum += c - '0';
    else if (c == '-') sum += 1;
  }
  return sum % 10;
}

static inline bool satLineOk(const char* line, char first) {
  if (!line || strlen(line) < 69 || line[0] != first || line[1] != ' ') return false;
  if (line[68] < '0' || line[68] > '9') return false;
  return satChecksum(line) == (line[68] - '0');
}

static inline double satFieldD(const char* s, int from, int len) {
  char b[24]; if (len > 22) len = 22;
  memcpy(b, s + from, (size_t)len); b[len] = 0;
  return atof(b);
}

// format "tanda-mantissa-eksponen", mis. " 28098-4" -> 0.28098e-4 (titik desimal tersirat)
static inline double satFieldExp(const char* s, int from, int len) {
  char b[16]; if (len > 14) len = 14;
  memcpy(b, s + from, (size_t)len); b[len] = 0;
  int i = 0; while (b[i] == ' ') i++;
  double sign = 1.0;
  if (b[i] == '-') { sign = -1.0; i++; } else if (b[i] == '+') i++;
  double mant = 0; int digits = 0;
  while (b[i] >= '0' && b[i] <= '9') { mant = mant * 10 + (b[i] - '0'); digits++; i++; }
  int ex = 0, es = 1;
  if (b[i] == '-' || b[i] == '+') { es = (b[i] == '-') ? -1 : 1; i++; }
  while (b[i] >= '0' && b[i] <= '9') { ex = ex * 10 + (b[i] - '0'); i++; }
  double v = mant; for (int k = 0; k < digits; k++) v /= 10.0;
  return sign * v * pow(10.0, es * ex);
}

static inline double satJd(int y, int mo, int d) {                 // JD pukul 00:00 UT (1900..2100)
  return 367.0 * y - floor(7.0 * (y + floor((mo + 9) / 12.0)) / 4.0) + floor(275.0 * mo / 9.0) + d + 1721013.5;
}

static inline double satGmst(double jdut1) {                       // rad
  double tut1 = (jdut1 - 2451545.0) / 36525.0;
  double t = -6.2e-6 * tut1 * tut1 * tut1 + 0.093104 * tut1 * tut1 + (876600.0 * 3600.0 + 8640184.812866) * tut1 + 67310.54841;
  t = fmod(t * SAT_D2R / 240.0, SAT_TWOPI);
  if (t < 0) t += SAT_TWOPI;
  return t;
}

// Menyiapkan SGP4 dari dua baris TLE. false = TLE rusak / orbit deep-space / tidak valid.
static inline bool satInit(const char* l1, const char* l2, SatRec* r) {
  memset(r, 0, sizeof(*r));
  if (!satLineOk(l1, '1') || !satLineOk(l2, '2')) return false;
  int yy = (int)satFieldD(l1, 18, 2);
  double day = satFieldD(l1, 20, 12);
  int year = (yy < 57) ? 2000 + yy : 1900 + yy;
  r->epochJd = satJd(year, 1, 1) + (day - 1.0);
  r->bstar = satFieldExp(l1, 53, 8);
  r->inclo = satFieldD(l2, 8, 8) * SAT_D2R;
  r->nodeo = satFieldD(l2, 17, 8) * SAT_D2R;
  r->ecco  = satFieldD(l2, 26, 7) / 1.0e7;
  r->argpo = satFieldD(l2, 34, 8) * SAT_D2R;
  r->mo    = satFieldD(l2, 43, 8) * SAT_D2R;
  r->no    = satFieldD(l2, 52, 11) * SAT_TWOPI / 1440.0;           // rad/menit (Kozai)
  if (r->no <= 0 || r->ecco < 0 || r->ecco >= 1.0) return false;
  r->incDeg = r->inclo * SAT_R2D;

  // ---- initl ----
  const double x2o3 = 2.0 / 3.0, j3oj2 = SAT_J3 / SAT_J2;
  double eccsq = r->ecco * r->ecco, omeosq = 1.0 - eccsq, rteosq = sqrt(omeosq);
  double cosio = cos(r->inclo), cosio2 = cosio * cosio;
  double ak = pow(SAT_XKE / r->no, x2o3);
  double d1 = 0.75 * SAT_J2 * (3.0 * cosio2 - 1.0) / (rteosq * omeosq);
  double del = d1 / (ak * ak);
  double adel = ak * (1.0 - del * del - del * (1.0 / 3.0 + 134.0 * del * del / 81.0));
  del = d1 / (adel * adel);
  r->no = r->no / (1.0 + del);                                      // no_unkozai
  double ao = pow(SAT_XKE / r->no, x2o3);
  double sinio = sin(r->inclo);
  double po = ao * omeosq;
  double con42 = 1.0 - 5.0 * cosio2;
  r->con41 = -con42 - cosio2 - cosio2;
  double posq = po * po, rp = ao * (1.0 - r->ecco);
  r->periodMin = SAT_TWOPI / r->no;
  if (r->periodMin >= 225.0) return false;                          // deep space (SDP4) tidak didukung

  // ---- sgp4init (near-earth) ----
  r->isimp = 0;
  if (rp < (220.0 / SAT_RE + 1.0)) r->isimp = 1;
  double sfour = 78.0 / SAT_RE + 1.0;
  double qzms24 = pow((120.0 - 78.0) / SAT_RE, 4.0);
  double perige = (rp - 1.0) * SAT_RE;
  if (perige < 156.0) {
    sfour = perige - 78.0;
    if (perige < 98.0) sfour = 20.0;
    qzms24 = pow((120.0 - sfour) / SAT_RE, 4.0);
    sfour = sfour / SAT_RE + 1.0;
  }
  double pinvsq = 1.0 / posq;
  double tsi = 1.0 / (ao - sfour);
  r->eta = ao * r->ecco * tsi;
  double etasq = r->eta * r->eta, eeta = r->ecco * r->eta, psisq = fabs(1.0 - etasq);
  double coef = qzms24 * pow(tsi, 4.0);
  double coef1 = coef / pow(psisq, 3.5);
  double cc2 = coef1 * r->no * (ao * (1.0 + 1.5 * etasq + eeta * (4.0 + etasq)) +
               0.375 * SAT_J2 * tsi / psisq * r->con41 * (8.0 + 3.0 * etasq * (8.0 + etasq)));
  r->cc1 = r->bstar * cc2;
  double cc3 = 0.0;
  if (r->ecco > 1.0e-4) cc3 = -2.0 * coef * tsi * j3oj2 * r->no * sinio / r->ecco;
  r->x1mth2 = 1.0 - cosio2;
  r->cc4 = 2.0 * r->no * coef1 * ao * omeosq *
           (r->eta * (2.0 + 0.5 * etasq) + r->ecco * (0.5 + 2.0 * etasq) -
            SAT_J2 * tsi / (ao * psisq) *
            (-3.0 * r->con41 * (1.0 - 2.0 * eeta + etasq * (1.5 - 0.5 * eeta)) +
             0.75 * r->x1mth2 * (2.0 * etasq - eeta * (1.0 + etasq)) * cos(2.0 * r->argpo)));
  r->cc5 = 2.0 * coef1 * ao * omeosq * (1.0 + 2.75 * (etasq + eeta) + eeta * etasq);
  double cosio4 = cosio2 * cosio2;
  double temp1 = 1.5 * SAT_J2 * pinvsq * r->no;
  double temp2 = 0.5 * temp1 * SAT_J2 * pinvsq;
  double temp3 = -0.46875 * SAT_J4 * pinvsq * pinvsq * r->no;
  r->mdot = r->no + 0.5 * temp1 * rteosq * r->con41 + 0.0625 * temp2 * rteosq * (13.0 - 78.0 * cosio2 + 137.0 * cosio4);
  r->argpdot = -0.5 * temp1 * con42 + 0.0625 * temp2 * (7.0 - 114.0 * cosio2 + 395.0 * cosio4) +
               temp3 * (3.0 - 36.0 * cosio2 + 49.0 * cosio4);
  double xhdot1 = -temp1 * cosio;
  r->nodedot = xhdot1 + (0.5 * temp2 * (4.0 - 19.0 * cosio2) + 2.0 * temp3 * (3.0 - 7.0 * cosio2)) * cosio;
  r->omgcof = r->bstar * cc3 * cos(r->argpo);
  r->xmcof = 0.0;
  if (r->ecco > 1.0e-4) r->xmcof = -x2o3 * coef * r->bstar / eeta;
  r->nodecf = 3.5 * omeosq * xhdot1 * r->cc1;
  r->t2cof = 1.5 * r->cc1;
  if (fabs(cosio + 1.0) > 1.5e-12) r->xlcof = -0.25 * j3oj2 * sinio * (3.0 + 5.0 * cosio) / (1.0 + cosio);
  else                             r->xlcof = -0.25 * j3oj2 * sinio * (3.0 + 5.0 * cosio) / 1.5e-12;
  r->aycof = -0.5 * j3oj2 * sinio;
  double dm = 1.0 + r->eta * cos(r->mo);
  r->delmo = dm * dm * dm;
  r->sinmao = sin(r->mo);
  r->x7thm1 = 7.0 * cosio2 - 1.0;
  if (r->isimp != 1) {
    double cc1sq = r->cc1 * r->cc1;
    r->d2 = 4.0 * ao * tsi * cc1sq;
    double temp = r->d2 * tsi * r->cc1 / 3.0;
    r->d3 = (17.0 * ao + sfour) * temp;
    r->d4 = 0.5 * temp * ao * tsi * (221.0 * ao + 31.0 * sfour) * r->cc1;
    r->t3cof = r->d2 + 2.0 * cc1sq;
    r->t4cof = 0.25 * (3.0 * r->d3 + r->cc1 * (12.0 * r->d2 + 10.0 * cc1sq));
    r->t5cof = 0.2 * (3.0 * r->d4 + 12.0 * r->cc1 * r->d3 + 6.0 * r->d2 * r->d2 + 15.0 * cc1sq * (2.0 * r->d2 + cc1sq));
  }
  r->ok = true;
  return true;
}

// Posisi (km) & kecepatan (km/s) TEME pada tsince menit setelah epoch. 0 = ok; >0 = kode galat SGP4.
static inline int satPropagate(const SatRec& s, double tsince, double rv[3], double vv[3]) {
  const double x2o3 = 2.0 / 3.0;
  const double vkmpersec = SAT_RE * SAT_XKE / 60.0;
  double t = tsince;
  double xmdf = s.mo + s.mdot * t;
  double argpdf = s.argpo + s.argpdot * t;
  double nodedf = s.nodeo + s.nodedot * t;
  double argpm = argpdf, mm = xmdf;
  double t2 = t * t;
  double nodem = nodedf + s.nodecf * t2;
  double tempa = 1.0 - s.cc1 * t;
  double tempe = s.bstar * s.cc4 * t;
  double templ = s.t2cof * t2;
  if (s.isimp != 1) {
    double delomg = s.omgcof * t;
    double c = 1.0 + s.eta * cos(xmdf);
    double delm = s.xmcof * (c * c * c - s.delmo);
    double temp = delomg + delm;
    mm = xmdf + temp;
    argpm = argpdf - temp;
    double t3 = t2 * t, t4 = t3 * t;
    tempa = tempa - s.d2 * t2 - s.d3 * t3 - s.d4 * t4;
    tempe = tempe + s.bstar * s.cc5 * (sin(mm) - s.sinmao);
    templ = templ + s.t3cof * t3 + t4 * (s.t4cof + t * s.t5cof);
  }
  double nm = s.no, em = s.ecco, inclm = s.inclo;
  if (nm <= 0.0) return 2;
  double am = pow(SAT_XKE / nm, x2o3) * tempa * tempa;
  nm = SAT_XKE / pow(am, 1.5);
  em = em - tempe;
  if (em >= 1.0 || em < -0.001) return 1;
  if (em < 1.0e-6) em = 1.0e-6;
  mm = mm + s.no * templ;
  double xlm = mm + argpm + nodem;
  nodem = fmod(nodem, SAT_TWOPI);
  argpm = fmod(argpm, SAT_TWOPI);
  xlm = fmod(xlm, SAT_TWOPI);
  mm = fmod(xlm - argpm - nodem, SAT_TWOPI);
  double sinim = sin(inclm), cosim = cos(inclm);
  double ep = em, xincp = inclm, argpp = argpm, nodep = nodem, mp = mm, sinip = sinim, cosip = cosim;
  // periodik panjang
  double axnl = ep * cos(argpp);
  double temp = 1.0 / (am * (1.0 - ep * ep));
  double aynl = ep * sin(argpp) + temp * s.aycof;
  double xl = mp + argpp + nodep + temp * s.xlcof * axnl;
  // persamaan Kepler
  double u = fmod(xl - nodep, SAT_TWOPI);
  double eo1 = u, tem5 = 9999.9, sineo1 = 0, coseo1 = 0;
  for (int ktr = 1; fabs(tem5) >= 1.0e-12 && ktr <= 10; ktr++) {
    sineo1 = sin(eo1); coseo1 = cos(eo1);
    tem5 = 1.0 - coseo1 * axnl - sineo1 * aynl;
    tem5 = (u - aynl * coseo1 + axnl * sineo1 - eo1) / tem5;
    if (fabs(tem5) >= 0.95) tem5 = tem5 > 0.0 ? 0.95 : -0.95;
    eo1 = eo1 + tem5;
  }
  // periodik pendek
  double ecose = axnl * coseo1 + aynl * sineo1;
  double esine = axnl * sineo1 - aynl * coseo1;
  double el2 = axnl * axnl + aynl * aynl;
  double pl = am * (1.0 - el2);
  if (pl < 0.0) return 4;
  double rl = am * (1.0 - ecose);
  double rdotl = sqrt(am) * esine / rl;
  double rvdotl = sqrt(pl) / rl;
  double betal = sqrt(1.0 - el2);
  temp = esine / (1.0 + betal);
  double sinu = am / rl * (sineo1 - aynl - axnl * temp);
  double cosu = am / rl * (coseo1 - axnl + aynl * temp);
  double su = atan2(sinu, cosu);
  double sin2u = (cosu + cosu) * sinu;
  double cos2u = 1.0 - 2.0 * sinu * sinu;
  temp = 1.0 / pl;
  double temp1 = 0.5 * SAT_J2 * temp;
  double temp2 = temp1 * temp;
  double mrt = rl * (1.0 - 1.5 * temp2 * betal * s.con41) + 0.5 * temp1 * s.x1mth2 * cos2u;
  su = su - 0.25 * temp2 * s.x7thm1 * sin2u;
  double xnode = nodep + 1.5 * temp2 * cosip * sin2u;
  double xinc = xincp + 1.5 * temp2 * cosip * sinip * cos2u;
  double mvt = rdotl - nm * temp1 * s.x1mth2 * sin2u / SAT_XKE;
  double rvdot = rvdotl + nm * temp1 * (s.x1mth2 * cos2u + 1.5 * s.con41) / SAT_XKE;
  double sinsu = sin(su), cossu = cos(su), snod = sin(xnode), cnod = cos(xnode), sini = sin(xinc), cosi = cos(xinc);
  double xmx = -snod * cosi, xmy = cnod * cosi;
  double ux = xmx * sinsu + cnod * cossu, uy = xmy * sinsu + snod * cossu, uz = sini * sinsu;
  double vx = xmx * cossu - cnod * sinsu, vy = xmy * cossu - snod * sinsu, vz = sini * cossu;
  double mr = mrt * SAT_RE;
  rv[0] = mr * ux; rv[1] = mr * uy; rv[2] = mr * uz;
  vv[0] = (mvt * ux + rvdot * vx) * vkmpersec;
  vv[1] = (mvt * uy + rvdot * vy) * vkmpersec;
  vv[2] = (mvt * uz + rvdot * vz) * vkmpersec;
  if (mrt < 1.0) return 6;                                          // satelit sudah jatuh
  return 0;
}

// ---------------------------------------------------------------------
// Waktu & geometri
// ---------------------------------------------------------------------
static inline double satUnixToJd(double unixSec) { return unixSec / 86400.0 + 2440587.5; }
static inline double satUnixToTsince(const SatRec& s, double unixSec) { return (satUnixToJd(unixSec) - s.epochJd) * 1440.0; }
static inline double satTleAgeDays(const SatRec& s, double unixSec) { return satUnixToJd(unixSec) - s.epochJd; }

// ECEF (km) satelit pada waktu UNIX; false kalau SGP4 galat
static inline bool satEcef(const SatRec& s, double unixSec, double ecef[3], double* speedKms = nullptr) {
  double r[3], v[3];
  if (satPropagate(s, satUnixToTsince(s, unixSec), r, v) != 0) return false;
  double g = satGmst(satUnixToJd(unixSec));
  double cg = cos(g), sg = sin(g);
  ecef[0] = r[0] * cg + r[1] * sg;
  ecef[1] = -r[0] * sg + r[1] * cg;
  ecef[2] = r[2];
  if (speedKms) *speedKms = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  return true;
}

static inline void satGeodetic(const double e[3], double* latDeg, double* lonDeg, double* altKm) {
  const double a = 6378.137, f = 1.0 / 298.257223563, e2 = f * (2.0 - f);
  double p = sqrt(e[0] * e[0] + e[1] * e[1]);
  double lat = atan2(e[2], p * (1.0 - e2)), N = a;
  for (int i = 0; i < 6; i++) {
    double sl = sin(lat);
    N = a / sqrt(1.0 - e2 * sl * sl);
    lat = atan2(e[2] + e2 * N * sl, p);
  }
  double cl = cos(lat);
  *altKm = (fabs(cl) > 1e-9) ? (p / cl - N) : (fabs(e[2]) / fabs(sin(lat)) - N * (1.0 - e2));
  *latDeg = lat * SAT_R2D;
  *lonDeg = atan2(e[1], e[0]) * SAT_R2D;
}

// titik di bawah satelit
static inline bool satSubpoint(const SatRec& s, double unixSec, double* lat, double* lon, double* altKm, double* speedKms = nullptr) {
  double e[3]; if (!satEcef(s, unixSec, e, speedKms)) return false;
  satGeodetic(e, lat, lon, altKm);
  return true;
}

// azimut (0..360), elevasi (-90..90), jarak (km) dari pengamat (derajat, km di atas ellipsoid), dari posisi ECEF
static inline bool satLookEcef(const double e[3], double obsLat, double obsLon, double obsAltKm,
                               double* az, double* el, double* rangeKm) {
  const double a = 6378.137, f = 1.0 / 298.257223563, e2 = f * (2.0 - f);
  double la = obsLat * SAT_D2R, lo = obsLon * SAT_D2R;
  double sl = sin(la), cl = cos(la), so = sin(lo), co = cos(lo);
  double N = a / sqrt(1.0 - e2 * sl * sl);
  double ox = (N + obsAltKm) * cl * co, oy = (N + obsAltKm) * cl * so, oz = (N * (1.0 - e2) + obsAltKm) * sl;
  double rx = e[0] - ox, ry = e[1] - oy, rz = e[2] - oz;
  double S = sl * co * rx + sl * so * ry - cl * rz;
  double E = -so * rx + co * ry;
  double Z = cl * co * rx + cl * so * ry + sl * rz;
  double rg = sqrt(rx * rx + ry * ry + rz * rz);
  if (rg < 1e-9) return false;
  *rangeKm = rg;
  *el = asin(Z / rg) * SAT_R2D;
  double azd = atan2(E, -S) * SAT_R2D;
  if (azd < 0) azd += 360.0;
  *az = azd;
  return true;
}

static inline bool satLook(const SatRec& s, double unixSec, double obsLat, double obsLon, double obsAltKm,
                           double* az, double* el, double* rangeKm) {
  double e[3]; if (!satEcef(s, unixSec, e)) return false;
  return satLookEcef(e, obsLat, obsLon, obsAltKm, az, el, rangeKm);
}

// semuanya sekaligus (satu kali SGP4): titik di bawah satelit, tinggi, kecepatan, dan sudut pandang pengamat
struct SatNow { double lat, lon, alt, spd, az, el, range; };
static inline bool satState(const SatRec& s, double unixSec, double obsLat, double obsLon, double obsAltKm, SatNow* o) {
  double e[3]; if (!satEcef(s, unixSec, e, &o->spd)) return false;
  satGeodetic(e, &o->lat, &o->lon, &o->alt);
  return satLookEcef(e, obsLat, obsLon, obsAltKm, &o->az, &o->el, &o->range);
}

static inline const char* satCompass(double azDeg) {                // 8 arah mata angin (Indonesia: T = timur)
  static const char* N8[8] = { "U", "TL", "T", "TG", "S", "BD", "B", "BL" };
  int i = (int)((azDeg + 22.5) / 45.0) & 7;
  return N8[i];
}

// ---------------------------------------------------------------------
// Prediksi lintasan di atas pengamat
// ---------------------------------------------------------------------
static inline double satElAt(const SatRec& s, double t, double la, double lo, double alt, double* az = nullptr) {
  double a, e, r;
  if (!satLook(s, t, la, lo, alt, &a, &e, &r)) return -90.0;
  if (az) *az = a;
  return e;
}

// Mengisi out[] (maks maxN) dengan lintasan berelevasi puncak >= minEl dalam `hours` jam dari t0. Mengembalikan jumlahnya.
static inline int satPredict(const SatRec& s, double obsLat, double obsLon, double obsAltKm,
                             double t0, double hours, double minEl, SatPass* out, int maxN) {
  if (!s.ok || maxN <= 0) return 0;
  const double tEnd = t0 + hours * 3600.0;
  int n = 0;
  double t = t0;
  double el = satElAt(s, t, obsLat, obsLon, obsAltKm);
  bool up = el > 0.0;
  double aos = t0; bool ongoing = up;
  while (t < tEnd && n < maxN) {
    double step = (el < -12.0) ? 60.0 : 20.0;
    double tn = t + step;
    double eln = satElAt(s, tn, obsLat, obsLon, obsAltKm);
    if (!up && eln > 0.0) {                                         // naik: cari AOS (bisection)
      double lo2 = t, hi2 = tn;
      for (int i = 0; i < 7; i++) { double m = 0.5 * (lo2 + hi2); if (satElAt(s, m, obsLat, obsLon, obsAltKm) > 0.0) hi2 = m; else lo2 = m; }
      aos = hi2; ongoing = false; up = true;
    } else if (up && eln <= 0.0) {                                  // turun: cari LOS, lalu puncak
      double lo2 = t, hi2 = tn;
      for (int i = 0; i < 7; i++) { double m = 0.5 * (lo2 + hi2); if (satElAt(s, m, obsLat, obsLon, obsAltKm) > 0.0) lo2 = m; else hi2 = m; }
      double los = lo2;
      double a = aos, b = los;                                      // puncak: pencarian rasio emas
      const double gr = 0.6180339887;
      double c = b - gr * (b - a), d = a + gr * (b - a);
      double fc = satElAt(s, c, obsLat, obsLon, obsAltKm), fd = satElAt(s, d, obsLat, obsLon, obsAltKm);
      for (int i = 0; i < 14; i++) {
        if (fc > fd) { b = d; d = c; fd = fc; c = b - gr * (b - a); fc = satElAt(s, c, obsLat, obsLon, obsAltKm); }
        else         { a = c; c = d; fc = fd; d = a + gr * (b - a); fd = satElAt(s, d, obsLat, obsLon, obsAltKm); }
      }
      double tca = 0.5 * (a + b), azM = 0, azA = 0, azL = 0;
      double elM = satElAt(s, tca, obsLat, obsLon, obsAltKm, &azM);
      satElAt(s, aos + 0.5, obsLat, obsLon, obsAltKm, &azA);
      satElAt(s, los - 0.5, obsLat, obsLon, obsAltKm, &azL);
      if (elM >= minEl) {
        SatPass& p = out[n++];
        p.aos = (uint32_t)aos; p.tca = (uint32_t)(tca + 0.5); p.los = (uint32_t)(los + 0.5);
        p.maxEl = (float)elM; p.aosAz = (int16_t)(azA + 0.5); p.maxAz = (int16_t)(azM + 0.5); p.losAz = (int16_t)(azL + 0.5);
        p.ongoing = ongoing;
      }
      up = false; ongoing = false;
    }
    t = tn; el = eln;
  }
  return n;
}

// ---------------------------------------------------------------------
// Parser keluaran CelesTrak (gp.php?...&FORMAT=TLE): tiap satelit = nama, baris 1, baris 2.
// Mengembalikan jumlah satelit yang lolos (checksum benar), maks maxN.
// ---------------------------------------------------------------------
static inline int satParseTleSet(const char* txt, SatTle* out, int maxN) {
  if (!txt) return 0;
  int n = 0;
  char line[96], prev[96]; prev[0] = 0;
  const char* p = txt;
  char l1[96]; bool have1 = false; char name[96]; name[0] = 0;
  while (*p && n < maxN) {
    size_t w = 0;
    while (*p && *p != '\n') { if (*p != '\r' && w + 1 < sizeof(line)) line[w++] = *p; p++; }
    if (*p == '\n') p++;
    while (w > 0 && line[w - 1] == ' ') w--;                        // nama dari CelesTrak biasa diberi spasi di ujung
    line[w] = 0;
    if (w == 0) continue;
    if (line[0] == '1' && line[1] == ' ' && w >= 69) {
      strncpy(l1, line, sizeof(l1) - 1); l1[sizeof(l1) - 1] = 0; have1 = true;
      strncpy(name, prev, sizeof(name) - 1); name[sizeof(name) - 1] = 0;
    } else if (line[0] == '2' && line[1] == ' ' && w >= 69 && have1) {
      if (satLineOk(l1, '1') && satLineOk(line, '2')) {
        SatTle& t = out[n++];
        memset(&t, 0, sizeof(t));
        const char* nm = name; while (*nm == ' ') nm++;
        if (nm[0] == '0' && nm[1] == ' ') nm += 2;                  // format 3LE lama: "0 ISS"
        strncpy(t.name, nm[0] ? nm : "SAT", sizeof(t.name) - 1);
        memcpy(t.l1, l1, 69); t.l1[69] = 0;
        memcpy(t.l2, line, 69); t.l2[69] = 0;
      }
      have1 = false;
    } else {
      strncpy(prev, line, sizeof(prev) - 1); prev[sizeof(prev) - 1] = 0;
      have1 = false;
    }
  }
  return n;
}

// nomor katalog NORAD (kolom 3-7 baris 1)
static inline int satCatNo(const SatTle& t) { return (int)satFieldD(t.l1, 2, 5); }

// ---------------------------------------------------------------------
// Garis pantai kasar untuk peta mini (bujur, lintang) -- hanya untuk orientasi, bukan peta akurat.
// Format: n, lon0,lat0, ..., lon(n-1),lat(n-1), n berikutnya ... ; ditutup 0.
// ---------------------------------------------------------------------
static const int16_t SAT_COAST[] = {
  // Amerika Utara
  61, -168,66, -162,70, -156,71, -141,70, -128,70, -115,68, -95,72, -85,69, -82,63, -93,59, -94,58, -88,56, -82,52,
       -79,55, -78,60, -70,59, -64,60, -61,56, -56,52, -60,47, -66,45, -70,42, -74,39, -76,35, -81,31, -80,26, -82,26,
       -84,30, -89,30, -94,29, -97,26, -97,21, -95,18, -91,19, -90,21, -87,21, -88,16, -83,15, -83,10, -79,9, -77,8,
       -83,8, -91,14, -96,16, -105,20, -110,27, -113,31, -110,23, -115,28, -117,32, -121,35, -124,40, -124,46,
       -125,49, -130,55, -137,59, -146,61, -152,59, -163,55, -165,62, -168,66,
  // Amerika Selatan
  29, -77,8, -72,12, -65,10, -60,8, -52,5, -50,0, -44,-2, -35,-5, -35,-9, -39,-14, -41,-22, -48,-26, -53,-34, -58,-35,
       -57,-38, -63,-41, -65,-45, -68,-50, -69,-53, -72,-53, -74,-47, -73,-40, -71,-30, -70,-18, -76,-14, -81,-6,
       -80,-2, -78,2, -77,8,
  // Greenland
  12, -73,78, -60,82, -30,83, -20,80, -20,72, -25,68, -40,65, -43,60, -50,63, -53,68, -58,75, -73,78,
  // Eurasia
  95, -9,38, -9,43, -2,44, -4,48, 2,51, 8,54, 9,57, 12,55, 21,55, 24,59, 30,60, 23,64, 25,66, 18,63, 17,60, 12,56,
       6,58, 5,62, 14,68, 25,71, 40,67, 44,68, 60,69, 70,73, 80,73, 100,77, 113,74, 130,71, 150,71, 170,70, 180,68,
       180,65, 170,60, 162,58, 156,51, 155,58, 142,59, 137,54, 141,52, 140,48, 131,43, 129,40, 127,35, 125,38, 122,40,
       119,37, 122,31, 120,26, 114,22, 108,21, 106,18, 109,12, 105,9, 101,13, 100,8, 104,1, 101,3, 98,8, 98,16, 94,17,
       91,22, 87,22, 80,15, 77,8, 73,16, 72,21, 67,25, 57,25, 52,27, 48,30, 50,26, 56,26, 59,22, 52,17, 44,12, 43,15,
       39,21, 35,28, 34,31, 36,36, 30,36, 27,37, 26,40, 23,40, 22,37, 19,41, 14,45, 12,44, 16,39, 8,44, 3,43, 0,39,
       -2,37, -6,36, -9,38,
  // Afrika
  32, -6,36, 10,37, 11,33, 20,31, 25,32, 32,31, 34,27, 38,20, 43,12, 51,12, 45,2, 40,-5, 40,-15, 35,-24, 32,-29,
       27,-34, 20,-35, 18,-32, 14,-23, 12,-13, 13,-6, 9,2, 9,4, 5,6, -4,5, -8,4, -13,8, -17,14, -17,21, -13,27,
       -10,30, -6,36,
  // Madagaskar
  6, 44,-25, 47,-25, 50,-15, 49,-12, 44,-17, 44,-25,
  // Australia
  16, 114,-22, 122,-18, 130,-12, 137,-12, 136,-15, 142,-11, 146,-19, 153,-26, 151,-34, 147,-39, 141,-38, 136,-35,
       131,-31, 124,-33, 115,-34, 114,-22,
  // Inggris
  9, -5,50, 1,51, 1,53, -2,56, -5,58, -6,56, -3,54, -5,52, -5,50,
  // Jepang
  8, 130,31, 135,34, 140,36, 142,40, 140,42, 138,37, 133,35, 130,31,
  // Sumatra
  5, 95,5, 106,-6, 104,-5, 98,0, 95,5,
  // Kalimantan
  6, 109,1, 117,7, 119,1, 116,-4, 110,-3, 109,1,
  // Selandia Baru
  9, 172,-35, 178,-38, 175,-41, 172,-41, 167,-46, 170,-46, 173,-41, 174,-37, 172,-35,
  // Antartika
  7, -180,-72, -120,-74, -60,-64, 0,-70, 60,-67, 120,-66, 180,-72,
  0
};

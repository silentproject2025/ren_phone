#include "langit_core.h"
#include "daycal_core.h"
#include <stdio.h>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("GAGAL baris %d: %s\n", __LINE__, #c); fails++; } } while (0)
static double jdOf(int y, int mo, int d, int hh, int mi) { return lgJd(dcDaysFromCivil(y, (unsigned)mo, (unsigned)d) * 86400 + hh * 3600 + mi * 60); }
static double sepBodies(int a, int b, double jd) { double r1, d1, r2, d2; lgBody(a, jd, &r1, &d1, 0); lgBody(b, jd, &r2, &d2, 0); return lgSep(r1, d1, r2, d2); }
int main() {
  // --- waktu ---
  CHECK(fabs(lgJd(946728000) - 2451545.0) < 1e-9);                                  // 2000-01-01 12:00 UTC
  CHECK(fabs(lgGmstDeg(2451545.0) - 280.46061837) < 1e-6);
  CHECK(lgRev(-10) == 350 && lgRev(370) == 10);

  // --- katalog bintang & garis ---
  CHECK(LG_NSTARS == 92);
  for (int i = 0; i < LG_NSTARS; i++) {
    const LgStar& s = LG_STARS[i];
    CHECK(s.ra >= 0 && s.ra < 24 && s.dec >= -90 && s.dec <= 90 && s.mag > -2 && s.mag < 4 && s.name && s.name[0]);
  }
  CHECK(strcmp(LG_STARS[0].name, "Sirius") == 0 && strcmp(LG_STARS[12].name, "Acrux") == 0 && strcmp(LG_STARS[43].name, "Polaris") == 0);
  CHECK(strcmp(LG_STARS[91].name, "Zosma") == 0 && strcmp(LG_STARS[9].name, "Betelgeuse") == 0 && strcmp(LG_STARS[24].name, "Shaula") == 0);
  for (int i = 0; i < LG_NLINES; i++) {
    int a = LG_LINES[i][0], b = LG_LINES[i][1];
    CHECK(a >= 0 && a < LG_NSTARS && b >= 0 && b < LG_NSTARS && a != b);
    double sp = lgSep(LG_STARS[a].ra, LG_STARS[a].dec, LG_STARS[b].ra, LG_STARS[b].dec);
    if (!(sp < 40.0)) printf("garis %d: %s-%s terlalu panjang (%.1f)\n", i, LG_STARS[a].name, LG_STARS[b].name, sp);
    CHECK(sp < 40.0);
  }
  // nama yang dipakai garis harus bintang yang dimaksud (cegah indeks salah)
  #define NAMEIS(i, n) CHECK(strcmp(LG_STARS[i].name, n) == 0)
  NAMEIS(6, "Rigel"); NAMEIS(25, "Bellatrix"); NAMEIS(30, "Alnitak"); NAMEIS(28, "Alnilam"); NAMEIS(68, "Mintaka"); NAMEIS(54, "Saiph");
  NAMEIS(23, "Gacrux"); NAMEIS(19, "Mimosa"); NAMEIS(65, "Imai"); NAMEIS(32, "Dubhe"); NAMEIS(57, "Merak"); NAMEIS(63, "Phecda"); NAMEIS(64, "Megrez");
  NAMEIS(31, "Alioth"); NAMEIS(62, "Mizar"); NAMEIS(38, "Alkaid"); NAMEIS(67, "Acrab"); NAMEIS(66, "Dschubba"); NAMEIS(14, "Antares"); NAMEIS(59, "Larawag");
  NAMEIS(78, "Mu Sco"); NAMEIS(77, "Zeta Sco"); NAMEIS(76, "Eta Sco"); NAMEIS(35, "Sargas"); NAMEIS(75, "Lesath"); NAMEIS(36, "Kaus Australis");
  NAMEIS(71, "Kaus Media"); NAMEIS(72, "Kaus Borealis"); NAMEIS(48, "Nunki"); NAMEIS(73, "Ascella"); NAMEIS(74, "Tau Sgr"); NAMEIS(18, "Deneb"); NAMEIS(60, "Sadr");
  NAMEIS(86, "Albireo"); NAMEIS(87, "Gienah"); NAMEIS(88, "Fawaris"); NAMEIS(83, "Markab"); NAMEIS(84, "Scheat"); NAMEIS(51, "Alpheratz"); NAMEIS(85, "Algenib");
  NAMEIS(50, "Mirach"); NAMEIS(20, "Regulus"); NAMEIS(56, "Algieba"); NAMEIS(55, "Denebola"); NAMEIS(4, "Vega"); NAMEIS(11, "Altair"); NAMEIS(22, "Castor");
  NAMEIS(16, "Pollux"); NAMEIS(21, "Adhara"); NAMEIS(34, "Wezen"); NAMEIS(69, "Aludra"); NAMEIS(44, "Mirzam"); NAMEIS(10, "Hadar"); NAMEIS(3, "Rigil Kentaurus");
  NAMEIS(89, "Tarazed"); NAMEIS(90, "Alshain"); NAMEIS(9, "Betelgeuse");

  // --- alt/az: Sirius melintas meridian di Jakarta (lintang -6.2): selatan, tinggi 90 - 10.5 ---
  { double alt, az; lgAltAzLst(LG_STARS[0].ra, LG_STARS[0].dec, -6.2, LG_STARS[0].ra * 15.0, &alt, &az);
    CHECK(fabs(alt - (90.0 - fabs(-6.2 - LG_STARS[0].dec))) < 1e-6 && fabs(az - 180.0) < 1e-6); }
  { double alt, az; lgAltAzLst(0, 0, 0, 90.0 + 0.0, &alt, &az); CHECK(fabs(alt) < 1e-9 && fabs(az - 270.0) < 1e-6); }     // 6 jam setelah melintas di ekuator: terbenam di barat
  { double alt, az; lgAltAzLst(0, 0, 0, 270.0, &alt, &az); CHECK(fabs(alt) < 1e-9 && fabs(az - 90.0) < 1e-6); }           // 6 jam sebelum melintas: terbit di timur
  { double alt, az; lgAltAzLst(0, 89.9999, 40.0, 123.0, &alt, &az); CHECK(fabs(alt - 40.0) < 0.01 && (az < 1 || az > 359)); }   // kutub langit: tinggi = lintang, utara
  // Polaris: tinggi tetap ~ lintang (+-1.0) sepanjang hari di lintang 40 N
  for (int h = 0; h < 24; h += 3) {
    double jd = jdOf(2026, 12, 9, h, 0), ra, dec, alt, az;
    lgPrecess(LG_STARS[43].ra, LG_STARS[43].dec, jd, &ra, &dec);
    lgAltAz(ra, dec, 40.0, -75.0, jd, &alt, &az);
    CHECK(alt > 38.9 && alt < 41.1);
  }
  // presesi: Polaris makin dekat kutub; Sirius RA bertambah ~ 0.0036 jam/tahun
  { double ra, dec; lgPrecess(LG_STARS[43].ra, LG_STARS[43].dec, jdOf(2026, 12, 9, 0, 0), &ra, &dec); CHECK(dec > LG_STARS[43].dec && dec < 89.5); }
  { double ra, dec; lgPrecess(LG_STARS[0].ra, LG_STARS[0].dec, jdOf(2026, 7, 1, 0, 0), &ra, &dec); double dr = ra - LG_STARS[0].ra; CHECK(dr > 0.015 && dr < 0.025); }
  { double ra, dec; lgPrecess(LG_STARS[0].ra, LG_STARS[0].dec, 2451545.0, &ra, &dec); CHECK(fabs(ra - LG_STARS[0].ra) < 1e-6 && fabs(dec - LG_STARS[0].dec) < 1e-6); }

  // --- proyeksi ---
  { int x, y; CHECK(lgProject(90, 0, 0, 100, 160, 160, &x, &y) && x == 160 && y == 160);                                 // zenit = pusat
    CHECK(lgProject(0, 0, 0, 100, 160, 160, &x, &y) && x == 160 && y == 60);                                             // utara di horizon = atas
    CHECK(lgProject(0, 90, 0, 100, 160, 160, &x, &y) && x == 60 && y == 160);                                            // timur = KIRI
    CHECK(lgProject(0, 180, 0, 100, 160, 160, &x, &y) && x == 160 && y == 260);                                          // selatan = bawah
    CHECK(lgProject(0, 270, 0, 100, 160, 160, &x, &y) && x == 260 && y == 160);                                          // barat = kanan
    CHECK(!lgProject(-1, 0, 0, 100, 160, 160, &x, &y)); }

  // --- Matahari: 2000-01-01 12:00 UT -> RA ~ 18.76 jam, dec ~ -23.03 ---
  { double ra, dec, r; lgBody(LG_SUN, 2451545.0, &ra, &dec, &r); CHECK(fabs(ra - 18.76) < 0.03 && fabs(dec + 23.03) < 0.1 && fabs(r - 0.983) < 0.003); }
  // Matahari di Jakarta saat tengah hari 2026-12-09 (04:55 UTC): tinggi ~ 90 - |-6.2 - (-22.9)| = 73.3
  { double jd = jdOf(2026, 12, 9, 4, 55), ra, dec, alt, az; lgBody(LG_SUN, jd, &ra, &dec, 0); CHECK(fabs(dec + 22.9) < 0.3);
    lgAltAz(ra, dec, -6.2, 106.8, jd, &alt, &az); CHECK(alt > 72.0 && alt < 74.5); }
  // tengah malam setempat Matahari jauh di bawah horizon
  { double jd = jdOf(2026, 12, 8, 17, 0), ra, dec, alt, az; lgBody(LG_SUN, jd, &ra, &dec, 0); lgAltAz(ra, dec, -6.2, 106.8, jd, &alt, &az); CHECK(alt < -40); }
  // --- Bulan: bulan baru 2000-01-06 18:14 UT, purnama 2000-01-21 04:40 UT, bulan baru 2026-12-09 23:52 UT (perkiraan) ---
  CHECK(sepBodies(LG_SUN, LG_MOON, jdOf(2000, 1, 6, 18, 14)) < 3.0);
  CHECK(sepBodies(LG_SUN, LG_MOON, jdOf(2000, 1, 21, 4, 40)) > 177.0);
  CHECK(lgMoonLit(jdOf(2000, 1, 6, 18, 14)) < 0.01 && lgMoonLit(jdOf(2000, 1, 21, 4, 40)) > 0.99);
  { double ra, dec, r; lgBody(LG_MOON, jdOf(2000, 1, 6, 18, 14), &ra, &dec, &r); CHECK(r > 55 && r < 64); CHECK(lgMoonParallaxDeg(r, 0) > 0.85 && lgMoonParallaxDeg(r, 0) < 1.05); }
  // --- planet ---
  CHECK(sepBodies(LG_JUPITER, LG_SATURN, jdOf(2020, 12, 21, 18, 20)) < 0.6);        // konjungsi besar Jupiter-Saturnus (0.1 derajat)
  CHECK(sepBodies(LG_JUPITER, LG_SATURN, jdOf(2020, 6, 21, 0, 0)) > 4.0);           // jauh sebelumnya: terpisah lebar
  { double rs, ds, rm, dm; lgBody(LG_SUN, jdOf(2022, 12, 8, 5, 41), &rs, &ds, 0); lgBody(LG_MARS, jdOf(2022, 12, 8, 5, 41), &rm, &dm, 0);
    auto eclLon = [](double raH, double decD) { double a = raH * 15 * LG_D2R, d = decD * LG_D2R, e = 23.44 * LG_D2R; return lgRev(atan2(sin(a) * cos(e) + tan(d) * sin(e), cos(a)) * LG_R2D); };
    double el = fabs(lgRev(eclLon(rm, dm) - eclLon(rs, ds)) - 180.0);   // 0 = tepat berlawanan
    CHECK(el < 1.5); }                                                  // oposisi Mars: bujur ekliptika berbeda 180 derajat
  { double r; lgBody(LG_MARS, jdOf(2022, 12, 8, 5, 41), 0, 0, &r); CHECK(r > 0.5 && r < 0.7); }            // ~0.55 AU
  // Venus & Merkurius tidak pernah jauh dari Matahari
  for (int k = 0; k < 40; k++) { double jd = jdOf(2026, 1, 1, 0, 0) + k * 9.3;
    CHECK(sepBodies(LG_VENUS, LG_SUN, jd) < 48.5 && sepBodies(LG_MERCURY, LG_SUN, jd) < 28.5); }
  // semua nilai terbatas (tidak NaN) sepanjang beberapa abad
  for (int k = 0; k < 200; k++) for (int b = 0; b < LG_NBODY; b++) { double ra, dec, r; lgBody(b, 2451545.0 + k * 700.0, &ra, &dec, &r); CHECK(ra >= 0 && ra < 24 && dec >= -90 && dec <= 90 && r > 0 && r == r); }
  if (fails == 0) printf("langit: semua tes lulus\n");
  return fails ? 1 : 0;
}

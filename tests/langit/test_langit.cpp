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

  // =================== LANGIT_V2 ===================
  // --- data kartu: tiap bintang punya jarak & rasi; rasi sesuai
  for (int i = 0; i < LG_NSTARS; i++) { CHECK(LG_STAR_LY[i] > 3.0f && LG_STAR_LY[i] < 3000.0f); CHECK(LG_STAR_CON[i] < LG_NCON); }
  for (int i = 0; i < LG_NCON; i++) CHECK(LG_CON_NAME[i] && LG_CON_NAME[i][0]);
  for (int i = 0; i < LG_NFACTS; i++) CHECK(LG_FACTS[i].star < LG_NSTARS && LG_FACTS[i].text && strlen(LG_FACTS[i].text) < 90);
  CHECK(lgStarFact(0) && !lgStarFact(8) && lgStarFact(43) && lgStarFact(86));
  CHECK(fabsf(LG_STAR_LY[0] - 8.6f) < 0.01f && strcmp(LG_CON_NAME[LG_STAR_CON[0]], "Anjing Besar") == 0);
  { const int orion[] = { 6, 9, 25, 28, 30, 54, 68 }; for (int k = 0; k < 7; k++) CHECK(strcmp(LG_CON_NAME[LG_STAR_CON[orion[k]]], "Orion") == 0); }
  { const int dipper[] = { 31, 32, 38, 57, 62, 63, 64 }; for (int k = 0; k < 7; k++) CHECK(strcmp(LG_CON_NAME[LG_STAR_CON[dipper[k]]], "Biduk") == 0); }
  CHECK(strcmp(LG_CON_NAME[LG_STAR_CON[14]], "Kalajengking") == 0 && strcmp(LG_CON_NAME[LG_STAR_CON[18]], "Angsa") == 0 && strcmp(LG_CON_NAME[LG_STAR_CON[43]], "Beruang Kecil") == 0);
  // bintang yang terhubung garis rasi harus satu rasi (kecuali penunjuk lintas rasi)
  { int cross = 0; for (int i = 0; i < LG_NLINES; i++) if (LG_STAR_CON[LG_LINES[i][0]] != LG_STAR_CON[LG_LINES[i][1]]) cross++; CHECK(cross <= 6); }

  // --- Bima Sakti
  { double ra, dec; lgGalToEq(0, 0, &ra, &dec); CHECK(fabs(ra - 17.76) < 0.05 && fabs(dec + 28.94) < 0.1);      // pusat galaksi
    lgGalToEq(0, 90, &ra, &dec); CHECK(fabs(ra - 12.857) < 0.01 && fabs(dec - 27.128) < 0.01);                    // kutub utara galaksi
    lgGalToEq(180, 0, &ra, &dec); CHECK(fabs(ra - 5.76) < 0.05 && fabs(dec - 28.94) < 0.1);                       // anti-pusat (Auriga/Taurus)
    CHECK(lgMwBright(0) > lgMwBright(180) && lgMwBright(0) <= 1.001f); }

  // --- kamera
  { LgCam c = lgCamFromAzAlt(0, 0, 0, 200, 120, 160); int x, y;
    CHECK(lgCamProject(c, lgAltAzVec(0, 0), &x, &y) && x == 120 && y == 160);                                    // arah pandang = pusat
    CHECK(lgCamProject(c, lgAltAzVec(0, 20), &x, &y) && x > 120 && y == 160);                                    // Timur di KANAN saat menghadap Utara
    CHECK(lgCamProject(c, lgAltAzVec(20, 0), &x, &y) && x == 120 && y < 160);                                    // atas = ke atas layar
    CHECK(!lgCamProject(c, lgAltAzVec(0, 180), &x, &y));                                                         // belakang kamera
    LgCam e = lgCamFromAzAlt(90, 0, 0, 200, 120, 160);
    CHECK(lgCamProject(e, lgAltAzVec(0, 90), &x, &y) && x == 120);                                               // menghadap Timur, Timur di tengah
    CHECK(lgCamProject(e, lgAltAzVec(0, 120), &x, &y) && x > 120);                                               // Tenggara di kanan saat menghadap Timur
    LgCam z = lgCamFromAzAlt(0, 89.9, 0, 200, 120, 160);
    CHECK(lgCamProject(z, lgAltAzVec(80, 180), &x, &y) && y < 160);                                              // menatap zenit (menghadap Utara): atas layar = Selatan
    CHECK(lgCamProject(z, lgAltAzVec(80, 90), &x, &y) && x > 120);                                               // Timur tetap di kanan
    LgCam r = lgCamFromAzAlt(0, 0, 90, 200, 120, 160);
    CHECK(lgCamProject(r, lgAltAzVec(20, 0), &x, &y) && x > 120 && y == 160);                                    // layar diputar 90 derajat: atas dunia ke kanan layar
    CHECK(fabsf(lgFocalForFov(240, 60) - 207.8f) < 0.5f); }

  // --- pemetaan sumbu
  { LgMap m; lgMapReset(&m, false); CHECK(!m.ok && m.ux == 1.0f);
    CHECK(!lgMapLearn(&m, 0.2f, 0.1f, 0.97f));                                                                   // HP rata: tidak belajar
    CHECK(lgMapLearn(&m, 0.0f, -0.98f, 0.1f) && m.ok && fabsf(m.uy + 1.0f) < 1e-5f);                             // tegak, atas layar = -Y sensor
    float dx, dy, dz; lgMapToDisplay(m, 0.0f, -1.0f, 0.0f, &dx, &dy, &dz); CHECK(fabsf(dx) < 1e-5f && fabsf(dy - 1.0f) < 1e-5f);   // gravitasi (atas) -> atas layar
    lgMapToDisplay(m, -1.0f, 0.0f, 0.0f, &dx, &dy, &dz); CHECK(fabsf(dx - 1.0f) < 1e-5f);                       // -X sensor = kanan layar (atas = -Y)
    // determinan +1: bukan cermin
    float a1x, a1y, a1z, a2x, a2y, a2z, a3x, a3y, a3z; lgMapToDisplay(m, 1, 0, 0, &a1x, &a1y, &a1z); lgMapToDisplay(m, 0, 1, 0, &a2x, &a2y, &a2z); lgMapToDisplay(m, 0, 0, 1, &a3x, &a3y, &a3z);
    float det = a1x * (a2y * a3z - a2z * a3y) - a1y * (a2x * a3z - a2z * a3x) + a1z * (a2x * a3y - a2y * a3x); CHECK(fabsf(det - 1.0f) < 1e-5f); }

  // --- filter arah: HP tegak menghadap Utara lalu didongakkan 30 derajat, lalu diputar ke Timur
  { LgAhrs a; lgAhrsReset(&a); lgAhrsInitFromAccel(&a, 0, 1, 0, 0);
    LgCam c = lgAhrsCam(&a, 200, 120, 160); int x, y;
    double az; CHECK(lgAhrsHeading(&a, &az) && (az < 0.5 || az > 359.5));
    CHECK(lgCamProject(c, lgAltAzVec(0, 0), &x, &y) && abs(x - 120) <= 1 && abs(y - 160) <= 1);                  // menghadap Utara di horizon
    CHECK(lgCamProject(c, lgAltAzVec(0, 30), &x, &y) && x > 120);                                                // Timur di kanan
    for (int i = 1; i <= 20; i++) { float ph = 0.5236f * i / 20.0f; lgAhrsUpdate(&a, 0.5236f, 0, 0, 0, cosf(ph), -sinf(ph), 0.05f); }   // atas HP ke arah kita 30 derajat (kamera belakang menengadah)
    c = lgAhrsCam(&a, 200, 120, 160);
    double fa, faz; LgV3 f = c.f; lgVecAltAz(f, &fa, &faz); CHECK(fabs(fa - 30.0) < 1.0 && (faz < 1.0 || faz > 359.0));
    CHECK(lgCamProject(c, lgAltAzVec(30, 0), &x, &y) && abs(x - 120) <= 2 && abs(y - 160) <= 2);
    CHECK(lgCamProject(c, lgAltAzVec(10, 0), &x, &y) && y > 160);                                                // objek lebih rendah muncul di bawah pusat
    // turun lagi, lalu putar ke kanan (searah jarum jam dari atas) 90 derajat
    for (int i = 1; i <= 20; i++) { float ph = 0.5236f * (1.0f - i / 20.0f); lgAhrsUpdate(&a, -0.5236f, 0, 0, 0, cosf(ph), -sinf(ph), 0.05f); }
    for (int i = 0; i < 20; i++) lgAhrsUpdate(&a, 0, -1.5708f, 0, 0, 1, 0, 0.05f);
    CHECK(lgAhrsHeading(&a, &az) && fabs(az - 90.0) < 1.5);
    lgAhrsTurn(&a, -90.0); CHECK(lgAhrsHeading(&a, &az) && (az < 1.5 || az > 358.5));                              // Sejajarkan: geser azimut
    // matriks tetap ortonormal
    for (int j = 0; j < 3; j++) { float n = a.m[0][j] * a.m[0][j] + a.m[1][j] * a.m[1][j] + a.m[2][j] * a.m[2][j]; CHECK(fabsf(n - 1.0f) < 1e-4f); } }
  // tilt salah di awal -> pulih oleh gravitasi dalam ~2 detik
  { LgAhrs a; lgAhrsReset(&a); lgAhrsInitFromAccel(&a, 0, 0, 1, 0);                                              // awalnya rata
    for (int i = 0; i < 100; i++) lgAhrsUpdate(&a, 0, 0, 0, 0, 0.8f, -0.6f, 0.05f);                             // sebenarnya miring
    LgV3 up = lgAhrsUpInDisplay(&a); CHECK(fabsf(up.y - 0.8f) < 0.05f && fabsf(up.z + 0.6f) < 0.05f); }
  // bias giro konstan saat diam tidak membuat azimut hanyut
  { LgAhrs a; lgAhrsReset(&a); lgAhrsInitFromAccel(&a, 0, 1, 0, 0); double az0, az1; lgAhrsHeading(&a, &az0);
    for (int i = 0; i < 1200; i++) lgAhrsUpdate(&a, 0.004f, 0.006f, -0.005f, 0, 1, 0, 0.05f);                    // 60 detik, bias ~0.4 derajat/detik
    lgAhrsHeading(&a, &az1); double d = fabs(lgRev(az1 - az0 + 180.0) - 180.0); CHECK(d < 1.0); }
  // putaran cepat dengan akselerasi tak andal (goyang): gravitasi diabaikan, tidak meledak
  { LgAhrs a; lgAhrsReset(&a); lgAhrsInitFromAccel(&a, 0, 1, 0, 0);
    for (int i = 0; i < 100; i++) lgAhrsUpdate(&a, 1.0f, 0.5f, -0.7f, 2.5f, -1.5f, 3.0f, 0.05f);
    for (int j = 0; j < 3; j++) { float n = a.m[0][j] * a.m[0][j] + a.m[1][j] * a.m[1][j] + a.m[2][j] * a.m[2][j]; CHECK(fabsf(n - 1.0f) < 1e-3f); } }

  // --- terbit / terbenam
  { double ra, dec; lgBody(LG_SUN, 1, &ra, &dec, 0); (void)ra; (void)dec; }
  { LgTarget t; t.kind = 1; t.idx = LG_SUN; t.ra = t.dec = 0; double rise, set;
    double j0 = jdOf(2026, 12, 9, 17, 0);                                                                         // 00:00 WIB 2026-12-10
    int st = lgRiseSet(t, j0, -6.2, 106.8, LG_H0_LIMB, &rise, &set);
    CHECK(st == 0 && rise > j0 && set > j0);
    double dayH = (set - rise) * 24.0; CHECK(dayH > 12.2 && dayH < 12.6);                                         // panjang siang Jakarta Desember ~12,4 jam
    double mid = (rise + set) / 2.0; double midUtc = (mid - jdOf(2026, 12, 10, 0, 0)) * 24.0; CHECK(fabs(midUtc - 4.77) < 0.1);   // tengah hari matahari ~11:46 WIB
    double riseWib = (rise - jdOf(2026, 12, 9, 17, 0)) * 24.0; CHECK(riseWib > 5.4 && riseWib < 6.0); }          // matahari terbit sekitar 05:40-05:50
  { LgTarget t; t.kind = 0; t.idx = 0; lgPrecess(LG_STARS[0].ra, LG_STARS[0].dec, jdOf(2026, 12, 10, 0, 0), &t.ra, &t.dec); double rise, set;
    int st = lgRiseSet(t, jdOf(2026, 12, 9, 17, 0), -6.2, 106.8, LG_H0_STAR, &rise, &set);
    CHECK(st == 0 && rise > 0 && set > 0);
    double gap = fabs(set - rise) * 24.0; CHECK(gap > 11.5 && gap < 12.5); }                                    // busur siang Sirius ~12 jam di lintang -6
  { LgTarget t; t.kind = 0; t.idx = 43; lgPrecess(LG_STARS[43].ra, LG_STARS[43].dec, jdOf(2026, 12, 10, 0, 0), &t.ra, &t.dec); double rise, set;
    CHECK(lgRiseSet(t, jdOf(2026, 12, 10, 0, 0), 40.0, -75.0, LG_H0_STAR, &rise, &set) == 1 && rise == 0 && set == 0);   // sirkumpolar di 40 LU
    CHECK(lgRiseSet(t, jdOf(2026, 12, 10, 0, 0), -30.0, 150.0, LG_H0_STAR, &rise, &set) == -1); }                // tak pernah terbit di 30 LS
  { LgTarget t; t.kind = 1; t.idx = LG_MOON; t.ra = t.dec = 0; double rise, set;
    int st = lgRiseSet(t, jdOf(2026, 12, 9, 17, 0), -6.2, 106.8, LG_H0_LIMB, &rise, &set);
    CHECK(st == 0 || st == 1 || st == -1); CHECK(!(st == 0) || rise > 0 || set > 0); }
  // Bulan baru ~2026-12-09 23:52 UT: terbit & terbenam mendekati Matahari (selisih < 1,5 jam)
  { LgTarget m, s; m.kind = s.kind = 1; m.idx = LG_MOON; s.idx = LG_SUN; m.ra = m.dec = s.ra = s.dec = 0; double mr, ms2, sr, ss;
    double j0 = jdOf(2026, 12, 9, 17, 0); lgRiseSet(m, j0, -6.2, 106.8, LG_H0_LIMB, &mr, &ms2); lgRiseSet(s, j0, -6.2, 106.8, LG_H0_LIMB, &sr, &ss);
    CHECK(mr > 0 && sr > 0 && fabs(mr - sr) * 24.0 < 1.6); }

  // --- fase Bulan
  CHECK(lgMoonPhaseIdx(jdOf(2000, 1, 6, 18, 14)) == 0 && lgMoonPhaseIdx(jdOf(2000, 1, 21, 4, 40)) == 4);
  CHECK(lgMoonPhaseIdx(jdOf(2000, 1, 14, 13, 34)) == 2 && lgMoonWaxing(jdOf(2000, 1, 14, 13, 34)));
  CHECK(lgMoonPhaseIdx(jdOf(2000, 1, 28, 7, 57)) == 6 && !lgMoonWaxing(jdOf(2000, 1, 28, 7, 57)));          // perempat akhir 2000-01-28
  CHECK(lgMoonPhaseIdx(jdOf(2000, 1, 10, 0, 0)) == 1 || lgMoonPhaseIdx(jdOf(2000, 1, 10, 0, 0)) == 2);

  // --- format
  { char b[24]; lgFmtNum(b, sizeof(b), 8.6, 1); CHECK(strcmp(b, "8,6") == 0); lgFmtNum(b, sizeof(b), 1234.0, 0); CHECK(strcmp(b, "1234") == 0);
    CHECK(lgYearOf(jdOf(2026, 12, 10, 0, 0)) == 2026 && lgYearOf(2451545.0) == 2000);
    CHECK(strcmp(lgCompass8(0), "U") == 0 && strcmp(lgCompass8(90), "T") == 0 && strcmp(lgCompass8(225), "BD") == 0 && strcmp(lgCompass8(350), "U") == 0 && strcmp(lgCompass8(180), "S") == 0); }
  if (fails == 0) printf("langit: semua tes lulus\n");
  return fails ? 1 : 0;
}

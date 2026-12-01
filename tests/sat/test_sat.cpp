// Tes PC sat_core.h: SGP4 dibandingkan dengan vektor uji resmi (Vallado/Spacetrack, satelit 00005), parser TLE, prediksi lintasan.
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "sat_core.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("GAGAL baris %d: %s\n", __LINE__, #c); fails++; } } while (0)
#define NEAR(a, b, tol) do { double _a = (a), _b = (b); if (!(fabs(_a - _b) <= (tol))) { printf("GAGAL baris %d: %s = %.8f, diharapkan %.8f (+-%g)\n", __LINE__, #a, _a, _b, (double)(tol)); fails++; } } while (0)

// bangun baris TLE 69 kolom dgn checksum benar dari 68 kolom pertama
static void mk(char* out, const char* first68) {
  snprintf(out, 70, "%.68s", first68);
  out[68] = 0;
  int sum = 0; for (int i = 0; i < 68; i++) { char c = out[i]; if (c >= '0' && c <= '9') sum += c - '0'; else if (c == '-') sum++; }
  out[68] = (char)('0' + sum % 10); out[69] = 0;
}

int main() {
  // ---- vektor uji resmi SGP4: satelit 00005 (near-earth, e = 0.186) ----
  const char* v1 = "1 00005U 58002B   00179.78495062  .00000023  00000-0  28098-4 0  4753";
  const char* v2 = "2 00005  34.2682 348.7242 1859667 331.7664  19.3264 10.82419157413667";
  CHECK(satLineOk(v1, '1') && satLineOk(v2, '2'));
  SatRec r;
  CHECK(satInit(v1, v2, &r));
  double p[3], v[3];
  CHECK(satPropagate(r, 0.0, p, v) == 0);
  NEAR(p[0], 7022.46529266, 1e-5); NEAR(p[1], -1400.08296755, 1e-5); NEAR(p[2], 0.03995155, 1e-5);
  NEAR(v[0], 1.893841015, 1e-7);   NEAR(v[1], 6.405893759, 1e-7);    NEAR(v[2], 4.534807250, 1e-7);
  CHECK(satPropagate(r, 360.0, p, v) == 0);
  NEAR(p[0], -7154.03120202, 1e-4); NEAR(p[1], -3783.17682504, 1e-4); NEAR(p[2], -3536.19412294, 1e-4);
  NEAR(v[0], 4.741887409, 1e-6);    NEAR(v[1], -4.151817765, 1e-6);   NEAR(v[2], -2.093935425, 1e-6);

  // ---- orbit mirip ISS (TLE sintetis; checksum dihitung) ----
  char i1[80], i2[80];
  mk(i1, "1 25544U 98067A   24100.50000000  .00016717  00000-0  10270-3 0  9990");
  mk(i2, "2 25544  51.6400 247.4627 0006703 130.5360 325.0288 15.50000000 10000");
  SatRec iss; CHECK(satInit(i1, i2, &iss));
  CHECK(iss.periodMin > 90 && iss.periodMin < 94);
  double t0 = (iss.epochJd - 2440587.5) * 86400.0 + 3600.0;       // 1 jam setelah epoch
  double la, lo, alt, spd;
  CHECK(satSubpoint(iss, t0, &la, &lo, &alt, &spd));
  CHECK(fabs(la) <= 51.7 && alt > 380 && alt < 440 && spd > 7.5 && spd < 7.8);
  // pengamat tepat di bawah satelit -> elevasi ~ 90
  double az, el, rg;
  CHECK(satLook(iss, t0, la, lo, 0.0, &az, &el, &rg));
  CHECK(el > 88.0 && fabs(rg - alt) < 5.0);
  { SatNow sn; CHECK(satState(iss, t0 + 600.0, -0.95, 100.35, 0.0, &sn));
    double la2, lo2, al2, sp2, az2, el2, rg2;
    CHECK(satSubpoint(iss, t0 + 600.0, &la2, &lo2, &al2, &sp2) && satLook(iss, t0 + 600.0, -0.95, 100.35, 0.0, &az2, &el2, &rg2));
    NEAR(sn.lat, la2, 1e-9); NEAR(sn.lon, lo2, 1e-9); NEAR(sn.alt, al2, 1e-9); NEAR(sn.spd, sp2, 1e-12);
    NEAR(sn.az, az2, 1e-9); NEAR(sn.el, el2, 1e-9); NEAR(sn.range, rg2, 1e-9); }
  // pengamat di sisi lain bumi -> di bawah horizon
  CHECK(satLook(iss, t0, -la, lo + 180.0, 0.0, &az, &el, &rg) && el < -60.0);

  // ---- prediksi lintasan: Padang (-0.95, 100.35) ----
  SatPass ps[SAT_MAX_PASS];
  int np = satPredict(iss, -0.95, 100.35, 0.0, t0, 24.0, 10.0, ps, SAT_MAX_PASS);
  CHECK(np >= 2);
  for (int i = 0; i < np; i++) {
    CHECK(ps[i].aos <= ps[i].tca && ps[i].tca <= ps[i].los);
    CHECK(ps[i].maxEl >= 10.0f && ps[i].maxEl <= 90.0f);
    CHECK(ps[i].los - ps[i].aos > 60 && ps[i].los - ps[i].aos < 1200);   // lintasan ISS 1-20 menit
    double e1 = satElAt(iss, ps[i].tca, -0.95, 100.35, 0.0);
    NEAR(e1, ps[i].maxEl, 0.5);
    CHECK(satElAt(iss, ps[i].aos + 3.0, -0.95, 100.35, 0.0) > -0.5);
    CHECK(satElAt(iss, ps[i].aos - 5.0, -0.95, 100.35, 0.0) < 3.0);
    if (i) CHECK(ps[i].aos > ps[i - 1].los);
  }
  CHECK(strcmp(satCompass(0), "U") == 0 && strcmp(satCompass(90), "T") == 0 && strcmp(satCompass(225), "BD") == 0 && strcmp(satCompass(359), "U") == 0);

  // ---- orbit tinggi (GPS ~ 12 jam) ditolak ----
  char g1[80], g2[80];
  mk(g1, "1 32260U 07047A   24100.50000000  .00000010  00000-0  00000-0 0  9990");
  mk(g2, "2 32260  55.0000 100.0000 0100000  50.0000 310.0000  2.00560000 10000");
  SatRec gps; CHECK(!satInit(g1, g2, &gps));
  // checksum salah ditolak
  char bad[80]; snprintf(bad, sizeof bad, "%s", i1); bad[68] = (bad[68] == '0') ? '1' : '0';
  SatRec rb; CHECK(!satInit(bad, i2, &rb));

  // ---- parser keluaran CelesTrak (CRLF, nama berspasi di ujung) ----
  char txt[1024];
  snprintf(txt, sizeof txt, "ISS (ZARYA)             \r\n%s\r\n%s\r\nHST                     \r\n%s\r\n%s\r\nRUSAK\r\n1 12345 salah\r\n2 12345 salah\r\n",
           i1, i2, v1, v2);
  SatTle tl[SAT_MAX];
  int n = satParseTleSet(txt, tl, SAT_MAX);
  CHECK(n == 2);
  CHECK(strcmp(tl[0].name, "ISS (ZARYA)") == 0 && satCatNo(tl[0]) == 25544);
  CHECK(strcmp(tl[1].name, "HST") == 0 && satCatNo(tl[1]) == 5);
  SatRec rr; CHECK(satInit(tl[0].l1, tl[0].l2, &rr));
  CHECK(satParseTleSet("", tl, SAT_MAX) == 0 && satParseTleSet(nullptr, tl, SAT_MAX) == 0);
  CHECK(satParseTleSet("Error 403", tl, SAT_MAX) == 0);

  // ---- garis pantai: jumlah titik konsisten & koordinat wajar ----
  { const int16_t* q = SAT_COAST; int polys = 0;
    while (*q) {
      int cnt = *q++; polys++;
      CHECK(cnt >= 2 && cnt < 200);
      for (int i = 0; i < cnt; i++) { CHECK(q[0] >= -180 && q[0] <= 180 && q[1] >= -90 && q[1] <= 90); q += 2; }
    }
    CHECK(polys == 13); }

  printf(fails ? "ADA %d GAGAL\n" : "SEMUA LULUS\n", fails);
  return fails ? 1 : 0;
}

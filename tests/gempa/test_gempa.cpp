#include "gempa_core.h"
#include <stdio.h>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("GAGAL baris %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main() {
  // autogempa.json: "gempa" berupa OBJEK tunggal
  const char* one =
    "{\"Infogempa\":{\"gempa\":{\"Tanggal\":\"03 Des 2026\",\"Jam\":\"10:11:12 WIB\",\"DateTime\":\"2026-12-03T03:11:12+00:00\","
    "\"Coordinates\":\"-6.12,106.50\",\"Lintang\":\"6.12 LS\",\"Bujur\":\"106.50 BT\",\"Magnitude\":\"5.1\",\"Kedalaman\":\"10 km\","
    "\"Wilayah\":\"Pusat gempa berada di laut 36 km barat daya Sumbawa Barat\",\"Potensi\":\"Tidak berpotensi tsunami\","
    "\"Dirasakan\":\"III Sukabumi, II Bogor\",\"Shakemap\":\"20261203101112.mmi.jpg\"}}}";
  GmpQuake q[GMP_MAX];
  int n = gmpParse(one, q, GMP_MAX);
  CHECK(n == 1);
  CHECK(strcmp(q[0].tgl, "03 Des 2026") == 0 && strcmp(q[0].jam, "10:11:12 WIB") == 0);
  CHECK(strcmp(q[0].mag, "5.1") == 0 && q[0].magf > 5.09f && q[0].magf < 5.11f);
  CHECK(strcmp(q[0].dep, "10 km") == 0);
  CHECK(strcmp(q[0].wil, "Pusat gempa berada di laut 36 km barat daya Sumbawa Barat") == 0);   // spasi utuh
  CHECK(q[0].hasLoc && q[0].lat < -6.11f && q[0].lat > -6.13f && q[0].lon > 106.49f && q[0].lon < 106.51f);
  CHECK(!gmpTsunami(q[0]));
  CHECK(strcmp(q[0].fel, "III Sukabumi, II Bogor") == 0);
  CHECK(gmpMagClass(q[0].magf) == 2);

  // gempaterkini.json: LARIK, urutan kunci berbeda + potensi tsunami + escape \/
  const char* many =
    "{\"Infogempa\":{\"gempa\":["
    "{\"Magnitude\":\"6.3\",\"Tanggal\":\"02 Des 2026\",\"Jam\":\"23:01:00 WIB\",\"Coordinates\":\"-8.50,119.90\",\"Kedalaman\":\"12 km\","
    "\"Wilayah\":\"Laut Flores \\/ NTT\",\"Potensi\":\"Berpotensi tsunami\"},"
    "{\"Tanggal\":\"01 Des 2026\",\"Jam\":\"05:00:00 WIB\",\"Coordinates\":\"1.20,127.40\",\"Magnitude\":\"5.0\",\"Kedalaman\":\"80 km\","
    "\"Wilayah\":\"Halmahera Barat\",\"Potensi\":\"Tidak berpotensi tsunami\"},"
    "{\"Tanggal\":\"30 Nov 2026\",\"Jam\":\"01:00:00 WIB\",\"Coordinates\":\"bukan angka\",\"Magnitude\":\"4.2\",\"Kedalaman\":\"5 km\",\"Wilayah\":\"X\"}"
    "]}}";
  n = gmpParse(many, q, GMP_MAX);
  CHECK(n == 3);
  CHECK(strcmp(q[0].mag, "6.3") == 0 && strcmp(q[0].tgl, "02 Des 2026") == 0);   // Magnitude muncul sebelum Tanggal
  CHECK(strcmp(q[0].wil, "Laut Flores / NTT") == 0);
  CHECK(gmpTsunami(q[0]) && !gmpTsunami(q[1]) && !gmpTsunami(q[2]));
  CHECK(gmpMagClass(q[0].magf) == 3 && gmpMagClass(4.2f) == 1 && gmpMagClass(3.0f) == 0);
  CHECK(q[1].hasLoc && q[1].lat > 1.19f && q[1].lon > 127.39f);
  CHECK(!q[2].hasLoc);                                                            // koordinat rusak tidak crash
  CHECK(strcmp(q[2].tgl, "30 Nov 2026") == 0 && strcmp(q[0].tgl, "02 Des 2026") == 0);

  // batas jumlah
  GmpQuake b[2];
  CHECK(gmpParse(many, b, 2) == 2);

  // bukan JSON gempa / kosong / terpotong
  CHECK(gmpParse("{\"error\":1}", q, GMP_MAX) == -1);
  CHECK(gmpParse("", q, GMP_MAX) == -1);
  CHECK(gmpParse(nullptr, q, GMP_MAX) == -1);
  CHECK(gmpParse("{\"Infogempa\":{\"gempa\":[]}}", q, GMP_MAX) == 0);
  CHECK(gmpParse("{\"Infogempa\":{\"gempa\":[{\"Tanggal\":\"01 Des", q, GMP_MAX) >= 0);       // terpotong: tidak crash
  CHECK(gmpParse("{\"Infogempa\":{\"gempa\":[{\"Tanggal\":\"01 Des 2026\",\"Magnitude\":\"4.", q, GMP_MAX) >= 0);

  // banyak gempa -> terpotong ke GMP_MAX
  static char big[60000]; char* w = big; w += sprintf(w, "{\"Infogempa\":{\"gempa\":[");
  for (int i = 0; i < 100; i++) w += sprintf(w, "%s{\"Tanggal\":\"%02d Des 2026\",\"Magnitude\":\"%d.%d\",\"Wilayah\":\"W%d\"}", i ? "," : "", i % 28 + 1, 3 + i % 4, i % 10, i);
  sprintf(w, "]}}");
  CHECK(gmpParse(big, q, GMP_MAX) == GMP_MAX);

  // teks sangat panjang dipotong aman
  static char longw[600]; memset(longw, 'a', sizeof(longw) - 1); longw[sizeof(longw) - 1] = 0;
  static char lj[900]; snprintf(lj, sizeof(lj), "{\"gempa\":{\"Tanggal\":\"1\",\"Magnitude\":\"5.5\",\"Wilayah\":\"%s\"}}", longw);
  CHECK(gmpParse(lj, q, GMP_MAX) == 1 && strlen(q[0].wil) == sizeof(q[0].wil) - 1);

  // jarak: Jakarta -> Bandung ~ 120 km
  float d = gmpDistKm(-6.2146, 106.8451, -6.9175, 107.6191);
  CHECK(d > 110.0f && d < 130.0f);
  CHECK(gmpDistKm(0, 0, 0, 0) < 0.01f);

  // bungkus teks
  int st[6], ln[6];
  const char* t = "Pusat gempa berada di laut 36 km barat daya Sumbawa Barat";
  int k = gmpWrap(t, 20, st, ln, 6);
  CHECK(k == 3);
  for (int i = 0; i < k; i++) CHECK(ln[i] <= 20 && ln[i] > 0);
  CHECK(strncmp(t + st[0], "Pusat gempa berada", ln[0]) == 0);
  CHECK(gmpWrap(t, 20, st, ln, 2) == 2);                                           // dibatasi maxLines
  CHECK(gmpWrap("", 20, st, ln, 6) == 0);
  CHECK(gmpWrap("abcdefghijklmnopqrstuvwxyz0123456789", 10, st, ln, 6) == 4);     // tanpa spasi: potong keras
  CHECK(gmpWrap(nullptr, 20, st, ln, 6) == 0);

  CHECK(strcmp(gmpShortWil("Pusat gempa berada di laut 36 km barat daya Sumbawa Barat"), "laut 36 km barat daya Sumbawa Barat") == 0);
  CHECK(strcmp(gmpShortWil("Halmahera Barat"), "Halmahera Barat") == 0);
  CHECK(strcmp(gmpShortWil(nullptr), "") == 0);

  printf(fails ? "ADA %d GAGAL\n" : "SEMUA LULUS\n", fails);
  return fails ? 1 : 0;
}

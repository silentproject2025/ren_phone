#include "flight_core.h"
#include <assert.h>
#include <stdio.h>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("GAGAL baris %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main() {
  const char* js =
    "{\"now\":1.7e9,\"messages\":1,\"aircraft\":[],\"ac\":["
    "{\"hex\":\"8a0123\",\"type\":\"adsb_icao\",\"flight\":\"GIA123  \",\"r\":\"PK-GFA\",\"t\":\"B738\",\"alt_baro\":35000,\"alt_geom\":35500,\"gs\":450.4,\"track\":90.2,\"baro_rate\":-64,\"squawk\":\"1234\",\"lat\":-0.80,\"lon\":100.60,\"nic\":8},"
    "{\"hex\":\"8a0456\",\"flight\":\"\",\"r\":\"PK-LQA\",\"t\":\"A320\",\"alt_baro\":\"ground\",\"gs\":12.0,\"track\":359.6,\"squawk\":\"7700\",\"lat\":-0.2300,\"lon\":100.6200},"
    "{\"hex\":\"8a0789\",\"flight\":\"SJY55\",\"alt_baro\":4500,\"lastPosition\":{\"lat\":-0.1,\"lon\":100.5,\"nic\":0}},"
    "{\"hex\":\"8a0aaa\",\"flight\":\"LNI777 \",\"t\":\"B739\",\"alt_geom\":12000,\"nav_lat\":9.9,\"lat\":0.10,\"lon\":100.50,\"mlat\":[],\"tisb\":[]}"
    "],\"msg\":\"No error\",\"total\":4}";
  FltAc a[FLT_MAX_AC];
  int n = fltParse(js, -0.2255, 100.6161, a, FLT_MAX_AC);
  CHECK(n == 3);                       // lastPosition dibuang
  CHECK(strcmp(a[0].hx, "8a0456") == 0);   // terdekat dulu
  CHECK(strcmp(a[0].cs, "PK-LQA") == 0);   // flight kosong -> registrasi
  CHECK(a[0].gnd && a[0].alt == 0);
  CHECK(a[0].trk == 0);                    // 359.6 -> 360 -> 0
  CHECK(a[0].sq == 7700 && fltEmergency(a[0]));
  CHECK(a[0].dnm < 3.0f);
  CHECK(strcmp(a[1].cs, "LNI777") == 0);   // lat dari 'lat', bukan 'nav_lat'
  CHECK(a[1].alt == 12000);                // jatuh ke alt_geom
  CHECK(a[1].gs == -1 && a[1].trk == -1);
  CHECK(strcmp(a[2].cs, "GIA123") == 0);   // spasi dibuang
  CHECK(strcmp(a[2].ty, "B738") == 0 && strcmp(a[2].rg, "PK-GFA") == 0);
  CHECK(a[2].gs == 450 && a[2].trk == 90 && a[2].vr == -64);
  CHECK(a[2].n < 0 && a[2].e < 0);         // barat daya pusat
  char t[16];
  fltAltText(a[2], t, sizeof t); CHECK(strcmp(t, "FL350") == 0);
  fltAltText(a[0], t, sizeof t); CHECK(strcmp(t, "GND") == 0);
  fltAltText(a[1], t, sizeof t); CHECK(strcmp(t, "FL120") != 0 && strcmp(t, "12000 ft") == 0);

  // batas jumlah: hanya N terdekat yang disimpan
  FltAc b[2];
  int m = fltParse(js, -0.2255, 100.6161, b, 2);
  CHECK(m == 2 && strcmp(b[0].hx, "8a0456") == 0 && strcmp(b[1].hx, "8a0aaa") == 0);
  CHECK(b[0].dnm <= b[1].dnm);

  // bukan JSON yang dikenal / kosong
  CHECK(fltParse("{\"error\":\"x\"}", 0, 0, a, FLT_MAX_AC) == -1);
  CHECK(fltParse("{\"ac\":[],\"msg\":\"No error\"}", 0, 0, a, FLT_MAX_AC) == 0);
  CHECK(fltParse(nullptr, 0, 0, a, FLT_MAX_AC) == -1);
  // terpotong di tengah objek: tidak crash
  CHECK(fltParse("{\"ac\":[{\"hex\":\"abc123\",\"lat\":1.0,\"lo", 0, 0, a, FLT_MAX_AC) >= 0);

  // banyak pesawat -> terpotong ke FLT_MAX_AC, tetap terurut
  static char big[200000]; char* w = big; w += sprintf(w, "{\"ac\":[");
  for (int i = 0; i < 300; i++) w += sprintf(w, "%s{\"hex\":\"%06x\",\"flight\":\"X%d\",\"lat\":%.4f,\"lon\":%.4f}", i ? "," : "", i, i, (i % 17) * 0.05, (i % 13) * 0.05);
  sprintf(w, "]}");
  int k = fltParse(big, 0, 0, a, FLT_MAX_AC);
  CHECK(k == FLT_MAX_AC);
  for (int i = 1; i < k; i++) CHECK(a[i - 1].dnm <= a[i].dnm);

  printf(fails ? "ADA %d GAGAL\n" : "SEMUA LULUS\n", fails);
  return fails ? 1 : 0;
}

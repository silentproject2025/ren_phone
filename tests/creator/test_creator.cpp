// tes logika murni firmware/phone/creator_core.h   (g++ -std=c++11 tests/creator/test_creator.cpp -I firmware/phone && ./a.out)
#include <cstdio>
#include "creator_core.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("GAGAL baris %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main() {
  char o[CRN_MAX][CRN_NAME_LEN];
  CHECK(creator::nameOk("Budi_1.x-y"));
  CHECK(!creator::nameOk("ab"));                       // terlalu pendek
  CHECK(!creator::nameOk("abcdefghijklmnopq"));        // 17 huruf
  CHECK(!creator::nameOk("bud i"));                    // spasi
  CHECK(!creator::nameOk("bud\"i"));                   // tanda kutip
  CHECK(!creator::nameOk(nullptr));
  CHECK(creator::eqCi("Budi", "bUDI"));
  CHECK(!creator::eqCi("Budi", "Budi2"));
  CHECK(creator::parseJson("[]", o, CRN_MAX) == 0);
  CHECK(creator::parseJson(" [ \"Budi\" , \"Sari_2\" ] ", o, CRN_MAX) == 2);
  CHECK(!strcmp(o[0], "Budi") && !strcmp(o[1], "Sari_2"));
  CHECK(creator::parseJson("[\"Budi\",\"budi\",\"BUDI\"]", o, CRN_MAX) == 1);        // ganda dibuang (tanpa beda huruf)
  CHECK(creator::parseJson("[\"ab\",\"ok_name\",\"bad name\"]", o, CRN_MAX) == 1);   // nama tak sah dilewati
  CHECK(!strcmp(o[0], "ok_name"));
  CHECK(creator::parseJson("[\"aaaaaaaaaaaaaaaaaaaaaaaaaaaa\"]", o, CRN_MAX) == 0);  // kepanjangan
  CHECK(creator::parseJson("[\"a\\\"bc\"]", o, CRN_MAX) == 0);                      // escape ditolak
  CHECK(creator::parseJson("{\"a\":1}", o, CRN_MAX) == -1);                          // bukan array
  CHECK(creator::parseJson("[1,2]", o, CRN_MAX) == -1);                              // bukan string
  CHECK(creator::parseJson("[\"Budi\"", o, CRN_MAX) == -1);                          // tidak tertutup
  CHECK(creator::parseJson("", o, CRN_MAX) == -1);
  CHECK(creator::parseJson(nullptr, o, CRN_MAX) == -1);
  CHECK(creator::parseJson("[\"aaa\",\"bbb\",\"ccc\"]", o, 2) == 2);                // dipotong sesuai max
  int n = creator::parseJson("[\"Budi\",\"Sari_2\",\"Dewi.k\"]", o, CRN_MAX);
  char line[CRN_MAX * CRN_NAME_LEN + 2]; creator::join(o, n, line, sizeof(line));
  CHECK(!strcmp(line, "Budi,Sari_2,Dewi.k"));
  char r[CRN_MAX][CRN_NAME_LEN];
  CHECK(creator::split(line, r, CRN_MAX) == 3 && !strcmp(r[2], "Dewi.k"));
  CHECK(creator::split("", r, CRN_MAX) == 0);
  CHECK(creator::split("ab,ok_name,,x y", r, CRN_MAX) == 1);
  if (!fails) printf("semua tes lolos\n");
  return fails ? 1 : 0;
}

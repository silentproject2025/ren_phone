// Uji rpFindDirtyCols (dirtyrect_core.h): hasil harus sama dengan kotak pembatas hasil hitung brute-force, dibulatkan ke batas kata 32-bit.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "../../firmware/phone/dirtyrect_core.h"
static int fails = 0;
static void check(bool ok, const char* m){ if(!ok){ printf("GAGAL: %s\n", m); fails++; } }
int main(){
  const int W = 480, H = 320; const size_t rowB = W * 2;
  std::vector<uint8_t> a(rowB * H), b(rowB * H);
  srand(7);
  for(auto& v : a) v = (uint8_t)rand(); b = a;
  int x0, x1;
  check(!rpFindDirtyCols(a.data(), b.data(), rowB, 0, H - 1, x0, x1), "identik harus false");
  // satu piksel
  { auto c = b; ((uint16_t*)(a.data() + 100 * rowB))[201] ^= 1;
    check(rpFindDirtyCols(a.data(), c.data(), rowB, 100, 100, x0, x1) && x0 == 200 && x1 == 201, "satu piksel (x=201) -> 200..201"); ((uint16_t*)(a.data() + 100 * rowB))[201] ^= 1; }
  // 3000 uji acak: beberapa kotak berubah
  for(int t = 0; t < 3000; t++){
    auto c = a;                                           // c = isi panel, a = canvas
    int n = 1 + rand() % 4, ymin = H, ymax = -1, pxmin = W, pxmax = -1;
    for(int k = 0; k < n; k++){
      int rw = 1 + rand() % 200, rh = 1 + rand() % 120, rx = rand() % (W - rw + 1), ry = rand() % (H - rh + 1);
      for(int y = ry; y < ry + rh; y++) for(int x = rx; x < rx + rw; x++){
        uint16_t* p = (uint16_t*)(c.data() + (size_t)y * rowB) + x; *p ^= (uint16_t)(1 + rand() % 65535);   // pasti beda
        if(y < ymin) ymin = y; if(y > ymax) ymax = y; if(x < pxmin) pxmin = x; if(x > pxmax) pxmax = x; }
    }
    // brute force (per piksel) dalam pita [ymin,ymax]
    int bx0 = W, bx1 = -1;
    for(int y = ymin; y <= ymax; y++) for(int x = 0; x < W; x++){ const uint16_t* pa = (const uint16_t*)(a.data() + (size_t)y * rowB); const uint16_t* pc = (const uint16_t*)(c.data() + (size_t)y * rowB); if(pa[x] != pc[x]){ if(x < bx0) bx0 = x; if(x > bx1) bx1 = x; } }
    bool f = rpFindDirtyCols(a.data(), c.data(), rowB, ymin, ymax, x0, x1);
    check(f, "harus ada beda");
    check(x0 == (bx0 & ~1) && x1 == (bx1 | 1), "kotak sama dgn brute force (dibulatkan kata)");
    check(x0 <= bx0 && x1 >= bx1 && x0 % 2 == 0 && x1 % 2 == 1, "mencakup semua piksel beda, genap/ganjil");
  }
  // pita penuh lebar: tepi kiri & kanan
  { auto c = a; ((uint16_t*)(c.data()))[0] ^= 5; ((uint16_t*)(c.data() + 10 * rowB))[W - 1] ^= 9;
    check(rpFindDirtyCols(a.data(), c.data(), rowB, 0, 10, x0, x1) && x0 == 0 && x1 == W - 1, "tepi kiri+kanan -> selebar layar"); }
  printf(fails ? "ADA YANG GAGAL (%d)\n" : "SEMUA LOLOS\n", fails);
  return fails ? 1 : 0;
}

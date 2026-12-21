#pragma once
// DIRTYRECT_V1: logika murni (diuji di PC: tests/dirtyrect/run.sh) untuk push canvas hanya pada PERSEGI yang berubah, bukan pita selebar layar.
// rpPushCanvas() sudah mencari baris pertama & terakhir yang berbeda (pita [y0,y1]); fungsi ini mencari kolom paling kiri & kanan yang berbeda di dalam pita itu.
// Ikon 120x120 yang bergerak: pita 480x120 (57.600 piksel) jadi persegi 120x120 (14.400 piksel), sekitar 4x lebih sedikit data lewat SPI.
#include <stdint.h>
#include <stddef.h>

// a = canvas, b = salinan isi panel; rowBytes kelipatan 4 (480 px x 2 byte). Dibandingkan per kata 32-bit (2 piksel), jadi x0 selalu genap dan x1 selalu ganjil.
// Pencarian per baris dibatasi pada bagian di luar kotak yang sudah ketemu, jadi baris yang beda di tengah hampir tanpa biaya. false = tidak ada beda.
static inline bool rpFindDirtyCols(const uint8_t* a, const uint8_t* b, size_t rowBytes, int y0, int y1, int& x0, int& x1){
  const int nw = (int)(rowBytes / 4);
  int lo = nw, hi = -1;
  for(int y = y0; y <= y1; y++){
    const uint32_t* pa = (const uint32_t*)(a + (size_t)y * rowBytes);
    const uint32_t* pb = (const uint32_t*)(b + (size_t)y * rowBytes);
    int i = 0; const int lim = lo;               // hanya cari yang lebih kiri dari lo
    while(i < lim && pa[i] == pb[i]) i++;
    if(i < lim) lo = i;
    int j = nw - 1; const int lim2 = hi + 1;     // hanya cari yang lebih kanan dari hi
    while(j >= lim2 && pa[j] == pb[j]) j--;
    if(j >= lim2) hi = j;
    if(lo == 0 && hi == nw - 1) break;           // sudah selebar layar
  }
  if(hi < 0) return false;
  x0 = lo * 2; x1 = hi * 2 + 1;
  return true;
}

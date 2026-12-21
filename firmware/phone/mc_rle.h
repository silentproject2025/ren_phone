#pragma once
#include <stdint.h>
#include <stddef.h>
// RLE pasangan (jumlah 1..255, nilai). Kembalian 0 = tidak muat / data rusak.
static inline size_t mcRleEnc(const uint8_t* in, size_t n, uint8_t* out, size_t cap){
  size_t i = 0, o = 0;
  while(i < n){
    size_t k = 1;
    while(k < 255 && i + k < n && in[i+k] == in[i]) k++;
    if(o + 2 > cap) return 0;
    out[o++] = (uint8_t)k; out[o++] = in[i]; i += k;
  }
  return o;
}
static inline size_t mcRleDec(const uint8_t* in, size_t n, uint8_t* out, size_t cap){
  size_t o = 0;
  if(n & 1) return 0;
  for(size_t i = 0; i < n; i += 2){
    size_t k = in[i];
    if(!k || o + k > cap) return 0;
    while(k--) out[o++] = in[i+1];
  }
  return o;
}

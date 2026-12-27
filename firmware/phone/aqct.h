#pragma once
// AQC Turbo: satu satuan = 4 piksel (32 bit). Lebar baris w WAJIB kelipatan 4.
// token [2 bit op][6 bit jumlah-1] (1..64 satuan)
//   00 ASLI: n*4 byte | 01 ULANG: 4 byte pola diulang n kali | 10 ATAS | 11 DIAM
#include <stdint.h>
#include <string.h>
static inline uint32_t aqct_g(const uint8_t* p){ uint32_t v; memcpy(&v, p, 4); return v; }
// up / old boleh NULL. out minimal w + w/256 + 8 byte.
static int aqct_enc_row(const uint8_t* s, const uint8_t* up, const uint8_t* old, int w, uint8_t* out){
  const int q = w >> 2; int i = 0, o = 0, lit = -1, ln = 0;   // lit = posisi token ASLI yang terbuka
  while(i < q){
    const uint32_t v = aqct_g(s + i*4);
    const int m = q - i > 64 ? 64 : q - i; int n = 1, op;
    if(old && v == aqct_g(old + i*4)){ op = 3; while(n < m && aqct_g(s+(i+n)*4) == aqct_g(old+(i+n)*4)) n++; }
    else if(up && v == aqct_g(up + i*4)){ op = 2; while(n < m && aqct_g(s+(i+n)*4) == aqct_g(up+(i+n)*4)) n++; }
    else { while(n < m && aqct_g(s+(i+n)*4) == v) n++; op = n >= 2 ? 1 : 0; }
    if(op == 0){
      if(lit < 0 || ln == 64){ lit = o++; ln = 0; }
      memcpy(out + o, &v, 4); o += 4; out[lit] = (uint8_t)ln++; i++; continue;
    }
    lit = -1; out[o++] = (uint8_t)(op << 6 | (n - 1));
    if(op == 1){ memcpy(out + o, &v, 4); o += 4; }
    i += n;
  }
  return o;
}
// dst = isi frame lama. Balik: byte terpakai, -1 = rusak.
static int aqct_dec_row(const uint8_t* in, int len, uint8_t* dst, const uint8_t* up, int w){
  int i = 0, x = 0;
  while(x < w){
    if(i >= len) return -1;
    const int op = in[i] >> 6, n = ((in[i] & 63) + 1) * 4; i++;
    if(x + n > w) return -1;
    if(op == 0){ if(i + n > len) return -1; memcpy(dst + x, in + i, n); i += n; }
    else if(op == 1){ if(i + 4 > len) return -1; const uint32_t v = aqct_g(in + i); i += 4; for(int k = 0; k < n; k += 4) memcpy(dst + x + k, &v, 4); }
    else if(op == 2){ if(!up) return -1; memcpy(dst + x, up + x, n); }
    x += n;
  }
  return i;
}

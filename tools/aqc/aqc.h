#pragma once
// AQC - Accretion Quad Codec (per baris, 8-bit indeks palet)
// token: [2 bit op][6 bit panjang]. panjang field 0..62 = 1..63; 63 = +1 byte (64..319)
//   00 ASLI  : n byte mentah      01 ULANG : 1 byte diulang n kali
//   10 ATAS  : salin baris atas   11 DIAM  : sama dengan frame sebelumnya (lewati)
#include <stdint.h>
#include <string.h>
static inline int aqc_head(uint8_t* o, int op, int n){
  if(n <= 63){ o[0] = (uint8_t)(op << 6 | (n - 1)); return 1; }
  o[0] = (uint8_t)(op << 6 | 63); o[1] = (uint8_t)(n - 64); return 2;
}
static inline int aqc_lit(const uint8_t* s, int n, uint8_t* o){
  int w = 0;
  while(n > 0){ int k = n > 319 ? 319 : n; w += aqc_head(o + w, 0, k); memcpy(o + w, s, k); w += k; s += k; n -= k; }
  return w;
}
// up / old boleh NULL (baris pertama paket / refresh). out minimal w + w/64 + 8 byte.
static int aqc_enc_row(const uint8_t* s, const uint8_t* up, const uint8_t* old, int w, uint8_t* out){
  int o = 0, i = 0, lit = 0;
  while(i < w){
    int m = w - i; if(m > 319) m = 319;
    int d = 0, a = 0, r = 1;
    if(old) while(d < m && s[i+d] == old[i+d]) d++;
    if(up)  while(a < m && s[i+a] == up[i+a]) a++;
    while(r < m && s[i+r] == s[i]) r++;
    int op = -1, n = 0;
    if(d >= 2 && d >= a && d >= r){ op = 3; n = d; }
    else if(a >= 2 && a >= r){ op = 2; n = a; }
    else if(r >= 3){ op = 1; n = r; }
    if(op < 0){ i++; continue; }
    o += aqc_lit(s + lit, i - lit, out + o);
    o += aqc_head(out + o, op, n);
    if(op == 1) out[o++] = s[i];
    i += n; lit = i;
  }
  return o + aqc_lit(s + lit, w - lit, out + o);
}
// dst = isi frame LAMA (didekode di tempat). Balik: byte terpakai, -1 = rusak.
static int aqc_dec_row(const uint8_t* in, int len, uint8_t* dst, const uint8_t* up, int w){
  int i = 0, x = 0;
  while(x < w){
    if(i >= len) return -1;
    int op = in[i] >> 6, n = (in[i] & 63) + 1; i++;
    if(n == 64){ if(i >= len) return -1; n = 64 + in[i++]; }
    if(x + n > w) return -1;
    if(op == 0){ if(i + n > len) return -1; memcpy(dst + x, in + i, n); i += n; }
    else if(op == 1){ if(i >= len) return -1; memset(dst + x, in[i++], n); }
    else if(op == 2){ if(!up) return -1; memcpy(dst + x, up + x, n); }
    x += n;
  }
  return i;
}

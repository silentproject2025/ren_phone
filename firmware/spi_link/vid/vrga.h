// vrga.h -- VID_RGA_V1: scale + rotasi + YUV420p -> RGB565 lewat RGA (vrga.cpp). Dipakai vid.c bila dibangun dengan -DVID_RGA.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { int x, y, w, h; } vrect_t;
// Kotak tujuan (rasio tetap, di tengah) untuk sumber sw x sh yang diputar rot derajat.
static inline vrect_t vrga_fit(int sw, int sh, int rot, int dw, int dh) {
  const int rw = rot % 180 ? sh : sw, rh = rot % 180 ? sw : sh;
  vrect_t r;
  if (rw * dh >= rh * dw) { r.w = dw; r.h = dw * rh / rw; } else { r.h = dh; r.w = dh * rw / rh; }
  r.w &= ~1; r.h &= ~1;
  if (r.w < 2) r.w = 2;
  if (r.h < 2) r.h = 2;
  r.x = ((dw - r.w) / 2) & ~1; r.y = ((dh - r.h) / 2) & ~1;
  return r;
}
int vrga_init(int sw, int sh, int dw, int dh);   // 1 = RGA lolos uji untuk ukuran ini
int vrga_frame(const uint8_t* yuv, int sw, int sh, int rot, uint16_t* dst, int dw, int dh);   // 1 = berhasil
#ifdef __cplusplus
}
#endif

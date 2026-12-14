#pragma once
// Tiruan minimal librga utk tes di PC: improcess() = crop + skala rata-rata kotak, RGB888 -> RGB565.
// Variabel lingkungan: WPPMOCK_CRASH=1 -> proses crash; WPPMOCK_FAIL=1 -> perintah gagal; WPPMOCK_SWAP=1 -> driver membalik merah/biru; WPPMOCK_BROKEN=1 -> hasil hitam.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#define WPPMOCK 1
#define RK_FORMAT_RGB_888 1
#define RK_FORMAT_RGB_565 2
#define RK_FORMAT_BGR_888 3
#define IM_SYNC 1
typedef enum { IM_STATUS_FAILED = 0, IM_STATUS_SUCCESS = 1 } IM_STATUS;
typedef struct { int x, y, width, height; } im_rect;
typedef struct { void* vir_addr; int width, height, wstride, hstride, format; } rga_buffer_t;
static inline rga_buffer_t wrapbuffer_fd_t(int fd, int w, int h, int ws, int hs, int f) {
  size_t n = (size_t)ws * hs * (f == RK_FORMAT_RGB_565 ? 2 : 3);
  rga_buffer_t b = { mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0), w, h, ws, hs, f }; return b;
}
static inline IM_STATUS improcess(rga_buffer_t s, rga_buffer_t d, rga_buffer_t, im_rect sr, im_rect dr, im_rect, int) {
  if (getenv("WPPMOCK_CRASH")) abort();
  if (getenv("WPPMOCK_FAIL")) return IM_STATUS_FAILED;
  if ((s.format != RK_FORMAT_RGB_888 && s.format != RK_FORMAT_BGR_888) || d.format != RK_FORMAT_RGB_565 || dr.width != d.width || dr.height != d.height) return IM_STATUS_FAILED;
  const bool swap = (getenv("WPPMOCK_SWAP") != NULL) != (s.format == RK_FORMAT_BGR_888);
  const uint8_t* src = (const uint8_t*)s.vir_addr; uint16_t* out = (uint16_t*)d.vir_addr;
  for (int dy = 0; dy < dr.height; dy++) {
    int y0 = sr.y + (int)((long long)dy * sr.height / dr.height), y1 = sr.y + (int)((long long)(dy + 1) * sr.height / dr.height); if (y1 <= y0) y1 = y0 + 1;
    for (int dx = 0; dx < dr.width; dx++) {
      int x0 = sr.x + (int)((long long)dx * sr.width / dr.width), x1 = sr.x + (int)((long long)(dx + 1) * sr.width / dr.width); if (x1 <= x0) x1 = x0 + 1;
      unsigned r = 0, g = 0, b = 0, n = 0;
      for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) { const uint8_t* p = src + ((size_t)y * s.wstride + x) * 3; r += p[0]; g += p[1]; b += p[2]; n++; }
      r /= n; g /= n; b /= n; if (getenv("WPPMOCK_BROKEN")) r = g = b = 0; if (swap) { unsigned t = r; r = b; b = t; }
      out[(size_t)dy * d.wstride + dx] = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }
  }
  return IM_STATUS_SUCCESS;
}

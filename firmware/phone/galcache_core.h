#ifndef GALCACHE_CORE_H
#define GALCACHE_CORE_H
// GALRGA_V1: nama & format cache Galeri, dipakai bersama oleh HP dan wpprep (Luckfox).
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define GC_THUMB     72
#define GC_HDR       16
#define GC_ZOOM_X10  25      // harus sama dgn GAL_ZOOM_MAXF (2.5)
static inline uint64_t gcKey64(const char* path, uint32_t size, uint32_t mtime) {
  uint64_t h = 1469598103934665603ULL;
  for (const char* p = path; *p; p++) { h ^= (uint8_t)*p; h *= 1099511628211ULL; }
  uint32_t v[2] = { size, mtime };
  const uint8_t* b = (const uint8_t*)v;
  for (int i = 0; i < 8; i++) { h ^= b[i]; h *= 1099511628211ULL; }
  return h;
}
static inline void gcViewPath(char* out, int cap, uint64_t k, int W, int H) {
  snprintf(out, cap, "/.gview/%08lx%08lx_%dx%d.gv", (unsigned long)(k >> 32), (unsigned long)(k & 0xFFFFFFFFULL), W, H);
}
#define GC_ZOOM_PATH "/.gview/zoom.gzm"
// header: "RGV1" | w u16 | h u16 | key u64 (semua little-endian); isi: w*h RGB565 urutan sprite (byte tertukar)
static inline void gcPutHdr(uint8_t* p, int w, int h, uint64_t k) {
  memset(p, 0, GC_HDR); memcpy(p, "RGV1", 4);
  p[4] = (uint8_t)w; p[5] = (uint8_t)(w >> 8); p[6] = (uint8_t)h; p[7] = (uint8_t)(h >> 8);
  for (int i = 0; i < 8; i++) p[8 + i] = (uint8_t)(k >> (8 * i));
}
static inline int gcReadHdr(const uint8_t* p, int* w, int* h, uint64_t k) {
  if (memcmp(p, "RGV1", 4) != 0) return 0;
  uint64_t got = 0; for (int i = 0; i < 8; i++) got |= (uint64_t)p[8 + i] << (8 * i);
  *w = p[4] | (p[5] << 8); *h = p[6] | (p[7] << 8);
  return got == k && *w > 0 && *h > 0;
}
#endif

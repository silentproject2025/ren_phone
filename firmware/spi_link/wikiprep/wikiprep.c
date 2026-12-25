// wikiprep -- WIKI_APP_V1: di Luckfox, ubah gambar unduhan HP (iN.src, JPEG/PNG) jadi RGB565 siap tampil (iN.raw).
//   wikiprep -d <folder artikel> -w <lebar maks> -h <tinggi maks>
// Format iN.raw: "W565", u16 lebar, u16 tinggi (little-endian), lalu piksel. Gagal -> iN.bad.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STB_IMAGE_IMPLEMENTATION
#include "../../phone/stb_image.h"

static int convert(const char* src, const char* raw, int maxw, int maxh) {
  int w, h, c;
  if (!stbi_info(src, &w, &h, &c) || w < 1 || h < 1 || (long long)w * h > 2000000LL) return -1;
  unsigned char* px = stbi_load(src, &w, &h, &c, 4);
  if (!px) return -1;
  int dw = w, dh = h;
  if (dw > maxw) { dh = (int)((long long)dh * maxw / dw); dw = maxw; }
  if (dh > maxh) { dw = (int)((long long)dw * maxh / dh); dh = maxh; }
  if (dw < 1) dw = 1;
  if (dh < 1) dh = 1;
  uint16_t* out = (uint16_t*)malloc((size_t)dw * dh * 2);
  if (!out) { stbi_image_free(px); return -1; }
  for (int y = 0; y < dh; y++) {
    int y0 = y * h / dh, y1 = (y + 1) * h / dh; if (y1 <= y0) y1 = y0 + 1;
    for (int x = 0; x < dw; x++) {
      int x0 = x * w / dw, x1 = (x + 1) * w / dw; if (x1 <= x0) x1 = x0 + 1;
      unsigned r = 0, g = 0, b = 0, n = 0;
      for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) {
        const unsigned char* s = px + ((size_t)j * w + i) * 4;
        unsigned a = s[3], bg = 255 - a;                     // transparan -> latar putih
        r += (s[0] * a + 255 * bg) / 255; g += (s[1] * a + 255 * bg) / 255; b += (s[2] * a + 255 * bg) / 255; n++;
      }
      r /= n; g /= n; b /= n;
      out[y * dw + x] = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    }
  }
  stbi_image_free(px);
  char tmp[600]; snprintf(tmp, sizeof(tmp), "%s.tmp", raw);
  FILE* f = fopen(tmp, "wb");
  int ok = 0;
  if (f) {
    unsigned char hd[8] = { 'W', '5', '6', '5', (unsigned char)dw, (unsigned char)(dw >> 8), (unsigned char)dh, (unsigned char)(dh >> 8) };
    ok = fwrite(hd, 1, 8, f) == 8 && fwrite(out, 2, (size_t)dw * dh, f) == (size_t)dw * dh;
    if (fclose(f)) ok = 0;
  }
  free(out);
  if (ok && rename(tmp, raw) == 0) return 0;
  unlink(tmp);
  return -1;
}

int main(int argc, char** argv) {
  const char* dir = NULL; int w = 480, h = 320, o;
  while ((o = getopt(argc, argv, "d:w:h:")) != -1) {
    if (o == 'd') dir = optarg; else if (o == 'w') w = atoi(optarg); else if (o == 'h') h = atoi(optarg);
  }
  if (!dir || w < 16 || h < 16 || w > 1024 || h > 1024) { fprintf(stderr, "pakai: wikiprep -d folder -w 480 -h 320\n"); return 2; }
  for (int i = 0; i < 8; i++) {
    char src[560], raw[560], bad[560];
    snprintf(src, sizeof(src), "%s/i%d.src", dir, i);
    snprintf(raw, sizeof(raw), "%s/i%d.raw", dir, i);
    snprintf(bad, sizeof(bad), "%s/i%d.bad", dir, i);
    if (access(src, R_OK)) continue;
    if (access(raw, F_OK) && convert(src, raw, w, h)) { FILE* f = fopen(bad, "w"); if (f) fclose(f); }
    unlink(src);
  }
  return 0;
}

// webimg.h -- dekode (stb_image), skala (RGA, cadangan CPU), dan warna gambar halaman. WEB_IMG_V1
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 2048
#include "../../phone/stb_image.h"
#ifdef WEB_RGA
int webrga_resize(const unsigned char* src, int sw, int sh, int ss, unsigned char* dst, int dw, int dh);
#endif
// Palet adaptif (median cut) dari semua gambar halaman, indeks 32..255, lalu dither Floyd-Steinberg halus.
typedef struct { uint16_t c; uint32_t n; } wi_col_t;
static int wi_axis;
static int wi_ch(uint16_t c, int k) { return k == 0 ? c >> 11 : (k == 1 ? (c >> 6) & 31 : c & 31); }
static int wi_cmp(const void* a, const void* b) { return wi_ch(((const wi_col_t*)a)->c, wi_axis) - wi_ch(((const wi_col_t*)b)->c, wi_axis); }
static void wi_quantize(wt_t* t, uint16_t* pal) {
  static uint32_t hist[65536]; static wi_col_t col[65536]; static int16_t lut[65536];
  int beg[224], end[224], axis[224], score[224], nbox = 1, nc = 0;
  memset(hist, 0, sizeof hist); memset(lut, -1, sizeof lut);
  for (int i = 0; i < t->nimg; i++) if (t->img[i].px) for (int p = 0; p < t->img[i].w * t->img[i].h; p++) hist[t->img[i].rgb[p]]++;
  for (int c = 0; c < 65536; c++) if (hist[c]) { col[nc].c = (uint16_t)c; col[nc++].n = hist[c]; }
  if (!nc) return;
  #define WI_MEASURE(q) do { int lo[3] = { 31, 31, 31 }, hi[3] = { 0, 0, 0 }; long tot = 0; \
    for (int j = beg[q]; j < end[q]; j++) { tot += col[j].n; for (int k = 0; k < 3; k++) { int v = wi_ch(col[j].c, k); if (v < lo[k]) lo[k] = v; if (v > hi[k]) hi[k] = v; } } \
    axis[q] = 0; for (int k = 1; k < 3; k++) if (hi[k] - lo[k] > hi[axis[q]] - lo[axis[q]]) axis[q] = k; \
    score[q] = (end[q] - beg[q] < 2) ? 0 : (hi[axis[q]] - lo[axis[q]]) * (int)(tot > 100000 ? 100000 : tot); } while (0)
  beg[0] = 0; end[0] = nc; WI_MEASURE(0);
  while (nbox < 224) {
    int q = 0; for (int i = 1; i < nbox; i++) if (score[i] > score[q]) q = i;
    if (!score[q]) break;
    wi_axis = axis[q]; qsort(col + beg[q], (size_t)(end[q] - beg[q]), sizeof col[0], wi_cmp);
    long tot = 0, acc = 0; for (int j = beg[q]; j < end[q]; j++) tot += col[j].n;
    int m = beg[q]; while (m < end[q] - 1 && acc < tot / 2) acc += col[m++].n;
    if (m <= beg[q]) m = beg[q] + 1;
    beg[nbox] = m; end[nbox] = end[q]; end[q] = m; WI_MEASURE(q); WI_MEASURE(nbox); nbox++;
  }
  #undef WI_MEASURE
  for (int q = 0; q < nbox; q++) {
    uint64_t s[3] = { 0, 0, 0 }, tot = 0;
    for (int j = beg[q]; j < end[q]; j++) { tot += col[j].n; s[0] += (uint64_t)(col[j].c >> 11) * col[j].n; s[1] += (uint64_t)((col[j].c >> 5) & 63) * col[j].n; s[2] += (uint64_t)(col[j].c & 31) * col[j].n; }
    pal[32 + q] = (uint16_t)((((s[0] + tot / 2) / tot) << 11) | (((s[1] + tot / 2) / tot) << 5) | ((s[2] + tot / 2) / tot));
  }
  for (int i = 0; i < t->nimg; i++) {
    wt_img_t* im = &t->img[i]; if (!im->px) continue;
    static int err[2][306][3]; memset(err, 0, sizeof err);
    for (int y = 0; y < im->h; y++) {
      int (*cur)[3] = err[y & 1], (*nxt)[3] = err[(y + 1) & 1]; memset(nxt, 0, sizeof err[0]);
      for (int x = 0; x < im->w; x++) {
        const uint16_t o = im->rgb[y * im->w + x];
        int v[3] = { (o >> 11) * 255 / 31, ((o >> 5) & 63) * 255 / 63, (o & 31) * 255 / 31 };
        for (int k = 0; k < 3; k++) { v[k] += cur[x + 1][k] / 16; v[k] = v[k] < 0 ? 0 : (v[k] > 255 ? 255 : v[k]); }
        const uint16_t c = (uint16_t)(((v[0] >> 3) << 11) | ((v[1] >> 2) << 5) | (v[2] >> 3));
        if (lut[c] < 0) {
          long best = 1L << 30;
          for (int q = 0; q < nbox; q++) {
            const int dr = (pal[32 + q] >> 11) * 255 / 31 - v[0], dg = ((pal[32 + q] >> 5) & 63) * 255 / 63 - v[1], db = (pal[32 + q] & 31) * 255 / 31 - v[2];
            const long e = 2L * dr * dr + 4L * dg * dg + 3L * db * db;
            if (e < best) { best = e; lut[c] = (int16_t)q; }
          }
        }
        const uint16_t p = pal[32 + lut[c]]; im->px[y * im->w + x] = (uint8_t)(32 + lut[c]);
        const int got[3] = { (p >> 11) * 255 / 31, ((p >> 5) & 63) * 255 / 63, (p & 31) * 255 / 31 };
        for (int k = 0; k < 3; k++) { const int e = (v[k] - got[k]) * 3 / 4;   // 75% supaya tidak berbintik
          cur[x + 2][k] += e * 7; nxt[x][k] += e * 3; nxt[x + 1][k] += e * 5; nxt[x + 2][k] += e; }
      }
    }
  }
}
static void wi_decode(wt_img_t* im, const uint8_t* data, int n) {
  int sw, sh, comp;
  if (!stbi_info_from_memory(data, n, &sw, &sh, &comp) || (long)sw * sh > 2000000L) return;
  unsigned char* src = stbi_load_from_memory(data, n, &sw, &sh, &comp, 4);
  if (!src) return;
  int w = im->bw < sw ? im->bw : sw, h = (int)((long)sh * w / sw);
  if (h > im->rows * 10) { h = im->rows * 10; w = (int)((long)sw * h / sh); }
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  unsigned char* rgba = (unsigned char*)malloc((size_t)w * h * 4);
  im->px = (uint8_t*)malloc((size_t)w * h);
  if (rgba && im->px) {
    int done = 0;
#ifdef WEB_RGA
    done = webrga_resize(src, sw, sh, sw, rgba, w, h);
#endif
    if (!done) for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
      int x0 = x * sw / w, x1 = (x + 1) * sw / w, y0 = y * sh / h, y1 = (y + 1) * sh / h; unsigned long sum[3] = { 0, 0, 0 }, n = 0;
      for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++, n++) for (int k = 0; k < 3; k++) sum[k] += src[((long)j * sw + i) * 4 + k];
      for (int k = 0; k < 3; k++) rgba[(y * w + x) * 4 + k] = (unsigned char)(sum[k] / (n ? n : 1));
    }
    im->rgb = (uint16_t*)malloc((size_t)w * h * 2);
    if (!im->rgb) { free(im->px); im->px = NULL; free(rgba); stbi_image_free(src); return; }
    for (int p = 0; p < w * h; p++) im->rgb[p] = (uint16_t)(((rgba[p * 4] >> 3) << 11) | ((rgba[p * 4 + 1] >> 2) << 5) | (rgba[p * 4 + 2] >> 3));
    im->w = w; im->h = h;
  } else { free(im->px); im->px = NULL; }
  free(rgba); stbi_image_free(src);
}

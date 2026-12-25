// wikiprep -- WIKI_APP_V1: di Luckfox, ubah gambar unduhan HP (iN.src, JPEG/PNG) jadi RGB565 siap tampil (iN.raw).
//   wikiprep -d <folder artikel> -w <lebar maks> -h <tinggi maks>
// Format iN.raw: "W565", u16 lebar, u16 tinggi (little-endian), lalu piksel. Gagal -> iN.bad.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <time.h>
#ifdef WIKI_RGA   // WIKI_RGA_V1: resize + konversi ke RGB565 oleh RGA (dibangun sebagai C++)
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <linux/dma-buf.h>
#include "im2d.hpp"
#include "rga.h"
#endif
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STB_IMAGE_IMPLEMENTATION
#include "../../phone/stb_image.h"

static double now_ms() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

// Rata-rata kotak di CPU (cadangan bila RGA tidak bisa dipakai). rgb: 3 byte per piksel.
static void cpu_scale(const unsigned char* rgb, int w, int h, int dw, int dh, uint16_t* out) {
  for (int y = 0; y < dh; y++) {
    int y0 = y * h / dh, y1 = (y + 1) * h / dh; if (y1 <= y0) y1 = y0 + 1;
    for (int x = 0; x < dw; x++) {
      int x0 = x * w / dw, x1 = (x + 1) * w / dw; if (x1 <= x0) x1 = x0 + 1;
      unsigned r = 0, g = 0, b = 0, n = 0;
      for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) {
        const unsigned char* s = rgb + ((size_t)j * w + i) * 3;
        r += s[0]; g += s[1]; b += s[2]; n++;
      }
      r /= n; g /= n; b /= n;
      out[y * dw + x] = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    }
  }
}

#ifdef WIKI_RGA
// Buffer DMA dari CMA Rockchip (sama dengan wpprep).
struct DmaBuf { int fd; unsigned char* p; size_t len; };
static int g_fmt = RK_FORMAT_RGB_888;   // sebagian driver menukar merah/biru: dipilih oleh uji RGA
static int g_rga = 0;

static int dma_alloc(DmaBuf* b, size_t len) {
  struct { uint64_t len; uint32_t fd; uint32_t fd_flags; uint64_t heap_flags; } a;
  b->fd = -1; b->p = NULL; b->len = len;
  int heap = open("/dev/rk_dma_heap/rk-dma-heap-cma", O_RDWR | O_CLOEXEC);
  if (heap < 0) return 0;
  memset(&a, 0, sizeof a); a.len = len; a.fd_flags = O_RDWR | O_CLOEXEC;
  int r = ioctl(heap, _IOWR('R', 0x0, a), &a);
  close(heap);
  if (r < 0) return 0;
  void* p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, a.fd, 0);
  if (p == MAP_FAILED) { close(a.fd); return 0; }
  b->fd = a.fd; b->p = (unsigned char*)p;
  return 1;
}
static void dma_free(DmaBuf* b) { if (b->p) munmap(b->p, b->len); if (b->fd >= 0) close(b->fd); b->p = NULL; b->fd = -1; }
static void dma_sync(const DmaBuf* b, uint64_t flags) { struct dma_buf_sync s; s.flags = flags; ioctl(b->fd, DMA_BUF_IOCTL_SYNC, &s); }

static int rga_scale(const unsigned char* rgb, int w, int h, int dw, int dh, uint16_t* out) {
  int sa = (w + 15) & ~15, da = (dw + 15) & ~15;   // stride rata 16 piksel
  DmaBuf sb, db;
  if (!dma_alloc(&sb, (size_t)sa * h * 3)) return 0;
  if (!dma_alloc(&db, (size_t)da * dh * 2)) { dma_free(&sb); return 0; }
  dma_sync(&sb, DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
  for (int y = 0; y < h; y++) memcpy(sb.p + (size_t)y * sa * 3, rgb + (size_t)y * w * 3, (size_t)w * 3);
  dma_sync(&sb, DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
  rga_buffer_t s = wrapbuffer_fd_t(sb.fd, w, h, sa, h, g_fmt);
  rga_buffer_t d = wrapbuffer_fd_t(db.fd, dw, dh, da, dh, RK_FORMAT_RGB_565);
  rga_buffer_t pat; memset(&pat, 0, sizeof pat);
  im_rect sr = { 0, 0, w, h }, dr = { 0, 0, dw, dh }, pr; memset(&pr, 0, sizeof pr);
  int ok = improcess(s, d, pat, sr, dr, pr, IM_SYNC) == IM_STATUS_SUCCESS;
  if (ok) {
    dma_sync(&db, DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
    for (int y = 0; y < dh; y++) memcpy(out + (size_t)y * dw, db.p + (size_t)y * da * 2, (size_t)dw * 2);
    dma_sync(&db, DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
  }
  dma_free(&sb); dma_free(&db);
  return ok;
}

// Uji di proses anak (librga bisa crash): gambar satu warna diperkecil, hasilnya harus warna yang sama.
static int rga_try(int fmt) {
  static unsigned char src[128 * 96 * 3];
  static uint16_t dst[64 * 48];
  for (int i = 0; i < 128 * 96; i++) { src[i * 3] = 248; src[i * 3 + 1] = 128; src[i * 3 + 2] = 0; }
  g_fmt = fmt;
  if (!rga_scale(src, 128, 96, 64, 48, dst)) return 0;
  uint16_t p = dst[24 * 64 + 32];
  return (p >> 11) >= 29 && ((p >> 5) & 63) >= 29 && ((p >> 5) & 63) <= 35 && (p & 31) <= 2;
}
static void rga_init() {
  fflush(stdout);
  pid_t pid = fork();
  if (pid == 0) _exit(rga_try(RK_FORMAT_RGB_888) ? 10 : rga_try(RK_FORMAT_BGR_888) ? 11 : 1);
  int st = 0;
  if (pid < 0 || waitpid(pid, &st, 0) != pid || !WIFEXITED(st)) return;
  if (WEXITSTATUS(st) == 10) g_rga = 1;
  if (WEXITSTATUS(st) == 11) { g_rga = 1; g_fmt = RK_FORMAT_BGR_888; }
}
#endif

static int convert(const char* src, const char* raw, int maxw, int maxh) {
  int w, h, c;
  double t0 = now_ms();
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
  for (size_t i = 0; i < (size_t)w * h; i++) {   // RGBA -> RGB di tempat; transparan -> latar putih
    const unsigned char* p = px + i * 4;
    unsigned a = p[3], bg = 255 - a, r = p[0], g = p[1], b = p[2];
    px[i * 3] = (unsigned char)((r * a + 255 * bg) / 255);
    px[i * 3 + 1] = (unsigned char)((g * a + 255 * bg) / 255);
    px[i * 3 + 2] = (unsigned char)((b * a + 255 * bg) / 255);
  }
  double t1 = now_ms();
  const char* by = "CPU";
#ifdef WIKI_RGA
  if (g_rga && w >= 64 && h >= 64 && rga_scale(px, w, h, dw, dh, out)) by = "RGA";
  else
#endif
    cpu_scale(px, w, h, dw, dh, out);
  printf("wikiprep: %dx%d -> %dx%d, decode %.0f ms, skala %s %.1f ms\n", w, h, dw, dh, t1 - t0, by, now_ms() - t1);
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
#ifdef WIKI_RGA
  rga_init();
#endif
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

// RGA_TEST_V1: resize 1280x960 -> 480x320 (RGB565), RGA vs CPU.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <signal.h>
#include <ucontext.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/dma-buf.h>
#include "im2d.hpp"
#include "rga.h"

static double ms() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

// CPU: rata-rata kotak (setara kualitas pengecilan yang layak)
static void cpuBox(const uint16_t* s, int sw, int sh, uint16_t* d, int dw, int dh) {
  for (int y = 0; y < dh; y++) {
    const int y0 = y * sh / dh, y1 = (y + 1) * sh / dh;
    for (int x = 0; x < dw; x++) {
      const int x0 = x * sw / dw, x1 = (x + 1) * sw / dw;
      unsigned r = 0, g = 0, b = 0, n = 0;
      for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) {
        const uint16_t p = s[j * sw + i];
        r += p >> 11; g += (p >> 5) & 63; b += p & 31; n++;
      }
      d[y * dw + x] = (uint16_t)(((r / n) << 11) | ((g / n) << 5) | (b / n));
    }
  }
}

// Cetak lokasi crash; alamatnya dicocokkan dengan simbol binari (jangan di-strip).
static void onSegv(int, siginfo_t* si, void* uc) {
  const mcontext_t& m = ((ucontext_t*)uc)->uc_mcontext;
  printf("CRASH addr=%p pc=%08lx lr=%08lx\n", si->si_addr, (unsigned long)m.arm_pc, (unsigned long)m.arm_lr);
  _exit(139);
}

// Buffer DMA (fisik bersambung) dari CMA Rockchip; definisi dari rk-dma-heap.h.
struct rk_heap_alloc { uint64_t len; uint32_t fd; uint32_t fd_flags; uint64_t heap_flags; };
#define RK_HEAP_ALLOC _IOWR('R', 0x0, struct rk_heap_alloc)

static uint16_t* dmaAlloc(size_t len, int* fd) {
  const int heap = open("/dev/rk_dma_heap/rk-dma-heap-cma", O_RDWR | O_CLOEXEC);
  if (heap < 0) { printf("GAGAL buka heap: %s\n", strerror(errno)); return NULL; }
  struct rk_heap_alloc a;
  memset(&a, 0, sizeof a);
  a.len = len;
  a.fd_flags = O_RDWR | O_CLOEXEC;
  const int r = ioctl(heap, RK_HEAP_ALLOC, &a);
  const int err = errno;
  close(heap);
  if (r < 0) { printf("GAGAL alokasi DMA %u byte: %s\n", (unsigned)len, strerror(err)); return NULL; }
  void* p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, a.fd, 0);
  if (p == MAP_FAILED) { printf("GAGAL mmap: %s\n", strerror(errno)); return NULL; }
  *fd = a.fd;
  return (uint16_t*)p;
}

// Sinkronkan cache CPU sebelum/sesudah buffer dipakai perangkat.
static void dmaSync(int fd, uint64_t flags) {
  struct dma_buf_sync s;
  s.flags = flags;
  if (ioctl(fd, DMA_BUF_IOCTL_SYNC, &s) < 0) printf("GAGAL sync: %s\n", strerror(errno));
}

// RGA_BLEND_V1: tempel gambar RGBA (alpha premultiplied) di atas latar RGB565 memakai RGA.
static void blendTest(uint16_t* ddst, int dfd, int W, int H) {
  int ffd = -1;
  uint8_t* fg = (uint8_t*)dmaAlloc(W * H * 4, &ffd);
  if (!fg) { puts("BLEND: GAGAL memori"); return; }
  dmaSync(ffd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {   // lingkaran cyan bertepi halus
    const int dx = x - W / 2, dy = y - H / 2;
    int a = (100 * 100 - dx * dx - dy * dy) * 255 / 200 + 128;
    a = a < 0 ? 0 : a > 255 ? 255 : a;
    uint8_t* p = fg + (y * W + x) * 4;
    p[0] = 0; p[1] = (uint8_t)(235 * a / 255); p[2] = (uint8_t)a; p[3] = (uint8_t)a;
  }
  dmaSync(ffd, DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
  dmaSync(dfd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
  for (int i = 0; i < W * H; i++) ddst[i] = 0x8000;                 // latar merah tua
  dmaSync(dfd, DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
  rga_buffer_t f = wrapbuffer_fd(ffd, W, H, RK_FORMAT_RGBA_8888);
  rga_buffer_t b = wrapbuffer_fd(dfd, W, H, RK_FORMAT_RGB_565);
  const double t0 = ms();
  for (int i = 0; i < 30; i++) {
    IM_STATUS st = imblend(f, b);
    if (st != IM_STATUS_SUCCESS) { printf("BLEND: GAGAL %s\n", imStrError(st)); return; }
  }
  const double t = (ms() - t0) / 30;
  dmaSync(dfd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
  const uint16_t tengah = ddst[(H / 2) * W + W / 2], pojok = ddst[0];
  dmaSync(dfd, DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
  printf("BLEND %dx%d: %.2f ms\nTengah %04X (harus ~075F)  Pojok %04X (harus 8000)\n", W, H, t, tengah, pojok);
}

int main() {
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = onSegv;
  sa.sa_flags = SA_SIGINFO;
  sigaction(SIGSEGV, &sa, NULL);
  setvbuf(stdout, NULL, _IONBF, 0);   // tulis langsung, supaya tidak hilang kalau crash
  puts("1. mulai");
  const int SW = 1280, SH = 960, DW = 480, DH = 320, N = 30;
  uint16_t *src = 0, *dst = 0, *ref = 0;
  if (posix_memalign((void**)&src, 4096, SW * SH * 2) || posix_memalign((void**)&dst, 4096, DW * DH * 2) ||
      posix_memalign((void**)&ref, 4096, DW * DH * 2)) { puts("GAGAL: memori"); return 1; }
  for (int y = 0; y < SH; y++) for (int x = 0; x < SW; x++)
    src[y * SW + x] = (uint16_t)(((x * 31 / SW) << 11) | ((y * 63 / SH) << 5) | 8);
  memset(dst, 0, DW * DH * 2);

  int sfd = -1, dfd = -1;
  uint16_t* dsrc = dmaAlloc(SW * SH * 2, &sfd);
  uint16_t* ddst = dsrc ? dmaAlloc(DW * DH * 2, &dfd) : NULL;
  if (!ddst) return 1;
  dmaSync(sfd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
  memcpy(dsrc, src, SW * SH * 2);
  dmaSync(sfd, DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
  dmaSync(dfd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
  memset(ddst, 0, DW * DH * 2);
  dmaSync(dfd, DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);

  rga_buffer_t s = wrapbuffer_fd(sfd, SW, SH, RK_FORMAT_RGB_565);
  rga_buffer_t d = wrapbuffer_fd(dfd, DW, DH, RK_FORMAT_RGB_565);

  puts("2. tes RGA");
  double t0 = ms();
  for (int i = 0; i < N; i++) {
    IM_STATUS st = imresize(s, d);
    if (st != IM_STATUS_SUCCESS) { printf("GAGAL RGA: %s\n", imStrError(st)); return 1; }
  }
  const double tr = (ms() - t0) / N;
  dmaSync(dfd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
  memcpy(dst, ddst, DW * DH * 2);
  dmaSync(dfd, DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);

  puts("3. tes CPU");
  t0 = ms();
  for (int i = 0; i < N; i++) cpuBox(src, SW, SH, ref, DW, DH);
  const double tc = (ms() - t0) / N;

  long diff = 0;
  for (int i = 0; i < DW * DH; i++) diff += labs((long)((dst[i] >> 5) & 63) - (long)((ref[i] >> 5) & 63));
  printf("RGA : %.2f ms\nCPU : %.2f ms\nSelisih rata-rata hijau (0-63): %.2f\n", tr, tc, (double)diff / (DW * DH));
  blendTest(ddst, dfd, DW, DH);
  return 0;
}

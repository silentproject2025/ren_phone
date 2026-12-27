// vrga.cpp -- VID_RGA_V1. Buffer DMA dari CMA Rockchip (cara yang sama dengan wikiprep).
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <linux/dma-buf.h>
#include "im2d.hpp"
#include "rga.h"
#include "vrga.h"

struct DmaBuf { int fd; uint8_t* p; size_t len; };
static DmaBuf sb = { -1, NULL, 0 }, db = { -1, NULL, 0 };
static int out_fmt = RK_FORMAT_RGB_565;   // dipilih oleh uji: sebagian driver menukar merah/biru
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

static void dma_free(DmaBuf* b) { if (b->p) munmap(b->p, b->len); if (b->fd >= 0) close(b->fd); b->p = NULL; b->fd = -1; b->len = 0; }
static int dma_need(DmaBuf* b, size_t len) {
  if (b->len == len) return 1;
  dma_free(b);
  struct { uint64_t len; uint32_t fd; uint32_t fd_flags; uint64_t heap_flags; } a;
  int heap = open("/dev/rk_dma_heap/rk-dma-heap-cma", O_RDWR | O_CLOEXEC);
  if (heap < 0) return 0;
  memset(&a, 0, sizeof a); a.len = len; a.fd_flags = O_RDWR | O_CLOEXEC;
  int r = ioctl(heap, _IOWR('R', 0x0, a), &a);
  close(heap);
  if (r < 0) return 0;
  void* p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, a.fd, 0);
  if (p == MAP_FAILED) { close(a.fd); return 0; }
  b->fd = a.fd; b->p = (uint8_t*)p; b->len = len;
  return 1;
}
static void dma_sync(const DmaBuf* b, uint64_t flags) { struct dma_buf_sync s; s.flags = flags; ioctl(b->fd, DMA_BUF_IOCTL_SYNC, &s); }

static int run(const uint8_t* yuv, int sw, int sh, int rot, uint16_t* dst, int dw, int dh) {
  const int ss = (sw + 15) & ~15, ds = (dw + 15) & ~15;
  if (!dma_need(&sb, (size_t)ss * sh * 3 / 2) || !dma_need(&db, (size_t)ds * dh * 2)) return 0;
  dma_sync(&sb, DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
  for (int y = 0; y < sh; y++) memcpy(sb.p + (size_t)y * ss, yuv + (size_t)y * sw, (size_t)sw);
  const uint8_t* c = yuv + (size_t)sw * sh;
  uint8_t* d = sb.p + (size_t)ss * sh;
  for (int y = 0; y < sh; y++) memcpy(d + (size_t)y * (ss / 2), c + (size_t)y * (sw / 2), (size_t)(sw / 2));   // U (sh/2 baris) lalu V
  dma_sync(&sb, DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
  dma_sync(&db, DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
  memset(db.p, 0, db.len);   // pinggiran hitam
  dma_sync(&db, DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
  rga_buffer_t s = wrapbuffer_fd_t(sb.fd, sw, sh, ss, sh, RK_FORMAT_YCbCr_420_P);
  rga_buffer_t t = wrapbuffer_fd_t(db.fd, dw, dh, ds, dh, out_fmt);
  rga_buffer_t pat; memset(&pat, 0, sizeof pat);
  const vrect_t r = vrga_fit(sw, sh, rot, dw, dh);
  im_rect sr = { 0, 0, sw, sh }, dr = { r.x, r.y, r.w, r.h }, pr; memset(&pr, 0, sizeof pr);
  const int turn = rot == 90 ? IM_HAL_TRANSFORM_ROT_90 : rot == 180 ? IM_HAL_TRANSFORM_ROT_180 : rot == 270 ? IM_HAL_TRANSFORM_ROT_270 : 0;
  if (improcess(s, t, pat, sr, dr, pr, IM_SYNC | turn) != IM_STATUS_SUCCESS) return 0;
  dma_sync(&db, DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
  for (int y = 0; y < dh; y++) memcpy(dst + (size_t)y * dw, db.p + (size_t)y * ds * 2, (size_t)dw * 2);
  dma_sync(&db, DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
  return 1;
}

int vrga_frame(const uint8_t* yuv, int sw, int sh, int rot, uint16_t* dst, int dw, int dh) {
  pthread_mutex_lock(&mu);
  const int ok = run(yuv, sw, sh, rot, dst, dw, dh);
  pthread_mutex_unlock(&mu);
  return ok;
}

// Separuh kiri sumber oranye, separuh kanan hitam: periksa warna dan arah putar di keempat sudut putar.
static int try_fmt(int fmt, int sw, int sh, int dw, int dh) {
  uint8_t* yuv = new uint8_t[(size_t)sw * sh * 3 / 2];
  uint16_t* out = new uint16_t[(size_t)dw * dh];
  uint8_t *u = yuv + (size_t)sw * sh, *v = u + (size_t)(sw / 2) * (sh / 2);
  for (int y = 0; y < sh; y++) for (int x = 0; x < sw; x++) yuv[y * sw + x] = x < sw / 2 ? 144 : 16;
  for (int y = 0; y < sh / 2; y++) for (int x = 0; x < sw / 2; x++) {
    u[y * (sw / 2) + x] = x < sw / 4 ? 54 : 128;
    v[y * (sw / 2) + x] = x < sw / 4 ? 190 : 128;
  }
  out_fmt = fmt;
  int ok = 1;
  for (int rot = 0; ok && rot < 360; rot += 90) {
    if (!run(yuv, sw, sh, rot, out, dw, dh)) { ok = 0; break; }
    const vrect_t r = vrga_fit(sw, sh, rot, dw, dh);
    int ax = r.x + r.w / 2, ay = r.y + r.h / 2, bx = ax, by = ay;   // a = harus oranye, b = harus hitam
    if (rot == 0)        { ax = r.x + r.w / 4;     bx = r.x + r.w * 3 / 4; }
    else if (rot == 90)  { ay = r.y + r.h / 4;     by = r.y + r.h * 3 / 4; }
    else if (rot == 180) { ax = r.x + r.w * 3 / 4; bx = r.x + r.w / 4; }
    else                 { ay = r.y + r.h * 3 / 4; by = r.y + r.h / 4; }
    const uint16_t a = out[ay * dw + ax], b = out[by * dw + bx];
    ok = (a >> 11) >= 27 && ((a >> 5) & 63) >= 26 && ((a >> 5) & 63) <= 38 && (a & 31) <= 5
         && (b >> 11) <= 3 && ((b >> 5) & 63) <= 6 && (b & 31) <= 3;
  }
  delete[] yuv; delete[] out;
  return ok;
}

int vrga_init(int sw, int sh, int dw, int dh) {
  pid_t pid = fork();   // uji di proses anak: librga bisa crash
  if (pid == 0) _exit(try_fmt(RK_FORMAT_RGB_565, sw, sh, dw, dh) ? 10 : try_fmt(RK_FORMAT_BGR_565, sw, sh, dw, dh) ? 11 : 1);
  int st = 0;
  if (pid < 0 || waitpid(pid, &st, 0) != pid || !WIFEXITED(st)) return 0;
  if (WEXITSTATUS(st) == 10) { out_fmt = RK_FORMAT_RGB_565; return 1; }
  if (WEXITSTATUS(st) == 11) { out_fmt = RK_FORMAT_BGR_565; return 1; }
  return 0;
}

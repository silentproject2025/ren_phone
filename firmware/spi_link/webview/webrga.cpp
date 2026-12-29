// webrga.cpp -- perkecil gambar RGBA dengan RGA Luckfox (librga + dma-heap CMA, pola sama dgn vid/vrga.cpp). WEB_IMG_V1
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/dma-heap.h>
#include "im2d.hpp"
#include "rga.h"
static int dmabuf(size_t len, void** p) {
  int heap = open("/dev/rk_dma_heap/rk-dma-heap-cma", O_RDWR | O_CLOEXEC); if (heap < 0) return -1;
  struct dma_heap_allocation_data a; memset(&a, 0, sizeof a); a.len = len; a.fd_flags = O_RDWR | O_CLOEXEC;
  int r = ioctl(heap, DMA_HEAP_IOCTL_ALLOC, &a); close(heap); if (r < 0) return -1;
  *p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, a.fd, 0);
  if (*p == MAP_FAILED) { close(a.fd); return -1; }
  return a.fd;
}
// sumber sudah dipotong ke kelipatan 4; 0 = gagal (pemanggil memakai CPU)
extern "C" int webrga_resize(const unsigned char* src, int sw, int sh, int ss, unsigned char* dst, int dw, int dh) {
  const int aw = sw & ~3, ds = (dw + 3) & ~3; void *s = NULL, *d = NULL;
  if (aw < 4 || aw > dw * 16 || sh > dh * 16) return 0;
  const int sfd = dmabuf((size_t)aw * sh * 4, &s), dfd = dmabuf((size_t)ds * dh * 4, &d);
  int ok = 0;
  if (sfd >= 0 && dfd >= 0) {
    for (int y = 0; y < sh; y++) memcpy((char*)s + (size_t)y * aw * 4, src + (size_t)y * ss * 4, (size_t)aw * 4);
    rga_buffer_t a = wrapbuffer_fd_t(sfd, aw, sh, aw, sh, RK_FORMAT_RGBA_8888);
    rga_buffer_t b = wrapbuffer_fd_t(dfd, dw, dh, ds, dh, RK_FORMAT_RGBA_8888);
    ok = imresize(a, b) == IM_STATUS_SUCCESS;
    if (ok) for (int y = 0; y < dh; y++) memcpy(dst + (size_t)y * dw * 4, (char*)d + (size_t)y * ds * 4, (size_t)dw * 4);
  }
  if (sfd >= 0) { munmap(s, (size_t)aw * sh * 4); close(sfd); }
  if (dfd >= 0) { munmap(d, (size_t)ds * dh * 4); close(dfd); }
  return ok;
}

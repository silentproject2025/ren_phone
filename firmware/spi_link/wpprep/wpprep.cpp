// =====================================================================
// wpprep.cpp -- menyiapkan cache wallpaper untuk Accretion v3 (jalan di Luckfox)   // WPPREP_V1
// =====================================================================
// Pakai:  wpprep -r /userdata/accretion [-w 480 -h 320] [-c] [-T] [-v]
//   -r  folder data (sama dgn splfsd)        -w -h  ukuran layar HP (urutan bebas; dua orientasi dibuat)
//   -c  jangan pakai RGA (CPU saja)          -T     hanya uji RGA lalu keluar (0 = RGA beres, 1 = tidak)
//
// Apa yang dikerjakan: untuk tiap orientasi (landscape/portrait) program memilih file wallpaper dgn urutan yg
// SAMA seperti HP (wallpaperResolve): app Theme > wallpaper2/1.jpg > wallpaper.jpg, men-decode JPEG, memotong gaya
// "cover" (tengah) tepat sebesar layar, lalu menulis /.wpc/<nama>_<W>x<H>.wp berisi gambar RGB565 siap pakai
// (urutan big-endian sprite) + salinan buram widget Home. HP tinggal membaca berkas itu: tanpa decode JPEG, tanpa
// bake blur. Format & penamaan ada di wpblur_core.h (WPPIPE_V1), dipakai bersama oleh HP dan program ini.
//
// RGA dipakai utk crop+skala (RGB888 -> RGB565). Sebelum dipakai, RGA diuji dgn gambar sintetis berpita warna dan
// hasilnya dibandingkan dgn skala CPU; kalau menyimpang (kanal tertukar, urutan byte salah, perintah gagal) seluruh
// pekerjaan dialihkan ke CPU, jadi hasil tidak pernah rusak hanya karena RGA belum teruji di board.
// Decode JPEG tetap di CPU (RV1103 tidak punya decoder JPEG).
//
// Berkas ditulis ke .tmp lalu di-rename. Sumber yang tak bisa diproses (terlalu besar / rusak / RAM kurang)
// ditandai <nama>.bad berisi ukuran sumber, supaya tidak dicoba lagi sampai file sumbernya berubah.
// =====================================================================
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#include "stb_image.h"
#include "wpblur_core.h"
#include "wppal_core.h"   // WPPAL_V1
#include "galcache_core.h"
#include <strings.h>
#include <sys/wait.h>
#include <unistd.h>
#ifndef WPP_NO_RGA
#include "im2d.hpp"
#include "rga.h"
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/dma-buf.h>
#endif

#define WPP_MAX_SRC_BYTES (12u * 1024u * 1024u)
#define WPP_MAX_PIXELS    6000000ull          // RGB888 6 MP = 18 MB; RAM Luckfox Pico Mini B cuma 64 MB
#define WPP_SELFTEST_TOL  10.0                // selisih rata-rata maksimum (skala 0..255) RGA vs CPU

static int g_verbose = 0;
#define LOG(...) do { printf("wpprep: " __VA_ARGS__); printf("\n"); fflush(stdout); } while (0)

static double now_ms() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }

static uint8_t* read_all(const char* path, size_t cap, size_t* n) {
  FILE* f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
  if (sz <= 0 || (size_t)sz > cap) { fclose(f); return NULL; }
  uint8_t* b = (uint8_t*)malloc((size_t)sz);
  if (!b || fread(b, 1, (size_t)sz, f) != (size_t)sz) { free(b); fclose(f); return NULL; }
  fclose(f); *n = (size_t)sz; return b;
}
static long mem_avail_kb() {
  FILE* f = fopen("/proc/meminfo", "r"); if (!f) return -1;
  char l[128]; long v = -1;
  while (fgets(l, sizeof l, f)) if (!strncmp(l, "MemAvailable:", 13)) { v = strtol(l + 13, NULL, 10); break; }
  fclose(f); return v;
}
static bool file_size(const char* path, uint32_t* out) {
  struct stat st; if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return false;
  *out = (uint32_t)st.st_size; return true;
}
static inline uint16_t to565(uint32_t r, uint32_t g, uint32_t b) { return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)); }

// ---- geometri "cover": potong bagian tengah sumber supaya rasionya sama dgn target ----
static void cover_rect(int w, int h, int W, int H, int* cx, int* cy, int* cw, int* ch) {
  if ((int64_t)w * H >= (int64_t)h * W) { *ch = h; *cw = (int)(((int64_t)h * W + H / 2) / H); if (*cw > w) *cw = w; if (*cw < 1) *cw = 1; }
  else                                   { *cw = w; *ch = (int)(((int64_t)w * H + W / 2) / W); if (*ch > h) *ch = h; if (*ch < 1) *ch = 1; }
  *cx = (w - *cw) / 2; *cy = (h - *ch) / 2;
}

// ---- skala CPU (rata-rata kotak; perbesaran = terdekat). rgb: stride dlm piksel. out: W*H RGB565 native ----
static void cpu_scale(const uint8_t* rgb, int stride, int cx, int cy, int cw, int ch, int W, int H, uint16_t* out) {
  for (int dy = 0; dy < H; dy++) {
    int y0 = cy + (int)((int64_t)dy * ch / H), y1 = cy + (int)((int64_t)(dy + 1) * ch / H); if (y1 <= y0) y1 = y0 + 1;
    for (int dx = 0; dx < W; dx++) {
      int x0 = cx + (int)((int64_t)dx * cw / W), x1 = cx + (int)((int64_t)(dx + 1) * cw / W); if (x1 <= x0) x1 = x0 + 1;
      uint32_t r = 0, g = 0, b = 0, n = 0;
      for (int y = y0; y < y1; y++) {
        const uint8_t* p = rgb + ((size_t)y * (size_t)stride + (size_t)x0) * 3;
        for (int x = x0; x < x1; x++, p += 3) { r += p[0]; g += p[1]; b += p[2]; n++; }
      }
      out[(size_t)dy * W + dx] = to565(r / n, g / n, b / n);
    }
  }
}

#ifndef WPP_NO_RGA
// RGA_DMA_V1: RGA diberi buffer DMA (fisik bersambung) seperti rga_test, bukan alamat memori biasa.
struct DmaBuf { int fd; uint8_t* p; size_t len; };
static bool dma_alloc(DmaBuf* b, size_t len) {
  b->fd = -1; b->p = NULL; b->len = len;
#ifdef WPPMOCK
  int fd = memfd_create("wppmock", 0);            // tes di PC
  if (fd < 0 || ftruncate(fd, (off_t)len) != 0) { if (fd >= 0) close(fd); return false; }
#else
  struct { uint64_t len; uint32_t fd; uint32_t fd_flags; uint64_t heap_flags; } a;
  int heap = open("/dev/rk_dma_heap/rk-dma-heap-cma", O_RDWR | O_CLOEXEC);
  if (heap < 0) return false;
  memset(&a, 0, sizeof a); a.len = len; a.fd_flags = O_RDWR | O_CLOEXEC;
  int r = ioctl(heap, _IOWR('R', 0x0, a), &a);
  close(heap);
  if (r < 0) return false;
  int fd = (int)a.fd;
#endif
  void* p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (p == MAP_FAILED) { close(fd); return false; }
  b->fd = fd; b->p = (uint8_t*)p; return true;
}
static void dma_free(DmaBuf* b) { if (b->p) munmap(b->p, b->len); if (b->fd >= 0) close(b->fd); b->p = NULL; b->fd = -1; }
static void dma_sync(const DmaBuf* b, uint64_t flags) { struct dma_buf_sync s; s.flags = flags; ioctl(b->fd, DMA_BUF_IOCTL_SYNC, &s); }

static int g_rga_fmt = RK_FORMAT_RGB_888;   // RGA_BGR_V1: di sebagian driver merah/biru terbalik; uji RGA memilih format yg benar
// Hanya bagian yg dipotong (cx,cy,cw,ch) yg disalin ke buffer DMA. Gagal di mana pun -> false, pemanggil memakai CPU.
static bool rga_scale(const uint8_t* rgb, int stride, int cx, int cy, int cw, int ch, int W, int H, uint16_t* out) {
  const int sa = (cw + 15) & ~15, da = (W + 15) & ~15;            // stride rata 16 piksel
  DmaBuf sb, db;
  if (!dma_alloc(&sb, (size_t)sa * ch * 3)) return false;
  if (!dma_alloc(&db, (size_t)da * H * 2)) { dma_free(&sb); return false; }
  dma_sync(&sb, DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
  for (int y = 0; y < ch; y++) memcpy(sb.p + (size_t)y * sa * 3, rgb + ((size_t)(cy + y) * stride + cx) * 3, (size_t)cw * 3);
  dma_sync(&sb, DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
  rga_buffer_t s = wrapbuffer_fd_t(sb.fd, cw, ch, sa, ch, g_rga_fmt);
  rga_buffer_t d = wrapbuffer_fd_t(db.fd, W, H, da, H, RK_FORMAT_RGB_565);
  rga_buffer_t pat; memset(&pat, 0, sizeof pat);
  im_rect sr = { 0, 0, cw, ch }, dr = { 0, 0, W, H }, pr; memset(&pr, 0, sizeof pr);
  const bool ok = improcess(s, d, pat, sr, dr, pr, IM_SYNC) == IM_STATUS_SUCCESS;
  if (ok) {
    dma_sync(&db, DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
    for (int y = 0; y < H; y++) memcpy(out + (size_t)y * W, db.p + (size_t)y * da * 2, (size_t)W * 2);
    dma_sync(&db, DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
  }
  dma_free(&sb); dma_free(&db);
  return ok;
}
#endif

static double diff565(const uint16_t* a, const uint16_t* b, size_t n) {
  double sum = 0;
  for (size_t i = 0; i < n; i++) {
    int ar = (a[i] >> 11) & 31, ag = (a[i] >> 5) & 63, ab = a[i] & 31, br = (b[i] >> 11) & 31, bg = (b[i] >> 5) & 63, bb = b[i] & 31;
    sum += abs(((ar << 3) | (ar >> 2)) - ((br << 3) | (br >> 2))) + abs(((ag << 2) | (ag >> 4)) - ((bg << 2) | (bg >> 4))) +
           abs(((ab << 3) | (ab >> 2)) - ((bb << 3) | (bb >> 2)));
  }
  return n ? sum / (3.0 * (double)n) : 0;
}

// Uji RGA: gambar 128x96 berpita merah/hijau/biru (dgn gradasi vertikal) diperkecil 2x, lalu dibandingkan dgn CPU.
static bool rga_selftest_run() {
#ifdef WPP_NO_RGA
  LOG("RGA tidak ikut dikompilasi (WPP_NO_RGA) -> CPU");
  return false;
#else
  const int sw = 128, sh = 96, W = 64, H = 48;
  uint8_t* src = (uint8_t*)malloc((size_t)sw * sh * 3);
  uint16_t* a = (uint16_t*)calloc((size_t)W * H, 2);
  uint16_t* b = (uint16_t*)calloc((size_t)W * H, 2);
  if (!src || !a || !b) { free(src); free(a); free(b); return false; }
  for (int y = 0; y < sh; y++) for (int x = 0; x < sw; x++) {
    uint8_t* p = src + ((size_t)y * sw + x) * 3; int band = x * 3 / sw, v = y * 40 / sh;
    p[0] = band == 0 ? 210 + v / 2 : 20 + v; p[1] = band == 1 ? 190 + v : 30 + v; p[2] = band == 2 ? 215 + v / 2 : 25 + v;
  }
  cpu_scale(src, sw, 0, 0, sw, sh, W, H, a);
  double t0 = now_ms();
  bool ok = rga_scale(src, sw, 0, 0, sw, sh, W, H, b);
  double ms = now_ms() - t0, d = ok ? diff565(a, b, (size_t)W * H) : -1;
  if (ok && d > WPP_SELFTEST_TOL) {                    // RGA_BGR_V1: coba urutan merah/biru dibalik
    g_rga_fmt = RK_FORMAT_BGR_888;
    t0 = now_ms();
    if (rga_scale(src, sw, 0, 0, sw, sh, W, H, b)) {
      const double d2 = diff565(a, b, (size_t)W * H);
      if (d2 <= WPP_SELFTEST_TOL) { d = d2; ms = now_ms() - t0; LOG("uji RGA: merah/biru terbalik -> pakai BGR"); }
    }
    if (d > WPP_SELFTEST_TOL) g_rga_fmt = RK_FORMAT_RGB_888;
  }
  free(src); free(a); free(b);
  if (!ok) { LOG("uji RGA: perintah gagal -> CPU"); return false; }
  LOG("uji RGA: selisih rata-rata %.2f/255 (batas %.0f), %.2f ms -> %s", d, WPP_SELFTEST_TOL, ms, d <= WPP_SELFTEST_TOL ? "RGA dipakai" : "MENYIMPANG, pakai CPU");
  return d <= WPP_SELFTEST_TOL;
#endif
}

// RGA_GUARD_V1: di sebagian board librga bisa segfault, jadi uji RGA dijalankan di proses anak. Anak crash -> pakai CPU.
static bool rga_selftest() {
#ifdef WPP_NO_RGA
  return rga_selftest_run();
#else
  fflush(stdout);
  pid_t pid = fork();
  if (pid < 0) { LOG("uji RGA: fork gagal -> CPU"); return false; }
  if (pid == 0) { bool ok = rga_selftest_run(); fflush(stdout); _exit(!ok ? 1 : g_rga_fmt == RK_FORMAT_BGR_888 ? 2 : 0); }
  int st = 0;
  while (waitpid(pid, &st, 0) < 0) if (errno != EINTR) return false;
  if (WIFSIGNALED(st)) { LOG("uji RGA: crash (sinyal %d) -> CPU", WTERMSIG(st)); return false; }
  if (!WIFEXITED(st)) return false;
  if (WEXITSTATUS(st) == 2) { g_rga_fmt = RK_FORMAT_BGR_888; return true; }
  return WEXITSTATUS(st) == 0;
#endif
}

// ---- satu sumber JPEG yang sudah di-decode (dipakai bersama oleh dua orientasi) ----
struct Decoded { char path[256]; uint8_t* rgb; int w, h, stride; bool failed; };
static void dec_free(Decoded* d) { free(d->rgb); d->rgb = NULL; d->path[0] = 0; d->failed = false; }

#ifdef WPP_LIBJPEG
#define WPP_BAD_TAG " J1"
#else
#define WPP_BAD_TAG ""
#endif
static void write_bad(const char* root, const char* name, uint32_t srcSize) {
  char p[1100]; snprintf(p, sizeof p, "%s%s.bad", root, name);
  FILE* f = fopen(p, "wb"); if (f) { fprintf(f, "%u%s\n", srcSize, WPP_BAD_TAG); fclose(f); }
}
static bool is_bad(const char* root, const char* name, uint32_t srcSize) {
  char p[1100], l[32]; snprintf(p, sizeof p, "%s%s.bad", root, name);
  FILE* f = fopen(p, "rb"); if (!f) return false;
  bool same = fgets(l, sizeof l, f) && (uint32_t)strtoul(l, NULL, 10) == srcSize && strstr(l, WPP_BAD_TAG);
  fclose(f); return same;
}
static bool cache_valid(const char* root, const char* name, int W, int H, uint32_t srcSize) {
  char p[1100]; snprintf(p, sizeof p, "%s%s", root, name);
  struct stat st; uint8_t h[WPC_HDR];
  if (stat(p, &st) != 0) return false;
  FILE* f = fopen(p, "rb"); if (!f) return false;
  bool ok = fread(h, 1, sizeof h, f) == sizeof h && wpcCheckHdr(h, W, H, srcSize, (size_t)st.st_size) == 0 && wpcBlurMatches(h) && wpcRevOk(h);   // BLUR_DITHER_V1: revisi lama = usang
  fclose(f); return ok;
}

#ifdef WPP_LIBJPEG   // WPP_BIGJPEG_V1
#include <setjmp.h>
#include <jpeglib.h>
struct JErr { struct jpeg_error_mgr m; jmp_buf j; };
static void jerr_exit(j_common_ptr c) { longjmp(((JErr*)c->err)->j, 1); }
// JPEG di atas WPP_MAX_PIXELS: diperkecil 1/2, 1/4 atau 1/8 saat decode. 0 = ok, 1 = tak bisa diproses, 2 = RAM kurang
static int big_jpeg(Decoded* d, const uint8_t* jpg, size_t n, bool useRga, const char* src) {
  struct jpeg_decompress_struct c; JErr e;
  uint8_t* volatile rgb = NULL;
  c.err = jpeg_std_error(&e.m); e.m.error_exit = jerr_exit;
  if (setjmp(e.j)) { jpeg_destroy_decompress(&c); free(rgb); LOG("%s: decode JPEG besar gagal", src); return 1; }
  jpeg_create_decompress(&c);
  jpeg_mem_src(&c, (unsigned char*)jpg, n);
  jpeg_read_header(&c, TRUE);
  unsigned den = 1;
  while (den < 8 && (uint64_t)((c.image_width + den - 1) / den) * ((c.image_height + den - 1) / den) > WPP_MAX_PIXELS) den *= 2;
  c.scale_num = 1; c.scale_denom = den; c.out_color_space = JCS_RGB;
  jpeg_calc_output_dimensions(&c);
  const int w = (int)c.output_width, h = (int)c.output_height;
  const int stride = (useRga && (w & 15)) ? ((w + 15) & ~15) : w;
  size_t coef = 0;                                  // JPEG progresif menahan semua koefisien di RAM
  if (jpeg_has_multiple_scans(&c))
    for (int i = 0; i < c.num_components; i++) coef += (size_t)c.comp_info[i].width_in_blocks * c.comp_info[i].height_in_blocks * 128u;
  const long need = (long)((n + coef + (size_t)stride * h * 3) / 1024) + 2048, avail = mem_avail_kb();
  if ((uint64_t)w * h > WPP_MAX_PIXELS || (avail > 0 && need > avail * 85 / 100)) {
    LOG("%s: RAM kurang (perlu ~%ld KB, ada %ld KB) -> dilewati", src, need, avail); jpeg_destroy_decompress(&c); return 2;
  }
  rgb = (uint8_t*)calloc((size_t)stride * h, 3);
  if (!rgb) { jpeg_destroy_decompress(&c); return 2; }
  jpeg_start_decompress(&c);
  while (c.output_scanline < c.output_height) {
    JSAMPROW row = rgb + (size_t)c.output_scanline * stride * 3;
    jpeg_read_scanlines(&c, &row, 1);
  }
  jpeg_finish_decompress(&c); jpeg_destroy_decompress(&c);
  d->rgb = rgb; d->w = w; d->h = h; d->stride = stride;
  LOG("%s: decode diperkecil 1/%u -> %dx%d", src, den, w, h);
  return 0;
}
#endif

// true = Decoded siap. false = gagal/dilewati (failed=true bila sumbernya memang tak bisa diproses -> tandai .bad)
static bool ensure_decoded(Decoded* d, const char* root, const char* src, bool useRga) {
  if (!strcmp(d->path, src)) return d->rgb != NULL;
  dec_free(d); snprintf(d->path, sizeof d->path, "%s", src);
  char full[1100]; snprintf(full, sizeof full, "%s%s", root, src);
  size_t n = 0; uint8_t* jpg = read_all(full, WPP_MAX_SRC_BYTES, &n);
  if (!jpg) { LOG("%s: tak bisa dibaca / > %u byte", src, WPP_MAX_SRC_BYTES); d->failed = true; return false; }
  int w = 0, h = 0, c = 0;
#ifdef WPP_LIBJPEG   // WPP_BIGJPEG_V1
  if (n > 2 && jpg[0] == 0xFF && jpg[1] == 0xD8 && stbi_info_from_memory(jpg, (int)n, &w, &h, &c) && (uint64_t)w * h > WPP_MAX_PIXELS) {
    const int r = big_jpeg(d, jpg, n, useRga, src);
    free(jpg); if (r == 1) d->failed = true; return r == 0;
  }
#endif
  if (!stbi_info_from_memory(jpg, (int)n, &w, &h, &c) || w <= 0 || h <= 0 || (uint64_t)w * h > WPP_MAX_PIXELS) {
    LOG("%s: bukan JPEG yang didukung atau > %llu piksel", src, WPP_MAX_PIXELS); free(jpg); d->failed = true; return false;
  }
  const int stride = (useRga && (w & 15)) ? ((w + 15) & ~15) : w;     // RGA butuh stride rata; salinan berlapis hanya bila perlu
  const long need = (long)((n + (size_t)w * h * 3 + (stride != w ? (size_t)stride * h * 3 : 0)) / 1024) + 2048, avail = mem_avail_kb();
  if (avail > 0 && need > avail * 85 / 100) { LOG("%s: RAM kurang (perlu ~%ld KB, ada %ld KB) -> dilewati", src, need, avail); free(jpg); return false; }
  double t0 = now_ms();
  uint8_t* rgb = stbi_load_from_memory(jpg, (int)n, &w, &h, &c, 3);
  free(jpg);
  if (!rgb) { LOG("%s: decode gagal (%s)", src, stbi_failure_reason()); d->failed = true; return false; }
  if (stride != w) {
    uint8_t* pad = (uint8_t*)malloc((size_t)stride * h * 3);
    if (!pad) { stbi_image_free(rgb); LOG("%s: RAM kurang utk salinan stride", src); return false; }
    for (int y = 0; y < h; y++) memcpy(pad + (size_t)y * stride * 3, rgb + (size_t)y * w * 3, (size_t)w * 3);
    stbi_image_free(rgb); rgb = pad;
  }
  d->rgb = rgb; d->w = w; d->h = h; d->stride = stride;
  LOG("%s: decode %dx%d %.0f ms", src, w, h, now_ms() - t0);
  return true;
}

// BLUR_DITHER_V1: salinan buram dihitung dari RGB888 ASLI (bukan dari gambar RGB565 yang sudah berpita), dgn presisi 8 bit + 4 bit pecahan,
// lalu diturunkan ke RGB565 dgn dither terurut (Bayer 4x4). Kaca adalah area gradasi halus; RGB565 polos (5/6 bit) membuatnya berpita
// (kontur) -- dgn dither pita itu menjadi butiran halus yg tak terlihat di layar kecil. Format berkas TIDAK berubah (HP membaca seperti biasa).
// -N mematikan (jalur lama: wpbDownscaleBE + wpbBlur di RGB565).
static bool g_dither = true;
static void box_line(const uint16_t* s, uint16_t* d, int n, size_t st, int rad) {
  const uint32_t w = (uint32_t)(2 * rad + 1);
  uint32_t sum = 0;
  for (int i = -rad; i <= rad; i++) { int k = i < 0 ? 0 : (i >= n ? n - 1 : i); sum += s[(size_t)k * st]; }
  for (int x = 0; x < n; x++) {
    d[(size_t)x * st] = (uint16_t)((sum + w / 2) / w);
    int a = x + 1 + rad; if (a >= n) a = n - 1;
    int r = x - rad;     if (r < 0) r = 0;
    sum += s[(size_t)a * st]; sum -= s[(size_t)r * st];
  }
}
static bool blur_bake_dither(const uint8_t* rgb, int stride, int cx, int cy, int cw, int ch, int W, int H, uint16_t* out, int rad = WPB_RADIUS) {   // WPPAL_V1: rad bisa diganti utk salinan kuat
  const int bw = wpbDimW(W), bh = wpbDimH(H);
  const size_t n = (size_t)bw * (size_t)bh * 3;
  uint16_t* c = (uint16_t*)malloc(n * 2); uint16_t* t = (uint16_t*)malloc(n * 2);
  if (!c || !t) { free(c); free(t); return false; }
  for (int by = 0; by < bh; by++) {                        // 1) rata-rata kotak dari sumber: tiap piksel buram = WPB_DIV x WPB_DIV piksel layar
    int sy0 = by * WPB_DIV, sy1 = sy0 + WPB_DIV; if (sy1 > H) sy1 = H;
    int y0 = cy + (int)((int64_t)sy0 * ch / H), y1 = cy + (int)((int64_t)sy1 * ch / H); if (y1 <= y0) y1 = y0 + 1;
    for (int bx = 0; bx < bw; bx++) {
      int sx0 = bx * WPB_DIV, sx1 = sx0 + WPB_DIV; if (sx1 > W) sx1 = W;
      int x0 = cx + (int)((int64_t)sx0 * cw / W), x1 = cx + (int)((int64_t)sx1 * cw / W); if (x1 <= x0) x1 = x0 + 1;
      uint64_t r = 0, g = 0, b = 0, cnt = 0;
      for (int y = y0; y < y1; y++) {
        const uint8_t* p = rgb + ((size_t)y * (size_t)stride + (size_t)x0) * 3;
        for (int x = x0; x < x1; x++, p += 3) { r += p[0]; g += p[1]; b += p[2]; cnt++; }
      }
      if (!cnt) cnt = 1;
      uint16_t* o = c + ((size_t)by * bw + bx) * 3;
      o[0] = (uint16_t)((r * 16 + cnt / 2) / cnt); o[1] = (uint16_t)((g * 16 + cnt / 2) / cnt); o[2] = (uint16_t)((b * 16 + cnt / 2) / cnt);   // skala x16
    }
  }
  for (int p = 0; p < WPB_PASSES; p++) {                   // 2) box blur terpisah (H lalu V), tepi = ulangi piksel tepi, presisi x16
    for (int y = 0; y < bh; y++) for (int k = 0; k < 3; k++) box_line(c + (size_t)y * bw * 3 + k, t + (size_t)y * bw * 3 + k, bw, 3, rad);
    for (int x = 0; x < bw; x++) for (int k = 0; k < 3; k++) box_line(t + (size_t)x * 3 + k, c + (size_t)x * 3 + k, bh, (size_t)bw * 3, rad);
  }
  static const uint8_t B4[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
  for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) {   // 3) turunkan ke RGB565 dgn dither (nilai harapan = nilai asli)
    const float thr = ((float)B4[(y & 3) * 4 + (x & 3)] + 0.5f) / 16.0f;
    const uint16_t* v = c + ((size_t)y * bw + x) * 3;
    int r5 = (int)((float)v[0] * (31.0f / 4080.0f) + thr), g6 = (int)((float)v[1] * (63.0f / 4080.0f) + thr), b5 = (int)((float)v[2] * (31.0f / 4080.0f) + thr);
    if (r5 > 31) r5 = 31; if (g6 > 63) g6 = 63; if (b5 > 31) b5 = 31;
    out[(size_t)y * bw + x] = (uint16_t)((r5 << 11) | (g6 << 5) | b5);
  }
  free(c); free(t);
  return true;
}

static bool write_cache(const char* root, const char* name, const uint16_t* nat, int W, int H, uint32_t srcSize,
                        const uint8_t* rgb, int stride, int cx, int cy, int cw, int ch) {
  const size_t pix = (size_t)W * H, imgB = wpcImgBytes(W, H), blurB = wpcBlurBytes(W, H);
  const int bw = wpbDimW(W), bh = wpbDimH(H);
  if (bw > WPB_MAX_W) { LOG("lebar salinan buram %d > %d", bw, WPB_MAX_W); return false; }
  uint16_t* be = (uint16_t*)malloc(imgB); uint16_t* a = (uint16_t*)malloc(blurB); uint16_t* b = (uint16_t*)malloc(blurB);
  int32_t* sums = (int32_t*)malloc((size_t)bw * 3 * sizeof(int32_t));
  bool ok = false;
  if (be && a && b && sums) {
    for (size_t i = 0; i < pix; i++) be[i] = wpbSwap(nat[i]);
    if (!(g_dither && rgb && blur_bake_dither(rgb, stride, cx, cy, cw, ch, W, H, a))) {   // BLUR_DITHER_V1 (gagal/dimatikan -> jalur lama)
      wpbDownscaleBE(be, W, H, a);
      wpbBlur(a, b, bw, bh, WPB_RADIUS, WPB_PASSES, sums);
    }
    uint8_t hdr[WPC_HDR]; wpcPutHdr(hdr, W, H, srcSize);
    char p[1100], t[1110]; snprintf(p, sizeof p, "%s%s", root, name); snprintf(t, sizeof t, "%s.tmp", p);
    FILE* f = fopen(t, "wb");
    if (f) {
      ok = fwrite(hdr, 1, sizeof hdr, f) == sizeof hdr && fwrite(be, 1, imgB, f) == imgB && fwrite(a, 1, blurB, f) == blurB;
      ok = (fflush(f) == 0) && ok;
      if (ok) fsync(fileno(f));
      ok = (fclose(f) == 0) && ok;
      ok = ok && rename(t, p) == 0;
      if (!ok) unlink(t);
    }
  }
  free(be); free(a); free(b); free(sums);
  return ok;
}

// WPPAL_V1: berkas pendamping <cache>.wpx = palet 5 warna + salinan buram KUAT utk Control Center. Format: wppal_core.h.
static bool wpx_valid(const char* root, const char* name, int W, int H, uint32_t srcSize) {
  char xn[320]; if (wpxName(name, xn, sizeof xn) != 0) return false;
  char p[1100]; snprintf(p, sizeof p, "%s%s", root, xn);
  struct stat st; uint8_t h[WPX_HDR];
  if (stat(p, &st) != 0) return false;
  FILE* f = fopen(p, "rb"); if (!f) return false;
  bool ok = fread(h, 1, sizeof h, f) == sizeof h && wpxCheckHdr(h, W, H, srcSize, (size_t)st.st_size) == 0 && h[19] == 1;
  fclose(f); return ok;
}
static bool write_wpx(const char* root, const char* name, const uint16_t* nat, int W, int H, uint32_t srcSize,
                      const uint8_t* rgb, int stride, int cx, int cy, int cw, int ch) {
  const size_t blurB = wpxBlurBytes(W, H); const int bw = wpbDimW(W), bh = wpbDimH(H);
  if (bw > WPB_MAX_W) return false;
  char xn[320]; if (wpxName(name, xn, sizeof xn) != 0) return false;
  WpPal pal; wppalCompute(nat, W, H, &pal);
  uint16_t* a = (uint16_t*)malloc(blurB); uint16_t* b = (uint16_t*)malloc(blurB); uint16_t* be = NULL;
  int32_t* sums = (int32_t*)malloc((size_t)bw * 3 * sizeof(int32_t));
  bool ok = false;
  if (a && b && sums) {
    if (!(g_dither && rgb && blur_bake_dither(rgb, stride, cx, cy, cw, ch, W, H, a, WPX_CC_RADIUS))) {   // cadangan: dari RGB565 (tanpa dither)
      be = (uint16_t*)malloc((size_t)W * H * 2);
      if (be) { for (size_t i = 0; i < (size_t)W * H; i++) be[i] = wpbSwap(nat[i]); wpbDownscaleBE(be, W, H, a); wpbBlur(a, b, bw, bh, WPX_CC_RADIUS, WPB_PASSES, sums); }
      else { free(a); free(b); free(sums); return false; }
    }
    uint8_t hdr[WPX_HDR]; wpxPutHdr(hdr, W, H, srcSize, &pal, 1);
    char p[1100], t[1110]; snprintf(p, sizeof p, "%s%s", root, xn); snprintf(t, sizeof t, "%s.tmp", p);
    FILE* f = fopen(t, "wb");
    if (f) {
      ok = fwrite(hdr, 1, sizeof hdr, f) == sizeof hdr && fwrite(a, 1, blurB, f) == blurB;
      ok = (fflush(f) == 0) && ok;
      if (ok) fsync(fileno(f));
      ok = (fclose(f) == 0) && ok;
      ok = ok && rename(t, p) == 0;
      if (!ok) unlink(t);
    }
    if (ok) LOG("palet %d warna, luma %d, %s", pal.n, pal.luma, pal.light ? "terang" : "gelap");
  }
  free(a); free(b); free(be); free(sums);
  return ok;
}

struct Job { char src[256]; int W, H; };

static bool exists_file(const char* root, const char* rel) { char p[1100]; uint32_t s; snprintf(p, sizeof p, "%s%s", root, rel); return file_size(p, &s); }

// Sama dgn wallpaperResolve() di phone.ino: Theme > wallpaper2/1.jpg > wallpaper.jpg
static bool resolve(const char* root, bool landscape, char* out, size_t cap) {
  const char* cand[3] = { landscape ? "/apps/theme/data/wallpaper2.jpg" : "/apps/theme/data/wallpaper1.jpg",
                          landscape ? "/wallpaper2.jpg" : "/wallpaper1.jpg", "/wallpaper.jpg" };
  for (int i = 0; i < 3; i++) if (exists_file(root, cand[i])) { snprintf(out, cap, "%s", cand[i]); return true; }
  return false;
}

static void clean_stale(const char* root, char names[][300], int nn) {
  char dir[1100]; snprintf(dir, sizeof dir, "%s/.wpc", root);
  DIR* d = opendir(dir); if (!d) return;
  struct dirent* e;
  while ((e = readdir(d)) != NULL) {
    if (e->d_name[0] == '.') continue;
    char rel[300]; snprintf(rel, sizeof rel, "/.wpc/%s", e->d_name);
    bool keep = false; for (int i = 0; i < nn; i++) if (!strcmp(names[i], rel)) { keep = true; break; }
    if (!keep) { char p[1000]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name); if (unlink(p) == 0) LOG("buang usang: %s", e->d_name); }
  }
  closedir(d);
}

#include "galprep.h"
#include "vidprep.h"
#include "galedit_prep.h"

int main(int argc, char** argv) {
  const char* zoom = NULL; const char* edit = NULL; bool gallery = false; const char* gaModel = NULL; const char* gaLabels = NULL;
  const char* root = NULL; int W = 480, H = 320, opt; bool cpuOnly = false, selftest = false;
  while ((opt = getopt(argc, argv, "r:w:h:cTvgz:NE:m:L:")) != -1) {
    switch (opt) {
      case 'm': gaModel = optarg; break; case 'L': gaLabels = optarg; break;   // GALAI_V1: model .rknn dan berkas label
      case 'g': gallery = true; break; case 'z': zoom = optarg; break; case 'E': edit = optarg; break;
      case 'r': root = optarg; break; case 'w': W = atoi(optarg); break; case 'h': H = atoi(optarg); break;
      case 'c': cpuOnly = true; break; case 'T': selftest = true; break; case 'v': g_verbose = 1; break; case 'N': g_dither = false; break;
      default: fprintf(stderr, "pakai: %s -r <folder> [-w 480 -h 320] [-c] [-N] [-T] [-v]\n", argv[0]); return 2;
    }
  }
  setvbuf(stdout, NULL, _IOLBF, 0);
  if (selftest) return rga_selftest() ? 0 : 1;
  if (!root || W < 16 || H < 16 || W > 2000 || H > 2000) { fprintf(stderr, "pakai: %s -r <folder> [-w 480 -h 320]\n", argv[0]); return 2; }
  size_t rl = strlen(root); char rootBuf[600]; snprintf(rootBuf, sizeof rootBuf, "%s", root);
  while (rl > 1 && rootBuf[rl - 1] == '/') rootBuf[--rl] = 0;
  root = rootBuf;

  if (edit) { printf("wpprep: GALEDIT_V2\n"); return ge_run(root, edit); }   // penanda dicari updater.sh

  if (gallery || zoom) {                                  // GALRGA_V1
    printf("wpprep: GALRGA_V1\n");   // penanda ini dicari updater.sh
    char gv[1100]; snprintf(gv, sizeof gv, "%s/.gview", root);
    if (mkdir(gv, 0755) != 0 && errno != EEXIST) { perror(gv); return 1; }
    const bool rga = !cpuOnly && rga_selftest();
    if (zoom) return gp_zoom(root, zoom, W, H, rga);
#ifdef GALAI_HAS_NPU
    printf("wpprep: GALAI_NPU_V1\n");   // penanda dicari updater.sh (hanya ada di build dgn NPU)
#endif
    { char mp[1100], lp[1100];   // GALAI_V1: bawaan: <folder data>/.bin/gal_cls.rknn dan gal_cls_labels.txt
      if (!gaModel)  { snprintf(mp, sizeof mp, "%s/.bin/gal_cls.rknn", root); gaModel = mp; }
      if (!gaLabels) { snprintf(lp, sizeof lp, "%s/.bin/gal_cls_labels.txt", root); gaLabels = lp; }
      ga_setup(root, gaModel, gaLabels);
      printf("wpprep: VIDTH_V1\n"); vt_all(root, rga); vt_lfx_all(root);   // video dulu (sedikit, ada yg menunggu)
      int left = 1000; gp_walk(root, "", 0, &left, W, H, rga);
      bool complete = left > 0;
      if (g_gaOn) { g_gaForce = true; int left2 = 1000; gp_walk(root, "", 0, &left2, W, H, rga); complete = complete && left2 > 0; }   // putaran label
      ga_finish(complete);
    }
    return 0;
  }
  char wdir[1100]; snprintf(wdir, sizeof wdir, "%s/.wpc", root);
  if (mkdir(wdir, 0755) != 0 && errno != EEXIST) { perror(wdir); return 1; }
  const int LW = W > H ? W : H, LH = W > H ? H : W;    // landscape LW x LH, portrait LH x LW
  Job jobs[2]; int nj = 0;
  { char s[256]; if (resolve(root, true, s, sizeof s))  { snprintf(jobs[nj].src, 256, "%s", s); jobs[nj].W = LW; jobs[nj].H = LH; nj++; }
    if (resolve(root, false, s, sizeof s)) { snprintf(jobs[nj].src, 256, "%s", s); jobs[nj].W = LH; jobs[nj].H = LW; nj++; } }

  bool useRga = !cpuOnly && rga_selftest();
  char keep[8][300]; int nk = 0;
  Decoded dec; memset(&dec, 0, sizeof dec);
  for (int i = 0; i < nj; i++) {
    char name[300]; if (wpcName(jobs[i].src, jobs[i].W, jobs[i].H, name, sizeof name) != 0) continue;
    char badn[310]; snprintf(badn, sizeof badn, "%s.bad", name);
    if (nk + 3 <= 8) { snprintf(keep[nk++], 300, "%s", name); snprintf(keep[nk++], 300, "%s", badn); wpxName(name, keep[nk++], 300); }   // WPPAL_V1: .wpx ikut disimpan
    char full[1100]; uint32_t srcSize; snprintf(full, sizeof full, "%s%s", root, jobs[i].src);
    if (!file_size(full, &srcSize)) continue;
    if (cache_valid(root, name, jobs[i].W, jobs[i].H, srcSize) && wpx_valid(root, name, jobs[i].W, jobs[i].H, srcSize)) { LOG("%s -> %dx%d sudah terbaru", jobs[i].src, jobs[i].W, jobs[i].H); continue; }
    if (is_bad(root, name, srcSize)) { LOG("%s: ditandai tak bisa diproses (.bad)", jobs[i].src); continue; }
    if (!ensure_decoded(&dec, root, jobs[i].src, useRga)) { if (dec.failed) write_bad(root, name, srcSize); continue; }

    int cx, cy, cw, ch; cover_rect(dec.w, dec.h, jobs[i].W, jobs[i].H, &cx, &cy, &cw, &ch);
    uint16_t* nat = (uint16_t*)malloc((size_t)jobs[i].W * jobs[i].H * 2);
    if (!nat) { LOG("RAM kurang"); continue; }
    double t0 = now_ms(); const char* how = "CPU"; bool done = false;
#ifndef WPP_NO_RGA
    if (useRga && rga_scale(dec.rgb, dec.stride, cx, cy, cw, ch, jobs[i].W, jobs[i].H, nat)) { done = true; how = "RGA"; }
    else if (useRga) LOG("RGA gagal utk %s -> CPU", jobs[i].src);
#endif
    if (!done) cpu_scale(dec.rgb, dec.stride, cx, cy, cw, ch, jobs[i].W, jobs[i].H, nat);
    double ts = now_ms() - t0; t0 = now_ms();
    bool ok = write_cache(root, name, nat, jobs[i].W, jobs[i].H, srcSize, dec.rgb, dec.stride, cx, cy, cw, ch);
    LOG("%s -> %dx%d: skala %s %.0f ms, tulis %.0f ms %s", jobs[i].src, jobs[i].W, jobs[i].H, how, ts, now_ms() - t0, ok ? "OK" : "GAGAL");
    if (ok) { t0 = now_ms(); bool okx = write_wpx(root, name, nat, jobs[i].W, jobs[i].H, srcSize, dec.rgb, dec.stride, cx, cy, cw, ch); LOG("WPPAL_V1 %s: %.0f ms %s", name, now_ms() - t0, okx ? "OK" : "GAGAL"); }
    free(nat);
  }
  dec_free(&dec);
  clean_stale(root, keep, nk);
  return 0;
}

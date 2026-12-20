#pragma once
// rec.h -- REC_LFX_V1: rekam layar + screenshot untuk program Luckfox yang mengirim frame lewat vtx.h (DOOM, emulator, Minecraft).
// Di-include oleh vtx.h, jadi semua program itu ikut mendapat fiturnya tanpa mengubah kodenya.
//
// Pemicu dari HP: byte [18] paket INPUT (vtx_wpn): bit2 = rekam/berhenti (denyut), bit3 = screenshot (denyut), bit4 = HP sedang menukar R/B.
// HP lama tidak pernah mengisi bit itu, Luckfox lama (vtx_wpn & 3) mengabaikannya.
// Balasan ke HP: flags paket VIDEO bit1 = sedang merekam, bit2 = screenshot baru tersimpan (~1,5 dtk).
//
// Biaya saat main: thread pengirim hanya menyalin frame (64 KB) ke antrean 6 slot; thread penulis memampatkan (PackBits dari selisih frame)
// dan menulis ke kartu. Tidak ada encode video selagi main: MP4 dibuat sesudah program keluar oleh `recmux` (dijalankan updater.sh).
// Frame yang tidak sempat ditulis dibuang (kartu lambat), bukan menahan game.
//
// Berkas (folder data = $REC_ROOT, bawaan folder kerja):
//   .rec/<app>_NNNN.nyxrec  rekaman mentah (dihapus recmux sesudah jadi MP4)    videos/<app>_NNNN.mp4  hasil (tampil di daftar video HP)
//   Screenshots/<app>_NNNN.png  screenshot 320x200 berpalet (tampil di Galeri)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include "vframe.h"
#include "recfmt.h"

#define REC_FPS         30       // laju rekam; sumber lebih cepat dijarangkan, lebih lambat diulang saat jadi video
#define REC_NQ          6        // slot frame menunggu ditulis
#define REC_NA          24       // slot potongan audio
#define REC_ASZ         2040     // sampel maksimum per potongan audio ((SL_PAYLOAD - 2) / 2)
#define REC_MIN_FREE_KB 16384    // berhenti sendiri bila kartu tinggal segini
#define REC_MAX_S       1200     // batas satu rekaman (detik)

typedef struct { uint8_t pix[VF_W * VF_H]; uint16_t pal[256]; uint32_t t_ms; uint8_t swap; } rec_fs_t;
typedef struct { int16_t pcm[REC_ASZ]; uint16_t n; uint8_t fmt; uint32_t t_ms; } rec_as_t;

static rec_fs_t* rec_fq;  static rec_as_t* rec_aq;  static rec_fs_t* rec_shotbuf;
static volatile unsigned rec_fh, rec_ah;             // kepala (produsen = thread pengirim)
static volatile unsigned rec_ft, rec_at;             // ekor (konsumen = thread penulis)
static volatile int      rec_on, rec_shot_need, rec_th_up;   // rec_shot_need: 1 = minta, 2 = frame sudah disalin
static volatile unsigned rec_req_tog, rec_req_shot, rec_dropped;
static volatile double   rec_t0, rec_shot_t;
static volatile uint8_t  rec_swap;
static double            rec_due;

static double rec_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
static void rec_log(const char* f, const char* a, long b, long c) { printf(f, a, b, c); fflush(stdout); }

static const char* rec_root(void) {
  static char r[256];
  if (!r[0]) {
    const char* e = getenv("REC_ROOT");
    if (e && *e) snprintf(r, sizeof r, "%s", e);
    else if (!getcwd(r, sizeof r)) snprintf(r, sizeof r, "/userdata/accretion");
  }
  return r;
}
static const char* rec_tag(void) {   // nama program tanpa awalan "x." (xbin di updater.sh menyalin ke /tmp/x.<nama>)
  static char t[32];
  if (!t[0]) {
    char p[128]; ssize_t n = readlink("/proc/self/exe", p, sizeof p - 1);
    const char* b = "app";
    if (n > 0) { p[n] = 0; b = strrchr(p, '/'); b = b ? b + 1 : p; if (b[0] == 'x' && b[1] == '.') b += 2; }
    snprintf(t, sizeof t, "%s", *b ? b : "app");
    for (char* c = t; *c; c++) if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9'))) *c = '_';
  }
  return t;
}
// Path berikutnya yang belum dipakai: <root>/<sub>/<tag>_NNNN.<ext> (dan tidak ada <root>/<asub>/<tag>_NNNN.<aext>).
static int rec_next_path(const char* sub, const char* ext, const char* asub, const char* aext, char* out, size_t n) {
  char d[300]; snprintf(d, sizeof d, "%s/%s", rec_root(), sub); mkdir(d, 0777);
  if (asub) { snprintf(d, sizeof d, "%s/%s", rec_root(), asub); mkdir(d, 0777); }
  for (int i = 1; i < 10000; i++) {
    char a[320]; snprintf(out, n, "%s/%s/%s_%04d.%s", rec_root(), sub, rec_tag(), i, ext);
    if (access(out, F_OK) == 0) continue;
    if (asub) { snprintf(a, sizeof a, "%s/%s/%s_%04d.%s", rec_root(), asub, rec_tag(), i, aext); if (access(a, F_OK) == 0) continue; }
    return 0;
  }
  return -1;
}
static long rec_free_kb(void) {
  struct statvfs s; if (statvfs(rec_root(), &s) != 0) return 1L << 30;
  return (long)((unsigned long long)s.f_bavail * s.f_frsize / 1024);
}

// ---------------------------------------------------------------- PNG berpalet (deflate "stored", tanpa pustaka)
static uint32_t rec_crc_t[256]; static int rec_crc_ok;
static uint32_t rec_crc32(uint32_t crc, const uint8_t* p, size_t n) {
  if (!rec_crc_ok) { for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1; rec_crc_t[i] = c; } rec_crc_ok = 1; }
  uint32_t c = crc ^ 0xFFFFFFFFu;
  while (n--) c = rec_crc_t[(c ^ *p++) & 255] ^ (c >> 8);
  return c ^ 0xFFFFFFFFu;
}
static void rec_be32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static size_t rec_chunk(uint8_t* o, const char* type, const uint8_t* d, uint32_t len) {
  rec_be32(o, len); memcpy(o + 4, type, 4); if (len) memcpy(o + 8, d, len);
  rec_be32(o + 8 + len, rec_crc32(0, o + 4, 4 + (size_t)len));
  return 12 + (size_t)len;
}
static int rec_png(const char* path, const uint8_t* pix, const uint16_t* pal, int swap) {
  const size_t raw = (size_t)(VF_W + 1) * VF_H, nblk = (raw + 65534) / 65535, zl = 2 + raw + nblk * 5 + 4;
  uint8_t* rb = (uint8_t*)malloc(raw); uint8_t* z = (uint8_t*)malloc(zl); uint8_t* o = (uint8_t*)malloc(8 + 25 + 780 + 12 + zl + 12 + 16);
  if (!rb || !z || !o) { free(rb); free(z); free(o); return -1; }
  for (int y = 0; y < VF_H; y++) { rb[(size_t)y * (VF_W + 1)] = 0; memcpy(rb + (size_t)y * (VF_W + 1) + 1, pix + (size_t)y * VF_W, VF_W); }
  size_t zi = 0; uint32_t a = 1, b = 0;
  z[zi++] = 0x78; z[zi++] = 0x01;
  for (size_t off = 0; off < raw; ) {
    const size_t l = raw - off > 65535 ? 65535 : raw - off;
    z[zi++] = (off + l >= raw) ? 1 : 0; z[zi++] = (uint8_t)l; z[zi++] = (uint8_t)(l >> 8); z[zi++] = (uint8_t)~l; z[zi++] = (uint8_t)(~l >> 8);
    memcpy(z + zi, rb + off, l); zi += l; off += l;
  }
  for (size_t i = 0; i < raw; i++) { a = (a + rb[i]) % 65521u; b = (b + a) % 65521u; }
  rec_be32(z + zi, (b << 16) | a); zi += 4;
  uint8_t ihdr[13], plte[768];
  rec_be32(ihdr, VF_W); rec_be32(ihdr + 4, VF_H); ihdr[8] = 8; ihdr[9] = 3; ihdr[10] = ihdr[11] = ihdr[12] = 0;
  for (int c = 0; c < 256; c++) {
    uint16_t v = pal[c]; if (swap) v = (uint16_t)(((v & 31) << 11) | (v & 0x07E0) | (v >> 11));
    const int r = v >> 11, g = (v >> 5) & 63, bl = v & 31;
    plte[c * 3] = (uint8_t)((r << 3) | (r >> 2)); plte[c * 3 + 1] = (uint8_t)((g << 2) | (g >> 4)); plte[c * 3 + 2] = (uint8_t)((bl << 3) | (bl >> 2));
  }
  size_t n = 0; static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
  memcpy(o, sig, 8); n = 8;
  n += rec_chunk(o + n, "IHDR", ihdr, 13); n += rec_chunk(o + n, "PLTE", plte, 768);
  n += rec_chunk(o + n, "IDAT", z, (uint32_t)zi); n += rec_chunk(o + n, "IEND", NULL, 0);
  char tmp[340]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
  int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0666), ok = 0;
  if (fd >= 0) { ok = write(fd, o, n) == (ssize_t)n; if (close(fd) != 0) ok = 0; }
  if (ok) ok = rename(tmp, path) == 0; else unlink(tmp);
  free(rb); free(z); free(o);
  return ok ? 0 : -1;
}

// ---------------------------------------------------------------- thread penulis
static uint8_t* rec_wb; static size_t rec_wn;
static int rec_flush(int fd) { size_t o = 0; while (o < rec_wn) { ssize_t w = write(fd, rec_wb + o, rec_wn - o); if (w <= 0) { rec_wn = 0; return -1; } o += (size_t)w; } rec_wn = 0; return 0; }
static int rec_put(int fd, const void* p, size_t n) {
  const uint8_t* s = (const uint8_t*)p;
  while (n) {
    size_t k = 65536 - rec_wn; if (k > n) k = n;
    memcpy(rec_wb + rec_wn, s, k); rec_wn += k; s += k; n -= k;
    if (rec_wn == 65536 && rec_flush(fd) != 0) return -1;
  }
  return 0;
}

static void* rec_thread(void* arg) {
  (void)arg;
  const long N = VF_W * VF_H, CAP = N + N / 64 + 64;
  uint8_t* prev = (uint8_t*)malloc(N); uint8_t* dl = (uint8_t*)malloc(N); uint8_t* enc = (uint8_t*)malloc(CAP);
  uint16_t prev_pal[256]; rec_wb = (uint8_t*)malloc(65536);
  if (!prev || !dl || !enc || !rec_wb) { rec_log("rekam: RAM kurang\n", "", 0, 0); return NULL; }
  int fd = -1, have_prev = 0; unsigned seen_t = 0, seen_s = 0, nfr = 0; double t_chk = 0; long bytes = 0; char path[340] = "";
  for (;;) {
    while (seen_t != __atomic_load_n(&rec_req_tog, __ATOMIC_ACQUIRE)) {                 // satu denyut = balik keadaan
      seen_t++;
      if (fd < 0) {
        if (rec_free_kb() < REC_MIN_FREE_KB) { rec_log("rekam: kartu hampir penuh, tidak mulai\n", "", 0, 0); continue; }
        if (rec_next_path(".rec", "nyxrec", "videos", "mp4", path, sizeof path) != 0) continue;
        fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd < 0) { rec_log("rekam: gagal membuka berkas\n", "", 0, 0); continue; }
        uint8_t h[REC_HDR]; memset(h, 0, sizeof h); memcpy(h, REC_MAGIC, 8); rec_p16(h + 8, VF_W); rec_p16(h + 10, VF_H);
        rec_wn = 0; rec_put(fd, h, sizeof h);
        rec_ft = rec_fh; rec_at = rec_ah; have_prev = 0; nfr = 0; bytes = 0; rec_due = 0; rec_dropped = 0; t_chk = rec_now();
        rec_t0 = rec_now(); __atomic_store_n(&rec_on, 1, __ATOMIC_RELEASE);
        rec_log("rekam: mulai %s\n", path, 0, 0);
      } else { __atomic_store_n(&rec_on, 0, __ATOMIC_RELEASE); seen_t--; break; }     // berhenti: keluar dari loop ini, kuras di bawah
    }
    const int stopping = (fd >= 0 && !__atomic_load_n(&rec_on, __ATOMIC_ACQUIRE));
    if (stopping) seen_t++;
    if (fd >= 0) {
      int bad = 0;
      while (rec_at != __atomic_load_n(&rec_ah, __ATOMIC_ACQUIRE) && !bad) {
        const rec_as_t* a = &rec_aq[rec_at % REC_NA]; uint8_t h[8];
        h[0] = 'A'; h[1] = a->fmt; rec_p32(h + 2, a->t_ms); rec_p16(h + 6, a->n);
        bad = rec_put(fd, h, 8) || rec_put(fd, a->pcm, (size_t)a->n * 2); bytes += 8 + a->n * 2;
        __atomic_store_n(&rec_at, rec_at + 1, __ATOMIC_RELEASE);
      }
      while (rec_ft != __atomic_load_n(&rec_fh, __ATOMIC_ACQUIRE) && !bad) {
        const rec_fs_t* f = &rec_fq[rec_ft % REC_NQ];
        const int key = !have_prev || (nfr % 150) == 0, palch = !have_prev || memcmp(f->pal, prev_pal, sizeof prev_pal) != 0;
        long cl;
        if (key) cl = rec_rle_enc(f->pix, N, enc, CAP);
        else { for (long i = 0; i < N; i++) dl[i] = f->pix[i] ^ prev[i]; cl = rec_rle_enc(dl, N, enc, CAP); }
        if (cl < 0) { bad = 1; break; }
        uint8_t h[10]; h[0] = 'F'; h[1] = (uint8_t)((palch ? REC_F_PAL : 0) | (f->swap ? REC_F_SWAP : 0) | (key ? REC_F_KEY : 0)); rec_p32(h + 2, f->t_ms); rec_p32(h + 6, (uint32_t)cl);
        bad = rec_put(fd, h, 10);
        if (!bad && palch) { uint8_t pb[512]; for (int i = 0; i < 256; i++) rec_p16(pb + i * 2, f->pal[i]); bad = rec_put(fd, pb, 512); memcpy(prev_pal, f->pal, sizeof prev_pal); }
        if (!bad) bad = rec_put(fd, enc, (size_t)cl);
        memcpy(prev, f->pix, (size_t)N); have_prev = 1; nfr++; bytes += 10 + cl + (palch ? 512 : 0);
        __atomic_store_n(&rec_ft, rec_ft + 1, __ATOMIC_RELEASE);
      }
      if (!bad) bad = rec_flush(fd);
      const double t = rec_now();
      if (!stopping && !bad && t - t_chk >= 2.0) {
        t_chk = t;
        if (rec_free_kb() < REC_MIN_FREE_KB) { rec_log("rekam: kartu hampir penuh, berhenti\n", "", 0, 0); bad = 1; }
        else if (t - rec_t0 > REC_MAX_S) { rec_log("rekam: batas %ld detik, berhenti\n", "", REC_MAX_S, 0); bad = 1; }
      }
      if (bad || stopping) {
        __atomic_store_n(&rec_on, 0, __ATOMIC_RELEASE);
        rec_flush(fd); close(fd); fd = -1;
        rec_log("rekam: selesai %s (%ld frame, %ld KB", path, nfr, bytes / 1024);
        printf(", dibuang %u)\n", rec_dropped); fflush(stdout);
      }
    }
    if (__atomic_load_n(&rec_shot_need, __ATOMIC_ACQUIRE) == 2) {                           // screenshot
      char p[340];
      if (rec_free_kb() < 1024) rec_log("foto: kartu penuh\n", "", 0, 0);
      else if (rec_next_path("Screenshots", "png", NULL, NULL, p, sizeof p) == 0 && rec_png(p, rec_shotbuf->pix, rec_shotbuf->pal, rec_shotbuf->swap) == 0) {
        rec_shot_t = rec_now(); rec_log("foto: %s\n", p, 0, 0);
      } else rec_log("foto: gagal menyimpan\n", "", 0, 0);
      __atomic_store_n(&rec_shot_need, 0, __ATOMIC_RELEASE);
    }
    usleep(8000);
  }
  return NULL;
}

static void rec_ensure(void) {
  if (rec_th_up) return;
  rec_fq = (rec_fs_t*)calloc(REC_NQ, sizeof(rec_fs_t)); rec_aq = (rec_as_t*)calloc(REC_NA, sizeof(rec_as_t)); rec_shotbuf = (rec_fs_t*)calloc(1, sizeof(rec_fs_t));
  pthread_t th;
  if (!rec_fq || !rec_aq || !rec_shotbuf || pthread_create(&th, NULL, rec_thread, NULL) != 0) { rec_log("rekam: tidak bisa memulai\n", "", 0, 0); return; }
  pthread_detach(th); __atomic_store_n(&rec_th_up, 1, __ATOMIC_RELEASE);
}

// ---------------------------------------------------------------- dipanggil vtx.h (thread pengirim)
static void rec_ctl(uint8_t b) {                 // byte [18] paket INPUT
  static uint8_t prev;
  const uint8_t rise = (uint8_t)(b & ~prev); prev = b;
  rec_swap = (uint8_t)((b >> 4) & 1);
  if (rise & 12) rec_ensure();
  if (!rec_th_up) return;
  if (rise & 4) __atomic_fetch_add(&rec_req_tog, 1, __ATOMIC_RELEASE);
  if ((rise & 8) && rec_shot_need == 0) __atomic_store_n(&rec_shot_need, 1, __ATOMIC_RELEASE);
}
static void rec_frame(const uint8_t* pix, const uint16_t* pal) {     // frame lengkap yang baru terkirim
  if (!rec_th_up) return;
  if (__atomic_load_n(&rec_shot_need, __ATOMIC_ACQUIRE) == 1) {
    memcpy(rec_shotbuf->pix, pix, VF_W * VF_H); memcpy(rec_shotbuf->pal, pal, 512); rec_shotbuf->swap = rec_swap;
    __atomic_store_n(&rec_shot_need, 2, __ATOMIC_RELEASE);
  }
  if (!__atomic_load_n(&rec_on, __ATOMIC_ACQUIRE)) return;
  const double t = rec_now();
  if (t < rec_due) return;
  rec_due = (t - rec_due > 2.0 / REC_FPS) ? t + 1.0 / REC_FPS : (rec_due ? rec_due : t) + 1.0 / REC_FPS;    // jadwal tetap; tertinggal jauh = mulai ulang
  const unsigned h = rec_fh;
  if (h - __atomic_load_n(&rec_ft, __ATOMIC_ACQUIRE) >= REC_NQ) { rec_dropped++; return; }
  rec_fs_t* s = &rec_fq[h % REC_NQ];
  memcpy(s->pix, pix, VF_W * VF_H); memcpy(s->pal, pal, 512); s->swap = rec_swap; s->t_ms = (uint32_t)((t - rec_t0) * 1000.0);
  __atomic_store_n(&rec_fh, h + 1, __ATOMIC_RELEASE);
}
static void rec_audio(const int16_t* pcm, int n, uint8_t fmt) {      // PCM yang baru terkirim ke HP
  if (!rec_th_up || !__atomic_load_n(&rec_on, __ATOMIC_ACQUIRE) || n <= 0 || n > REC_ASZ) return;
  const unsigned h = rec_ah;
  if (h - __atomic_load_n(&rec_at, __ATOMIC_ACQUIRE) >= REC_NA) return;
  rec_as_t* s = &rec_aq[h % REC_NA];
  memcpy(s->pcm, pcm, (size_t)n * 2); s->n = (uint16_t)n; s->fmt = fmt; s->t_ms = (uint32_t)((rec_now() - rec_t0) * 1000.0);
  __atomic_store_n(&rec_ah, h + 1, __ATOMIC_RELEASE);
}
static uint8_t rec_flags(void) {                  // flags paket VIDEO: bit1 = merekam, bit2 = foto baru tersimpan
  uint8_t f = 0;
  if (rec_on) f |= 2;
  const double ts = rec_shot_t; if (ts > 0 && rec_now() - ts < 1.5) f |= 4;
  return f;
}

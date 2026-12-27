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
#include <errno.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <sys/syscall.h>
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
static volatile int      rec_busy;                           // 1 = berkas .nyxrec terbuka (dari dibuka sampai ditutup thread penulis)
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

// ---------------------------------------------------------------- REC_LIVE_V1: encode H.264 LANGSUNG selama merekam (bawaan hidup, bisa dimatikan)
// Bawaan HIDUP. Dimatikan dengan berkas kosong <folder data>/.update/reclive_off (atau REC_LIVE=0). Saat REC dimulai, rec.h menjalankan `rechw` (encoder hardware VENC)
// sebagai proses anak dan mengirim frame NV12 ke stdin-nya lewat thread sendiri; hasilnya <app>_NNNN.h264 + penanda <app>_NNNN.live di .rec/.
// .nyxrec TETAP ditulis (jaring pengaman: suara, dan cadangan bila live gagal). Sesudah game keluar recmux melihat penanda itu dan hanya MENGEMAS
// H.264 + audio ke MP4 (detik, bukan menit). Frame live dipilih menurut waktu (sama persis dengan recmux), jadi frame yang dibuang tidak menggeser sinkron.
// Bila live gagal di mana pun (rechw tidak ada / bukan V2 / mati / kartu penuh) penanda tidak ditulis dan recmux memakai jalur biasa.
#define REC_LV_NQ  4
#define REC_LV_W   (VF_W * 2)
#define REC_LV_H   (VF_H * 2)
#define REC_LV_SZ  ((size_t)REC_LV_W * REC_LV_H * 3 / 2)
#ifndef F_SETPIPE_SZ
#define F_SETPIPE_SZ 1031
#endif
static rec_fs_t* rec_lq; static volatile unsigned rec_lqh, rec_lqt;
static volatile int rec_lv_run, rec_lv_fin, rec_lv_ok; static volatile uint32_t rec_lv_tend;
static pthread_t rec_lv_th; static int rec_lv_join; static int rec_lv_fd = -1; static pid_t rec_lv_pid; static char rec_lv_base[340];
static unsigned rec_lv_drop;

static int rec_lv_enabled(void) {                          // bawaan HIDUP; mati bila REC_LIVE=0 atau ada berkas kosong <folder data>/.update/reclive_off
  const char* e = getenv("REC_LIVE"); if (e && *e == '0') return 0;
  char p[320]; snprintf(p, sizeof p, "%s/.update/reclive_off", rec_root()); return access(p, F_OK) != 0;
}
static const char* rec_lv_exec(char* tmp, size_t n) {     // kartu SD (FAT) tanpa izin eksekusi: salin ke /tmp seperti xbin di updater.sh
  char p[320]; snprintf(p, sizeof p, "%s/.bin/rechw", rec_root());
  if (access(p, F_OK) != 0) return NULL;
  if (access(p, X_OK) == 0) { snprintf(tmp, n, "%s", p); return tmp; }
  snprintf(tmp, n, "/tmp/x.rechw");
  FILE* a = fopen(p, "rb"); FILE* b = a ? fopen(tmp, "wb") : NULL; if (!b) { if (a) fclose(a); return NULL; }
  char buf[8192]; size_t k; while ((k = fread(buf, 1, sizeof buf, a)) > 0) fwrite(buf, 1, k, b);
  fclose(a); fclose(b); chmod(tmp, 0755);
  return access(tmp, X_OK) == 0 ? tmp : NULL;
}
// ---------------------------------------------------------------- REC_NOW_V1: begitu STOP dan encode live selesai, MP4 langsung dikemas (tidak menunggu game keluar)
// Sebelumnya recmux baru jalan lewat recpost di updater.sh SESUDAH game keluar. Sekarang rec.h menjalankan recmux sendiri (lepas dari game, prioritas terendah)
// untuk berkas ini saja; hasilnya <folder data>/videos/<app>_NNNN.mp4 langsung muncul di aplikasi video. Hanya mengemas (H.264 sudah jadi), beberapa detik.
// Mati: berkas kosong <folder data>/.update/recnow_off (atau REC_NOW=0) -> alur lama (recpost sesudah game keluar). Bila ini gagal, .nyxrec tetap ada dan recpost memprosesnya nanti.
static int rec_now_enabled(void) {
  const char* e = getenv("REC_NOW"); if (e && *e == '0') return 0;
  char p[320]; snprintf(p, sizeof p, "%s/.update/recnow_off", rec_root()); return access(p, F_OK) != 0;
}
static void rec_post_now(const char* nyx) {
  if (!rec_now_enabled()) return;
  char a[340], b[340]; snprintf(a, sizeof a, "%s/.bin/recmux", rec_root()); snprintf(b, sizeof b, "%s/.bin/ffmpeg", rec_root());
  if (access(a, F_OK) != 0 || access(b, F_OK) != 0) return;
  static const char sc[] =   // kartu SD (FAT) tanpa izin eksekusi: salin ke /tmp seperti xbin di updater.sh, bersihkan sesudahnya
    "R=\"$1\"; x() { [ -x \"$1\" ] && { echo \"$1\"; return 0; }; t=/tmp/x.${1##*/}; rm -f \"$t\"; cp \"$1\" \"$t\" && chmod +x \"$t\" && echo \"$t\"; }; "
    "xr=$(x \"$R/.bin/recmux\") && xf=$(x \"$R/.bin/ffmpeg\") || exit 1; "
    "\"$xr\" -r \"$R\" -ff \"$xf\" -hw \"$R/.bin/rechw\" \"$2\"; "
    "[ \"$xr\" = \"$R/.bin/recmux\" ] || rm -f \"$xr\"; [ \"$xf\" = \"$R/.bin/ffmpeg\" ] || rm -f \"$xf\"";
  const pid_t c1 = fork();                      // fork ganda: cucu lepas dari game, tidak jadi zombie, tetap hidup walau game keluar
  if (c1 < 0) return;
  if (c1 == 0) {
    setsid();
    const pid_t c2 = fork();
    if (c2 == 0) { execl("/bin/sh", "sh", "-c", sc, "sh", rec_root(), nyx, (char*)NULL); _exit(127); }
    _exit(0);
  }
  while (waitpid(c1, NULL, 0) < 0 && errno == EINTR) {}
  rec_log("rekam: MP4 dikemas sekarang (recmux), tidak menunggu game keluar\n", "", 0, 0);
}
static void* rec_lv_thread(void* arg) {
  (void)arg;
  sigset_t ss; sigemptyset(&ss); sigaddset(&ss, SIGPIPE); sigaddset(&ss, SIGTERM); sigaddset(&ss, SIGINT); pthread_sigmask(SIG_BLOCK, &ss, NULL);   // TERM/INT hanya ditangani thread game (rec_on_term); rechw mati -> write gagal (EPIPE), game tidak ikut mati
  setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);                                        // di bawah thread game
  const long N = (long)VF_W * VF_H;
  rec_fs_t* st = (rec_fs_t*)calloc(1, sizeof(rec_fs_t)); uint8_t* nv = (uint8_t*)malloc(REC_LV_SZ);
  int ok = st && nv, dirty = 1; long k = 0;
  while (ok) {
    if (rec_lqt != __atomic_load_n(&rec_lqh, __ATOMIC_ACQUIRE)) {
      const rec_fs_t* f = &rec_lq[rec_lqt % REC_LV_NQ];
      while (ok && (uint32_t)((long long)k * 1000 / REC_FPS) < f->t_ms) {                         // keluaran ke-k memakai keadaan SEBELUM frame ini
        if (dirty) { rec_nv12_expand(st->pix, VF_W, VF_H, st->pal, st->swap, 0, nv); dirty = 0; }
        for (size_t o = 0; ok && o < REC_LV_SZ; ) { ssize_t w = write(rec_lv_fd, nv + o, REC_LV_SZ - o); if (w < 0 && errno == EINTR) continue; if (w <= 0) ok = 0; else o += (size_t)w; }
        k++;
      }
      memcpy(st->pix, f->pix, (size_t)N); memcpy(st->pal, f->pal, sizeof st->pal); st->swap = f->swap; dirty = 1;
      __atomic_store_n(&rec_lqt, rec_lqt + 1, __ATOMIC_RELEASE);
      continue;
    }
    if (__atomic_load_n(&rec_lv_fin, __ATOMIC_ACQUIRE)) {
      const long nout = (long)((long long)rec_lv_tend * REC_FPS / 1000) + 1;
      while (ok && k < nout) {
        if (dirty) { rec_nv12_expand(st->pix, VF_W, VF_H, st->pal, st->swap, 0, nv); dirty = 0; }
        for (size_t o = 0; ok && o < REC_LV_SZ; ) { ssize_t w = write(rec_lv_fd, nv + o, REC_LV_SZ - o); if (w < 0 && errno == EINTR) continue; if (w <= 0) ok = 0; else o += (size_t)w; }
        k++;
      }
      break;
    }
    usleep(4000);
  }
  close(rec_lv_fd); rec_lv_fd = -1;
  int status = 0; const int wp = waitpid(rec_lv_pid, &status, ok ? 0 : WNOHANG);
  if (!ok) { kill(rec_lv_pid, SIGKILL); waitpid(rec_lv_pid, &status, 0); }
  const int good = ok && wp > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0 && __atomic_load_n(&rec_lv_ok, __ATOMIC_ACQUIRE);
  char h264[360], mk[360]; snprintf(h264, sizeof h264, "%s.h264", rec_lv_base); snprintf(mk, sizeof mk, "%s.live", rec_lv_base);
  if (good && k > 0) {
    char tmp[370]; snprintf(tmp, sizeof tmp, "%s.tmp", mk); FILE* f = fopen(tmp, "w");
    if (f) { fprintf(f, "REC_LIVE_V1 %ld %d %d %d\n", k, REC_FPS, REC_LV_W, REC_LV_H); const int e = fclose(f); if (e == 0 && rename(tmp, mk) == 0) { rec_log("rekam live: %s (%ld frame, VENC hardware)\n", mk, k, 0); { char nyx[370]; snprintf(nyx, sizeof nyx, "%s.nyxrec", rec_lv_base); rec_post_now(nyx); } } else unlink(tmp); }
  } else { unlink(h264); rec_log("rekam live: gagal, recmux memakai jalur biasa\n", "", 0, 0); }
  free(st); free(nv);
  __atomic_store_n(&rec_lv_run, 0, __ATOMIC_RELEASE);
  return NULL;
}
// dipanggil thread penulis saat rekaman dimulai; nyx = path .nyxrec
static void rec_lv_begin(const char* nyx) {
  if (rec_lv_join) { pthread_join(rec_lv_th, NULL); rec_lv_join = 0; }
  if (!rec_lv_enabled()) return;
  char tmp[340]; const char* hw = rec_lv_exec(tmp, sizeof tmp); if (!hw) { rec_log("rekam live: rechw tidak ada\n", "", 0, 0); return; }
  { char cmd[400]; snprintf(cmd, sizeof cmd, "'%s' -caps </dev/null 2>/dev/null", hw); FILE* p = popen(cmd, "r"); char l[128] = "";
    if (!p) return;
    if (!fgets(l, sizeof l, p)) l[0] = 0;
    const int st = pclose(p);
    if (st != 0 || !strstr(l, "REC_HW_V2") || !strstr(l, " nv12")) { rec_log("rekam live: rechw bukan V2, dilewati\n", "", 0, 0); return; } }
  if (!rec_lq) rec_lq = (rec_fs_t*)calloc(REC_LV_NQ, sizeof(rec_fs_t));
  if (!rec_lq) return;
  snprintf(rec_lv_base, sizeof rec_lv_base, "%s", nyx); { char* d = strrchr(rec_lv_base, '.'); if (d) *d = 0; }
  char h264[360]; snprintf(h264, sizeof h264, "%s.h264", rec_lv_base);
  int p[2]; if (pipe(p) != 0) return;
  fcntl(p[1], F_SETPIPE_SZ, 1 << 20);
  char sf[16], sk[16]; snprintf(sf, sizeof sf, "%d", REC_FPS); snprintf(sk, sizeof sk, "3072");
  const pid_t pid = fork();
  if (pid < 0) { close(p[0]); close(p[1]); return; }
  if (pid == 0) {
    dup2(p[0], 0); for (int fd = 3; fd < 64; fd++) close(fd);
    execl(hw, "rechw", "-w", "640", "-h", "400", "-fps", sf, "-kbps", sk, "-o", h264, "-pix", "nv12", (char*)NULL); _exit(127);
  }
  close(p[0]); rec_lv_fd = p[1]; rec_lv_pid = pid; rec_lqh = rec_lqt = 0; rec_lv_drop = 0;
  __atomic_store_n(&rec_lv_fin, 0, __ATOMIC_RELEASE); __atomic_store_n(&rec_lv_ok, 1, __ATOMIC_RELEASE); __atomic_store_n(&rec_lv_run, 1, __ATOMIC_RELEASE);
  if (pthread_create(&rec_lv_th, NULL, rec_lv_thread, NULL) != 0) { close(rec_lv_fd); rec_lv_fd = -1; kill(pid, SIGKILL); waitpid(pid, NULL, 0); unlink(h264); __atomic_store_n(&rec_lv_run, 0, __ATOMIC_RELEASE); return; }
  rec_lv_join = 1; rec_log("rekam live: rechw jalan (NV12 640x400)\n", "", 0, 0);
}
static void rec_lv_push(const rec_fs_t* f) {              // setelah frame ditulis ke .nyxrec; antrean penuh = frame live ini dilewati (waktu tetap benar)
  if (!__atomic_load_n(&rec_lv_run, __ATOMIC_ACQUIRE)) return;
  const unsigned h = rec_lqh;
  if (h - __atomic_load_n(&rec_lqt, __ATOMIC_ACQUIRE) >= REC_LV_NQ) { rec_lv_drop++; return; }
  memcpy(&rec_lq[h % REC_LV_NQ], f, sizeof(rec_fs_t));
  __atomic_store_n(&rec_lqh, h + 1, __ATOMIC_RELEASE);
}
static void rec_lv_end(int good, uint32_t t_end) {        // rekaman ditutup: good = .nyxrec utuh dan punya frame
  if (!rec_lv_join) return;
  if (!good) __atomic_store_n(&rec_lv_ok, 0, __ATOMIC_RELEASE);
  rec_lv_tend = t_end; __atomic_store_n(&rec_lv_fin, 1, __ATOMIC_RELEASE);
}

static void* rec_thread(void* arg) {
  (void)arg;
  { sigset_t ss; sigemptyset(&ss); sigaddset(&ss, SIGTERM); sigaddset(&ss, SIGINT); pthread_sigmask(SIG_BLOCK, &ss, NULL); }   // supaya rec_on_term tidak berjalan di thread ini lalu menunggu dirinya sendiri
  const long N = VF_W * VF_H, CAP = N + N / 64 + 64;
  uint8_t* prev = (uint8_t*)malloc(N); uint8_t* dl = (uint8_t*)malloc(N); uint8_t* enc = (uint8_t*)malloc(CAP);
  uint16_t prev_pal[256]; rec_wb = (uint8_t*)malloc(65536);
  if (!prev || !dl || !enc || !rec_wb) { rec_log("rekam: RAM kurang\n", "", 0, 0); return NULL; }
  int fd = -1, have_prev = 0; unsigned seen_t = 0, seen_s = 0, nfr = 0; double t_chk = 0; long bytes = 0; char path[340] = ""; uint32_t last_t = 0;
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
        rec_t0 = rec_now(); __atomic_store_n(&rec_busy, 1, __ATOMIC_RELEASE); __atomic_store_n(&rec_on, 1, __ATOMIC_RELEASE);
        rec_log("rekam: mulai %s\n", path, 0, 0);
        rec_lv_begin(path); last_t = 0;                                  // REC_LIVE_V1 (opsional)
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
        rec_lv_push(f); last_t = f->t_ms;                                   // REC_LIVE_V1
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
        rec_lv_end(!bad && nfr > 0, last_t);                                // REC_LIVE_V1
        __atomic_store_n(&rec_busy, 0, __ATOMIC_RELEASE);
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

// ---------------------------------------------------------------- REC_EXIT_V1: game keluar (exit/return/SIGTERM) = rekaman DITUTUP dan encode live DISELESAIKAN dulu
// Tanpa ini thread penulis/live ikut mati bersama proses: .nyxrec terpotong, penanda .live tidak pernah ditulis, dan recmux harus meng-encode ulang SEMUANYA.
// Batas tunggu 15 dtk (GetStream rechw berbatas 5 dtk); lewat itu proses tetap keluar dan recmux memakai jalur biasa.
static void rec_wrapup(void) {
  if (!__atomic_load_n(&rec_th_up, __ATOMIC_ACQUIRE)) return;
  if (__atomic_load_n(&rec_busy, __ATOMIC_ACQUIRE) && __atomic_load_n(&rec_on, __ATOMIC_ACQUIRE)) __atomic_fetch_add(&rec_req_tog, 1, __ATOMIC_RELEASE);   // masih merekam: STOP
  for (int i = 0; i < 1500; i++) {
    if (!__atomic_load_n(&rec_busy, __ATOMIC_ACQUIRE) && !__atomic_load_n(&rec_lv_run, __ATOMIC_ACQUIRE)) break;
    struct timespec d = { 0, 10 * 1000 * 1000 }; nanosleep(&d, NULL);
  }
}
static void rec_on_term(int sig) {
  rec_wrapup();
  signal(sig, SIG_DFL); raise(sig);
}
static void rec_ensure(void) {
  if (rec_th_up) return;
  rec_fq = (rec_fs_t*)calloc(REC_NQ, sizeof(rec_fs_t)); rec_aq = (rec_as_t*)calloc(REC_NA, sizeof(rec_as_t)); rec_shotbuf = (rec_fs_t*)calloc(1, sizeof(rec_fs_t));
  pthread_t th;
  if (!rec_fq || !rec_aq || !rec_shotbuf || pthread_create(&th, NULL, rec_thread, NULL) != 0) { rec_log("rekam: tidak bisa memulai\n", "", 0, 0); return; }
  pthread_detach(th); __atomic_store_n(&rec_th_up, 1, __ATOMIC_RELEASE);
  atexit(rec_wrapup);                                              // REC_EXIT_V1
  { struct sigaction sa; static const int sg[2] = { SIGTERM, SIGINT };
    for (int i = 0; i < 2; i++) { if (sigaction(sg[i], NULL, &sa) == 0 && sa.sa_handler == SIG_DFL) { memset(&sa, 0, sizeof sa); sa.sa_handler = rec_on_term; sigaction(sg[i], &sa, NULL); } } }   // handler milik game dibiarkan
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

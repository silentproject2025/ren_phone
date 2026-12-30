#pragma once
// Logika server file (POSIX), dipisah dari SPI supaya bisa dites di PC.
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <signal.h>
#include <time.h>
#include <sys/wait.h>
#include "splfs.h"

// SAFEWRITE_V1: paksa isi file / folder turun ke penyimpanan. 0 = berhasil.
static inline int fs_syncpath(const char* p) {
  int fd = open(p, O_RDONLY);
  if (fd < 0) return -1;
  int rc = fsync(fd), e = errno;
  close(fd); errno = e;
  return rc;
}
static inline void fs_syncparent(const char* p) {
  char d[700]; snprintf(d, sizeof d, "%s", p);
  char* s = strrchr(d, '/');
  if (s && s != d) { *s = 0; (void)fs_syncpath(d); }
}

static inline uint8_t fs_err(void) {
  return errno == ENOENT ? FS_ENOENT : (errno == ENOSPC ? FS_ENOSPC : FS_EIO);
}

// Path dari S3 wajib diawali '/', tanpa komponen "..", lalu ditempel ke root.
static inline int fs_path(const char* root, const uint8_t* p, size_t n, char* out, size_t cap) {
  if (!n || n > FS_PATHMAX || p[0] != '/' || memchr(p, 0, n)) return -1;
  for (size_t i = 0; i + 2 < n; i++)
    if (p[i] == '/' && p[i + 1] == '.' && p[i + 2] == '.' && (i + 3 == n || p[i + 3] == '/')) return -1;
  int w = snprintf(out, cap, "%s%.*s", root, (int)n, (const char*)p);
  return (w < 0 || (size_t)w >= cap) ? -1 : 0;
}

// LFX_POWER_V1: diset oleh FS_POWEROFF. Daemon baru boleh mematikan Linux SETELAH balasan OK terkirim ke S3.
static volatile int fs_poweroff_pending = 0;

// LFX_HWMON_V1: statistik untuk app HWmonitor di HP. Semua dari /proc dan /sys; yang tidak ada diisi FS_SI_NONE.
static inline int fs_read_text(const char* path, char* buf, size_t cap) {
  int fd = open(path, O_RDONLY);
  if (fd < 0) return -1;
  ssize_t n = read(fd, buf, cap - 1);
  close(fd);
  if (n < 0) return -1;
  buf[n] = 0;
  return (int)n;
}
static inline uint32_t fs_meminfo_kb(const char* txt, const char* key) {
  const char* p = strstr(txt, key);
  return p ? (uint32_t)strtoul(p + strlen(key), NULL, 10) : FS_SI_NONE;
}
static inline void fs_sysinfo(const char* root, uint8_t* out) {
  static uint64_t prevBusy = 0, prevTotal = 0;
  char b[2048]; uint32_t v[8];
  for (int i = 0; i < 8; i++) v[i] = FS_SI_NONE;

  if (fs_read_text("/proc/stat", b, sizeof b) > 0 && !strncmp(b, "cpu ", 4)) {   // user nice system idle iowait irq softirq steal
    unsigned long long u = 0, n = 0, sy = 0, id = 0, io = 0, ir = 0, si = 0, st = 0;
    if (sscanf(b + 4, "%llu %llu %llu %llu %llu %llu %llu %llu", &u, &n, &sy, &id, &io, &ir, &si, &st) >= 4) {
      uint64_t total = u + n + sy + id + io + ir + si + st, busy = total - id - io;
      if (prevTotal && total > prevTotal) {
        uint64_t pm = (busy - prevBusy) * 1000ull / (total - prevTotal);
        v[0] = (uint32_t)(pm > 1000 ? 1000 : pm);
      }
      prevBusy = busy; prevTotal = total;
    }
  }
  if (fs_read_text("/sys/class/thermal/thermal_zone0/temp", b, sizeof b) > 0) v[1] = (uint32_t)(int32_t)strtol(b, NULL, 10);
  if (fs_read_text("/proc/meminfo", b, sizeof b) > 0) {
    v[2] = fs_meminfo_kb(b, "MemTotal:");
    v[3] = fs_meminfo_kb(b, "MemAvailable:");
    if (v[3] == FS_SI_NONE) v[3] = fs_meminfo_kb(b, "MemFree:");
  }
  if (fs_read_text("/proc/uptime", b, sizeof b) > 0) v[4] = (uint32_t)strtod(b, NULL);
  if (fs_read_text("/proc/loadavg", b, sizeof b) > 0) v[5] = (uint32_t)(strtod(b, NULL) * 100.0);
  struct statvfs sv;
  if (statvfs(root, &sv) == 0) {
    v[6] = (uint32_t)((uint64_t)sv.f_blocks * sv.f_frsize / 1024);
    v[7] = (uint32_t)((uint64_t)sv.f_bavail * sv.f_frsize / 1024);
  }
  for (int i = 0; i < 8; i++) sl_put32(out + i * 4, v[i]);
}

// LFX_TERM_V1: perintah jalan di proses terpisah supaya link SPI tidak macet. Proses pengawas
// mematikan perintah setelah FS_TERM_SECS detik atau output melewati FS_TERM_MAX.
#define FS_TERM_OUT  "/tmp/ren_term.out"
#define FS_TERM_SECS 20
#define FS_TERM_MAX  32768
static pid_t fs_term_pid = 0;
static int fs_term_code = 0;
static inline int fs_term_running(void) {
  int st;
  if (fs_term_pid > 0 && waitpid(fs_term_pid, &st, WNOHANG) == fs_term_pid) {
    fs_term_code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
    fs_term_pid = 0;
  }
  return fs_term_pid > 0;
}
static volatile sig_atomic_t fs_term_stop = 0;
static void fs_term_onstop(int s) { (void)s; fs_term_stop = 1; }
static inline int fs_term_start(const char* cmd) {
  if (fs_term_running()) return -1;
  unlink(FS_TERM_OUT);
  int fd = open(FS_TERM_OUT, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd < 0) return -1;
  fflush(NULL);
  pid_t p = fork();
  if (p == 0) {                                  // pengawas
    signal(SIGTERM, fs_term_onstop); signal(SIGINT, fs_term_onstop);
    int nul = open("/dev/null", O_RDONLY);
    dup2(nul, 0); dup2(fd, 1); dup2(fd, 2);
    for (int i = 3; i < 256; i++) close(i);      // lepas spidev & GPIO
    pid_t w = fork();
    if (w == 0) { setpgid(0, 0); execl("/bin/sh", "sh", "-c", cmd, (char*)NULL); _exit(127); }
    if (w < 0) _exit(126);
    setpgid(w, w);
    int st = 0;
    for (int t = 0; t < FS_TERM_SECS * 10; t++) {
      if (waitpid(w, &st, WNOHANG) == w) _exit(WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st));
      struct stat sb;
      if (fs_term_stop || (fstat(1, &sb) == 0 && sb.st_size > FS_TERM_MAX)) break;
      usleep(100000);
    }
    kill(-w, SIGKILL); waitpid(w, &st, 0);
    _exit(124);
  }
  close(fd);
  if (p < 0) return -1;
  fs_term_pid = p; fs_term_code = 0;
  return 0;
}

// LFX_BENCH_V1: uji Luckfox Score. Berjalan di dalam fs_serve, jadi link diam selama uji (maks ~0,4 dtk;
// klien menunggu sampai 1 dtk). Permintaan yang diulang dijawab dari cache, tidak dijalankan lagi.
static volatile uint32_t fs_bench_sink = 0;
static inline uint64_t fs_now_us(void) {
  struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000ull + (uint64_t)t.tv_nsec / 1000ull;
}
static inline uint32_t fs_bench_ms(uint32_t v) { return v < 10 ? 10 : (v > 400 ? 400 : v); }
static inline void fs_bench(const char* root, const fs_msg_t* q, fs_msg_t* r, uint8_t* out) {
  const uint32_t mode = q->arg, par = q->off;
  uint8_t* data = out + FS_HDR;
  r->data = data;
  switch (mode) {
    case FB_RD: {
      uint32_t n = par > FS_CHUNK ? FS_CHUNK : par;
      for (uint32_t i = 0; i < n; i++) data[i] = (uint8_t)(i * 31u + q->id);
      r->dlen = (uint16_t)n;
    } break;
    case FB_WR: r->arg = q->dlen; break;
    case FB_CPU: {
      const uint64_t lim = (uint64_t)fs_bench_ms(par) * 1000ull;
      uint32_t x = 2463534242u, a = 1; uint64_t n = 0, el, t0 = fs_now_us();
      do {
        for (int i = 0; i < 1000; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; a += x * 2654435761u; }
        n += 1000; el = fs_now_us() - t0;
      } while (el < lim);
      fs_bench_sink = a ^ x;
      r->off = (uint32_t)(n / 1000u); r->arg = (uint32_t)el;
    } break;
    case FB_RAM: {
      static uint8_t ba[131072], bb[131072];
      const uint64_t lim = (uint64_t)fs_bench_ms(par) * 1000ull;
      uint64_t kb = 0, el, t0 = fs_now_us(); uint8_t k = 0;
      do {
        for (int i = 0; i < 8; i++) {
          ba[0] ^= ++k; memcpy(bb, ba, sizeof ba); __asm__ volatile("" ::: "memory");
          bb[1] ^= k;   memcpy(ba, bb, sizeof bb); __asm__ volatile("" ::: "memory");
        }
        kb += 8u * 2u * 128u; el = fs_now_us() - t0;
      } while (el < lim);
      fs_bench_sink = ba[0] ^ bb[1];
      r->off = (uint32_t)kb; r->arg = (uint32_t)el;
    } break;
    case FB_DISK: {
      const uint32_t kb = par < 4 ? 4 : (par > 256 ? 256 : par);
      char path[700]; snprintf(path, sizeof path, "%s/.bench.tmp", root);
      static uint8_t blk[4096];
      for (int i = 0; i < 4096; i++) blk[i] = (uint8_t)(i * 7 + 1);
      int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
      if (fd < 0) { r->status = fs_err(); break; }
      errno = 0;
      int bad = 0; uint64_t t0 = fs_now_us();
      for (uint32_t i = 0; i < kb / 4; i++) if (write(fd, blk, sizeof blk) != (ssize_t)sizeof blk) { bad = 1; break; }
      if (!bad && fsync(fd) != 0) bad = 1;
      const uint64_t tw = fs_now_us() - t0;
      int e = errno ? errno : ENOSPC;
      if (close(fd) != 0 && !bad) { bad = 1; e = errno; }
      if (bad) { unlink(path); errno = e; r->status = fs_err(); break; }
      uint64_t tr = 0;
      fd = open(path, O_RDONLY);
      if (fd >= 0) {
#ifdef POSIX_FADV_DONTNEED
        posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);   // buang cache supaya yang terbaca benar-benar dari penyimpanan
#endif
        static uint8_t rb[4096];
        t0 = fs_now_us();
        while (read(fd, rb, sizeof rb) > 0) {}
        tr = fs_now_us() - t0;
        close(fd);
      }
      unlink(path);
      r->off = (uint32_t)tw; r->arg = (uint32_t)tr;
    } break;
    default: r->status = FS_EBADOP;
  }
}

// NYXWW_LFX_V1: wake word openWakeWord (nyxww.c) di Luckfox. Hitungan ~20 ms/80 ms jalan di utas sendiri supaya link SPI
// tidak tertahan: FS_WWFEED hanya menaruh 80 ms PCM ke antrean lalu langsung membalas dengan skor langkah selesai terakhir.
// Model: <root>/nyxww.bin (dibuat tools/nyxww/export_ww.py). Hanya aktif bila dibangun dengan -DLFX_WW_V1.
#ifdef LFX_WW_V1
#include <pthread.h>
#include "nyxww.h"
#define FS_WW_BLK  1280
#define FS_WW_RING 12
typedef struct {
  pthread_mutex_t mu; pthread_cond_t cv;
  int16_t blk[FS_WW_RING][FS_WW_BLK]; int head, cnt;     // head = slot tulis berikutnya, cnt = blok menunggu
  uint32_t score_u, steps, drops; int reset, started;
  char model[700];
} fs_ww_t;
static fs_ww_t fs_ww = { PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, {{0}}, 0, 0, FS_SI_NONE, 0, 0, 0, 0, {0} };

static void* fs_ww_thread(void* arg) {
  (void)arg;
  nyxww_t* w = nyxww_open(fs_ww.model);
  if (!w) {
    fprintf(stderr, "nyxww: gagal memuat %s\n", fs_ww.model);
    pthread_mutex_lock(&fs_ww.mu); fs_ww.started = 0; pthread_mutex_unlock(&fs_ww.mu);
    return NULL;
  }
  printf("nyxww: model dimuat (%s)\n", fs_ww.model);
  static int16_t buf[FS_WW_BLK];
  pthread_mutex_lock(&fs_ww.mu);
  for (;;) {
    while (!fs_ww.cnt) pthread_cond_wait(&fs_ww.cv, &fs_ww.mu);
    int idx = (fs_ww.head + FS_WW_RING - fs_ww.cnt) % FS_WW_RING;          // blok terlama
    memcpy(buf, fs_ww.blk[idx], sizeof buf); fs_ww.cnt--;
    int rs = fs_ww.reset; fs_ww.reset = 0;
    pthread_mutex_unlock(&fs_ww.mu);
    if (rs) nyxww_reset(w);
    float s = -1.0f;
    int n = nyxww_feed(w, buf, FS_WW_BLK, &s, 1);
    pthread_mutex_lock(&fs_ww.mu);
    if (n == 1) { fs_ww.score_u = s < 0 ? FS_SI_NONE : (uint32_t)(s * 1000000.0f + 0.5f); fs_ww.steps++; }
  }
  return NULL;
}
#endif

static inline void fs_ww_feed(const char* root, const fs_msg_t* q, fs_msg_t* r) {
#ifdef LFX_WW_V1
  fs_ww_t* W = &fs_ww;
  if (q->dlen != 0 && q->dlen != FS_WW_BLK * 2) { r->status = FS_EBADOP; return; }
  pthread_mutex_lock(&W->mu);
  if (!W->started) {
    char mp[700]; snprintf(mp, sizeof mp, "%s/nyxww.bin", root);
    if (access(mp, R_OK) != 0) { pthread_mutex_unlock(&W->mu); r->status = FS_ENOENT; return; }
    snprintf(W->model, sizeof W->model, "%s", mp);
    pthread_t t;
    if (pthread_create(&t, NULL, fs_ww_thread, NULL) != 0) { pthread_mutex_unlock(&W->mu); r->status = FS_EIO; return; }
    pthread_detach(t); W->started = 1;
  }
  if (q->arg & 1) { W->reset = 1; W->cnt = 0; W->score_u = FS_SI_NONE; }
  if (q->dlen) {
    memcpy(W->blk[W->head], q->data, FS_WW_BLK * 2);
    W->head = (W->head + 1) % FS_WW_RING;
    if (W->cnt < FS_WW_RING) W->cnt++; else W->drops++;                    // penuh: yang terlama tergantikan
    pthread_cond_signal(&W->cv);
  }
  r->off = W->score_u; r->arg = W->steps;
  pthread_mutex_unlock(&W->mu);
#else
  (void)root; (void)q; r->status = FS_EBADOP;
#endif
}

// Memproses satu permintaan, menulis balasan ke out (SL_PAYLOAD byte). Mengembalikan panjang balasan.
static inline uint16_t fs_serve(const char* root, const uint8_t* in, uint16_t inlen, uint8_t* out) {
  fs_msg_t q, r; memset(&r, 0, sizeof r);
  if (fs_unpack(in, inlen, &q) != 0) { r.status = FS_EBADOP; return fs_pack(out, &r); }
  r.id = q.id; r.op = q.op; r.off = q.off;

  if (q.op == FS_PING) {
    struct statvfs v;
    if (statvfs(root, &v) != 0) r.status = fs_err();
    else {                                   // off = total KB, arg = sisa KB
      r.off = (uint32_t)((uint64_t)v.f_blocks * v.f_frsize / 1024);
      r.arg = (uint32_t)((uint64_t)v.f_bavail * v.f_frsize / 1024);
    }
    return fs_pack(out, &r);
  }
  if (q.op == FS_POWEROFF) {                 // balasan OK dulu; daemon mematikan Linux sesudah balasan terkirim
    fs_poweroff_pending = 1;
    return fs_pack(out, &r);
  }
  if (q.op == FS_WWFEED) {                   // NYXWW_LFX_V1
    fs_ww_feed(root, &q, &r);
    return fs_pack(out, &r);
  }
  if (q.op == FS_BENCH) {                    // LFX_BENCH_V1
    fs_bench(root, &q, &r, out);
    return fs_pack(out, &r);
  }
  if (q.op == FS_HID) {                      // USBHID_V1: tulis laporan HID langsung, tanpa shell
    const int sz = q.arg ? 4 : 8;
    if (!q.arg && !q.dlen) {                 // USBSTATE_V1: OK = PC sudah mengenali, EIO = belum
      char st[32] = "", p[300];
      DIR* d = opendir("/sys/class/udc");
      struct dirent* e;
      while (d && (e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "/sys/class/udc/%s/state", e->d_name);
        FILE* f = fopen(p, "r");
        if (f) { if (!fgets(st, sizeof st, f)) st[0] = 0; fclose(f); }
        break;
      }
      if (d) closedir(d);
      if (!st[0]) r.status = FS_EBADOP;                      // tak terbaca: HP pakai cara lama
      else if (access("/dev/hidg0", F_OK) != 0) r.status = FS_ENOENT;   // mode HID belum dipasang
      else r.status = strncmp(st, "configured", 10) ? FS_EIO : FS_OK;
    }
    else if (q.arg > 1 || !q.dlen || q.dlen % sz) r.status = FS_EBADOP;
    else {
      const int fd = open(q.arg ? "/dev/hidg1" : "/dev/hidg0", O_WRONLY | O_NONBLOCK);   // tanpa O_CREAT
      if (fd < 0) r.status = FS_ENOENT;
      else {
        for (int i = 0; i < q.dlen && r.status == FS_OK; i += sz) {
          if (i) usleep(4000);                // beri waktu komputer mengambil laporan sebelumnya
          if (write(fd, q.data + i, sz) != sz) r.status = FS_EIO;
        }
        close(fd);
      }
    }
    return fs_pack(out, &r);
  }
  if (q.op == FS_SYSINFO) {
    fs_sysinfo(root, out + FS_HDR);
    r.dlen = FS_SYSINFO_LEN; r.data = out + FS_HDR;
    return fs_pack(out, &r);
  }

  if (q.op == FS_EXEC) {                     // LFX_TERM_V1
    if (q.arg == 1) {
      char cmd[1024];   // EXEC_LONG_V1
      if (!q.dlen || q.dlen >= sizeof cmd) r.status = FS_EBADOP;
      else {
        memcpy(cmd, q.data, q.dlen); cmd[q.dlen] = 0;
        if (fs_term_start(cmd) != 0) r.status = FS_EIO;
      }
      return fs_pack(out, &r);
    }
    if (q.arg == 2) { if (fs_term_running()) kill(fs_term_pid, SIGTERM); return fs_pack(out, &r); }
    r.off = (uint32_t)fs_term_running(); r.arg = (uint32_t)fs_term_code;   // cek status DULU, baru baca
    int fd = open(FS_TERM_OUT, O_RDONLY);
    if (fd >= 0) {
      ssize_t n = pread(fd, out + FS_HDR, FS_CHUNK, (off_t)q.off);
      if (n > 0) { r.dlen = (uint16_t)n; r.data = out + FS_HDR; }
      close(fd);
    }
    return fs_pack(out, &r);
  }

  char path[640], path2[640];
  if (fs_path(root, q.path, q.plen, path, sizeof path) != 0) { r.status = FS_EBADPATH; return fs_pack(out, &r); }
  uint8_t* data = out + FS_HDR;              // balasan tanpa path
  r.data = data;
  struct stat st;

  switch (q.op) {
    case FS_STAT:                            // off = 1 bila folder, arg = ukuran
      if (stat(path, &st) != 0) r.status = fs_err();
      else { r.off = S_ISDIR(st.st_mode) ? 1 : 0; r.arg = (uint32_t)st.st_size; }
      break;
    case FS_LIST: {                          // off = indeks awal; entri: [dir][size u32][nlen][nama]
      DIR* d = opendir(path);
      if (!d) { r.status = fs_err(); break; }
      uint32_t idx = 0; uint16_t used = 0; struct dirent* e; r.arg = FS_END;
      while ((e = readdir(d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        size_t n = strlen(e->d_name);
        if (n > 255) continue;
        if (idx < q.off) { idx++; continue; }
        if (used + 6 + n > FS_CHUNK) { r.arg = idx; break; }
        char full[1024];
        snprintf(full, sizeof full, "%s/%s", path, e->d_name);
        if (stat(full, &st) != 0) memset(&st, 0, sizeof st);
        data[used] = S_ISDIR(st.st_mode) ? 1 : 0;
        sl_put32(data + used + 1, (uint32_t)st.st_size);
        data[used + 5] = (uint8_t)n;
        memcpy(data + used + 6, e->d_name, n);
        used = (uint16_t)(used + 6 + n); idx++;
      }
      closedir(d); r.dlen = used;
    } break;
    case FS_READ: {                          // arg permintaan = panjang; arg balasan = ukuran file
      int fd = open(path, O_RDONLY);
      if (fd < 0) { r.status = fs_err(); break; }
      uint32_t want = q.arg > FS_CHUNK ? FS_CHUNK : q.arg;
      ssize_t n = pread(fd, data, want, (off_t)q.off);
      if (n < 0 || fstat(fd, &st) != 0) r.status = fs_err();
      else { r.dlen = (uint16_t)n; r.arg = (uint32_t)st.st_size; }
      close(fd);
    } break;
    case FS_WRITE: {                         // arg bit0 = kosongkan file dulu
      int fd = open(path, O_WRONLY | O_CREAT | ((q.arg & 1) ? O_TRUNC : 0), 0644);
      if (fd < 0) { r.status = fs_err(); break; }
      errno = 0;
      if (pwrite(fd, q.data, q.dlen, (off_t)q.off) != (ssize_t)q.dlen) r.status = errno ? fs_err() : (uint8_t)FS_ENOSPC;
      if (close(fd) != 0 && r.status == FS_OK) r.status = fs_err();
    } break;
    case FS_REMOVE: if (remove(path) != 0) r.status = fs_err(); break;
    case FS_MKDIR:  if (mkdir(path, 0755) != 0 && errno != EEXIST) r.status = fs_err(); break;
    case FS_RENAME:
      if (fs_path(root, q.data, q.dlen, path2, sizeof path2) != 0) r.status = FS_EBADPATH;
      else if (fs_syncpath(path) != 0 || rename(path, path2) != 0) r.status = fs_err();   // SAFEWRITE_V1
      else { fs_syncparent(path2); fs_syncparent(path); }
      break;
    case FS_MAPRECT: {                       // MAPS_STREAM_V1: potongan peta langsung dari tile, tanpa program luar / file
      if (q.dlen < 12 || q.arg > 22) { r.status = FS_EBADOP; break; }
      const int32_t x0 = (int32_t)sl_get32(q.data), y0 = (int32_t)sl_get32(q.data + 4);
      const int w = sl_get16(q.data + 8), h = sl_get16(q.data + 10);
      if (w < 1 || h < 1 || (long)w * h * 2 > FS_CHUNK || x0 < -(1 << 30) || x0 > (1 << 30) || y0 < -(1 << 30) || y0 > (1 << 30)) { r.status = FS_EBADOP; break; }
      for (int i = 0; i < w * h; i++) { data[2 * i] = (uint8_t)(q.off >> 8); data[2 * i + 1] = (uint8_t)q.off; }
      uint32_t found = 0;
      for (int ty = y0 >> 8; ty <= (y0 + h - 1) >> 8; ty++)
        for (int tx = x0 >> 8; tx <= (x0 + w - 1) >> 8; tx++) {
          if (tx < 0 || ty < 0) continue;
          char tp[768]; snprintf(tp, sizeof tp, "%s/%u/%d/%d.565", path, (unsigned)q.arg, tx, ty);
          const int fd = open(tp, O_RDONLY);
          if (fd < 0) continue;
          const int l = x0 > tx * 256 ? x0 : tx * 256, rt = x0 + w < (tx + 1) * 256 ? x0 + w : (tx + 1) * 256;
          const int t = y0 > ty * 256 ? y0 : ty * 256, b = y0 + h < (ty + 1) * 256 ? y0 + h : (ty + 1) * 256;
          for (int y = t; y < b; y++)
            if (pread(fd, data + ((y - y0) * w + (l - x0)) * 2, (size_t)(rt - l) * 2, (off_t)(((y - ty * 256) * 256 + (l - tx * 256)) * 2)) < 0) break;
          close(fd); found++;
        }
      r.dlen = (uint16_t)(w * h * 2); r.arg = found;
    } break;
    default: r.status = FS_EBADOP;
  }
  return fs_pack(out, &r);
}

// Cache balasan terakhir: permintaan yang diulang (frame rusak) tidak dijalankan dua kali.
typedef struct { uint8_t req[SL_PAYLOAD]; uint16_t reqlen; uint8_t rsp[SL_PAYLOAD]; uint16_t rsplen; } fs_cache_t;

static inline uint16_t fs_serve_cached(fs_cache_t* c, const char* root, const uint8_t* in, uint16_t len) {
  if (c->rsplen && len == c->reqlen && !memcmp(c->req, in, len)) return c->rsplen;
  memcpy(c->req, in, len); c->reqlen = len;
  c->rsplen = fs_serve(root, in, len, c->rsp);
  return c->rsplen;
}

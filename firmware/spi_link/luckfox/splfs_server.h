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
#include "splfs.h"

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
  if (q.op == FS_SYSINFO) {
    fs_sysinfo(root, out + FS_HDR);
    r.dlen = FS_SYSINFO_LEN; r.data = out + FS_HDR;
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
      else if (rename(path, path2) != 0) r.status = fs_err();
      break;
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

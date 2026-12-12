#pragma once
// splfs.h -- RPC file di atas splink (S3 = klien, Luckfox = server).
// HARUS IDENTIK di luckfox/ dan s3_fs_test/ (CI memeriksa dengan cmp).
// Payload (little-endian):
//   0-1 id | 2 op | 3 status | 4-7 off | 8-11 arg | 12-13 plen | 14-15 dlen | path | data
#include <string.h>
#include "splink.h"

#define SL_T_REQ   2
#define SL_T_RSP   3
#define FS_HDR     16
#define FS_PATHMAX 255
#define FS_CHUNK   3800          // data maksimum per baca/tulis
#define FS_END     0xFFFFFFFFu   // LIST: tidak ada lanjutan

enum { FS_PING = 1, FS_LIST, FS_STAT, FS_READ, FS_WRITE, FS_REMOVE, FS_MKDIR, FS_RENAME,
       FS_POWEROFF,      // LFX_POWER_V1: S3 minta Luckfox shutdown (balasan OK dikirim dulu, baru sync + poweroff)
       FS_SYSINFO };     // LFX_HWMON_V1: statistik Luckfox untuk app HWmonitor (lihat FS_SYSINFO_LEN)

// FS_SYSINFO: balasan tanpa path, dlen = FS_SYSINFO_LEN, delapan u32 little-endian:
//   0 cpu_permil (0..1000; FS_SI_NONE = belum ada pembanding)   4 suhu miliderajat C (int32; FS_SI_NONE = tidak ada sensor)
//   8 RAM total KB   12 RAM tersedia KB   16 uptime detik   20 load 1 menit x100
//   24 penyimpanan total KB   28 penyimpanan sisa KB
#define FS_SYSINFO_LEN 32
#define FS_SI_NONE     0x80000000u
enum { FS_OK = 0, FS_ENOENT, FS_EBADPATH, FS_ENOSPC, FS_EIO, FS_EBADOP, FS_ELINK = 100 };

typedef struct {
  uint16_t id; uint8_t op, status; uint32_t off, arg; uint16_t plen, dlen;
  const uint8_t *path, *data;
} fs_msg_t;

// Menyusun payload ke p (minimal SL_PAYLOAD byte). Mengembalikan panjangnya.
// data boleh sudah berada di posisinya (p + FS_HDR + plen).
static inline uint16_t fs_pack(uint8_t* p, const fs_msg_t* m) {
  sl_put16(p, m->id); p[2] = m->op; p[3] = m->status;
  sl_put32(p + 4, m->off); sl_put32(p + 8, m->arg);
  sl_put16(p + 12, m->plen); sl_put16(p + 14, m->dlen);
  if (m->plen) memmove(p + FS_HDR, m->path, m->plen);
  if (m->dlen && m->data != p + FS_HDR + m->plen) memmove(p + FS_HDR + m->plen, m->data, m->dlen);
  return (uint16_t)(FS_HDR + m->plen + m->dlen);
}
static inline int fs_unpack(const uint8_t* p, uint16_t len, fs_msg_t* m) {
  if (len < FS_HDR) return -1;
  m->id = sl_get16(p); m->op = p[2]; m->status = p[3];
  m->off = sl_get32(p + 4); m->arg = sl_get32(p + 8);
  m->plen = sl_get16(p + 12); m->dlen = sl_get16(p + 14);
  if ((uint32_t)FS_HDR + m->plen + m->dlen > len) return -1;
  m->path = p + FS_HDR; m->data = p + FS_HDR + m->plen;
  return 0;
}

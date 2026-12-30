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
       FS_SYSINFO,       // LFX_HWMON_V1: statistik Luckfox untuk app HWmonitor (lihat FS_SYSINFO_LEN)
       FS_EXEC,          // LFX_TERM_V1: arg 1 = jalankan (data = perintah), 0 = baca output (off), 2 = stop.
                         //   balasan: off = 1 bila masih jalan, arg = exit code
       FS_BENCH,         // LFX_BENCH_V1: uji untuk Luckfox Score (arg = mode FB_*, off = parameter). Daemon lama membalas FS_EBADOP.
       FS_WWFEED,        // NYXWW_LFX_V1: wake word di Luckfox. data = 1280 sampel PCM 16 kHz mono int16 LE (80 ms) atau kosong (hanya tanya),
                         //   arg bit0 = reset penyangga. Balasan LANGSUNG (hitungan jalan di utas lain): off = skor langkah selesai terakhir
                         //   x1e6 (FS_SI_NONE = belum ada), arg = jumlah langkah selesai. FS_ENOENT = nyxww.bin tidak ada di folder layanan,
                         //   FS_EBADOP = daemon lama / dibangun tanpa -DLFX_WW_V1.
       FS_MAPRECT,       // MAPS_STREAM_V1: path = folder tile, arg = zoom, off = warna kosong, data = i32 x, i32 y, u16 w, u16 h
                         //   (piksel dunia). Balasan: w*h*2 byte RGB565 urutan kabel (maks FS_CHUNK), arg = jumlah tile ketemu.
       FS_HID };         // USBHID_V1: arg = 0 keyboard (/dev/hidg0, 8 byte), 1 mouse (/dev/hidg1, 4 byte); data = laporan berurutan.


// FS_BENCH (LFX_BENCH_V1). Tiap uji paling lama sekitar 0,4 detik (link S3 menunggu balasan maksimal 1 detik).
//   FB_RD   : balas off byte (maks FS_CHUNK) berpola tetap              -> kecepatan Luckfox -> S3
//   FB_WR   : data yang dikirim dibuang; balasan arg = dlen yang diterima -> kecepatan S3 -> Luckfox
//   FB_CPU  : loop integer off ms (10..400); balasan off = ribu iterasi, arg = mikrodetik terpakai
//   FB_RAM  : salin blok 128 KB bolak-balik off ms (10..400); balasan off = KB tersalin, arg = mikrodetik
//   FB_DISK : tulis + fsync lalu baca balik off KB (4..256) di folder layanan; balasan off = mikrodetik tulis, arg = mikrodetik baca
//             (file uji dihapus lagi; status FS_ENOSPC bila penyimpanan penuh)
#define FB_RD   0
#define FB_WR   1
#define FB_CPU  2
#define FB_RAM  3
#define FB_DISK 4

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

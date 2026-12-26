#pragma once
// vtx.h -- pengirim frame 320x200 lewat spidev. Include sekali saja (satu file .c).
// Pakai: vtx_open(...), lalu vtx_send(pixels, palet) tiap frame; tombol dari S3 ada di vtx_buttons.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <poll.h>
#include <time.h>
#include <sys/ioctl.h>
#include <linux/spi/spidev.h>
#include "vframe.h"
#include "rec.h"   // REC_LFX_V1: rekam layar + screenshot untuk semua program yang memakai vtx.h

static double now_s(void) {
  struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

// ---------- handshake lewat sysfs GPIO (edge rising + poll) ----------
static int hs_fd = -1;

static int write_file(const char* path, const char* s) {
  int fd = open(path, O_WRONLY);
  if (fd < 0) return -1;
  ssize_t r = write(fd, s, strlen(s));
  close(fd);
  return r < 0 ? -1 : 0;
}

static int hs_setup(int gpio) {
  char p[128], b[16];
  snprintf(p, sizeof p, "/sys/class/gpio/gpio%d", gpio);
  if (access(p, F_OK) != 0) {
    snprintf(b, sizeof b, "%d", gpio);
    if (write_file("/sys/class/gpio/export", b) < 0) {
      fprintf(stderr, "gagal export GPIO %d (sysfs GPIO tidak ada / pin dipakai driver lain): %s\n", gpio, strerror(errno));
      return -1;
    }
    usleep(150000);
  }
  snprintf(p, sizeof p, "/sys/class/gpio/gpio%d/direction", gpio);
  if (write_file(p, "in") < 0) { perror("direction"); return -1; }
  snprintf(p, sizeof p, "/sys/class/gpio/gpio%d/edge", gpio);
  if (write_file(p, "rising") < 0) { perror("edge"); return -1; }
  snprintf(p, sizeof p, "/sys/class/gpio/gpio%d/value", gpio);
  hs_fd = open(p, O_RDONLY);
  if (hs_fd < 0) { perror("value"); return -1; }
  return 0;
}

// 0 = HS tinggi, -1 = timeout, -2 = error
static int hs_wait(int timeout_ms) {
  struct pollfd pf;
  pf.fd = hs_fd; pf.events = POLLPRI | POLLERR; pf.revents = 0;
  for (;;) {
    char c = '0';
    lseek(hs_fd, 0, SEEK_SET);
    if (read(hs_fd, &c, 1) == 1 && c == '1') return 0;
    int r = poll(&pf, 1, timeout_ms);
    if (r == 0) return -1;
    if (r < 0 && errno != EINTR) return -2;
  }
}

static int      vtx_fd = -1;
static uint32_t vtx_hz;
static uint16_t vtx_seq, vtx_no;
static uint16_t vtx_buttons, vtx_s3_fps;
static uint32_t vtx_s3_drop;
static uint32_t vtx_rx_bad;   // LFX_BAD_V1: balasan S3 yang rusak
#define SL_T_AUDIO 'A'                   // VID_AUDIO_V1: Luckfox -> S3 (flags = nomor segmen)
static volatile uint32_t vtx_aud_clock;  // ms audio yang sudah diputar HP pada segmen ini
static volatile uint8_t  vtx_wpn;        // WPN_BTN_V1: bit0 = senjata sebelumnya, bit1 = berikutnya (HP: byte [18] paket INPUT)
static volatile uint8_t  vtx_aud_gen, vtx_aud_out;   // out: 0 = tanpa suara, 1 = TWS, 2 = speaker

// ---- Kemampuan (handshake dua arah; nilai HARUS sama dengan DOOM_LFX_CAPS / DOOM_LFX_FLAG_MOUSE di doom_renphone.ino) ----
//  S3 -> Luckfox : paket INPUT len>=12:  [8..9] dx geser-lihat (int16, piksel sejak paket INPUT sebelumnya), [10..11] caps
//  Luckfox -> S3 : header paket VIDEO, byte flags
#define VTX_CAP_SPARSE   1   // S3 boleh menerima frame yang melewati blok 12 baris tanpa perubahan (paket terakhir selalu dikirim)
#define VTX_CAP_MOUSE    2   // S3 mengirim dx
#define VTX_CAP_DUAL     8   // VID_RGB565_DUAL_V1: status (bukan kemampuan): HP sedang menggambar video di core kedua
#define VTX_CAP_RGB565   4   // VID_RGB565_V1: S3 bisa menampilkan paket video 16-bit
#define VTX_FLAG_MOUSE   1   // Luckfox memakai dx (S3 lalu berhenti mengirim panah kiri/kanan dari geseran)
#define VTX_REFRESH_FRAMES 60 // paksa kirim penuh tiap N frame supaya blok yang hilang di kabel pulih sendiri
static volatile uint16_t vtx_caps;      // kemampuan S3 terakhir yang terbaca (0 = S3 lama / belum tahu -> frame penuh)
static int32_t  vtx_mouse_y_acc;                     // MC_TOUCH_V1: geser vertikal
static volatile uint8_t  vtx_slot;                   // MC_TOUCH_V1: slot hotbar 1..6 (0 = tidak ada)
// MC_TOUCHMENU_V1: ketukan terakhir di layar HP (480x320). Paket INPUT len >= 26: [22..23] x, [24..25] = y (bit 0..9) | seq << 10.
// seq 1..63 naik tiap ketukan baru (0 = belum pernah). Pembaca membandingkan seq dengan nilai sebelumnya.
static volatile uint16_t vtx_tapx, vtx_tapy;
static volatile uint8_t  vtx_tapseq, vtx_tapcap;     // vtx_tapcap = 1 kalau HP mengirim len >= 26 (HP baru)
static int32_t  vtx_mouse_acc;          // piksel geser yang belum diambil engine (atomic)
static int      vtx_use_sparse = 1;     // -nosparse mematikan
static unsigned vtx_pkts, vtx_frames;   // statistik: paket terkirim / frame selesai

// LFX_PROF_V1: jumlah mikrodetik per tahap (akumulasi; dibaca vtx_prof_line sebagai selisih). Hanya thread pengirim yang menulis.
//  susun = vf_pack + sl_seal (CRC) + memcmp blok   tunggu-HS = hs_wait (sysfs + poll)   ioctl = transaksi spidev (kabel + driver)
//  sisa = memcpy prev + sl_open balasan.   HS-sudah-siap = persen paket yang HS-nya sudah tinggi saat kita tiba (<50 us tunggu):
//  tinggi -> S3 yang menunggu Luckfox; rendah -> Luckfox yang menunggu S3.
static unsigned vtx_p_n, vtx_p_pack, vtx_p_hs, vtx_p_ioc, vtx_p_post, vtx_p_ready, vtx_p_iocmax;

static int vtx_open(const char* dev, uint32_t hz, int hs_gpio) {
  uint8_t mode = 0, bpw = 8;
  sl_crc_init();
  vtx_hz = hz;
  vtx_fd = open(dev, O_RDWR);
  if (vtx_fd < 0) { perror(dev); return -1; }
  if (ioctl(vtx_fd, SPI_IOC_WR_MODE, &mode) < 0 || ioctl(vtx_fd, SPI_IOC_WR_BITS_PER_WORD, &bpw) < 0 ||
      ioctl(vtx_fd, SPI_IOC_WR_MAX_SPEED_HZ, &vtx_hz) < 0) { perror("spidev"); return -1; }
  return hs_setup(hs_gpio);
}

// 0 = frame terkirim, -1 = S3 tidak siap / SPI error (sisa blok dikirim lagi di frame berikutnya)
//
// Mode jarang (sparse): hanya blok yang berbeda dari yang TERAKHIR TERKIRIM yang dikirim; paket terakhir (palet + penanda
// frame) selalu dikirim. Syarat: S3 mengiklankan VTX_CAP_SPARSE. Layar HP menggambar tiap blok saat tiba dan menahan sisanya,
// jadi blok yang dilewati otomatis tetap. Palet baru baru dipakai HP setelah paket terakhir tiba, jadi saat palet berubah
// frame itu DAN frame berikutnya dikirim penuh (kalau tidak, blok tak berubah tertinggal berwarna palet lama).
static int vtx_send(const uint8_t* pix, const uint16_t* pal) {
  static uint8_t  tx[SL_FRAME], rx[SL_FRAME];
  static uint8_t  prev[VF_W * VF_H];
  static uint16_t prev_pal[256];
  static int      have_prev, full_left, since_full;
  vtx_no++;

  const int sparse = vtx_use_sparse && (vtx_caps & VTX_CAP_SPARSE);
  if (!have_prev || memcmp(pal, prev_pal, sizeof prev_pal) != 0) full_left = 2;
  int full = !sparse || full_left > 0 || ++since_full >= VTX_REFRESH_FRAMES;
  if (full) since_full = 0;
  if (full_left > 0) full_left--;

  for (int i = 0; i < VF_PKTS; i++) {
    const int y = i * VF_LINES, n = VF_H - y < VF_LINES ? VF_H - y : VF_LINES;
    const int last = (i == VF_PKTS - 1);
    if (!last && !full && memcmp(pix + y * VF_W, prev + y * VF_W, (size_t)n * VF_W) == 0) continue;

    const double tp0 = now_s();                                   // LFX_PROF_V1
    uint16_t len = vf_pack(tx + SL_HDR, vtx_no, i, pix, pal);
    sl_seal(tx, SL_T_VIDEO, VTX_FLAG_MOUSE | rec_flags(), ++vtx_seq, 0, len);   // REC_LFX_V1: bit1/bit2 = status rekam/foto
    const double tp1 = now_s();
    if (hs_wait(500) != 0) return -1;
    const double tp2 = now_s();
    struct spi_ioc_transfer tr;
    memset(&tr, 0, sizeof tr);
    tr.tx_buf = (unsigned long)tx; tr.rx_buf = (unsigned long)rx;
    tr.len = SL_FRAME; tr.speed_hz = vtx_hz; tr.bits_per_word = 8;
    if (ioctl(vtx_fd, SPI_IOC_MESSAGE(1), &tr) != SL_FRAME) return -1;
    const double tp3 = now_s();

    memcpy(prev + y * VF_W, pix + y * VF_W, (size_t)n * VF_W);   // blok ini sudah terkirim
    if (last) { memcpy(prev_pal, pal, sizeof prev_pal); have_prev = 1; }
    vtx_pkts++;

    sl_hdr_t h;
    const int ro = sl_open(rx, &h);
    if (ro != SL_OK) vtx_rx_bad++;                              // LFX_BAD_V1
    if (ro == SL_OK && h.type == SL_T_INPUT && h.len >= 8) {
      vtx_buttons = sl_get16(rx + SL_HDR);
      vtx_s3_fps  = sl_get16(rx + SL_HDR + 2);
      vtx_s3_drop = sl_get32(rx + SL_HDR + 4);
      if (h.len >= 12) {
        __atomic_fetch_add(&vtx_mouse_acc, (int32_t)(int16_t)sl_get16(rx + SL_HDR + 8), __ATOMIC_RELAXED);
        vtx_caps = sl_get16(rx + SL_HDR + 10);
      } else vtx_caps = 0;                                         // S3 lama: selalu frame penuh, tanpa mouse
      if (h.len >= 22) { vtx_slot = rx[SL_HDR + 19]; __atomic_fetch_add(&vtx_mouse_y_acc, (int32_t)(int16_t)sl_get16(rx + SL_HDR + 20), __ATOMIC_RELAXED); }
      if (h.len >= 26) { vtx_tapx = sl_get16(rx + SL_HDR + 22); const uint16_t tv = sl_get16(rx + SL_HDR + 24); vtx_tapy = tv & 0x3FF; vtx_tapcap = 1; __atomic_store_n(&vtx_tapseq, (uint8_t)(tv >> 10), __ATOMIC_RELEASE); }   // MC_TOUCHMENU_V1
      if (h.len >= 20) { vtx_aud_clock = sl_get32(rx + SL_HDR + 12); vtx_aud_gen = rx[SL_HDR + 16]; vtx_aud_out = rx[SL_HDR + 17]; vtx_wpn = rx[SL_HDR + 18]; rec_ctl(vtx_wpn); }   // REC_LFX_V1
#ifdef VTX_RX_HOOK                                               // WEB_LFX_V1: webview.c membaca potongan halaman di ekor frame INPUT. Program lain tidak mendefinisikannya.
      VTX_RX_HOOK(rx + SL_HDR, h.len);
#endif
    }
    {                                                              // LFX_PROF_V1
      const double tp4 = now_s();
      const unsigned ioc = (unsigned)((tp3 - tp2) * 1e6);
      vtx_p_pack += (unsigned)((tp1 - tp0) * 1e6); vtx_p_hs += (unsigned)((tp2 - tp1) * 1e6);
      vtx_p_ioc += ioc; vtx_p_post += (unsigned)((tp4 - tp3) * 1e6);
      if ((tp2 - tp1) < 50e-6) vtx_p_ready++;
      if (ioc > vtx_p_iocmax) vtx_p_iocmax = ioc;
      vtx_p_n++;
    }
  }
  vtx_frames++;
  rec_frame(pix, pal);                                             // REC_LFX_V1: frame lengkap terakhir (hanya bekerja saat merekam / minta foto)
  return 0;
}

// LFX_SND_V1: satu paket audio PCM mono s16 ke HP. Hanya dari thread pengirim, sesudah vtx_send (satu jalur SPI).
// EMU_SND_V1: fmt 1 = 11025 Hz (Doom), fmt 2 = 22050 Hz (emulator GBA/NES).
static int vtx_send_pcm_fmt(const int16_t* pcm, int n, uint8_t fmt) {
  static uint8_t tx[SL_FRAME], rx[SL_FRAME];
  if (n <= 0 || n > (SL_PAYLOAD - 2) / 2) return -1;
  tx[SL_HDR] = 0; tx[SL_HDR + 1] = fmt;                        // [0] bit0 jeda, [1] 1 = PCM s16 mono 11025 Hz, 2 = 22050 Hz
  memcpy(tx + SL_HDR + 2, pcm, (size_t)n * 2);
  sl_seal(tx, SL_T_AUDIO, 1, ++vtx_seq, 0, (uint16_t)(2 + n * 2));
  if (hs_wait(200) != 0) return -1;
  struct spi_ioc_transfer tr; memset(&tr, 0, sizeof tr);
  tr.tx_buf = (unsigned long)tx; tr.rx_buf = (unsigned long)rx;
  tr.len = SL_FRAME; tr.speed_hz = vtx_hz; tr.bits_per_word = 8;
  if (ioctl(vtx_fd, SPI_IOC_MESSAGE(1), &tr) != SL_FRAME) return -1;
  sl_hdr_t h;
  if (sl_open(rx, &h) == SL_OK && h.type == SL_T_INPUT && h.len >= 20) {
    vtx_buttons = sl_get16(rx + SL_HDR); vtx_s3_fps = sl_get16(rx + SL_HDR + 2);
    __atomic_fetch_add(&vtx_mouse_acc, (int32_t)(int16_t)sl_get16(rx + SL_HDR + 8), __ATOMIC_RELAXED);
    vtx_aud_out = rx[SL_HDR + 17]; vtx_wpn = rx[SL_HDR + 18]; rec_ctl(vtx_wpn);   // REC_LFX_V1
  }
  rec_audio(pcm, n, fmt);                                          // REC_LFX_V1
  return 0;
}
static int vtx_send_pcm(const int16_t* pcm, int n) { return vtx_send_pcm_fmt(pcm, n, 1); }   // Doom: 11025 Hz

// LFX_PROF_V1: satu baris rata-rata per paket sejak panggilan terakhir. 0 = belum ada paket baru (b tidak diisi).
static int vtx_prof_line(char* b, size_t cap) {
  static unsigned on, opack, ohs, oioc, opost, oready;
  const unsigned n = vtx_p_n - on;
  if (!n) return 0;
  const unsigned wire = (unsigned)(SL_FRAME * 8.0 / (vtx_hz ? vtx_hz : 1) * 1e6);   // waktu murni di kabel
  snprintf(b, cap, "prof/paket (us): susun=%u tunggu-HS=%u ioctl=%u (kabel %u, maks %u) sisa=%u  HS-sudah-siap=%u%%",
           (vtx_p_pack - opack) / n, (vtx_p_hs - ohs) / n, (vtx_p_ioc - oioc) / n, wire, vtx_p_iocmax,
           (vtx_p_post - opost) / n, (unsigned)((unsigned long long)(vtx_p_ready - oready) * 100 / n));
  on = vtx_p_n; opack = vtx_p_pack; ohs = vtx_p_hs; oioc = vtx_p_ioc; opost = vtx_p_post; oready = vtx_p_ready; vtx_p_iocmax = 0;
  return 1;
}

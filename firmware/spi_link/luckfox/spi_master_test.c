// ============================================================
//  spi_master_test.c -- Luckfox (Linux, spidev) sebagai SPI MASTER
//  Tes link ke ESP32-S3 slave (s3_link_test.ino): kirim N frame 4096 B,
//  verifikasi frame balasan, hitung error & throughput.
//
//  Pakai:  ./spi_master_test -g <nomor-gpio-HS> [-d /dev/spidev0.0] [-s 10000000] [-n 5000] [-m 0]
//  Nomor GPIO sysfs Rockchip = bank*32 + grup*8 + pin   (A=0, B=1, C=2, D=3)
//     contoh GPIO1_C6 = 1*32 + 2*8 + 6 = 54
//  Build:  make            (lokal)  |  make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static
// ============================================================
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <poll.h>
#include <time.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <linux/spi/spidev.h>
#include "splink.h"

static volatile sig_atomic_t g_stop = 0;
static void on_sig(int s) { (void)s; g_stop = 1; }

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

static void usage(const char* a) {
  fprintf(stderr, "pakai: %s -g <gpio HS> [-d dev=/dev/spidev0.0] [-s hz=10000000] [-n frame=5000] [-m mode=0]\n", a);
}

int main(int argc, char** argv) {
  const char* dev = "/dev/spidev0.0";
  uint32_t speed = 10000000;
  long nframes = 5000;
  int gpio = -1, mode = 0, opt;
  while ((opt = getopt(argc, argv, "d:s:g:n:m:h")) != -1) {
    switch (opt) {
      case 'd': dev = optarg; break;
      case 's': speed = (uint32_t)strtoul(optarg, NULL, 0); break;
      case 'g': gpio = atoi(optarg); break;
      case 'n': nframes = atol(optarg); break;
      case 'm': mode = atoi(optarg); break;
      default: usage(argv[0]); return 2;
    }
  }
  if (gpio < 0) { usage(argv[0]); return 2; }
  signal(SIGINT, on_sig);
  sl_crc_init();

  int fd = open(dev, O_RDWR);
  if (fd < 0) { fprintf(stderr, "buka %s gagal: %s (SPI sudah di-enable? lihat README)\n", dev, strerror(errno)); return 1; }
  uint8_t m8 = (uint8_t)mode, bpw = 8;
  if (ioctl(fd, SPI_IOC_WR_MODE, &m8) < 0 || ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bpw) < 0 ||
      ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed) < 0) { perror("konfigurasi spidev"); return 1; }
  if (hs_setup(gpio) < 0) return 1;

  uint8_t* tx = (uint8_t*)calloc(1, SL_FRAME);
  uint8_t* rx = (uint8_t*)calloc(1, SL_FRAME);
  if (!tx || !rx) { fprintf(stderr, "malloc gagal\n"); return 1; }

  printf("master: %s  %u Hz  mode %d  HS=gpio%d  frame=%d B  N=%ld\n", dev, speed, mode, gpio, SL_FRAME, nframes);

  long ok = 0, e_sof = 0, e_len = 0, e_crc = 0, e_gap = 0, e_ack = 0, e_xfer = 0, e_hs = 0;
  uint64_t bytes_ok = 0;
  int have_rx = 0; uint16_t last_rx = 0;
  double t0 = now_s(), tp = t0;
  long k;

  for (k = 0; k < nframes && !g_stop; k++) {
    uint16_t seq = (uint16_t)(k + 1);
    sl_fill_pattern(tx + SL_HDR, SL_PAYLOAD, seq, 'M');
    sl_seal(tx, SL_T_TEST, 0, seq, have_rx ? last_rx : 0, SL_PAYLOAD);

    int w = hs_wait(500);
    if (w != 0) { e_hs++; if (e_hs >= 5) { fprintf(stderr, "HS tidak pernah naik (slave tidak siap / kabel HS?). berhenti.\n"); break; } k--; continue; }

    struct spi_ioc_transfer tr;
    memset(&tr, 0, sizeof tr);
    tr.tx_buf = (unsigned long)tx; tr.rx_buf = (unsigned long)rx;
    tr.len = SL_FRAME; tr.speed_hz = speed; tr.bits_per_word = 8;
    if (ioctl(fd, SPI_IOC_MESSAGE(1), &tr) != SL_FRAME) { e_xfer++; perror("SPI_IOC_MESSAGE"); if (e_xfer >= 5) break; k--; continue; }

    sl_hdr_t h;
    int r = sl_open(rx, &h);
    if (r == SL_E_SOF) e_sof++;
    else if (r == SL_E_LEN) e_len++;
    else if (r == SL_E_CRC) e_crc++;
    else if (h.type == SL_T_TEST) {
      ok++; bytes_ok += h.len;
      if (have_rx && (uint16_t)(h.seq - last_rx) != 1) e_gap++;
      if (k >= 2 && h.ack != (uint16_t)(seq - 1)) e_ack++;      // ack slave telat satu transaksi
      last_rx = h.seq; have_rx = 1;
    }

    double t = now_s();
    if (t - tp >= 1.0) {
      printf("[%6.1fs] frame=%ld ok=%ld sof=%ld len=%ld crc=%ld gap=%ld ack=%ld xfer=%ld hs=%ld\n",
             t - t0, k + 1, ok, e_sof, e_len, e_crc, e_gap, e_ack, e_xfer, e_hs);
      tp = t;
    }
  }

  double dt = now_s() - t0;
  long errs = e_sof + e_len + e_crc + e_gap + e_ack + e_xfer + e_hs;
  double mbs = dt > 0 ? (double)bytes_ok / dt / 1048576.0 : 0;
  printf("\n=== RINGKASAN ===\nframe dikirim : %ld\nframe valid   : %ld\nerror         : sof=%ld len=%ld crc=%ld gap=%ld ack=%ld xfer=%ld hs=%ld\n",
         k, ok, e_sof, e_len, e_crc, e_gap, e_ack, e_xfer, e_hs);
  printf("waktu         : %.2f s\nthroughput    : %.2f MB/s payload per arah (%.0f frame/s)\nclock         : %u Hz (teoretis %.2f MB/s mentah)\n",
         dt, mbs, dt > 0 ? (double)ok / dt : 0, speed, speed / 8.0 / 1048576.0);
  printf("HASIL         : %s\n", errs == 0 ? "LULUS" : "ADA ERROR - turunkan clock / periksa kabel");
  close(fd); free(tx); free(rx);
  return errs == 0 ? 0 : 1;
}

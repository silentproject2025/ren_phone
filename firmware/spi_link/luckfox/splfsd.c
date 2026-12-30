// ============================================================
//  splfsd.c -- daemon file di Luckfox (SPI master) untuk Accretion v3
//  Pakai:  ./splfsd -g 54 [-a 55] [-r /userdata/accretion] [-s 40000000] [-d /dev/spidev0.0]
//    -g GPIO HS (S3 siap transaksi)   -a GPIO ATTN (S3 punya permintaan, opsional)
//    -r folder yang dilayani (nanti tinggal diarahkan ke kartu SD)
// ============================================================
#define _GNU_SOURCE
#include <stdlib.h>
#include <stdint.h>
#include <poll.h>
#include <getopt.h>
#include <sys/ioctl.h>
#include <linux/spi/spidev.h>
#include <sys/reboot.h>
#include <dirent.h>
#include "splfs_server.h"

typedef struct { int fd; } gpio_t;

static int put_file(const char* p, const char* s) {
  int fd = open(p, O_WRONLY);
  if (fd < 0) return -1;
  ssize_t n = write(fd, s, strlen(s));
  close(fd);
  return n < 0 ? -1 : 0;
}
static int gpio_in(int num, gpio_t* g) {
  char p[96], b[16];
  snprintf(p, sizeof p, "/sys/class/gpio/gpio%d", num);
  if (access(p, F_OK) != 0) {
    snprintf(b, sizeof b, "%d", num);
    if (put_file("/sys/class/gpio/export", b) != 0) return -1;
    usleep(150000);
  }
  snprintf(p, sizeof p, "/sys/class/gpio/gpio%d/direction", num);
  if (put_file(p, "in") != 0) return -1;
  snprintf(p, sizeof p, "/sys/class/gpio/gpio%d/edge", num);
  if (put_file(p, "rising") != 0) return -1;
  snprintf(p, sizeof p, "/sys/class/gpio/gpio%d/value", num);
  g->fd = open(p, O_RDONLY);
  return g->fd < 0 ? -1 : 0;
}
// 1 = tinggi, 0 = masih rendah setelah timeout
static int gpio_wait_high(gpio_t* g, int ms) {
  char c = '0';
  if (pread(g->fd, &c, 1, 0) == 1 && c == '1') return 1;
  struct pollfd pf = { .fd = g->fd, .events = POLLPRI | POLLERR };
  poll(&pf, 1, ms);
  return pread(g->fd, &c, 1, 0) == 1 && c == '1';
}

// LEDOFF_V1: halt tidak memutus daya, jadi GPIO LED tetap di kondisi terakhir. Matikan semua LED dulu.
static void leds_off(void) {
  DIR* d = opendir("/sys/class/leds");
  if (!d) return;
  struct dirent* e;
  while ((e = readdir(d)) != NULL) {
    if (e->d_name[0] == '.') continue;
    const char* item[2] = { "trigger", "brightness" };   // trigger dulu, supaya tidak menyalakan lagi
    const char* val[2]  = { "none", "0" };
    for (int i = 0; i < 2; i++) {
      char f[400];
      snprintf(f, sizeof f, "/sys/class/leds/%s/%s", e->d_name, item[i]);
      int fd = open(f, O_WRONLY);
      if (fd < 0) continue;
      if (write(fd, val[i], strlen(val[i])) < 0) perror(f);
      close(fd);
    }
  }
  closedir(d);
}

// LFX_POWER_V1: dipanggil setelah balasan FS_POWEROFF terkirim. Tidak kembali.
static void do_poweroff(void) {
  printf("splfsd: S3 minta shutdown -> sync + halt\n");
  fflush(stdout);
  sync();
  { // SAFEWRITE_V1: tanda shutdown bersih -> boot berikutnya tidak perlu fsck
    const char* m = getenv("BASE"); char f[300];
    snprintf(f, sizeof f, "%s/clean", m ? m : "/userdata");
    int fd = open(f, O_WRONLY | O_CREAT, 0644);
    if (fd >= 0) { fsync(fd); close(fd); }
  }
  { // USBEJECT_V1: kosongkan flashdisk dulu supaya SD bisa di-unmount saat halt
    const char* m = getenv("BASE"); char c[320];
    snprintf(c, sizeof c, "sh %s/usbmode.sh eject >/dev/null 2>&1; sync", m ? m : "/userdata");
    if (system(c)) {}
  }
  // Urutan: halt (ada di semua busybox), lalu poweroff, lalu panggilan sistem langsung (tanpa unmount rapi).
  // USBHALT_V1: script shutdown nyangkut di board ini; halt langsung ke kernel setelah SD aman.
  sync();
  if (system("grep -q ' /mnt/sdcard ' /proc/mounts") == 0 &&
      system("umount /mnt/sdcard 2>/dev/null || mount -o remount,ro /mnt/sdcard 2>/dev/null") != 0) {
    const char* m = getenv("BASE"); char f[300];
    snprintf(f, sizeof f, "%s/clean", m ? m : "/userdata");
    unlink(f);                           // SD tidak terlepas rapi -> biarkan boot berikutnya memeriksa
  }
  sync();
  leds_off();                            // LEDOFF_V1
  reboot(RB_HALT_SYSTEM);
  for (;;) sleep(60);                    // jangan keluar: pembungkus S99splfsd akan menjalankan daemon lagi
}

int main(int argc, char** argv) {
  const char *dev = "/dev/spidev0.0", *root = "/userdata/accretion";
  uint32_t speed = 40000000;
  int hs_num = -1, attn_num = -1, opt;
  while ((opt = getopt(argc, argv, "d:r:s:g:a:")) != -1) {
    switch (opt) {
      case 'd': dev = optarg; break;
      case 'r': root = optarg; break;
      case 's': speed = (uint32_t)strtoul(optarg, NULL, 0); break;
      case 'g': hs_num = atoi(optarg); break;
      case 'a': attn_num = atoi(optarg); break;
      default: return 2;
    }
  }
  if (hs_num < 0) { fprintf(stderr, "pakai: %s -g <gpio HS> [-a <gpio ATTN>] [-r folder] [-s hz]\n", argv[0]); return 2; }
  setvbuf(stdout, NULL, _IOLBF, 0);
  if (mkdir(root, 0755) != 0 && errno != EEXIST) { perror(root); return 1; }

  int fd = open(dev, O_RDWR);
  uint8_t mode = 0, bpw = 8;
  if (fd < 0 || ioctl(fd, SPI_IOC_WR_MODE, &mode) < 0 || ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bpw) < 0 ||
      ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed) < 0) { perror(dev); return 1; }
  gpio_t hs, attn = { -1 };
  if (gpio_in(hs_num, &hs) != 0) { perror("gpio HS"); return 1; }
  if (attn_num >= 0 && gpio_in(attn_num, &attn) != 0) { perror("gpio ATTN"); return 1; }

  static uint8_t tx[SL_FRAME], rx[SL_FRAME];
  static fs_cache_t cache;
  uint16_t seq = 0, pend = 0;            // pend = panjang balasan yang belum terkirim
  unsigned long served = 0, bad = 0;
  printf("splfsd: root=%s spi=%u Hz HS=%d ATTN=%d\n", root, speed, hs_num, attn_num);

  for (;;) {
    if (attn.fd >= 0 && !pend && !gpio_wait_high(&attn, 1000)) continue;
    if (!gpio_wait_high(&hs, 100)) continue;

    if (pend) { memcpy(tx + SL_HDR, cache.rsp, pend); sl_seal(tx, SL_T_RSP, 0, ++seq, 0, pend); }
    else sl_seal(tx, SL_T_NOP, 0, ++seq, 0, 0);

    struct spi_ioc_transfer t;
    memset(&t, 0, sizeof t);
    t.tx_buf = (unsigned long)tx; t.rx_buf = (unsigned long)rx;
    t.len = SL_FRAME; t.speed_hz = speed; t.bits_per_word = 8;
    if (ioctl(fd, SPI_IOC_MESSAGE(1), &t) != SL_FRAME) { perror("spi"); usleep(100000); continue; }
    int shipped = pend;
    pend = 0;
    if (shipped && fs_poweroff_pending) do_poweroff();   // balasan OK sudah sampai di S3

    sl_hdr_t h;
    if (sl_open(rx, &h) != SL_OK) { bad++; continue; }   // S3 akan mengulang
    if (h.type == SL_T_REQ && h.len >= FS_HDR) {
      pend = fs_serve_cached(&cache, root, rx + SL_HDR, h.len);
      if (++served % 100 == 0) printf("permintaan=%lu frame_rusak=%lu\n", served, bad);
    }
  }
}

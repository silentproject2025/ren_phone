#!/usr/bin/env python3
# apply_tgl_release.py (TGL_LFX_V1): demo TinyGL untuk Luckfox, dibangun CI dan dipasang lewat Update > Luckfox.
# Jalankan dari root repo:  python3 apply_tgl_release.py
# Membuat firmware/spi_link/tgl_demo/ (tgl_demo.c, Makefile, README.md, .gitignore) dan mengubah 3 berkas:
# release-luckfox.yml (clone TinyGL + build + rilis), updater.sh (pasang tgl di $ROOT/.bin), ota_check_renphone.ino (item Update Luckfox).
import sys, os

MARK = "TGL_LFX_V1"

def patch(path, pairs):
    s = open(path, encoding="utf-8").read()
    if MARK in s:
        print("lewati (sudah dipatch):", path); return
    for old, new in pairs:
        n = s.count(old)
        if n != 1:
            sys.exit("GAGAL %s: potongan ditemukan %d kali (harus 1):\n%s" % (path, n, old[:160]))
        s = s.replace(old, new)
    open(path, "w", encoding="utf-8").write(s)
    print("ok:", path)

for f in ("firmware/spi_link/accretion_mc/luckfox/mc.c", ".github/workflows/release-luckfox.yml",
          "firmware/spi_link/luckfox/updater.sh", "firmware/phone/ota_check_renphone.ino",
          "firmware/spi_link/accretion_doom/luckfox/vtx.h"):
    if not os.path.exists(f):
        sys.exit("berkas tidak ada: %s (jalankan dari root repo; apply_mc_release.py harus sudah diterapkan)" % f)

# ---- berkas baru ----
d = "firmware/spi_link/tgl_demo"
os.makedirs(d, exist_ok=True)
files = {
    "tgl_demo.c": r"""// tgl_demo.c -- kubus 3D berputar dengan TinyGL, tampil di ESP32-S3 lewat SPI link yang sama dengan DOOM/mc.
// TinyGL render ke RGB565 (CPU), lalu diubah ke 8-bit berpalet tetap (RGB332) karena link menerima 320x200 x 256 warna.
// Cross: make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static TGL=/jalur/ke/tinygl
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <math.h>
#include "vtx.h"
#include <GL/gl.h>
#include "zbuffer.h"

#if TGL_FEATURE_RENDER_BITS != 16
#error "tgl_demo butuh TGL_FEATURE_RENDER_BITS=16 (Makefile memberinya lewat -D)"
#endif

#define W VF_W
#define H VF_H

static uint8_t  pix[W * H];
static uint16_t pal[256];
static uint8_t  lut_r[32], lut_g[64], lut_b[32];

static void build_pal(void) {                         // palet tetap RGB332 -> RGB565 (sama format dengan pal565 di mc_core.h)
  for (int i = 0; i < 256; i++) {
    int r = (i >> 5) & 7, g = (i >> 2) & 7, b = i & 3;
    pal[i] = (uint16_t)(((r * 31 / 7) << 11) | ((g * 63 / 7) << 5) | (b * 31 / 3));
  }
  for (int i = 0; i < 32; i++) { lut_r[i] = (uint8_t)((i >> 2) << 5); lut_b[i] = (uint8_t)(i >> 3); }
  for (int i = 0; i < 64; i++) lut_g[i] = (uint8_t)((i >> 3) << 2);
}

static void cube(void) {
  static const float n[6][3] = {{0,0,1},{0,0,-1},{1,0,0},{-1,0,0},{0,1,0},{0,-1,0}};
  static const float v[8][3] = {{-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1},{-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1}};
  static const int f[6][4] = {{0,1,2,3},{5,4,7,6},{1,5,6,2},{4,0,3,7},{3,2,6,7},{4,5,1,0}};
  static const float col[6][3] = {{1,.3f,.3f},{.3f,1,.3f},{.3f,.5f,1},{1,1,.3f},{1,.3f,1},{.3f,1,1}};
  glBegin(GL_QUADS);
  for (int i = 0; i < 6; i++) {
    glColor3f(col[i][0], col[i][1], col[i][2]);
    glNormal3f(n[i][0], n[i][1], n[i][2]);
    for (int j = 0; j < 4; j++) glVertex3f(v[f[i][j]][0], v[f[i][j]][1], v[f[i][j]][2]);
  }
  glEnd();
}

int main(int argc, char** argv) {
  const char* dev = "/dev/spidev0.0"; uint32_t hz = 40000000; int gpio = 54;
  for (int i = 1; i + 1 < argc; i++) {
    if (!strcmp(argv[i], "-hs")) gpio = atoi(argv[i + 1]);
    else if (!strcmp(argv[i], "-spihz")) hz = (uint32_t)strtoul(argv[i + 1], NULL, 0);
    else if (!strcmp(argv[i], "-spidev")) dev = argv[i + 1];
  }
  build_pal();

  // --- TinyGL ---
  // Fork C-Chads:  ZB_open(W, H, ZB_MODE_5R6G5B, 0)
  // TinyGL asli Bellard: ZB_open(W, H, ZB_MODE_5R6G5B, 0, NULL, NULL, NULL)
#ifdef TGL_BELLARD
  ZBuffer* zb = ZB_open(W, H, ZB_MODE_5R6G5B, 0, NULL, NULL, NULL);
#else
  ZBuffer* zb = ZB_open(W, H, ZB_MODE_5R6G5B, 0);
#endif
  if (!zb) { fprintf(stderr, "ZB_open gagal\n"); return 1; }
  glInit(zb);
  glViewport(0, 0, W, H);
  glMatrixMode(GL_PROJECTION); glLoadIdentity(); glFrustum(-0.8, 0.8, -0.5, 0.5, 1.0, 20.0);
  glMatrixMode(GL_MODELVIEW);
  glEnable(GL_DEPTH_TEST); glEnable(GL_CULL_FACE); glShadeModel(GL_SMOOTH);
  glEnable(GL_LIGHTING); glEnable(GL_LIGHT0); glEnable(GL_COLOR_MATERIAL);
  { GLfloat pos[4] = {2, 3, 4, 0}, amb[4] = {.25f, .25f, .25f, 1}; glLightfv(GL_LIGHT0, GL_POSITION, pos); glLightfv(GL_LIGHT0, GL_AMBIENT, amb); }
  glClearColor(0.05f, 0.05f, 0.12f, 1);

  if (vtx_open(dev, hz, gpio) < 0) { fprintf(stderr, "link SPI gagal dibuka\n"); return 1; }

  double t_stat = now_s(), t_ok = t_stat, rd_acc = 0; unsigned n = 0, ok = 0, fail = 0;
  float ang = 0;
  for (;;) {
    if (vtx_buttons & BTN_QUIT) break;
    const double t0 = now_s();

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glLoadIdentity(); glTranslatef(0, 0, -5); glRotatef(ang, 1, 1, 0); glRotatef(ang * 0.6f, 0, 0, 1);
    cube();
    ang += 1.5f; if (ang > 3600) ang -= 3600;

    const unsigned short* src = (const unsigned short*)zb->pbuf;   // RGB565, pitch = W piksel
    for (int i = 0; i < W * H; i++) {
      unsigned p = src[i];
      pix[i] = (uint8_t)(lut_r[p >> 11] | lut_g[(p >> 5) & 63] | lut_b[p & 31]);
    }
    rd_acc += now_s() - t0; n++;

    if (vtx_send(pix, pal) == 0) { ok++; t_ok = now_s(); } else fail++;
    if (now_s() - t_ok > 4.0) { fprintf(stderr, "link ke S3 putus\n"); break; }

    const double t1 = now_s();
    if (t1 - t_stat >= 2.0) {
      printf("render+konversi=%.1f ms  kirim=%.1f fps  gagal=%u  S3 tampil=%u fps\n", rd_acc / n * 1000.0, ok / (t1 - t_stat), fail, vtx_s3_fps);
      fflush(stdout); t_stat = t1; rd_acc = 0; n = 0; ok = 0;
    }
  }
  ZB_close(zb);
  return 0;
}
""",
    "Makefile": r"""# TGL_LFX_V1. Source TinyGL diambil CI ke ./tinygl (git clone, tidak disimpan di repo). Lokal: git clone --depth 1 https://github.com/C-Chads/tinygl tinygl
# Cross: make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static     (TinyGL asli Bellard: CFLAGS_EXTRA=-DTGL_BELLARD)
CC ?= gcc
TGL ?= tinygl
CFLAGS = -O3 -Wall -Wno-unused-function -Wno-misleading-indentation -fno-strict-aliasing -DTGL_FEATURE_RENDER_BITS=16 -I../accretion_doom/luckfox -I$(TGL)/include -I$(TGL)/src $(CFLAGS_EXTRA)
SRCS = tgl_demo.c $(wildcard $(TGL)/src/*.c)

tgl: $(SRCS)
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(LDFLAGS) -lm -lpthread
clean:
	rm -f tgl
""",
    "README.md": r"""# tgl: demo TinyGL di Luckfox (TGL_LFX_V1)

Kubus 3D berputar (lighting + z-buffer) dirender TinyGL di CPU Luckfox, diubah ke palet RGB332, tampil di ESP32-S3 lewat SPI link yang sama dengan DOOM / mc.

## Pasang lewat HP
Jalankan workflow *Release Luckfox* (CI meng-clone TinyGL dan membangun `tgl`), lalu **Update > Luckfox** di HP. `tgl` terpasang di `<folder SD>/.bin/tgl`.
Kalau langkah build tgl di CI gagal, rilis lain tetap jalan dan `tgl` tidak muncul di Update.

## Jalankan (SD sering tanpa izin eksekusi, jadi salin dulu)
    /etc/init.d/S99splfsd stop
    cp <folder SD>/.bin/tgl /tmp/tgl && chmod +x /tmp/tgl && cd /tmp && ./tgl -hs 54
Opsi: `-hs N` (GPIO handshake), `-spihz`, `-spidev`. Keluar: tombol QUIT dari HP, atau stop prosesnya. Log tiap 2 detik: `render+konversi=.. ms`, `kirim=.. fps`.
""",
    ".gitignore": r"""tinygl/
tgl
""",
}
for name, body in files.items():
    with open(os.path.join(d, name), "w", encoding="utf-8", newline="\n") as fh:
        fh.write(body)
    print("tulis:", os.path.join(d, name))

# ---- CI ----
patch(".github/workflows/release-luckfox.yml", [
  ('"firmware/spi_link/accretion_mc/**", ',
   '"firmware/spi_link/accretion_mc/**", "firmware/spi_link/tgl_demo/**", '),
  ('          cp firmware/spi_link/accretion_mc/luckfox/mc out/\n',
   '          cp firmware/spi_link/accretion_mc/luckfox/mc out/\n'
   '      - name: Build tgl (demo TinyGL; boleh gagal, tidak menahan rilis lain)   # TGL_LFX_V1\n'
   '        continue-on-error: true\n'
   '        run: |\n'
   '          rm -rf firmware/spi_link/tgl_demo/tinygl\n'
   '          git clone --depth 1 https://github.com/C-Chads/tinygl firmware/spi_link/tgl_demo/tinygl\n'
   '          make -C firmware/spi_link/tgl_demo clean\n'
   '          make -C firmware/spi_link/tgl_demo CC=arm-linux-gnueabihf-gcc LDFLAGS=-static\n'
   '          cp firmware/spi_link/tgl_demo/tgl out/\n'),
  ('          if [ -f out/mc ]; then arm-linux-gnueabihf-strip out/mc || rm -f out/mc; fi   # MC_LFX_V1: binary rusak dibuang\n',
   '          if [ -f out/mc ]; then arm-linux-gnueabihf-strip out/mc || rm -f out/mc; fi   # MC_LFX_V1: binary rusak dibuang\n'
   '          if [ -f out/tgl ]; then arm-linux-gnueabihf-strip out/tgl || rm -f out/tgl; fi   # TGL_LFX_V1: binary rusak dibuang\n'),
  ('doom:doom mc:mc rgatest:rga_test', 'doom:doom mc:mc tgl:tgl rgatest:rga_test'),
])

# ---- updater di Luckfox: tgl di $ROOT/.bin (seperti mc) ----
patch("firmware/spi_link/luckfox/updater.sh", [
  ('emugba|emunes|vid|ffmpeg|mc) echo "$ROOT/.bin/$1" ;;',
   'emugba|emunes|vid|ffmpeg|mc|tgl) echo "$ROOT/.bin/$1" ;;   # TGL_LFX_V1'),
  ('for n in updater splfsd conf doom mc rgatest',
   'for n in updater splfsd conf doom mc tgl rgatest'),
  ('doom|mc|wpprep|rgatest|mapsrender|emugba|emunes|vid|ffmpeg)',
   'doom|mc|tgl|wpprep|rgatest|mapsrender|emugba|emunes|vid|ffmpeg)'),
  ('if [ "$name" = doom ] || [ "$name" = mc ] ||',
   'if [ "$name" = doom ] || [ "$name" = mc ] || [ "$name" = tgl ] ||'),
])

# ---- firmware HP: item Update Luckfox ----
patch("firmware/phone/ota_check_renphone.ino", [
  ('  { "mc",      "mc",          "", 0 },   // MC_LFX_V1: Minecraft clone\n',
   '  { "mc",      "mc",          "", 0 },   // MC_LFX_V1: Minecraft clone\n'
   '  { "tgl",     "tgl",         "", 0 },   // TGL_LFX_V1: demo TinyGL\n'),
  ('!strcmp(it.name, "mc") ||',
   '!strcmp(it.name, "mc") || !strcmp(it.name, "tgl") ||'),
  ('strcmp(it.name, "mc") == 0 ||',
   'strcmp(it.name, "mc") == 0 || strcmp(it.name, "tgl") == 0 ||'),
])
print("selesai")

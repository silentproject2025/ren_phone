#!/usr/bin/env python3
# RGA_OTA_V1: tes RGA dipasang lewat update Luckfox dari HP. Jalankan dari root repo ren_phone.
import os, sys
U = "firmware/spi_link/luckfox/updater.sh"
F = "firmware/phone/ota_check_renphone.ino"
W = ".github/workflows/release-luckfox.yml"
C = "CHANGELOG.md"
src = {f: open(f, encoding="utf-8", newline="").read() for f in (U, F, W, C)}
if "rgatest" in src[U]:
    sys.exit("Patch sudah terpasang.")

def rep(f, old, new):
    nl = "\r\n" if "\r\n" in src[f] else "\n"
    old, new = old.replace("\n", nl), new.replace("\n", nl)
    if src[f].count(old) != 1:
        sys.exit("GAGAL, tidak ada file yang diubah. Teks tidak cocok di %s:\n%s" % (f, old))
    src[f] = src[f].replace(old, new)

CPP = r'''// RGA_TEST_V1: resize 1280x960 -> 480x320 (RGB565), RGA vs CPU.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include "im2d.hpp"
#include "rga.h"

static double ms() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

// CPU: rata-rata kotak (setara kualitas pengecilan yang layak)
static void cpuBox(const uint16_t* s, int sw, int sh, uint16_t* d, int dw, int dh) {
  for (int y = 0; y < dh; y++) {
    const int y0 = y * sh / dh, y1 = (y + 1) * sh / dh;
    for (int x = 0; x < dw; x++) {
      const int x0 = x * sw / dw, x1 = (x + 1) * sw / dw;
      unsigned r = 0, g = 0, b = 0, n = 0;
      for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) {
        const uint16_t p = s[j * sw + i];
        r += p >> 11; g += (p >> 5) & 63; b += p & 31; n++;
      }
      d[y * dw + x] = (uint16_t)(((r / n) << 11) | ((g / n) << 5) | (b / n));
    }
  }
}

int main() {
  const int SW = 1280, SH = 960, DW = 480, DH = 320, N = 30;
  uint16_t *src = 0, *dst = 0, *ref = 0;
  if (posix_memalign((void**)&src, 4096, SW * SH * 2) || posix_memalign((void**)&dst, 4096, DW * DH * 2) ||
      posix_memalign((void**)&ref, 4096, DW * DH * 2)) { puts("GAGAL: memori"); return 1; }
  for (int y = 0; y < SH; y++) for (int x = 0; x < SW; x++)
    src[y * SW + x] = (uint16_t)(((x * 31 / SW) << 11) | ((y * 63 / SH) << 5) | 8);
  memset(dst, 0, DW * DH * 2);

  rga_buffer_t s = wrapbuffer_virtualaddr((void*)src, SW, SH, RK_FORMAT_RGB_565);
  rga_buffer_t d = wrapbuffer_virtualaddr((void*)dst, DW, DH, RK_FORMAT_RGB_565);

  double t0 = ms();
  for (int i = 0; i < N; i++) {
    IM_STATUS st = imresize(s, d);
    if (st != IM_STATUS_SUCCESS) { printf("GAGAL RGA: %s\n", imStrError(st)); return 1; }
  }
  const double tr = (ms() - t0) / N;

  t0 = ms();
  for (int i = 0; i < N; i++) cpuBox(src, SW, SH, ref, DW, DH);
  const double tc = (ms() - t0) / N;

  long diff = 0;
  for (int i = 0; i < DW * DH; i++) diff += labs((long)((dst[i] >> 5) & 63) - (long)((ref[i] >> 5) & 63));
  printf("RGA : %.2f ms\nCPU : %.2f ms\nSelisih rata-rata hijau (0-63): %.2f\n", tr, tc, (double)diff / (DW * DH));
  return 0;
}
'''

rep(U, 'doom) echo "$BASE/doom" ;;\n', 'doom) echo "$BASE/doom" ;; rgatest) echo "$BASE/rga_test" ;;\n')
rep(U, "for n in updater splfsd conf doom; do", "for n in updater splfsd conf doom rgatest; do")
rep(U, '  echo "$want" >"$dst.trial"; sync\n',
       '  if [ "$name" = rgatest ]; then         # RGA_OTA_V1: pasang, jalankan sekali, hasil terbaca di HP\n'
       '    mv -f "$dst.next" "$dst"; sync; vers; state ok "$name" "$want"\n'
       '    "$dst" >"$ROOT/rga_test.txt" 2>&1 &\n'
       '    return\n'
       '  fi\n'
       '  echo "$want" >"$dst.trial"; sync\n')

rep(F, '  { "doom",    "doom",        "", 0 },\n', '  { "doom",    "doom",        "", 0 },\n  { "rgatest", "rga_test",    "", 0 },   // RGA_OTA_V1\n')
rep(F, 'if (strcmp(it.name, "doom") == 0) return', 'if (strcmp(it.name, "doom") == 0 || strcmp(it.name, "rgatest") == 0) return')
rep(F, "for (int i = 0; i < 4 && !err; i++)", "for (int i = 0; i < 5 && !err; i++)")

rep(W, '"firmware/spi_link/accretion_doom/luckfox/**", ', '"firmware/spi_link/accretion_doom/luckfox/**", "firmware/spi_link/rga_test/**", ')
rep(W, "      - name: Publikasikan\n",
r"""      - name: Build tes RGA (boleh gagal, tidak menahan rilis lain)
        continue-on-error: true
        run: |
          sudo apt-get install -y g++-arm-linux-gnueabihf
          git clone https://codeberg.org/airockchip/librga.git /tmp/librga
          git -C /tmp/librga checkout 562b2cd11b2e639b27a2a7f26f3798f77d17299f
          arm-linux-gnueabihf-g++ -O2 -static -I/tmp/librga/include \
            firmware/spi_link/rga_test/rga_test.cpp \
            /tmp/librga/libs/Linux/gcc-armhf/librga.a -lpthread -o out/rga_test
      - name: Publikasikan
""")
rep(W, '[ -f out/doom ] && arm-linux-gnueabihf-strip out/doom\n',
       '[ -f out/doom ] && arm-linux-gnueabihf-strip out/doom\n          [ -f out/rga_test ] && arm-linux-gnueabihf-strip out/rga_test\n')
rep(W, "splfsd:splfsd doom:doom; do", "splfsd:splfsd doom:doom rgatest:rga_test; do")
rep(C, "## Unreleased\n", "## Unreleased\n- New: RGA resize test delivered through the phone's Luckfox update (RGA_OTA_V1); it writes `rga_test.txt` to the data folder. Not yet tested on a device.\n")

os.makedirs("firmware/spi_link/rga_test", exist_ok=True)
open("firmware/spi_link/rga_test/rga_test.cpp", "w").write(CPP)
if os.path.exists(".github/workflows/build-rga-test.yml"):
    os.remove(".github/workflows/build-rga-test.yml")
for f, t in src.items():
    open(f, "w", encoding="utf-8", newline="").write(t)
print("OK, patch terpasang.")

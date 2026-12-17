#!/usr/bin/env python3
# RGA_TEST_V1: menambah program tes RGA + workflow build. Jalankan dari root repo ren_phone.
import os, sys
if not os.path.isdir("firmware/spi_link"):
    sys.exit("Jalankan dari root repo ren_phone.")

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

YML = '''name: Build RGA test (Luckfox)

on:
  push:
    branches: [ "main" ]
    paths: [ "firmware/spi_link/rga_test/**", ".github/workflows/build-rga-test.yml" ]
  workflow_dispatch:

jobs:
  build:
    runs-on: ubuntu-latest
    steps:
      - uses: actions/checkout@v4
      - name: Ambil librga (dipin)
        run: |
          git clone https://codeberg.org/airockchip/librga.git /tmp/librga
          git -C /tmp/librga checkout 562b2cd11b2e639b27a2a7f26f3798f77d17299f
      - name: Build (ARM statis)
        run: |
          sudo apt-get update
          sudo apt-get install -y g++-arm-linux-gnueabihf
          arm-linux-gnueabihf-g++ -O2 -static -I/tmp/librga/include \\
            firmware/spi_link/rga_test/rga_test.cpp \\
            /tmp/librga/libs/Linux/gcc-armhf/librga.a -lpthread -o rga_test
      - uses: actions/upload-artifact@v4
        with:
          name: rga-test
          path: rga_test
'''

os.makedirs("firmware/spi_link/rga_test", exist_ok=True)
os.makedirs(".github/workflows", exist_ok=True)
open("firmware/spi_link/rga_test/rga_test.cpp", "w").write(CPP)
open(".github/workflows/build-rga-test.yml", "w").write(YML)
print("OK, 2 file dibuat.")

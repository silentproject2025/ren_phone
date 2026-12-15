#!/usr/bin/env python3
"""WPP_BIGJPEG_V1: wpprep memproses JPEG > 6 MP lewat decode diperkecil (libjpeg-turbo).
Jalankan dari root repo: python apply_wp_besar.py"""
import sys, pathlib

CPP = pathlib.Path("firmware/spi_link/wpprep/wpprep.cpp")
YML = pathlib.Path(".github/workflows/release-luckfox.yml")
files = {p: p.read_text(encoding="utf-8", errors="surrogateescape") for p in (CPP, YML)}
if "WPP_BIGJPEG_V1" in files[CPP]:
    sys.exit("Patch sudah terpasang.")

def sub(p, old, new):
    n = files[p].count(old)
    if n != 1:
        sys.exit(f"GAGAL: {p}: anchor ketemu {n}x: {old[:60]!r}\nTidak ada file yang diubah.")
    files[p] = files[p].replace(old, new)

sub(CPP, "#define WPP_MAX_SRC_BYTES (8u * 1024u * 1024u)", "#define WPP_MAX_SRC_BYTES (12u * 1024u * 1024u)")

sub(CPP, "// true = Decoded siap. false = gagal/dilewati", r'''#ifdef WPP_LIBJPEG   // WPP_BIGJPEG_V1
#include <setjmp.h>
#include <jpeglib.h>
struct JErr { struct jpeg_error_mgr m; jmp_buf j; };
static void jerr_exit(j_common_ptr c) { longjmp(((JErr*)c->err)->j, 1); }
// JPEG di atas WPP_MAX_PIXELS: diperkecil 1/2, 1/4 atau 1/8 saat decode. 0 = ok, 1 = tak bisa diproses, 2 = RAM kurang
static int big_jpeg(Decoded* d, const uint8_t* jpg, size_t n, bool useRga, const char* src) {
  struct jpeg_decompress_struct c; JErr e;
  uint8_t* volatile rgb = NULL;
  c.err = jpeg_std_error(&e.m); e.m.error_exit = jerr_exit;
  if (setjmp(e.j)) { jpeg_destroy_decompress(&c); free(rgb); LOG("%s: decode JPEG besar gagal", src); return 1; }
  jpeg_create_decompress(&c);
  jpeg_mem_src(&c, (unsigned char*)jpg, n);
  jpeg_read_header(&c, TRUE);
  unsigned den = 1;
  while (den < 8 && (uint64_t)((c.image_width + den - 1) / den) * ((c.image_height + den - 1) / den) > WPP_MAX_PIXELS) den *= 2;
  c.scale_num = 1; c.scale_denom = den; c.out_color_space = JCS_RGB;
  jpeg_calc_output_dimensions(&c);
  const int w = (int)c.output_width, h = (int)c.output_height;
  const int stride = (useRga && (w & 15)) ? ((w + 15) & ~15) : w;
  size_t coef = 0;                                  // JPEG progresif menahan semua koefisien di RAM
  if (jpeg_has_multiple_scans(&c))
    for (int i = 0; i < c.num_components; i++) coef += (size_t)c.comp_info[i].width_in_blocks * c.comp_info[i].height_in_blocks * 128u;
  const long need = (long)((n + coef + (size_t)stride * h * 3) / 1024) + 2048, avail = mem_avail_kb();
  if ((uint64_t)w * h > WPP_MAX_PIXELS || (avail > 0 && need > avail * 85 / 100)) {
    LOG("%s: RAM kurang (perlu ~%ld KB, ada %ld KB) -> dilewati", src, need, avail); jpeg_destroy_decompress(&c); return 2;
  }
  rgb = (uint8_t*)calloc((size_t)stride * h, 3);
  if (!rgb) { jpeg_destroy_decompress(&c); return 2; }
  jpeg_start_decompress(&c);
  while (c.output_scanline < c.output_height) {
    JSAMPROW row = rgb + (size_t)c.output_scanline * stride * 3;
    jpeg_read_scanlines(&c, &row, 1);
  }
  jpeg_finish_decompress(&c); jpeg_destroy_decompress(&c);
  d->rgb = rgb; d->w = w; d->h = h; d->stride = stride;
  LOG("%s: decode diperkecil 1/%u -> %dx%d", src, den, w, h);
  return 0;
}
#endif

// true = Decoded siap. false = gagal/dilewati''')

sub(CPP, "  int w = 0, h = 0, c = 0;\n  if (!stbi_info_from_memory(", '''  int w = 0, h = 0, c = 0;
#ifdef WPP_LIBJPEG   // WPP_BIGJPEG_V1
  if (n > 2 && jpg[0] == 0xFF && jpg[1] == 0xD8 && stbi_info_from_memory(jpg, (int)n, &w, &h, &c) && (uint64_t)w * h > WPP_MAX_PIXELS) {
    const int r = big_jpeg(d, jpg, n, useRga, src);
    free(jpg); if (r == 1) d->failed = true; return r == 0;
  }
#endif
  if (!stbi_info_from_memory(''')

# tanda .bad lama (dari versi tanpa libjpeg) harus dicoba ulang
sub(CPP, "static void write_bad(const char* root", '''#ifdef WPP_LIBJPEG
#define WPP_BAD_TAG " J1"
#else
#define WPP_BAD_TAG ""
#endif
static void write_bad(const char* root''')
sub(CPP, 'fprintf(f, "%u\\n", srcSize);', 'fprintf(f, "%u%s\\n", srcSize, WPP_BAD_TAG);')
sub(CPP, "(uint32_t)strtoul(l, NULL, 10) == srcSize;", "(uint32_t)strtoul(l, NULL, 10) == srcSize && strstr(l, WPP_BAD_TAG);")

# ---- CI: build libjpeg-turbo statis; gagal = wpprep tetap dibuild seperti dulu ----
sub(YML, '          F="-O2 -static -Wno-format-truncation -Ifirmware/phone"\n', '''          F="-O2 -static -Wno-format-truncation -Ifirmware/phone"
          J=""; JL=""
          if git clone https://github.com/libjpeg-turbo/libjpeg-turbo /tmp/ljt &&
             git -C /tmp/ljt checkout f29eda648547b36aa594c4116c7764a6c8a079b9 &&
             cmake -S /tmp/ljt -B /tmp/ljt/build -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=arm \\
               -DCMAKE_C_COMPILER=arm-linux-gnueabihf-gcc -DCMAKE_BUILD_TYPE=Release -DENABLE_SHARED=0 -DWITH_TURBOJPEG=0 -DWITH_SIMD=0 &&
             cmake --build /tmp/ljt/build --target jpeg-static -j4; then
            J="-DWPP_LIBJPEG -I/tmp/ljt -I/tmp/ljt/build"; JL=/tmp/ljt/build/libjpeg.a
          else
            echo "::warning::libjpeg gagal dibuild -> wallpaper > 6 MP tetap dilewati"
          fi
''')
sub(YML, "arm-linux-gnueabihf-g++ $F -I/tmp/librga/include firmware/spi_link/wpprep/wpprep.cpp \\\n",
         "arm-linux-gnueabihf-g++ $F $J -I/tmp/librga/include firmware/spi_link/wpprep/wpprep.cpp $JL \\\n")
sub(YML, "arm-linux-gnueabihf-g++ $F -DWPP_NO_RGA firmware/spi_link/wpprep/wpprep.cpp -o out/wpprep",
         "arm-linux-gnueabihf-g++ $F $J -DWPP_NO_RGA firmware/spi_link/wpprep/wpprep.cpp $JL -o out/wpprep")

for p, t in files.items():
    p.write_text(t, encoding="utf-8", errors="surrogateescape")
print("OK: WPP_BIGJPEG_V1 terpasang.")

// Jalur JPEG progresif seperti di firmware: stb_image -> wlDecodeCover565() -> wlJpegEncode565() -> berkas baseline.
// Pakai:  test_prog <masuk.jpg> <keluar.jpg> <lebar> <tinggi>      (dipanggil oleh run.sh)
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#include "wallpaper_core.h"
#include <vector>

int main(int argc, char** argv) {
  if (argc < 5) { printf("pakai: %s in.jpg out.jpg w h\n", argv[0]); return 2; }
  FILE* f = fopen(argv[1], "rb"); if (!f) { printf("tak bisa buka %s\n", argv[1]); return 2; }
  std::vector<uint8_t> in; uint8_t tmp[4096]; size_t r;
  while ((r = fread(tmp, 1, sizeof(tmp), f)) > 0) in.insert(in.end(), tmp, tmp + r);
  fclose(f);
  int dw = atoi(argv[3]), dh = atoi(argv[4]);
  std::vector<uint16_t> px((size_t)dw * (size_t)dh);
  int rc = wlDecodeCover565(in.data(), (int)in.size(), dw, dh, px.data(), true, 400000L);
  if (rc) { printf("dekode gagal rc=%d\n", rc); return 10 + rc; }
  std::vector<uint8_t> out((size_t)dw * (size_t)dh * 3 + 2048);
  size_t n = wlJpegEncode565(px.data(), true, dw, dh, 85, out.data(), out.size());
  if (!n) { printf("encode gagal\n"); return 3; }
  f = fopen(argv[2], "wb"); fwrite(out.data(), 1, n, f); fclose(f);
  printf("OK %zu -> %zu bytes\n", in.size(), n);
  return 0;
}

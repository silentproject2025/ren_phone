// Tes kode HP (blok WPPIPE di phone.ino: wpcTryLoad / wpcRequest / wpcInvalidate) dgn File, SD_MMC, sprite tiruan.
// run.sh mengekstrak blok itu dari phone.ino ke berkas yang di-include lewat -DS3BLOCK.  Pakai: test_s3load <folder data> (berisi wallpaper.jpg + .wpc dari wpprep)
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include "wpblur_core.h"
#define FILE_READ "r"
#define WP_BLUR_CARD 1
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
static void* heap_caps_malloc(size_t n, int) { return malloc(n); }
static void heap_caps_free(void* p) { free(p); }
static size_t heap_caps_get_free_size(int) { return 100u * 1024 * 1024; }
static std::string gRoot;
struct File {
  FILE* f = NULL;
  File() {}
  explicit File(FILE* x) : f(x) {}
  operator bool() const { return f != NULL; }
  size_t size() { long p = ftell(f); fseek(f, 0, SEEK_END); long s = ftell(f); fseek(f, p, SEEK_SET); return (size_t)s; }
  size_t read(uint8_t* b, size_t n) { return fread(b, 1, n, f); }
  size_t write(const uint8_t* b, size_t n) { return fwrite(b, 1, n, f); }
  void close() { if (f) fclose(f); f = NULL; }
};
static struct { 
  File open(const char* p, const char* m) { return File(fopen((gRoot + p).c_str(), m)); }
  bool exists(const char* p) { struct stat st; return stat((gRoot + p).c_str(), &st) == 0; }
  bool remove(const char* p) { return ::remove((gRoot + p).c_str()) == 0; }
  bool rename(const char* a, const char* b) { return ::rename((gRoot + a).c_str(), (gRoot + b).c_str()) == 0; }
} SD_MMC;
static struct {
  uint8_t* buf = NULL;
  void setPsram(bool) {}
  bool createSprite(int w, int h) { buf = (uint8_t*)calloc((size_t)w * h, 2); return buf != NULL; }
  void deleteSprite() { free(buf); buf = NULL; }
  void* getBuffer() { return buf; }
  int getColorDepth() { return 16; }
} wallpaperImg;
static bool sdReady = true;
static int SCR_W = 480, SCR_H = 320;
static uint16_t* wpbBuf = NULL; static int wpbBw = 0, wpbBh = 0; static bool wpbReady = false;
#include "wppal_core.h"   // WPPAL_V1
#define WPX_CC_V1 1
static WpPal wpPal; static bool wpPalOk = false; static uint16_t* wpxBuf = NULL; static int wpxBw = 0, wpxBh = 0;
#include S3BLOCK

static std::string slurp(const std::string& p) { FILE* f = fopen(p.c_str(), "rb"); assert(f); std::string s; char b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n); fclose(f); return s; }
int main(int argc, char** argv) {
  assert(argc == 2); gRoot = argv[1];
  const std::string cf = slurp(gRoot + "/.wpc/wallpaper.jpg_480x320.wp");
  // cache cocok -> gambar & salinan buram persis isi berkas
  assert(wpcTryLoad("/wallpaper.jpg"));
  assert(memcmp(wallpaperImg.buf, cf.data() + WPC_HDR, wpcImgBytes(480, 320)) == 0);
  assert(wpbReady && wpbBw == 240 && wpbBh == 160 && memcmp(wpbBuf, cf.data() + WPC_HDR + wpcImgBytes(480, 320), wpcBlurBytes(480, 320)) == 0);
  // WPPAL_V1: berkas pendamping .wpx ikut termuat: palet + salinan buram kuat persis isi berkas
  { const std::string xf = slurp(gRoot + "/.wpc/wallpaper.jpg_480x320.wpx");
    assert(wpPalOk && wpPal.n >= 1 && wpxBuf && wpxBw == 240 && wpxBh == 160);
    assert(memcmp(wpxBuf, xf.data() + WPX_HDR, wpxBlurBytes(480, 320)) == 0);
    free(wpxBuf); wpxBuf = NULL; wpPalOk = false; }
  wallpaperImg.deleteSprite(); wpbReady = false; free(wpbBuf); wpbBuf = NULL;
  // orientasi lain: wpprep membuat dua orientasi sekaligus -> portrait juga ada
  SCR_W = 320; SCR_H = 480; assert(wpcTryLoad("/wallpaper.jpg") && wallpaperImg.buf); wallpaperImg.deleteSprite(); wpbReady = false; free(wpbBuf); wpbBuf = NULL;
  // ukuran layar yang tak pernah dibuat -> false, tidak menyisakan sprite
  SCR_W = 400; SCR_H = 300; assert(!wpcTryLoad("/wallpaper.jpg") && wallpaperImg.buf == NULL); SCR_W = 480; SCR_H = 320;
  // sumber berubah ukuran -> cache usang -> false
  { FILE* f = fopen((gRoot + "/wallpaper.jpg").c_str(), "ab"); fputc(0, f); fclose(f); }
  assert(!wpcTryLoad("/wallpaper.jpg") && wallpaperImg.buf == NULL && !wpbReady);
  // berkas cache terpotong -> false
  { std::string t = cf.substr(0, cf.size() / 2); FILE* f = fopen((gRoot + "/.wpc/wallpaper.jpg_480x320.wp").c_str(), "wb"); fwrite(t.data(), 1, t.size(), f); fclose(f); }
  { FILE* f = fopen((gRoot + "/wallpaper.jpg").c_str(), "r+b"); fseek(f, -1, SEEK_END); if (ftruncate(fileno(f), ftell(f)) != 0) abort(); fclose(f); }   // kembalikan ukuran sumber
  assert(!wpcTryLoad("/wallpaper.jpg") && wallpaperImg.buf == NULL);
  // SD belum siap -> false
  sdReady = false; assert(!wpcTryLoad("/wallpaper.jpg")); sdReady = true;
  // gambar saja tanpa salinan buram (parameter blur beda): gambar dipakai, wpbReady tetap false -> HP bake sendiri
  { std::string t = cf.substr(0, WPC_HDR + wpcImgBytes(480, 320)); t[12] = (char)(WPB_DIV + 1);
    FILE* f = fopen((gRoot + "/.wpc/wallpaper.jpg_480x320.wp").c_str(), "wb"); fwrite(t.data(), 1, t.size(), f); fclose(f); }
  assert(wpcTryLoad("/wallpaper.jpg") && wallpaperImg.buf && !wpbReady);
  assert(memcmp(wallpaperImg.buf, cf.data() + WPC_HDR, wpcImgBytes(480, 320)) == 0);
  wallpaperImg.deleteSprite();
  // wpcRequest: hanya bila wpp.ok ada; tidak menimpa permintaan yang menunggu; isi = ukuran layar
  mkdir((gRoot + "/.update").c_str(), 0755);
  wpcRequest(); assert(!SD_MMC.exists("/.update/WPPREP"));
  { File f = SD_MMC.open("/.update/wpp.ok", "w"); f.write((const uint8_t*)"1", 1); f.close(); }
  wpcRequest(); assert(SD_MMC.exists("/.update/WPPREP") && !SD_MMC.exists("/.update/WPPREP.tmp"));
  assert(slurp(gRoot + "/.update/WPPREP") == "480 320\n");
  SCR_W = 320; SCR_H = 480; wpcRequest(); assert(slurp(gRoot + "/.update/WPPREP") == "480 320\n"); SCR_W = 480; SCR_H = 320;
  // wpcInvalidate: buang cache dua orientasi
  { File f = SD_MMC.open("/.wpc/wallpaper.jpg_320x480.wp", "w"); f.write((const uint8_t*)"x", 1); f.close(); }
  wpcInvalidate("/wallpaper.jpg");
  assert(!SD_MMC.exists("/.wpc/wallpaper.jpg_480x320.wp") && !SD_MMC.exists("/.wpc/wallpaper.jpg_320x480.wp"));
  printf("LULUS test_s3load\n"); return 0;
}

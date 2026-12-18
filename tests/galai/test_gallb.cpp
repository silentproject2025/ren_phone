// Menjalankan blok GALLB (pembaca label di gallery_renphone.ino) terhadap labels.bin nyata buatan wpprep.
// Pakai: test_gallb <root> <path-foto> [<path-foto> ...]   (path relatif root, mis. /a/b.jpg). Cetak: "<path> HIT|MISS <nama> <kat> <persen>"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define RP_SD_REMOTE 1
static void* heap_caps_malloc(size_t n, int) { return malloc(n); }
static void heap_caps_free(void* p) { free(p); }
#define FILE_READ "rb"
static const char* g_root = "";
struct File {
  FILE* f = NULL; uint32_t sz = 0;
  operator bool() const { return f != NULL; }
  uint32_t size() const { return sz; }
  size_t read(uint8_t* b, size_t n) { return fread(b, 1, n, f); }
  void close() { if (f) fclose(f); f = NULL; }
};
static struct { File open(const char* p, const char*) { File x; char full[1200]; snprintf(full, sizeof full, "%s%s", g_root, p);
  struct stat st; if (stat(full, &st) != 0) return x; x.f = fopen(full, "rb"); x.sz = (uint32_t)st.st_size; return x; } } SD_MMC;
static bool sdReady = true;
#define GAL_PATH_MAX 112
struct GalItem { char name[44]; uint32_t size; uint32_t mtime; uint8_t kind; uint8_t st; };
static GalItem galItems[64]; static int galItemCount = 0;
static char galPaths[64][GAL_PATH_MAX];
static void galItemStat(int) {}
static void galItemPath(char* out, int cap, int idx) { snprintf(out, cap, "%s", galPaths[idx]); }
#include "gallabel_core.h"
#include "galcache_core.h"
#include BLOCK
int main(int argc, char** argv) {
  g_root = argv[1];
  for (int i = 2; i < argc && i - 2 < 64; i++) {
    snprintf(galPaths[i - 2], GAL_PATH_MAX, "%s", argv[i]);
    char full[1200]; snprintf(full, sizeof full, "%s%s", g_root, argv[i]); struct stat st;
    galItems[i - 2].size = stat(full, &st) == 0 ? (uint32_t)st.st_size : 0; galItems[i - 2].mtime = 0; galItemCount = i - 1;
  }
  for (int i = 0; i < galItemCount; i++) {
    galLbLookup(i);
    if (galLbHit) printf("%s HIT %s %d %d\n", galPaths[i], galLbName, (int)galLbCat, (int)galLbPct); else printf("%s MISS\n", galPaths[i]);
  }
  galLbFree();
  return 0;
}

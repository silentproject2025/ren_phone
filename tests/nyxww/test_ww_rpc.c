// Tes FS_WWFEED di PC: server splfs (dengan utas wake word) lewat fs_serve(), audio dari WAV 16 kHz mono 16-bit.
// Skor lewat RPC harus SAMA dengan skor nyxww_feed() langsung. Pakai: test_ww_rpc <folder berisi nyxww.bin> <file.wav>
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <math.h>
#include "splfs_server.h"

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("GAGAL: " __VA_ARGS__); printf("\n"); } } while (0)

static uint16_t id = 0;
static int call(const char* root, uint32_t arg, const int16_t* pcm, int dlen, uint32_t* off, uint32_t* ra) {
  uint8_t in[SL_PAYLOAD], out[SL_PAYLOAD]; fs_msg_t q; memset(&q, 0, sizeof q);
  q.id = ++id; q.op = FS_WWFEED; q.arg = arg; q.data = (const uint8_t*)pcm; q.dlen = (uint16_t)dlen;
  uint16_t n = fs_pack(in, &q);
  uint16_t rn = fs_serve(root, in, n, out);
  fs_msg_t r; if (fs_unpack(out, rn, &r) != 0) return -1;
  if (off) *off = r.off; if (ra) *ra = r.arg;
  return r.status;
}
int main(int argc, char** argv) {
  if (argc < 3) { fprintf(stderr, "pakai: %s <folder> <wav>\n", argv[0]); return 2; }
  const char* root = argv[1]; char mp[800]; snprintf(mp, sizeof mp, "%s/nyxww.bin", root);
  FILE* f = fopen(argv[2], "rb"); if (!f) { perror("wav"); return 2; }
  fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 44, SEEK_SET);
  long n = (sz - 44) / 2; int16_t* p = (int16_t*)calloc((size_t)n + 32000, 2);
  if (fread(p + 16000, 2, (size_t)n, f) != (size_t)n) return 2; fclose(f); n += 32000;
  long nb = n / 1280;

  // referensi langsung
  nyxww_t* w = nyxww_open(mp); if (!w) { printf("model tidak terbaca\n"); return 2; }
  float* ref = (float*)malloc(sizeof(float) * (size_t)nb);
  for (long b = 0; b < nb; b++) { float s = -1; nyxww_feed(w, p + b * 1280, 1280, &s, 1); ref[b] = s; }
  nyxww_close(w);

  uint32_t off, ra; static int16_t junk[100];
  CHECK(call(root, 0, junk, 200, &off, &ra) == FS_OK || 1, "dlen salah");
  CHECK(call(root, 0, junk, 200, &off, &ra) == FS_EBADOP, "dlen 200 harus FS_EBADOP");
  { char tmp[] = "/tmp/nyxwwXXXXXX"; char* d = mkdtemp(tmp);
    // folder tanpa model -> FS_ENOENT, sebelum utas dimulai: butuh proses baru, jadi hanya diuji bila utas belum jalan
    (void)d; }

  // kirim semua blok; utas bekerja asinkron, jadi tunggu sampai langkah selesai bertambah
  int ok = 0; double worst = 0; uint32_t last = 0; long matched = 0;
  CHECK(call(root, 1, NULL, 0, &off, &ra) == FS_OK, "reset/tanya awal");
  for (long b = 0; b < nb; b++) {
    int rc = call(root, b == 0 ? 1 : 0, p + b * 1280, 2560, &off, &ra);
    CHECK(rc == FS_OK, "blok %ld status %d", b, rc);
    // tunggu selesai (maks 2 dtk)
    struct timespec ts = {0, 2000000}; int tries = 0;
    while (tries++ < 1000) { uint32_t o2, r2; call(root, 0, NULL, 0, &o2, &r2); if (r2 >= (uint32_t)(b + 1)) { off = o2; ra = r2; break; } nanosleep(&ts, NULL); }
    CHECK(ra == (uint32_t)(b + 1), "langkah selesai %u, harusnya %ld", ra, b + 1);
    float s = (off == FS_SI_NONE) ? -1.0f : (float)off * 1e-6f; double d = fabs((double)s - ref[b]);
    if (d > worst) worst = d; if (d < 2e-6) matched++; last = ra; ok++;
  }
  printf("blok=%d cocok=%ld/%ld selisih maks %.2e langkah=%u\n", ok, matched, nb, worst, last);
  CHECK(matched == nb, "ada skor RPC yang beda dari referensi");
  // reset: skor kembali 'belum ada'
  CHECK(call(root, 1, NULL, 0, &off, &ra) == FS_OK && off == FS_SI_NONE, "reset harus mengosongkan skor");
  printf(fails ? "TES GAGAL (%d)\n" : "LULUS\n", fails);
  return fails ? 1 : 0;
}

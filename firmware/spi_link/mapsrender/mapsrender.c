// =====================================================================
// mapsrender.c -- merender satu layar peta dari tile .565 (jalan di Luckfox)   // MAPS_LFX_V1
// =====================================================================
// Pakai:  mapsrender -r <folder data> -z <zoom> -x <cx> -y <cy> -w <lebar> -h <tinggi> [-f <warna hex RGB565>] -o <berkas relatif>
//   cx, cy = koordinat piksel dunia pada zoom z untuk TITIK TENGAH layar (rumus sama dgn HP: kiri = cx - w/2, atas = cy - h/2).
// Tile dibaca dari <folder data>/maps/<z>/<x>/<y>.565 (256x256 RGB565, urutan byte kabel / big-endian) -- format yang sama
// dgn tools/make_tiles.py dan app Peta di HP. Hasil: w*h piksel RGB565 urutan byte yang sama, ditulis ke <folder data>/<berkas>
// lewat .tmp lalu rename. Tile yang tidak ada diisi warna -f. HP tinggal membaca berkas itu lalu pushImage satu kali.
// Kode keluar: 0 beres (minimal satu tile ketemu), 1 argumen salah, 2 gagal baca/tulis, 3 tidak ada tile sama sekali.
// Cuma pakai libc (tanpa RGA/NPU): tugasnya salin baris, ukurannya kecil, aman dijalankan sebagai binary statis.
// =====================================================================
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>

#define MR_TILE   256
#define MR_TBYTES (MR_TILE * MR_TILE * 2)
#define MR_MAXDIM 1024

static int usage(void) {
  fprintf(stderr, "pakai: mapsrender -r DIR -z Z -x CX -y CY -w W -h H [-f HEX] -o REL\n");
  return 1;
}

int main(int argc, char** argv) {
  const char *root = NULL, *rel = NULL;
  long z = -1, cx = -1, cy = -1, w = 0, h = 0, fill = 0x2104;
  int c;
  while ((c = getopt(argc, argv, "r:z:x:y:w:h:f:o:")) != -1) {
    switch (c) {
      case 'r': root = optarg; break;
      case 'z': z = atol(optarg); break;
      case 'x': cx = atol(optarg); break;
      case 'y': cy = atol(optarg); break;
      case 'w': w = atol(optarg); break;
      case 'h': h = atol(optarg); break;
      case 'f': fill = strtol(optarg, NULL, 16) & 0xFFFF; break;
      case 'o': rel = optarg; break;
      default: return usage();
    }
  }
  if (!root || !*root || !rel || !*rel || z < 0 || z > 22 || cx < 0 || cy < 0 || w < 16 || h < 16 || w > MR_MAXDIM || h > MR_MAXDIM) return usage();
  if (rel[0] == '/' || strstr(rel, "..")) return usage();     // hasil hanya boleh di dalam folder data

  const size_t obytes = (size_t)w * (size_t)h * 2;
  uint8_t* out = (uint8_t*)malloc(obytes);
  if (!out) { fprintf(stderr, "RAM kurang\n"); return 2; }
  for (size_t i = 0; i < obytes; i += 2) { out[i] = (uint8_t)(fill >> 8); out[i + 1] = (uint8_t)fill; }

  const long left = cx - w / 2, top = cy - h / 2;
  const long n = 1L << z;                                      // jumlah tile per sisi pada zoom z
  const long tx0 = left >> 8, tx1 = (left + w - 1) >> 8, ty0 = top >> 8, ty1 = (top + h - 1) >> 8;   // >> pada nilai negatif = pembulatan ke bawah (gcc)
  int need = 0, found = 0;
  for (long ty = ty0; ty <= ty1; ty++) {
    for (long tx = tx0; tx <= tx1; tx++) {
      if (tx < 0 || ty < 0 || tx >= n || ty >= n) continue;    // di luar dunia
      need++;
      char p[640];
      snprintf(p, sizeof p, "%s/maps/%ld/%ld/%ld.565", root, z, tx, ty);
      // MAPS_SMOOTH_V1: baca HANYA baris dan kolom tile yang kelihatan (pread langsung ke gambar hasil), bukan seluruh tile 128 KB
      const int fd = open(p, O_RDONLY);
      if (fd < 0) continue;
      const off_t fsz = lseek(fd, 0, SEEK_END);
      if (fsz < (off_t)MR_TBYTES) { close(fd); continue; }     // tile rusak/terpotong: dianggap tidak ada
      const long px0 = tx * MR_TILE - left, py0 = ty * MR_TILE - top;   // posisi pojok tile di layar
      long sx = 0, dx = px0, cw = MR_TILE;
      if (dx < 0) { sx = -dx; cw += dx; dx = 0; }
      if (dx + cw > w) cw = w - dx;
      int rok = cw > 0;
      for (long r = 0; r < MR_TILE && rok; r++) {
        const long dy = py0 + r;
        if (dy < 0 || dy >= h) continue;
        rok = pread(fd, out + ((size_t)dy * (size_t)w + (size_t)dx) * 2, (size_t)cw * 2,
                    (off_t)r * MR_TILE * 2 + (off_t)sx * 2) == (ssize_t)((size_t)cw * 2);
      }
      close(fd);
      if (rok) found++;
    }
  }
  if (!found) { printf("NONE need=%d\n", need); free(out); return 3; }

  char dst[700], tmp[710], dir[700];
  snprintf(dst, sizeof dst, "%s/%s", root, rel);
  snprintf(tmp, sizeof tmp, "%s.tmp", dst);
  snprintf(dir, sizeof dir, "%s", dst);
  char* sl = strrchr(dir, '/');
  if (sl) { *sl = 0; mkdir(dir, 0755); }
  FILE* o = fopen(tmp, "wb");
  if (!o) { fprintf(stderr, "tidak bisa menulis %s: %s\n", tmp, strerror(errno)); free(out); return 2; }
  int ok = fwrite(out, 1, obytes, o) == obytes;
  ok = (fflush(o) == 0) && ok;
  // MAPS_SMOOTH_V1: tanpa fsync. view.565 hanya cache sementara yang langsung dibaca HP lewat page cache yang sama; fsync menunggu kartu SD menulis 307 KB tiap render.
  ok = (fclose(o) == 0) && ok;
  free(out);
  if (!ok || rename(tmp, dst) != 0) { unlink(tmp); fprintf(stderr, "gagal menulis hasil\n"); return 2; }
  printf("OK found=%d need=%d\n", found, need);
  return 0;
}

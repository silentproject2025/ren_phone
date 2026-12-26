#!/usr/bin/env python3
# VID_SWAPMEM_V1: cek RAM pemutar video ikut menghitung swap, dan cache yang sudah
# lengkap tidak lagi diminta RAM untuk decoder. Jalankan dari akar repo ren_phone.
import sys

P = "firmware/spi_link/vid/vid.c"
s = open(P, encoding="utf-8").read()
if "VID_SWAPMEM_V1" in s:
    sys.exit("sudah terpasang")

def sub(old, new):
    global s
    if s.count(old) != 1:
        sys.exit("gagal, bagian ini tidak cocok (tidak ada yang diubah): " + old[:60])
    s = s.replace(old, new)

# 1) baca SwapFree
sub("// VID_POLISH_V1: rotasi akhir",
"""// VID_SWAPMEM_V1: swap kosong (kB). Decoder boleh meminjam swap, asal RAM asli masih >= 8 MB.
static long swap_free_kb(void) {
  FILE* f = fopen("/proc/meminfo", "r"); if (!f) return 0;
  char l[128]; long kb = 0;
  while (fgets(l, sizeof l, f)) if (sscanf(l, "SwapFree: %ld kB", &kb) == 1) break;
  fclose(f); return kb;
}
static int mem_ok(long need_kb) {
  const long a = mem_avail_kb();
  return a <= 0 || a >= need_kb || (a >= 8192 && a + swap_free_kb() >= need_kb + 4096);
}
// VID_POLISH_V1: rotasi akhir""")

# 2) cek apakah cache sudah lengkap (nama berkas sama dengan vc_start)
sub("// 0 = cache siap atau sedang dibuat, -1 = tidak bisa",
"""// VID_SWAPMEM_V1
static int vc_full(const char* file, double fps) {
  char p[1200]; struct stat sv, sc;
  snprintf(p, sizeof p, "%s.r%d.f%d.vc", file, rot, (int)(fps * 1000 + 0.5));
  return stat(file, &sv) == 0 && stat(p, &sc) == 0 && src_ok(p, &sv, &sc)
      && sc.st_size > 0 && sc.st_size % (off_t)sizeof(vslot_t) == 0;
}
// 0 = cache siap atau sedang dibuat, -1 = tidak bisa""")

# 3) cache latar
sub('if (have_kb > 0 && need_kb > have_kb) { printf("VIDBG_V2: RAM kurang, cache dilewati\\n"); return 2; }',
    'if (!mem_ok(need_kb)) { printf("VIDBG_V2: RAM kurang (%ld kB, swap %ld kB), cache dilewati\\n", have_kb, swap_free_kb()); return 2; }')

# 4) pemutaran
sub('if (have_kb > 0 && need_kb > have_kb) {\n      printf("playerr:',
    'if (!(cache && vc_full(file, fps)) && !mem_ok(need_kb)) {\n      printf("playerr:')

open(P, "w", encoding="utf-8").write(s)
print("OK:", P)

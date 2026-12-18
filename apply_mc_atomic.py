#!/usr/bin/env python3
# apply_mc_atomic.py (MC_ATOMIC_V1): simpanan dunia Minecraft yang tahan listrik mati / dicabut tiba-tiba.
# Perubahan (hanya firmware/spi_link/accretion_mc/luckfox/mc.c):
#  - tulis ke mcworld.dat.tmp, fsync data ke kartu SEBELUM ganti nama (dulu hanya fclose: data bisa belum sampai ke kartu)
#  - simpanan lama dijadikan mcworld.dat.bak, lalu .tmp menjadi mcworld.dat, lalu fsync folder .savegame
#  - muat: coba mcworld.dat, lalu .tmp, lalu .bak; hasil dimuat ke buffer sementara dulu, jadi dunia yang sedang main tidak rusak
# Jalankan dari root repo:  python3 apply_mc_atomic.py   (lalu rilis Luckfox dibangun ulang oleh CI, dan Update > Luckfox)
import sys, os
P = "firmware/spi_link/accretion_mc/luckfox/mc.c"
if not os.path.isfile(P):
    sys.exit("file tidak ada: %s (jalankan dari root repo)" % P)
s = open(P, encoding="utf-8").read()
if "MC_ATOMIC_V1" in s:
    print("lewati (sudah dipatch)"); sys.exit(0)

ADD = r'''// MC_ATOMIC_V1 -- begin
// FAT tidak punya jurnal. Urutan aman: data ke .tmp -> fsync -> simpanan lama jadi .bak -> .tmp jadi simpanan -> fsync folder.
// Kalau daya putus di tengah, selalu tersisa minimal satu salinan utuh (mcworld.dat, .tmp, atau .bak).
#define MC_SAVE_TMP ".savegame/mcworld.dat.tmp"
#define MC_SAVE_BAK ".savegame/mcworld.dat.bak"
static int save_safe(void) {
  FILE* f = fopen(MC_SAVE_TMP, "wb"); if (!f) return -1;
  const uint32_t hdr[5] = { MC_MAGIC2, MC_W, MC_D, MC_H, W.seed };
  int ok = fwrite(hdr, sizeof hdr, 1, f) == 1 && fwrite(&P, sizeof P, 1, f) == 1 && fwrite(W.b, sizeof W.b, 1, f) == 1;
  ok = ok && fflush(f) == 0 && fsync(fileno(f)) == 0;
  ok = (fclose(f) == 0) && ok;
  if (!ok) { remove(MC_SAVE_TMP); return -1; }
  if (access(SAVE_PATH, F_OK) == 0) {
    remove(MC_SAVE_BAK);
    if (rename(SAVE_PATH, MC_SAVE_BAK) != 0) { remove(MC_SAVE_TMP); return -1; }
  }
  if (rename(MC_SAVE_TMP, SAVE_PATH) != 0) return -1;   // .tmp utuh tetap ada, dipakai saat muat
  { int d = open(".savegame", O_RDONLY); if (d >= 0) { fsync(d); close(d); } }
  return 0;
}
// Muat ke buffer sementara dulu: file rusak tidak menimpa dunia yang sedang berjalan. P tidak berubah kalau semua gagal.
static int load_world(void) {
  static mc_world_t T; mc_player_t tp;
  const char* c[3] = { SAVE_PATH, MC_SAVE_TMP, MC_SAVE_BAK };
  for (int i = 0; i < 3; i++) {
    memset(&tp, 0, sizeof tp);
    if (mc_load(c[i], &T, &tp) == 0) {
      memcpy(W.b, T.b, sizeof W.b); W.seed = T.seed; P = tp;
      if (i) printf("simpanan utama rusak/hilang, dimuat dari %s\n", c[i]);
      return 0;
    }
  }
  return -1;
}
// MC_ATOMIC_V1 -- end

'''
REPL = [
 ("static void save_world(void) {", ADD + "static void save_world(void) {"),
 ("if (mc_save(SAVE_PATH, &W, &P) == 0) printf(\"dunia tersimpan\\n\");", "if (save_safe() == 0) printf(\"dunia tersimpan\\n\");"),
 ("if (mc_load(SAVE_PATH, &W, &P) == 0) printf(\"dunia dimuat dari simpanan\\n\");", "if (load_world() == 0) printf(\"dunia dimuat dari simpanan\\n\");"),
 ("{ mc_player_t pp = P; if (mc_load(SAVE_PATH, &W, &P) == 0) printf(\"dunia dimuat\\n\"); else { P = pp; printf(\"belum ada simpanan\\n\"); } }",
  "{ if (load_world() == 0) printf(\"dunia dimuat\\n\"); else printf(\"belum ada simpanan\\n\"); }"),
]
for old, new in REPL:
    if s.count(old) != 1:
        sys.exit("gagal: titik tidak ditemukan tepat satu kali (%d): %s\n(file tidak diubah)" % (s.count(old), old[:60]))
for old, new in REPL:
    s = s.replace(old, new)
open(P, "w", encoding="utf-8").write(s)
print("selesai: MC_ATOMIC_V1 diterapkan ke", P)

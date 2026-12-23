#!/usr/bin/env python3
# apply_mc_release.py (MC_LFX_V1): bawa program `mc` (Minecraft clone Luckfox) lewat Update > Luckfox.
# Jalankan dari root repo:  python3 apply_mc_release.py
# Mengubah 4 berkas: release-luckfox.yml (build + rilis), updater.sh (pasang mc di $ROOT/.bin seperti emu/vid),
# ota_check_renphone.ino (daftar item Update Luckfox), accretion_mc/README.md (catatan lokasi).
import sys, os

def patch(path, pairs):
    s = open(path, encoding="utf-8").read()
    if "MC_LFX_V1" in s and path.endswith(("updater.sh", "ota_check_renphone.ino", "release-luckfox.yml")):
        print("lewati (sudah dipatch):", path); return
    for old, new in pairs:
        n = s.count(old)
        if n != 1:
            sys.exit("GAGAL %s: potongan ditemukan %d kali (harus 1):\n%s" % (path, n, old[:160]))
        s = s.replace(old, new)
    open(path, "w", encoding="utf-8").write(s)
    print("ok:", path)

for f in ("firmware/spi_link/accretion_mc/mc_core.h", ".github/workflows/release-luckfox.yml",
          "firmware/spi_link/luckfox/updater.sh", "firmware/phone/ota_check_renphone.ino"):
    if not os.path.exists(f):
        sys.exit("berkas tidak ada: %s (jalankan dari root repo, dan pastikan accretion_mc sudah dipush)" % f)

# ---- CI ----
patch(".github/workflows/release-luckfox.yml", [
  ('"firmware/spi_link/accretion_doom/luckfox/**", ',
   '"firmware/spi_link/accretion_doom/luckfox/**", "firmware/spi_link/accretion_mc/**", '),
  ('          cp firmware/spi_link/accretion_doom/luckfox/doom out/\n',
   '          cp firmware/spi_link/accretion_doom/luckfox/doom out/\n'
   '      - name: Tes mc (PC; boleh gagal, tidak menahan rilis lain)   # MC_LFX_V1\n'
   '        continue-on-error: true\n'
   '        run: sh firmware/spi_link/accretion_mc/test/run.sh\n'
   '      - name: Build mc (Minecraft clone; boleh gagal, tidak menahan rilis lain)   # MC_LFX_V1\n'
   '        continue-on-error: true\n'
   '        run: |\n'
   '          make -C firmware/spi_link/accretion_mc/luckfox clean\n'
   '          make -C firmware/spi_link/accretion_mc/luckfox CC=arm-linux-gnueabihf-gcc LDFLAGS=-static\n'
   '          cp firmware/spi_link/accretion_mc/luckfox/mc out/\n'),
  ('          [ -f out/doom ] && arm-linux-gnueabihf-strip out/doom\n',
   '          [ -f out/doom ] && arm-linux-gnueabihf-strip out/doom\n'
   '          if [ -f out/mc ]; then arm-linux-gnueabihf-strip out/mc || rm -f out/mc; fi   # MC_LFX_V1: binary rusak dibuang\n'),
  ('doom:doom rgatest:rga_test', 'doom:doom mc:mc rgatest:rga_test'),
])

# ---- updater di Luckfox: mc di $ROOT/.bin (seperti emugba/emunes/vid/ffmpeg) ----
patch("firmware/spi_link/luckfox/updater.sh", [
  ('    emugba|emunes|vid|ffmpeg) echo "$ROOT/.bin/$1" ;;',
   '    emugba|emunes|vid|ffmpeg|mc) echo "$ROOT/.bin/$1" ;;   # MC_LFX_V1:'),
  ('for n in updater splfsd conf doom rgatest wpprep mapsrender emugba emunes vid ffmpeg; do',
   'for n in updater splfsd conf doom mc rgatest wpprep mapsrender emugba emunes vid ffmpeg; do'),
  ('    doom|wpprep|rgatest|mapsrender|emugba|emunes|vid|ffmpeg)\n',
   '    doom|mc|wpprep|rgatest|mapsrender|emugba|emunes|vid|ffmpeg)   # MC_LFX_V1\n'),
  ('if [ "$name" = doom ] || [ "$name" = wpprep ]',
   'if [ "$name" = doom ] || [ "$name" = mc ] || [ "$name" = wpprep ]'),
])

# ---- firmware HP: item Update Luckfox ----
patch("firmware/phone/ota_check_renphone.ino", [
  ('  { "doom",    "doom",        "", 0 },\n',
   '  { "doom",    "doom",        "", 0 },\n  { "mc",      "mc",          "", 0 },   // MC_LFX_V1: Minecraft clone\n'),
  ('if (!strcmp(it.name, "doom") || !strncmp(it.name, "emu", 3)',
   'if (!strcmp(it.name, "doom") || !strcmp(it.name, "mc") || !strncmp(it.name, "emu", 3)'),
  ('if (strcmp(it.name, "doom") == 0 || strncmp(it.name, "emu", 3) == 0',
   'if (strcmp(it.name, "doom") == 0 || strcmp(it.name, "mc") == 0 || strncmp(it.name, "emu", 3) == 0'),
])

# ---- README ----
rp = "firmware/spi_link/accretion_mc/README.md"
s = open(rp, encoding="utf-8").read()
if "Update > Luckfox" not in s:
    s = s.replace("## Coba sekarang (tanpa app di HP)",
      "## Pasang lewat HP (MC_LFX_V1)\nJalankan workflow *Release Luckfox*, lalu **Update > Luckfox** di HP. `mc` terpasang di `<folder SD>/.bin/mc`\n(seperti emulator dan video). Kartu SD sering di-mount tanpa izin eksekusi: salin dulu ke `/tmp`, `chmod +x`, lalu jalankan.\n\n## Coba sekarang (tanpa app di HP)")
    open(rp, "w", encoding="utf-8").write(s); print("ok:", rp)
print("selesai")

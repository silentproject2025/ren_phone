#!/usr/bin/env python3
# apply_mc3.py (MC3_V1): Minecraft v3 untuk Luckfox (Accretion v3).
#
# Cara pakai (dari root repo, branch main):
#   unzip -o ~/storage/downloads/mc3-patch.zip      # menaruh 4 berkas baru/pengganti + skrip ini di tempatnya
#   python3 apply_mc3.py                            # mengubah berkas yang sudah ada (run.sh, README, CHANGELOG, 2 berkas HP)
#   sh firmware/spi_link/accretion_mc/test/run.sh   # opsional: tes PC (63 tes v3 + tes v2)
#
# Berkas BARU / PENGGANTI (dari zip, bukan dari skrip ini):
#   firmware/spi_link/accretion_mc/mc3_core.h          inti v3 (BARU, khusus Luckfox)
#   firmware/spi_link/accretion_mc/luckfox/mc.c        program Luckfox (diganti, include mc3_core.h)
#   firmware/spi_link/accretion_mc/luckfox/Makefile    dependensi ../mc3_core.h + -ffast-math (diganti)
#   firmware/spi_link/accretion_mc/test/mc3_pc.c       tes PC v3 (BARU)
# Berkas yang DIUBAH skrip ini: test/run.sh, README.md (accretion_mc), CHANGELOG.md, CHANGELOG-accretion-v3.md,
#   firmware/phone/mc_touch.h + doom_renphone.ino (ketukan slot hotbar jadi pulsa 180 ms, supaya "ketuk slot aktif = buka inventaris").
# TIDAK diubah: mc_core.h (v2) dan salinannya di firmware/phone/ (dipakai bersama mode lokal ESP32-S3), workflow release-luckfox.yml
#   (sudah memicu di accretion_mc/** dan membangun lewat make -C .../accretion_mc/luckfox), updater.sh (argumen -scale/-hs/-spihz tetap sama).
#
# Skrip ini memeriksa SEMUA syarat dulu, baru menulis: kalau satu potongan tidak ditemukan, tidak ada berkas yang berubah.
import sys, os

MARK = "MC3_V1"
CORE3 = "firmware/spi_link/accretion_mc/mc3_core.h"
MCC = "firmware/spi_link/accretion_mc/luckfox/mc.c"
MAKE = "firmware/spi_link/accretion_mc/luckfox/Makefile"
TEST3 = "firmware/spi_link/accretion_mc/test/mc3_pc.c"
RUNSH = "firmware/spi_link/accretion_mc/test/run.sh"
README = "firmware/spi_link/accretion_mc/README.md"
CLOG = "CHANGELOG.md"
CLOG3 = "CHANGELOG-accretion-v3.md"
TOUCH = "firmware/phone/mc_touch.h"
DOOMINO = "firmware/phone/doom_renphone.ino"
CORE2 = "firmware/spi_link/accretion_mc/mc_core.h"
CORE2PH = "firmware/phone/mc_core.h"
WORKFLOW = ".github/workflows/release-luckfox.yml"

def rd(p): return open(p, encoding="utf-8").read()
def die(m): sys.exit("GAGAL: " + m)

# ---------- 1) pemeriksaan awal (semua dulu, belum menulis apa pun) ----------
for f in (CORE3, MCC, MAKE, TEST3, RUNSH, README, CLOG, CLOG3, TOUCH, DOOMINO, CORE2, CORE2PH, WORKFLOW):
    if not os.path.exists(f):
        die("berkas tidak ada: %s\n  (jalankan dari root repo setelah `unzip -o mc3-patch.zip`)" % f)
if rd(CORE2) != rd(CORE2PH):
    die("mc_core.h di accretion_mc/ dan firmware/phone/ tidak identik SEBELUM patch; samakan dulu (cp %s %s)" % (CORE2, CORE2PH))
if '#include "mc3_core.h"' not in rd(MCC): die("%s tidak meng-include mc3_core.h (zip belum di-unzip -o?)" % MCC)
if "../mc3_core.h" not in rd(MAKE): die("%s tidak menyebut ../mc3_core.h (dependensi build; zip belum di-unzip -o?)" % MAKE)
wf = rd(WORKFLOW)
if "firmware/spi_link/accretion_mc/**" not in wf or "make -C firmware/spi_link/accretion_mc/luckfox" not in wf:
    die("%s tidak memicu / membangun accretion_mc; tambahkan dulu (apply_mc_release.py)" % WORKFLOW)
if "firmware/spi_link/accretion_mc/test/run.sh" not in wf:
    print("peringatan: workflow tidak menjalankan accretion_mc/test/run.sh; tes v3 tidak ikut CI")

edits = {}      # path -> teks baru (ditulis di akhir, semuanya atau tidak sama sekali)
def once(path, old, new):
    s = edits.get(path, rd(path))
    n = s.count(old)
    if n != 1: die("%s: potongan ditemukan %d kali (harus 1):\n%s" % (path, n, old[:200]))
    edits[path] = s.replace(old, new)
def has_mark(path): return MARK in rd(path)

# ---------- 2) run.sh ----------
RUN_ADD = '''# MC3_V1: inti Minecraft v3 KHUSUS Luckfox (mc3_core.h; mc_core.h v2 tetap untuk mode lokal ESP32-S3). Pengaman supaya berkas baru tidak terlewat:
grep -q "mc3_core.h" ../luckfox/Makefile || { echo "GAGAL: luckfox/Makefile tidak menyebut ../mc3_core.h (dependensi build)"; exit 1; }
grep -q '#include "mc3_core.h"' ../luckfox/mc.c || { echo "GAGAL: luckfox/mc.c tidak meng-include mc3_core.h"; exit 1; }
[ -f ../mc3_core.h ] && [ -f mc3_pc.c ] || { echo "GAGAL: mc3_core.h / test/mc3_pc.c tidak ada"; exit 1; }
gcc -O2 -c -Werror=frame-larger-than=2048 -Wno-misleading-indentation -Wno-unused-function -Wno-unused-result -o /dev/null mc3_pc.c || { echo "GAGAL: fungsi mc3_core.h dengan frame stack > 2 KB"; exit 1; }
gcc -O2 -Wall -Wno-misleading-indentation -Wno-unused-function -Wno-unused-result -fsanitize=address,undefined -o mc3_pc mc3_pc.c -lm || exit 1
./mc3_pc || exit 1
# build yang sama dengan Luckfox (-O3 -ffast-math) harus lulus tes yang sama
gcc -O3 -ffast-math -fno-math-errno -Wno-unused-function -Wno-misleading-indentation -Wno-unused-result -fno-strict-aliasing -o mc3_pc_fast mc3_pc.c -lm || exit 1
./mc3_pc_fast | tail -n 2 || exit 1
'''
if has_mark(RUNSH): print("lewati (sudah dipatch):", RUNSH)
else:
    s = rd(RUNSH)
    if not s.endswith("\n"): s += "\n"
    edits[RUNSH] = s + RUN_ADD

# ---------- 3) README accretion_mc ----------
README_V3 = '''## MC_CORE_V3 (Luckfox) -- MC3_V1
Luckfox sekarang memakai **`mc3_core.h`** (V3). `mc_core.h` (V2) tidak berubah dan tetap dipakai mode lokal ESP32-S3
(`firmware/phone/mc_local_renphone.ino`, salinannya di `firmware/phone/` harus identik): dunia V3 (768 KB + larik render) tidak muat
di sana. Jadi di Aether / ES3C35P / v1 / v2 Minecraft tetap V2.

| Baru | Isi |
|---|---|
| Dunia 128 x 48 x 128 | 4x lebih luas, tetap menyambung. Biome: rumput, gurun (kaktus), salju (juga di puncak gunung). Gua, ruang besar di dasar, bijih (batu bara, besi, emas, berlian). Pohon bervariasi |
| Air mengalir | Air jatuh, menyebar maks 6 blok, surut bertahap kalau sumbernya dibuang. Gali tepi laut = air masuk. Dihitung 8x/detik, maks 192 sel per langkah, antrean terbatas |
| Obor + kaca | Obor menerangi radius ~6 blok (dither). Kaca tembus pandang. Gua dan bawah tanah gelap (tidak terkena cahaya langit); malam hari obor terlihat jelas |
| Bayangan sudut (AO) | Pinggir dan sudut cekung antar-blok digelapkan lembut (dither) |
| Mob | Zombie muncul malam hari / di gua gelap (terbakar matahari, tidak muncul dekat obor), babi di siang hari. Pukul pakai tombol HANCURKAN. Zombie memukul 3 nyawa per detik |
| Nyawa | 10 hati. Jatuh > 3 blok melukai, tenggelam melukai (gelembung napas). Pulih sendiri. Mati = layar merah, lahir kembali di titik awal 3 detik kemudian |
| Inventaris + crafting | Mode **Survival**: blok yang dihancurkan masuk tas (rumput jadi tanah, batu jadi batu bulat), menaruh blok memakai stok. Resep: papan, obor, kaca, bata, batu, batu pasir. Mode **Kreatif**: semua blok tak terbatas, tanpa damage dan tanpa zombie |
| 3 slot dunia | `.savegame/mcworld3_1..3.dat` (~800 KB). Pindah slot menyimpan dunia lama dulu. Simpanan V2 (`mcworld.dat`) tidak dimuat dan tidak disentuh |
| Render lebih cepat | Batas tinggi dunia (sinar ke langit berhenti lebih awal), `-ffast-math`, resolusi adaptif: *Tajam* turun sendiri ke 160x100 kalau render lebih lama dari jatah frame, naik lagi kalau lega (`-noauto` mematikan) |

### Menu (inventaris / crafting / pengaturan)
Buka: **ketuk slot hotbar yang sedang aktif** (butuh HP dengan `MC3_V1`, lihat bawah), atau tekan tombol jeda dua kali cepat.
Saat menu terbuka dunia berhenti. Stik: pilih. Ketuk layar: pasang blok ke slot aktif / buat barang / tukar. LOM: tab berikut
(Inventaris, Crafting, Pengaturan). Tahan layar (atau HANCURKAN): tutup. Ketuk slot lain di hotbar = ganti slot tujuan.
Pengaturan: tukar Survival/Kreatif, pindah ke dunia 1/2/3, dunia baru (acak, perlu ketuk dua kali), simpan sekarang.

### Sisi HP (MC3_V1, `mc_touch.h` + `doom_renphone.ino`)
Dulu `mcSlotPick` tidak pernah dikosongkan, jadi slot terakhir yang diketuk terkirim terus dan menimpa tombol `<` `>`. Sekarang
ketukan hotbar menjadi pulsa 180 ms; Luckfox membaca ketukan BARU (tepi naik). Tanpa patch HP semuanya tetap jalan, hanya
"ketuk slot aktif = buka inventaris" tidak tersedia (pakai tombol jeda dua kali, atau pasang patch HP dan flash ulang).

### Batas yang diketahui
- Cahaya obor tidak terhalang dinding (tembus ke sisi lain dinding tipis).
- Air digambar sebagai sel penuh (tinggi tingkat aliran tidak divisualkan); sumber air tidak bisa dipungut (tidak ada ember), hanya ditimpa blok.
- Mob tidak disimpan di berkas dunia (muncul lagi sesuai waktu / tempat). Belum ada suara, belum ada makanan.
- Layar menu memakai huruf 3x5 sendiri (hanya A-Z, 0-9 dan tanda dasar).

### Tes
`test/run.sh` menjalankan tes V2 (`mc_pc.c`), lalu 63 tes V3 (`mc3_pc.c`, ASan + UBSan, lalu ulang dengan flag Luckfox -O3 -ffast-math), termasuk
batas frame stack 2 KB. Gambar contoh di `test/out/m3_*.ppm`.
'''
if has_mark(README): print("lewati (sudah dipatch):", README)
else:
    s = rd(README)
    i = s.find("## Belum ada")
    if i < 0 or s.count("## Belum ada") != 1 or "\n## " in s[i + 5:]: die("README: bagian 'Belum ada' tidak seperti yang diharapkan (harus satu-satunya dan terakhir)")
    NEW_TAIL = "## Belum ada\nV2 (varian ESP32-S3): suara, mob, air mengalir, obor / bayangan, kaca, inventaris. V3 (Luckfox): suara, makanan, ember air, mob disimpan ke berkas, cahaya yang terhalang dinding.\n"
    s = s[:i] + README_V3 + "\n" + NEW_TAIL
    head = "# Minecraft clone di Luckfox (Accretion v3) -- MC_LFX_V1, inti MC_CORE_V2"
    if s.count(head) != 1: die("README: judul tidak ditemukan")
    s = s.replace(head, "# Minecraft clone di Luckfox (Accretion v3) -- MC_LFX_V1, inti MC_CORE_V3 (`mc3_core.h`)\n\n> Luckfox memakai `mc3_core.h` (V3, lihat bagian *MC_CORE_V3*). `mc_core.h` (V2) tinggal untuk mode lokal ESP32-S3. Bagian di bawah ini yang berawalan V2 masih berlaku untuk varian itu.")
    edits[README] = s

# ---------- 4) CHANGELOG ----------
E3 = ("- New: **Minecraft v3** on the Luckfox (MC3_V1, `firmware/spi_link/accretion_mc/mc3_core.h`). 128x48x128 world with biomes (grass, desert, snow), caves and ores "
      "(coal, iron, gold, diamond), flowing water (falls, spreads up to 6 blocks, recedes when the source is removed), torches that light their surroundings, glass, cactus, "
      "ambient-occlusion shading at block edges, dark caves, mobs (zombies at night and in caves, pigs by day; hit with the break button), health with fall and drowning damage, death and respawn, "
      "an inventory with crafting (Survival) or every block (Creative), three world slots (`.savegame/mcworld3_N.dat`), and an adaptive render size (*Tajam* drops to 160x100 on its own when a frame takes too long). "
      "The menu opens by tapping the active hotbar slot (or the pause button twice); the phone now sends a hotbar tap as a 180 ms pulse instead of a value that never cleared (it used to override the `<` `>` buttons). "
      "Boards without a Luckfox keep Minecraft v2 (`mc_core.h`, unchanged). Old v2 worlds are left untouched and not loaded. 63 PC tests (`mc3_pc.c`); `run.sh` also checks that the Makefile and `mc.c` reference `mc3_core.h`.\n")
if has_mark(CLOG3): print("lewati (sudah dipatch):", CLOG3)
else: once(CLOG3, "## Unreleased\n", "## Unreleased\n" + E3)
E1 = ("- New: Minecraft v3 on the Accretion v3 / Luckfox (MC3_V1): bigger world with biomes and caves, flowing water, torches, mobs, health, crafting and three world slots; see CHANGELOG-accretion-v3.md. "
      "Phone side: hotbar taps in the Minecraft app are now sent as a short pulse (`mc_touch.h`, `doom_renphone.ino`). Minecraft on the other boards is unchanged (v2).\n")
if has_mark(CLOG): print("lewati (sudah dipatch):", CLOG)
else: once(CLOG, "## Unreleased\n\n", "## Unreleased\n\n" + E1)

# ---------- 5) sisi HP ----------
if has_mark(TOUCH) or has_mark(DOOMINO):
    print("lewati (sudah dipatch): sisi HP")
else:
    once(TOUCH, "static uint8_t mcSlotPick = 0;\n",
         "static uint8_t mcSlotPick = 0;\nstatic uint32_t mcSlotUntil = 0;     // MC3_V1: ketukan hotbar = pulsa 180 ms (dulu nilai tetap yang tak pernah dikosongkan)\n")
    once(TOUCH, "{ mcSlotPick = (x - hx) / 30 + 1; return; }",
         "{ mcSlotPick = (x - hx) / 30 + 1; mcSlotUntil = millis() + 180; return; }")
    once(DOOMINO, "    lfxDtx[SL_HDR + 19] = mcSlotPick;\n",
         "    lfxDtx[SL_HDR + 19] = ((int32_t)(mcSlotUntil - millis()) > 0) ? mcSlotPick : 0;   // MC3_V1: pulsa, bukan nilai tetap\n")

# ---------- 6) tulis semuanya ----------
for p, s in edits.items():
    open(p, "w", encoding="utf-8", newline="\n").write(s)
    print("ok:", p)
print("\nSelesai. Berikutnya: sh firmware/spi_link/accretion_mc/test/run.sh   lalu git add -A && git commit && git push origin main")
print("HP: sisi HP (mc_touch.h + doom_renphone.ino) ikut berubah -> build & flash firmware HP kalau mau fitur 'ketuk slot aktif = inventaris'.")
print("Luckfox: workflow release-luckfox.yml membangun mc baru; pasang lewat Update > Luckfox (mc).")

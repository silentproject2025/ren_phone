#!/usr/bin/env python3
# apply_tgl_off.py (TGL_OFF_V1): menonaktifkan TinyGL sepenuhnya, supaya bisa dites apakah ia memengaruhi Minecraft.
#  - HP (firmware/phone/phone.ino): entri app TinyGL dihapus dari daftar app, APP_COUNT 58 -> 57, warna Minecraft kembali ke entri terakhir.
#  - Luckfox (.github/workflows/release-luckfox.yml): langkah build tgl dan binary tgl dibuang dari rilis.
# Kode TinyGL (tgl_demo, tglEnter dst.) tidak dihapus, jadi bisa dinyalakan lagi dengan membalik perubahan ini (git revert).
# Jalankan dari root repo:  python3 apply_tgl_off.py   (lalu build S3 + rilis Luckfox; setelah itu Update > Luckfox supaya tgl.ok hilang)
import sys, os
def edit(path, pairs):
    if not os.path.isfile(path):
        sys.exit("file tidak ada: %s (jalankan dari root repo)" % path)
    s = open(path, encoding="utf-8").read()
    if "TGL_OFF_V1" in s:
        print("lewati (sudah dipatch):", path); return
    for old, new in pairs:
        if s.count(old) != 1:
            sys.exit("gagal: titik tidak ditemukan tepat satu kali (%d) di %s:\n%s\n(tidak ada file yang diubah)" % (s.count(old), path, old[:120]))
    for old, new in pairs:
        s = s.replace(old, new)
    open(path, "w", encoding="utf-8").write(s)
    print("selesai:", path)

# cek semua titik dulu sebelum menulis apa pun (supaya HP dan workflow tidak setengah-setengah)
PH = "firmware/phone/phone.ino"
WF = ".github/workflows/release-luckfox.yml"
ph = [
 ("  { \"TinyGL\", '^', 0, tglEnter, tglExit, drawTgl, tglTouch, SCR_TGL },   // TGL_APP_V1: sesudah Minecraft\n",
  "  // TGL_OFF_V1: app TinyGL dinonaktifkan (entri dihapus)\n"),
 ("#define APP_COUNT (58 - RP_NASA_N)   // LFX_TERM_V1 + MAPS_V1 + MC_APP_V1 + TGL_APP_V1\n",
  "#define APP_COUNT (57 - RP_NASA_N)   // LFX_TERM_V1 + MAPS_V1 + MC_APP_V1 (TGL_OFF_V1: TinyGL dinonaktifkan)\n"),
 ("  apps[APP_COUNT-2].color=0x5DC9; // MC_APP_V1: Minecraft - hijau rumput\n  apps[APP_COUNT-1].color=0x3D7F; // TGL_APP_V1: TinyGL - biru\n",
  "  apps[APP_COUNT-1].color=0x5DC9; // MC_APP_V1: Minecraft - hijau rumput   // TGL_OFF_V1\n"),
]
wf = [
 ("      - name: Build tgl (demo TinyGL; boleh gagal, tidak menahan rilis lain)   # TGL_LFX_V1\n        continue-on-error: true\n        run: |\n          rm -rf firmware/spi_link/tgl_demo/tinygl\n          git clone --depth 1 https://github.com/C-Chads/tinygl firmware/spi_link/tgl_demo/tinygl\n          make -C firmware/spi_link/tgl_demo clean\n          make -C firmware/spi_link/tgl_demo CC=arm-linux-gnueabihf-gcc LDFLAGS=-static\n          cp firmware/spi_link/tgl_demo/tgl out/\n",
  "      # TGL_OFF_V1: langkah build tgl dinonaktifkan\n"),
 ("mc:mc tgl:tgl rgatest:rga_test", "mc:mc rgatest:rga_test"),
]
for path, pairs in ((PH, ph), (WF, wf)):
    s = open(path, encoding="utf-8").read() if os.path.isfile(path) else sys.exit("file tidak ada: %s (jalankan dari root repo)" % path)
    if "TGL_OFF_V1" in s: continue
    for old, _ in pairs:
        if s.count(old) != 1:
            sys.exit("gagal: titik tidak ditemukan tepat satu kali (%d) di %s:\n%s\n(tidak ada file yang diubah)" % (s.count(old), path, old[:120]))
edit(PH, ph)
edit(WF, wf)

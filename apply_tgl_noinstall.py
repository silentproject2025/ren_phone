#!/usr/bin/env python3
# apply_tgl_noinstall.py (TGL_OFF_V1 + TGL_NOINSTALL_V1): TinyGL tidak lagi dibangun, diunduh, atau dipasang ke Luckfox.
#  - HP (firmware/phone/ota_check_renphone.ino): "tgl" dikeluarkan dari daftar program yang dipasang Update Luckfox.
#  - HP (firmware/phone/phone.ino): app TinyGL disembunyikan dari daftar app (APP_COUNT 58 -> 57), warna Minecraft kembali ke entri terakhir.
#  - Rilis (.github/workflows/release-luckfox.yml): langkah build tgl dan binary tgl dibuang.
# Aman dijalankan setelah apply_tgl_off.py (bagian yang sudah terpasang dilewati) dan aman dijalankan ulang.
# Kode TinyGL (tgl_demo, tglEnter dst.) tidak dihapus. Jalankan dari root repo:  python3 apply_tgl_noinstall.py
# Binary tgl yang SUDAH terpasang di Luckfox tidak ikut terhapus; hapus lewat ADB: rm /mnt/sdcard/accretion/.bin/tgl
import sys, os
FILES = {
 "firmware/phone/ota_check_renphone.ino": ("TGL_NOINSTALL_V1", [
   ("  { \"tgl\",     \"tgl\",         \"\", 0 },   // TGL_LFX_V1: demo TinyGL\n",
    "  // TGL_NOINSTALL_V1: tgl (demo TinyGL) tidak dipasang ke Luckfox\n"),
 ]),
 "firmware/phone/phone.ino": ("TGL_OFF_V1", [
   ("  { \"TinyGL\", '^', 0, tglEnter, tglExit, drawTgl, tglTouch, SCR_TGL },   // TGL_APP_V1: sesudah Minecraft\n",
    "  // TGL_OFF_V1: app TinyGL dinonaktifkan (entri dihapus)\n"),
   ("#define APP_COUNT (58 - RP_NASA_N)   // LFX_TERM_V1 + MAPS_V1 + MC_APP_V1 + TGL_APP_V1\n",
    "#define APP_COUNT (57 - RP_NASA_N)   // LFX_TERM_V1 + MAPS_V1 + MC_APP_V1 (TGL_OFF_V1: TinyGL dinonaktifkan)\n"),
   ("  apps[APP_COUNT-2].color=0x5DC9; // MC_APP_V1: Minecraft - hijau rumput\n  apps[APP_COUNT-1].color=0x3D7F; // TGL_APP_V1: TinyGL - biru\n",
    "  apps[APP_COUNT-1].color=0x5DC9; // MC_APP_V1: Minecraft - hijau rumput   // TGL_OFF_V1\n"),
 ]),
 ".github/workflows/release-luckfox.yml": ("TGL_OFF_V1", [
   ("      - name: Build tgl (demo TinyGL; boleh gagal, tidak menahan rilis lain)   # TGL_LFX_V1\n        continue-on-error: true\n        run: |\n          rm -rf firmware/spi_link/tgl_demo/tinygl\n          git clone --depth 1 https://github.com/C-Chads/tinygl firmware/spi_link/tgl_demo/tinygl\n          make -C firmware/spi_link/tgl_demo clean\n          make -C firmware/spi_link/tgl_demo CC=arm-linux-gnueabihf-gcc LDFLAGS=-static\n          cp firmware/spi_link/tgl_demo/tgl out/\n",
    "      # TGL_OFF_V1: langkah build tgl dinonaktifkan\n"),
   ("mc:mc tgl:tgl rgatest:rga_test", "mc:mc rgatest:rga_test"),
 ]),
}
todo = []
for path, (mark, pairs) in FILES.items():
    if not os.path.isfile(path):
        sys.exit("file tidak ada: %s (jalankan dari root repo)" % path)
    s = open(path, encoding="utf-8").read()
    if mark in s:
        print("lewati (sudah dipatch):", path); continue
    for old, _ in pairs:
        if s.count(old) != 1:
            sys.exit("gagal: titik tidak ditemukan tepat satu kali (%d) di %s:\n%s\n(tidak ada file yang diubah)" % (s.count(old), path, old[:120]))
    todo.append((path, s, pairs))
for path, s, pairs in todo:
    for old, new in pairs:
        s = s.replace(old, new)
    open(path, "w", encoding="utf-8").write(s)
    print("selesai:", path)

# Minecraft clone di Luckfox (Accretion v3) -- MC_LFX_V1

Dunia voxel 64x32x64 yang menyambung (tanpa tepi), render software (DDA per piksel) di Luckfox, tampil di ESP32-S3 lewat
SPI link yang sama dengan DOOM: frame 320x200 berpalet 256 warna (`../accretion_doom/luckfox/vframe.h`), tombol dan
geser-lihat balik ke Luckfox. Satu core (`mc_core.h`) tidak tahu soal SPI/layar, jadi nanti bisa dipakai juga di ESP32-S3
untuk varian selain v3.

| File | Isi |
|---|---|
| `mc_core.h` | dunia + pembuat terrain, fisika, pilih/hancurkan/taruh blok, tekstur 16x16, palet, renderer, HUD, simpan/muat |
| `luckfox/mc.c` | program Luckfox: loop game, thread pengirim, input dari HP (pola `dg_luckfox.c`) |
| `test/mc_pc.c` | tes PC (`test/run.sh`, ASan + UBSan): dunia, fisika, blok, simpan/muat, render. Gambar contoh di `test/out/` |

## Build (Luckfox)
`cd luckfox && make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static` (sama dengan langkah doom di `release-luckfox.yml`).

## Pasang lewat HP (MC_LFX_V1)
Jalankan workflow *Release Luckfox*, lalu **Update > Luckfox** di HP. `mc` terpasang di `<folder SD>/.bin/mc`
(seperti emulator dan video). Kartu SD sering di-mount tanpa izin eksekusi: salin dulu ke `/tmp`, `chmod +x`, lalu jalankan.

## Coba sekarang (tanpa app di HP)
Sketsa mandiri `../accretion_doom/s3_doom/` sudah menampilkan frame 320x200 apa pun dari Luckfox, jadi bisa dipakai:
1. Flash `s3_doom/` ke S3 (menimpa firmware HP, flash ulang firmware HP sesudahnya).
2. Salin `mc` ke `/userdata` Luckfox, lalu `/etc/init.d/S99splfsd stop` dan `cd /userdata && ./mc -hs 54`.
3. Opsi: `-scale 2` (render 160x100 lalu diperbesar 2x, jauh lebih ringan), `-fps N`, `-seed N`, `-look 0.006` (sensitivitas geser), `-spihz`, `-spidev`, `-nosparse`.

Log tiap 2 detik: `render=.. ms`, `kirim=.. fps`, `S3 tampil=.. fps`. Angka `render` di Luckfox yang menentukan apakah `-scale 1` cukup.

## Kontrol (sementara, memakai tombol DOOM yang sudah ada)
| Tombol | Fungsi |
|---|---|
| Atas / Bawah | maju / mundur |
| Kiri / Kanan | putar |
| Geser kiri / kanan | geser samping |
| Geser jari di layar | lihat kiri-kanan (dx) |
| OK | lompat |
| FIRE (tahan) | hancurkan blok yang disorot |
| USE | taruh blok hotbar |
| RUN | lari |
| MAP (tahan) + Atas/Bawah | dongak / tunduk (sementara; kontrol asli menunggu geseran vertikal di paket INPUT) |
| MENU atau tombol senjata < > | ganti blok hotbar (6 slot) |
| QS / QL | simpan / muat dunia (`.savegame/mcworld.dat`) |

Keluar dari app (`BTN_QUIT`) atau link putus menyimpan dunia otomatis, lalu `mc` berhenti.

## App di HP (MC_APP_V1)
App **Minecraft** ada di Home (kategori Game). Ketuk **Main**: HP menulis `/.update/MC`, `updater.sh` menjalankan `mc`, frame tampil di
layar main DOOM yang sama. Tombol *Detail* memilih render ringan (`-scale 2`, bawaan) atau tajam (`-scale 1`, berat); pilihan tersimpan.
Kalau tombol Main abu-abu: jalankan **Update > Luckfox** supaya `mc` dan `updater.sh` terbaru terpasang (`/.update/mc.ok` muncul).
Dunia tersimpan otomatis saat keluar (ketuk Back 2x) atau link putus.

| Tombol di HP | Fungsi |
|---|---|
| Joystick kiri | maju / mundur / geser samping |
| Geser jari di kanan layar | lihat kiri-kanan |
| HAN (bulat merah, tahan) | hancurkan blok yang disorot |
| TAR (bulat hijau) | taruh blok hotbar |
| LOM (bulat biru) | lompat |
| LARI (kuning, tahan) | lari |
| LIHAT (tahan) + stik atas/bawah | dongak / tunduk |
| < > atau tombol jeda | ganti blok hotbar |
| QS / QL | simpan / muat dunia |

## Belum ada
Geseran vertikal untuk dongak/tunduk (sementara: tahan LIHAT + stik), suara, air, siang-malam, mob. Renderer ESP32-S3 untuk varian lain juga belum.

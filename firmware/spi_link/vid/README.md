# VID: pemutar video di Luckfox, tampil di ESP32-S3 (Accretion v3)   `VID_LFX_V1`

`vid` membuka video (mp4 H.264) di Luckfox, men-decode lewat program `ffmpeg` terpisah, lalu mengirim frame 320x200
ke layar HP lewat link SPI yang sama dengan DOOM/emulator. Suara: lihat `vaud.h` (perlu ffmpeg dengan libmp3lame, lihat workflow release-luckfox).

## Status
Teruji di PC (decode mp4, letterbox ke 320x200, palet kubus, tolak nama file berbahaya) dan tes `tests/splink/test_updater.sh`.
**Diuji di perangkat oleh maintainer** (video, suara, cache, buffer, laju adaptif). Video dipilih dan diputar dari app *Emulator* di HP (folder `videos/`).

## Pasang di Luckfox
1. `make CC=arm-rockchip830-linux-uclibcgnueabihf-gcc LDFLAGS=-static` di folder ini.
2. Bangun `ffmpeg` statis kecil (H.264 saja) dengan toolchain yang sama, contoh:
   `./configure --enable-cross-compile --cross-prefix=arm-rockchip830-linux-uclibcgnueabihf- --arch=arm --target-os=linux --enable-static --disable-shared --disable-everything --disable-doc --disable-network --disable-autodetect --enable-small --enable-protocol=file --enable-pipe --enable-demuxer=mov,matroska,avi --enable-parser=h264 --enable-decoder=h264 --enable-encoder=rawvideo --enable-muxer=rawvideo --enable-filter=scale,pad,fps,format --enable-swscale --disable-ffplay --disable-ffprobe`
3. Salin `vid` dan `ffmpeg` ke `<folder SD>/.bin/` (sama seperti `emugba`/`emunes`), `chmod +x`, lalu pakai `updater.sh` yang baru.
4. Updater menulis `/.update/mp4.ok` kalau keduanya ada.

## Pakai
- Manual: `./vid -f /userdata/accretion/film.mp4 -ff ./ffmpeg -hs 54` (tambah `-fps 15`, `-ss 30`, `-spihz 40000000`).
- Dari HP: tulis `/.update/MP4` (baris 1 path relatif ke folder SD, baris 2 detik mulai, opsional). State: `playing`, `play-ended`, `playerr`.
- Tombol: OK = jeda, kiri/kanan = mundur/maju 10 dtk, atas = putar 90 derajat, keluar app (`BTN_QUIT`) = berhenti.
- Tes tanpa SPI: `./vid -f video.mp4 -dump last.ppm` menulis frame ke-45 sebagai PPM.

## Batas
Hanya H.264 (decode software, Cortex-A7); video besar dikecilkan ke 320x200 dengan pita hitam. Kalau decode lebih lambat dari fps,
frame dilewati. 256 warna (kubus 6x7x6 + dither), sama dengan jalur DOOM/emulator; RGB565 penuh butuh perubahan di sisi S3.

## Mode RGB565 (opsional) `VID_RGB565_V1`
Aktif bawaan `VIDBG_V3`; buat file `.update/norgb565` di folder data untuk memaksa 256 warna. Saat diputar, cache yang sudah ada dipakai (565 dulu, lalu 256). Tekan lama kartu video untuk memilih cache latar RGB256 atau RGB565. Cache 565 berupa berkas terpisah `.565.vc` (±92 MB per menit), maks 12 fps.
Perlu firmware HP baru dan *Update Luckfox*; firmware HP lama otomatis dilayani 256 warna. Rekam layar/screenshot Luckfox tidak menangkap frame RGB565.

## Buffer besar `VID_BUF_V1`
Thread decode mengisi ring frame di RAM (64,5 KB per frame). Pemutar mulai setelah ring penuh, atau lebih awal kalau decode jelas lebih cepat
dari fps video, atau setelah `-fill` detik (20). Kalau ring kosong saat putar, video berhenti di frame terakhir, mengisi ulang ~8 dtk, lalu lanjut
(tidak ada lagi frame yang dilewati karena decode telat). Ukuran ring = `-bufmb` (24 MB) dikecilkan sesuai RAM bebas dikurangi kebutuhan ffmpeg.
Log tiap 5 dtk: `putar` (frame diambil dari ring), `kirim` (frame yang benar-benar lolos SPI), `decode`, `buffer`, `isi_ulang`.
Buffer hanya meratakan, tidak menambah kecepatan: kalau rata-rata `decode` di bawah fps video, buffer akan habis lagi dan video berhenti mengisi ulang.

## Laju mengikuti decode `VID_ADAPT_V1`
Pemutar mengukur laju decode dan mengatur kecepatan putar (`laju=` di log) antara 20% dan 100% fps target, sehingga ring tetap ~separuh
dan video jalan terus tanpa berhenti-isi-ulang. Kalau decode lebih lambat dari video, gerakan jadi lebih lambat dari aslinya (tanpa suara,
jadi tidak ada yang tak sinkron). `-adapt 0` mengembalikan laju tetap.

# VID: pemutar video di Luckfox, tampil di ESP32-S3 (Accretion v3)   `VID_LFX_V1`

`vid` membuka video (mp4 H.264) di Luckfox, men-decode lewat program `ffmpeg` terpisah, lalu mengirim frame 320x200
ke layar HP lewat link SPI yang sama dengan DOOM/emulator. Tanpa suara.

## Status
Teruji di PC (decode mp4, letterbox ke 320x200, palet kubus, tolak nama file berbahaya) dan tes `tests/splink/test_updater.sh`.
**Belum diuji di perangkat dan belum ada tombol/app di UI HP** (app "Video" di firmware HP masih harus dibuat).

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

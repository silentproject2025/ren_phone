# webview (WEB_LFX_V1) -- browser teks di Luckfox

Program Luckfox yang menampilkan halaman web (teks) di layar HP lewat jalur video SPI yang sama dengan Doom dan Minecraft:
frame 320x200 berpalet dikirim dengan `vtx.h`. Halaman datang dari ESP32-S3 (yang punya Wi-Fi/HTTPS) lewat `splweb.h`.

## Status

| Bagian | Status |
|---|---|
| `webtext.h` (HTML -> teks, URL), `webdraw.h` (gambar), logika penampil | diuji di PC (`sh tests/webview/run.sh`, dengan ASan/UBSan) |
| Protokol halaman S3 -> Luckfox (`splweb.h`) | diuji di PC di kanal yang membuang/merusak frame (`tests/splink/test_splweb.cpp`) |
| Peluncuran lewat `updater.sh` (`WEBTEST`) | diuji dengan biner tiruan (`sh tests/webview/test_launch.sh`) |
| Jalan di Luckfox + tampil di HP | **belum dicoba di perangkat** |
| Sisi S3 (WEB_S3_V1): unduh HTTP/HTTPS ke PSRAM + jawab frame `'U'`, memakai layar main Minecraft (`emuSys = 4`) | ditulis, **belum dicoba di perangkat** |
| Mode gambar (NetSurf) | belum |

## Uji dari HP saja, tanpa adb (WEB_PHONE_V1)

1. HP: *Daya/Update Luckfox*, ketuk dua kali sampai selesai. `webview` ikut terpasang bila rilis `luckfox-latest` memilikinya.
2. Buka app **Browser**, muat halaman (atau biarkan kosong), lalu ketuk chip **Web uji**. Halaman yang sedang tampil dibuka di `webview` (S3 mengunduhnya lewat WiFi); tanpa halaman, HP menulis halaman uji `/.web/test.html` bila belum ada dan membukanya. Tautan di halaman dibuka lewat S3 juga.
3. Keluar seperti keluar dari Minecraft (tombol Back). Sekali pakai: ketuk **Main** berikutnya kembali ke Minecraft.

## Uji lewat adb (tanpa mengubah firmware HP)

Tombol Minecraft di HP dipakai sebagai pintu masuk: bila ada berkas `.update/WEBTEST` dan `.bin/webview`, `updater.sh`
menjalankan `webview` sebagai pengganti `mc`. HP tidak tahu bedanya (sama-sama menerima frame 320x200).

1. Ambil `webview` dari rilis (workflow *Release Luckfox*) atau bangun sendiri (`make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static`).
2. Di folder layanan Luckfox (tempat `.update` dan `.bin` berada):
   ```
   adb push webview  <folder layanan>/.bin/webview
   adb push test.html <folder layanan>/.web/test.html      # halaman apa saja
   adb shell "echo .web/test.html > <folder layanan>/.update/WEBTEST"
   ```
3. Di HP: Aplikasi -> Minecraft -> Main. Layar menampilkan halaman, bukan dunia Minecraft.
4. Kembali normal: `adb shell rm <folder layanan>/.update/WEBTEST`.

Tombol (tata letak Minecraft):

| Tombol HP | Aksi |
|---|---|
| joystick atas/bawah | gulir 1 baris (tahan = berulang; LARI = 6 baris) |
| geser jari di layar | gulir |
| `<` `>` (slot blok) | tautan sebelumnya / berikutnya |
| HAN | halaman ke bawah |
| jeda | halaman ke atas |
| LOM | buka tautan terpilih (lewat S3) |
| TAR | kembali (riwayat 16 halaman) |

Bila gulir terbalik arahnya, jalankan dengan `-dragsign -1`.

## Opsi

`-f berkas.html` halaman lokal, `-b URL` alamat dasar untuk tautan relatif (bawaan `https://local/`), `-u URL` halaman awal bila tanpa `-f`,
`-hs GPIO`, `-spihz Hz`, `-spidev`, `-fps 5..30` (15), `-maxkb 64..2048` (768, batas ukuran halaman), `-dragsign 1|-1`.

Uji di PC tanpa SPI: `./webview -nospi -pages tests/webview/pages -u https://situs.test/ -keys "n.n.o..b" -dump hasil.ppm`
(`d`/`u` gulir, `n`/`p` tautan, `o` buka, `b` kembali, `f`/`g` halaman, `.` tunggu satu frame; `WV_TRACE=1` mencetak keadaan tiap frame).

## Yang didukung / tidak

Didukung: judul, h1-h6, p, br, hr, ul/ol/li, tautan, pre, tabel (jadi teks), alt gambar, entitas, UTF-8 dilipat ke ASCII (aksen dibuang).
Tidak ada CSS, JavaScript, gambar, form. Halaman dipotong di 12000 baris. Seluruh halaman disimpan di RAM (tanpa cache di SD, supaya kartu tidak aus).

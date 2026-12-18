# Minecraft clone di Luckfox (Accretion v3) -- MC_LFX_V1, inti MC_CORE_V2

Dunia voxel 64x32x64 yang menyambung (tanpa tepi), render software (DDA per piksel) di Luckfox, tampil di ESP32-S3 lewat
SPI link yang sama dengan DOOM: frame 320x200 berpalet 256 warna (`../accretion_doom/luckfox/vframe.h`), tombol dan
geser-lihat balik ke Luckfox. Satu core (`mc_core.h`) tidak tahu soal SPI/layar, jadi nanti bisa dipakai juga di ESP32-S3
untuk varian selain v3.

| File | Isi |
|---|---|
| `mc_core.h` | dunia + pembuat terrain (danau), fisika (air, naik 1 blok otomatis), pilih/hancurkan/taruh blok, tekstur 16x16, palet siang-malam, renderer, HUD, simpan/muat |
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
3. Opsi: `-scale 2` (render 160x100 lalu diperbesar 2x, jauh lebih ringan), `-fps N`, `-seed N`, `-look 0.006` (sensitivitas geser), `-tod X` (waktu hari saat mulai: 0 terbit, 0.25 siang, 0.5 senja, 0.75 malam), `-spihz`, `-spidev`, `-nosparse`.

Log tiap 2 detik: `render=.. ms`, `kirim=.. fps`, `S3 tampil=.. fps`, `hari=..` (waktu), `[air]` kalau sedang berenang. Angka `render` di Luckfox yang menentukan apakah `-scale 1` cukup.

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
| MENU atau tombol senjata < > | ganti blok hotbar (9 slot) |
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
| Ketuk hotbar | pilih slot 1..9 langsung |
| QS / QL | simpan / muat dunia |

## Baru di MC_CORE_V2
- **Tidak bisa terperangkap.** Semua blok kecuali bedrock bisa dihancurkan, dan blok hotbar tak terbatas, jadi selalu ada jalan keluar:
  - Terjebak di lubang yang terlalu dalam (lompat cuma 1,25 blok): **tunduk (geser jari ke bawah) lalu taruh blok**. Blok yang jatuh tepat di bawah kaki mengangkat pemain 1 blok (menara), ulangi sampai di tepi. Lompat + taruh juga bisa.
  - Terkurung batu di semua sisi: hancurkan dinding / langit-langit (FIRE), atau menara ke atas.
  - Naik 1 blok sekarang otomatis (jalan menabrak tangga = naik sendiri, kamera ikut naik mulus). Dinding 2 blok tetap harus dilewati dengan menara / digali.
  - Jaga-jaga: kalau badan entah bagaimana berada di dalam blok, pemain diangkat sampai bebas.
- **Lebih halus:** percepatan / perlambatan gerak (bukan langsung berhenti), fisika dipecah sub-langkah 20 ms (tidak menembus lantai tipis walau frame lambat), geser-lihat diperhalus (~35 ms), kamera naik tangga mulus, awan bergeser.
- **Air:** danau di cekungan, tembus pandang (dither, makin dalam makin pekat), bergelombang, bisa berenang (tahan LOM = naik, lepas = tenggelam pelan), keluar kolam ke tepi 1 blok otomatis, di bawah air layar biru. Dasar kolam bisa digali / ditimpa blok. Air belum mengalir.
- **Siang-malam:** satu hari = `MC_DAYLEN` detik (600 = 10 menit; ganti dengan `-DMC_DAYLEN=1200`). Matahari, bulan, bintang, senja oranye. Palet hanya dibangun ulang saat senja/fajar (sekitar tiap 7 detik, nol saat tengah hari / tengah malam) supaya link SPI tidak terus mengirim frame penuh.
- **Blok baru:** batu bulat (cobble), batu pasir (di bawah pasir), air. Hotbar jadi 9 slot (6 slot pertama sama seperti dulu, jadi tombol HP lama tidak bergeser): tanah, batu, pasir, kayu, papan, bata, cobble, daun, batu pasir.
- Spawn selalu di darat. Simpanan lama (`MCW1`) tetap termuat; format baru `MCW2` (menyimpan waktu hari).
- Geser vertikal untuk dongak/tunduk sudah ada di app HP (MC_TOUCH_V1); tahan LIHAT + stik tetap jalan untuk tombol fisik.

Catatan: HP perlu firmware dengan `mc_touch.h` baru (hotbar 9 slot) supaya ketukan hotbar tepat; tanpa itu hanya 6 slot kiri yang bisa diketuk (tombol < > tetap jalan untuk semua 9).

## Varian tanpa Luckfox (MC_LOCAL_V1)
Aether, ES3C35P, v1 dan v2 menjalankan `mc_core.h` langsung di ESP32-S3 (`firmware/phone/mc_local_renphone.ino`). App **Minecraft** di Home
sama dengan versi Luckfox: kontrol yang sama, dunia di `/mcworld.dat` (SD, atau FFat bila tanpa SD, format sama dengan Luckfox).
*Detail*: **Ringan** = 80x50 diperbesar 4x (`scale 4`), **Tajam** = 160x100 diperbesar 2x. Butuh PSRAM (~210 KB).
`firmware/phone/mc_core.h` adalah SALINAN `mc_core.h` di folder ini (sketch Arduino tidak bisa menyertakan file di luar foldernya);
ubah di sini lalu `cp mc_core.h ../../phone/mc_core.h`. `test/run.sh` memeriksa keduanya sama.

## Belum ada
Suara, mob, air mengalir, pencahayaan obor / bayangan, tekstur transparan (kaca), inventaris terbatas. Renderer ESP32-S3 untuk varian lain juga belum.

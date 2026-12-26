# Minecraft clone di Luckfox (Accretion v3) -- MC_LFX_V1, inti MC_CORE_V3 (`mc3_core.h`)

> Luckfox memakai `mc3_core.h` (V3, lihat bagian *MC_CORE_V3*). `mc_core.h` (V2) tinggal untuk mode lokal ESP32-S3. Bagian di bawah ini yang berawalan V2 masih berlaku untuk varian itu.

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

## MC_CORE_V3 (Luckfox) -- MC3_V1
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
| 10 slot dunia | `.savegame/mcworld3_1..10.dat` (~800 KB). Di Pengaturan: **PILIH DUNIA** lalu **BUKA DUNIA**. Pindah slot menyimpan dunia lama dulu. Simpanan V2 (`mcworld.dat`) tidak dimuat dan tidak disentuh |
| Render lebih cepat | Batas tinggi dunia (sinar ke langit berhenti lebih awal), `-ffast-math`, resolusi adaptif: *Tajam* turun sendiri ke 160x100 kalau render lebih lama dari jatah frame, naik lagi kalau lega (`-noauto` mematikan) |

### Menu (inventaris / crafting / pengaturan)
Buka: **ketuk slot hotbar yang sedang aktif** (butuh HP dengan `MC3_V1`, lihat bawah), atau tekan tombol jeda dua kali cepat.
Saat menu terbuka dunia berhenti. Stik: pilih. Ketuk layar: pasang blok ke slot aktif / buat barang / tukar. LOM: tab berikut
(Inventaris, Crafting, Pengaturan). Tahan layar (atau HANCURKAN): tutup. Ketuk slot lain di hotbar = ganti slot tujuan.
Pengaturan: tukar Survival/Kreatif, pindah ke dunia 1..10, dunia baru (acak, perlu ketuk dua kali), simpan sekarang.

### Sisi HP (MC3_V1, `mc_touch.h` + `doom_renphone.ino`)
Dulu `mcSlotPick` tidak pernah dikosongkan, jadi slot terakhir yang diketuk terkirim terus dan menimpa tombol `<` `>`. Sekarang
ketukan hotbar menjadi pulsa 180 ms; Luckfox membaca ketukan BARU (tepi naik). Tanpa patch HP semuanya tetap jalan, hanya
"ketuk slot aktif = buka inventaris" tidak tersedia (pakai tombol jeda dua kali, atau pasang patch HP dan flash ulang).

### Menu sentuh langsung (MC_TOUCHMENU_V1)
Selain stik dan geser jari, menu sekarang bisa dipakai hanya dengan mengetuk:

| Ketuk | Hasil |
|---|---|
| Judul tab (INVENTARIS / CRAFTING / PENGATURAN) | pindah ke tab itu |
| Sel di tab Inventaris | pasang blok itu ke slot hotbar aktif |
| Baris di tab Crafting | langsung buat barang (bahan kurang = hanya terpilih, ada pesan) |
| Baris di tab Pengaturan | jalankan: tukar mode, pindah dunia, dunia baru (ketuk dua kali), simpan |
| Di luar panel | tutup menu |

Geser jari (pindah kursor / ganti tab) dan tahan layar (tutup) tetap jalan. Cara kerjanya: HP mengirim koordinat ketukan terakhir di
byte 22..25 paket INPUT (panjang paket 26, dulu 22; x, lalu y | nomor urut << 10). Luckfox hanya memakainya kalau menu terbuka dan
mencocokkannya dengan tata letak `mc_draw_menu` di `mc_menu_tap` (`mc3_core.h`): kalau tata letak menu diubah, ubah juga fungsi itu
dan tes `MC_TOUCHMENU_V1` di `test/mc3_pc.c`. Pulsa USE dari ketukan yang sama dibuang supaya tidak jadi dua aksi. Bagian kiri atas
judul INVENTARIS (x < 56, y < 44 di layar HP) adalah tombol keluar app, jadi ketuk bagian kanannya.
Butuh firmware HP baru DAN `mc` baru. HP baru + `mc` lama jalan seperti dulu; HP lama + `mc` baru juga (tanpa ketuk langsung).

### Batas yang diketahui
- Cahaya obor tidak terhalang dinding (tembus ke sisi lain dinding tipis).
- Air digambar sebagai sel penuh (tinggi tingkat aliran tidak divisualkan); sumber air tidak bisa dipungut (tidak ada ember), hanya ditimpa blok.
- Mob tidak disimpan di berkas dunia (muncul lagi sesuai waktu / tempat). Belum ada suara, belum ada makanan.
- Layar menu memakai huruf 3x5 sendiri (hanya A-Z, 0-9 dan tanda dasar).

### Tes
`test/run.sh` menjalankan tes V2 (`mc_pc.c`), lalu 63 tes V3 (`mc3_pc.c`, ASan + UBSan, lalu ulang dengan flag Luckfox -O3 -ffast-math), termasuk
batas frame stack 2 KB. Gambar contoh di `test/out/m3_*.ppm`.

## Belum ada
V2 (varian ESP32-S3): suara, mob, air mengalir, obor / bayangan, kaca, inventaris. V3 (Luckfox): suara, makanan, ember air, mob disimpan ke berkas, cahaya yang terhalang dinding.


## MC_TOOLS_V1 / MC_HUNGER_V1: alat, tungku, kasur, lapar (hanya Luckfox, `mc3_core.h`)
Mode Survival sekarang punya kemajuan. Mode Kreatif tidak berubah: semua blok langsung pecah, tidak ada lapar.

| Hal | Aturan |
|---|---|
| Item | Id item menyambung setelah id blok (`I_INGOT` ... `I_SWORD3`, `MC_NID` = 44). `inv[]` dan `hot[]` memakai satu ruang id. Item tidak bisa dipasang sebagai blok. |
| Alat | Beliung (batu, bijih), kapak (kayu, kaktus, kasur), pedang (serangan), masing-masing kayu / batu / besi / berlian. Tanpa daya tahan (tidak habis dipakai). |
| Gali | Menahan tombol *hancurkan* mengisi bilah kecil di bawah crosshair. Tangan kosong: tanah 0,35 s, batu 2,2 s, berlian 4 s. Alat yang tepat membagi waktu dengan 2 / 3,5 / 5 / 7 (minimum 0,12 s). Alat yang salah tidak membantu. |
| Drop | Batu, batu bulat, batu pasir, bata, tungku, batu bara: butuh beliung apa saja. Bijih besi: beliung batu. Bijih emas dan berlian: beliung besi. Tanpa alat yang cukup blok tetap pecah tapi tidak menjatuhkan apa-apa (pesan di layar). |
| Serangan | Tangan 3,5; beliung 4-5,5; kapak 4,5-6; pedang 5 / 6 / 7 / 8. Babi (8 nyawa) menjatuhkan 1-2 daging mentah. |
| Tungku | 8 batu bulat. Resep bertanda *+ TUNGKU* (batang besi = bijih besi + batu bara, daging matang) hanya bisa dibuat kalau ada tungku dalam 3 blok. |
| Kasur | 6 daun + 3 papan. Ketuk kasur (tombol *taruh*) malam hari: waktu lompat ke pagi, zombie hilang, titik lahir pindah ke atas kasur. Siang hari: pesan saja. Kasur adalah satu blok penuh (renderer hanya mengenal kubus). |
| Lapar | 20 poin (10 paha di HUD). Turun 1 tiap 30 detik, 1,8x lebih cepat saat lari; tiap penyembuhan menambah 4 detik. Di atas 6: nyawa pulih (3,5 s per 1; di atas 17: 1,8 s). 0: kehilangan 1 nyawa tiap 4 detik tapi berhenti di 1. Daging mentah +3, matang +8. Makan = tombol *taruh* dengan daging di slot aktif. |
| Berkas | Format baru: `hdr[7] = MC_FMT2`, `inv[MC_NID]`, ekor 16 byte (kenyang). Berkas lama (`hdr[7] = 27`) tetap dimuat. |

Resep: 22 baris, daftar bergulir 6 baris. Tes: `bash test/run.sh` (ikon: `out/m3_hud_baru.ppm`, `out/m3_menu_*.ppm`, `out/m3_blok_baru.ppm`).

## MC_FARM_V1: peti, creeper, ternak, berkebun, ember (hanya Luckfox)
- **Peti** (8 papan): tombol *taruh* pada peti untuk membuka; judul atas / LOM menukar AMBIL dan SIMPAN. Dihancurkan = isi kembali ke tas. Maks 32 per dunia, tahan ledakan.
- **Creeper**: muncul di gelap, meledak 1,5 detik setelah dekat (jauhi > 3,5 blok untuk membatalkan).
- **Sapi, ayam**: daging mentah, bisa dimasak di dekat tungku.
- **Berkebun**: cangkul (2 papan + 2 batu bulat) pada rumput / tanah, tanam benih, panen setelah tinggi dan kuning. Lebih cepat tumbuh jika ada air dalam 4 blok. 3 gandum = roti. Maks 256 tanaman.
- **Ember** (3 batang besi): mengambil dan menuang sumber air.
- Format simpanan baru (inv[60] + peti). Simpanan lama dimigrasikan otomatis; `mc` lama tidak bisa membaca simpanan baru.

## MC_HOUSE_V1: rumah awal
Dunia **baru** dimulai di dalam rumah 7x7 (kasur, peti berisi bekal, tungku, obor) dengan kebun di depan pintu. Dunia lama tidak diubah.
Creeper tidak lagi menyulut kalau terhalang blok.

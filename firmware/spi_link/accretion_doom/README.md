# DOOM: jalan di Luckfox, tampil di ESP32-S3 (Accretion v3)

Layar 320x200 di tengah, SPI link 40 MHz. Efek suara dikirim ke HP sebagai PCM (`snd_luckfox.c`, hanya saat HP siap, lihat LFX_SND_V1); musik tidak ada. Sketsa `s3_doom/` mandiri tetap bisu.

## S3
Arduino IDE: ESP32S3 Dev Module, PSRAM "OPI PSRAM", library LovyanGFX. Flash `s3_doom/`.
Ini menimpa firmware HP; flash ulang firmware HP kalau mau balik.

## Luckfox
1. Di PC (toolchain dari SDK Luckfox):
   `cd luckfox && make CC=arm-rockchip830-linux-uclibcgnueabihf-gcc LDFLAGS=-static`
2. Salin `doom` dan file WAD (DOOM1.WAD shareware atau freedoom1.wad) ke /userdata.
3. `/etc/init.d/S99splfsd stop`
4. `cd /userdata && ./doom -iwad doom1.wad -hs 54`
   (`-hs` = nomor GPIO pin HS di Luckfox; clock default 40000000, ubah dengan `-spihz`)

## Tombol
Kiri atas MENU (Esc). Kiri bawah panah. Kanan atas USE (buka pintu). Kanan bawah FIRE (juga OK di menu).

Gambar terbalik -> ubah `ROT` jadi 3 di s3_doom.ino. Merah/biru tertukar -> set `c.rgb_order = true`.

## Dijalankan dari HP (otomatis, tanpa ADB tiap main)
Syarat sekali pasang (Accretion v3, firmware HP baru):
1. `doom` dan `updater.sh` (versi baru) ada di `/userdata` Luckfox. Bisa lewat ADB sekali, atau lewat
   update Luckfox di HP (rilis `luckfox-latest` membawa `doom` kalau build-nya di CI berhasil).
2. WAD (`doom1.wad` / `freedoom1.wad`, dst) ada di `/userdata/accretion` (folder yang di HP tampil sebagai "SD").
3. Restart updater sekali: `/etc/init.d/S99splfsd stop; /etc/init.d/S99splfsd start`.
   Updater menulis `/userdata/accretion/.update/play.ok` kalau semua siap.

Lalu buka app **DOOM** di HP. Alurnya otomatis:
HP menulis `/.update/PLAY` -> `updater.sh` menghentikan `splfsd`, menjalankan `doom` -> gambar tampil di layar HP ->
keluar dari app (ketuk Back 2x / swipe naik dari bawah) -> HP mengirim `BTN_QUIT`, `doom` berhenti, `splfsd` hidup lagi.
Kalau `play.ok` / WAD di Luckfox tidak ada, app DOOM memakai mode lama (jalan di ESP32).
Tombol baru yang dikirim: OK (ENTER), geser kiri/kanan, lari, peta. Ganti senjata (< >) belum didukung di mode Luckfox.

## Frame jarang + geser-lihat halus (DOOM_LFX_SPARSE_MOUSE_V1)
Handshake kemampuan dua arah, jadi `doom` dan firmware HP boleh di-update terpisah (versi lama tetap jalan seperti dulu):

| | Luckfox lama | Luckfox baru |
|---|---|---|
| **HP / S3 lama** | frame penuh, geser = panah | frame penuh, geser = panah |
| **HP baru** | frame penuh, geser = panah | **frame jarang**, **geser-lihat halus** |

- **Frame jarang:** hanya blok 12 baris yang berbeda dari yang terakhir terkirim yang dikirim (paket terakhir, pembawa palet, selalu dikirim). Saat palet berubah (kilatan luka/item) dua frame berturut-turut dikirim penuh, dan tiap 60 frame ada refresh penuh supaya blok yang hilang di kabel pulih sendiri. Log Luckfox menampilkan `paket/frame=` dan `[jarang]` kalau aktif. Matikan dengan `./doom ... -nosparse`.
- **Geser-lihat halus:** HP mengirim selisih x jari (piksel) di paket INPUT (len 12: dx int16 di byte 8-9, kemampuan di 10-11); `doom` mengalikan dengan `-mouse N` (bawaan 8) lalu memasukkannya lewat `DG_MouseTake()` sebagai gerakan mouse. Log menampilkan `[mouse]`. Menu DOOM tetap memakai tombol (mouse diabaikan saat menu terbuka).
- `s3_doom/` (sketsa mandiri) tidak diubah: tidak mengiklankan kemampuan, jadi Luckfox mengirim frame penuh.
- Tes logika (PC): `./tests/vtx_sparse/run.sh`.

## Simpan cepat, muat cepat, simpan otomatis (DOOM_QSAVE_V1)
Hanya mode Luckfox, layar lebar (Accretion v3). Dua tombol kecil di margin kiri atas:

| Tombol | Fungsi |
|---|---|
| **QS** | Simpan cepat ke slot 4 (nama "QUICKSAVE"). Hanya saat di dalam level, hidup, menu tertutup. |
| **QL** | Muat simpanan terbaru: simpanan cepat, atau simpan otomatis sesi sebelumnya ("lanjut main"). Bisa dipakai dari layar judul. |

- **Simpan otomatis:** saat keluar dari app DOOM (HP mengirim `BTN_QUIT`) atau link putus, `doom` menyimpan ke slot 5 ("AUTOSAVE") lalu berhenti (maks 2,5 dtk). Tidak menyimpan kalau sedang mati, di menu utama, atau di layar judul.
- File ada di `<folder SD>/.savegame/` (`doomsav4.dsg`, `doomsav5.dsg`) dan `doomlast.txt` (slot terbaru + nama WAD). Folder `.savegame` tersembunyi karena diawali titik.
- Slot 4 dan 5 ikut tampil di menu Save/Load DOOM; pakai slot 0-3 untuk simpanan manual supaya tidak tertimpa.
- Muat cepat menolak simpanan dari WAD lain (pesan "SAVE IS FROM ANOTHER WAD"), karena peta Doom dan Freedoom berbeda.
- Butuh `doom` DAN firmware HP baru (bit `BTN_QSAVE`/`BTN_QLOAD` di `vframe.h`). Salah satu saja yang baru: tombol tidak muncul atau tidak berefek, simpan otomatis saat keluar tetap jalan dengan `doom` baru.

## Suara DOOM (LFX_SND_V1) dan biaya link
`snd_luckfox.c` memadukan sampai 16 kanal efek DMX menjadi mono 16-bit 11025 Hz mengikuti jam nyata. Thread pengirim mengirimnya ke HP dalam paket `A` (format 1) sesudah tiap frame, hanya kalau HP melaporkan keluaran audionya terbuka. Musik tidak ada.
Satu paket PCM = satu frame SPI penuh (4096 byte, ~1,83 ms; link maks ~545 paket/dtk), jadi dua pengaturan menjaga FPS:

| Makro (CFLAGS di Makefile) | Bawaan | Arti |
|---|---|---|
| `LFX_SND_MIN` | 640 | Sampel minimum per paket (~58 ms). 256 = perilaku lama (~35 paket/dtk, FPS turun ~2). |
| `LFX_SND_GATE` | 1 | Potongan PCM yang semuanya nol tidak dikirim; HP menulis hening sendiri. 0 = kirim semua (coba kalau earbuds berderak). |

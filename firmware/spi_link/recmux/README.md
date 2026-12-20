# REC: rekam layar + screenshot Luckfox (Accretion v3)   `REC_LFX_V1` / `REC_HW_V2`

Tombol **REC** dan **FOTO** muncul di layar main DOOM, emulator GBA/NES, dan Minecraft (margin kanan; Minecraft: pojok kanan atas).
Rekaman memakai **encoder video hardware bawaan Luckfox** (VENC di RV1103, H.264); screenshot disimpan sebagai PNG.

## Alur
1. Ketuk **REC**: HP mengirim denyut lewat byte [18] paket INPUT (bit2). `rec.h` (di-include `vtx.h`, jadi semua program pengirim frame ikut) mulai menulis
   `<folder data>/.rec/<app>_NNNN.nyxrec`: frame 320x200 berpalet 30 fps (selisih frame + PackBits, ~100-300 KB/dtk) dan PCM yang dikirim ke HP (suara game).
   Selama merekam hanya ada salinan 64 KB per frame dan penulisan ke kartu; **tidak ada encode video di CPU saat main**. Tombol berubah jadi **STOP** (merah).
2. Ketuk **STOP** (atau keluar dari game): rekaman ditutup. Batas: 20 menit, atau berhenti sendiri bila kartu tinggal 16 MB.
3. Setelah game keluar, `updater.sh` (`recpost`) menjalankan `recmux` di latar belakang (prioritas terendah):
   - `recmux` memperbesar frame 2x (640x400, kelipatan 16 syarat VENC) dan mengumpankannya ke **`rechw`** lewat pipa. Bila `rechw -caps` menjawab `REC_HW_V2 rgb nv12`, frame dikirim sebagai **NV12** (YUV420SP, 384 KB/frame, separuh RGB888; satu piksel asli = satu sampel chroma, jadi warna tidak berkurang); rechw V1 tidak mengenal `-caps`, maka dipakai RGB888 seperti dulu.
   - `rechw` = RK_MPI_VENC H.264 (CBR 3072 kbps, GOP 2 dtk, profil **High**, jatuh ke Main bila ditolak) pada encoder hardware; pola sama dengan contoh resmi Luckfox (kolam MB DMA, `SendFrame`, `GetStream`), tetapi dengan **3 blok DMA bergilir dan 2 frame di dalam encoder**: CPU membaca/menyiapkan frame berikutnya selagi encoder bekerja, dan `MmzFlushCache` dipanggil sebelum `SendFrame`. `GetStream` berbatas 5 dtk (tidak menggantung).
   - ffmpeg hanya **mengemas** (video `-c:v copy` + audio AAC) ke `<folder data>/videos/<app>_NNNN.mp4`, jadi muncul di daftar video app Emulator dan di Galeri.
   - Bila `rechw` tidak ada, encoder tidak bisa dibuka, atau gagal di tengah jalan, `recmux` otomatis memakai ffmpeg software (mpeg4) supaya rekaman tidak hilang. Log: `recmux: encoder hardware Luckfox (VENC H.264)` atau `... pakai encode software` di `/tmp/splfsd.log`.
4. Ketuk **FOTO**: `<folder data>/Screenshots/<app>_NNNN.png` (320x200, PNG berpalet), tombol hijau sebentar.

## Mode live (bawaan HIDUP, `REC_LIVE_V1`)
Video di-encode SELAGI merekam; alur "sesudah game keluar" di atas tetap menjadi cadangan otomatis. Mode live meng-encode H.264 pada VENC hardware SELAGI merekam, jadi MP4 siap beberapa detik setelah game keluar, bukan menunggu konversi penuh.
- **Matikan:** buat berkas kosong `<folder data>/.update/reclive_off` di Luckfox (atau `REC_LIVE=0`). Hapus berkas itu untuk menyalakan lagi.
- **Cara kerja:** saat REC ditekan, `rec.h` menjalankan `rechw` sebagai proses anak dan mengirim frame NV12 lewat thread sendiri (prioritas lebih rendah dari game; antrean penuh = frame live itu dilewati, sinkron waktu tetap benar karena frame dipilih menurut waktu seperti di `recmux`). Hasil: `.rec/<app>_NNNN.h264` + penanda `<app>_NNNN.live`.
- **Jaring pengaman:** `.nyxrec` TETAP ditulis (suara juga ada di situ). `recmux` hanya memakai hasil live bila penanda cocok (jumlah frame, fps, ukuran) dan `rechw` keluar bersih; selain itu ia meng-encode ulang dari `.nyxrec` seperti biasa. Live dilewati bila `rechw` tidak ada atau bukan V2 (`rechw -caps`).
- **Biaya saat main:** satu thread tambahan (palet -> NV12 640x400, 30 fps, ~384 KB per frame) + proses `rechw` (CPU kecil, kerja berat di VENC). Ini yang belum terukur di papan: kalau FPS game turun saat merekam, matikan dengan membuat `.update/reclive_off`.
- Kalau game ditutup tepat setelah STOP sebelum encode live selesai, penanda tidak ada dan `recmux` memakai jalur biasa (tidak ada rekaman yang hilang). `recmux -nolive` memaksa jalur biasa.

## Pasang
Update > Luckfox mengunduh `recmux`, `rechw`, dan `ffmpeg` baru (ffmpeg harus yang baru: butuh muxer mp4, encoder aac/mpeg4, demuxer h264). Program `doom`, `mc`, `emugba`, `emunes` juga harus yang baru (di sanalah `rec.h`). Firmware HP yang baru untuk tombolnya.
Manual: `./recmux -r /userdata/accretion -ff ./ffmpeg -hw ./rechw` (tambah `-sw` untuk memaksa software, `-rgb` untuk memaksa jalur RGB888 lama, `-keep` menyimpan .nyxrec, `-bgr` bila merah/biru tertukar di jalur hardware; opsi harus ditaruh sebelum nama berkas). `rechw -main` memaksa profil Main..

## Build
`make -C firmware/spi_link/recmux recmux CC=arm-rockchip830-linux-uclibcgnueabihf-gcc LDFLAGS=-static` dan
`make -C firmware/spi_link/recmux rechw CC=... SDK=<luckfox_pico_rkmpi_example>` (rechw dinamis terhadap `librockit`; header dan pustaka dari repo contoh Luckfox, lihat `release-luckfox.yml`).

## Status uji
- Di PC (`tests/rec/run.sh`, gcc + ffmpeg): perekam (30 fps, audio, palet berubah, screenshot saat merekam), pengubah, jalur hardware dengan `rechw` palsu berbasis libx264 (NV12, RGB888 paksa `-rgb`, dan rechw V1 tanpa `-caps`), jalur software, dan jatuh ke software saat `rechw` gagal. Isi video NV12 dibandingkan dengan RGB888 (PSNR 44-46 dB pada frame uji).
- `rechw.c` dikompilasi (`-fsyntax-only -Wall -Wextra`, bersih) terhadap header SDK Luckfox asli. **Belum dijalankan di perangkat** (V2 juga belum: pipeline 3 blok, NV12 dan profil High perlu dicoba di papan; kalau macet atau hasilnya aneh, jalankan `recmux -rgb` dan `rechw -main`, lalu lapor lognya): bila layanan kamera bawaan (rkipc) memegang kanal VENC, `rechw` mencoba kanal 0-3; bila semuanya terpakai ia keluar dengan kode 2 dan `recmux` memakai software.
  Bila warna merah/biru tertukar di MP4 hardware, jalankan `recmux` dengan `-bgr`.
- Suara hanya ikut bila HP sedang membuka speaker/TWS untuk game itu (paket PCM hanya dikirim saat itu).

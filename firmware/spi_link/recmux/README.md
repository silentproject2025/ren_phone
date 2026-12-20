# REC: rekam layar + screenshot Luckfox (Accretion v3)   `REC_LFX_V1` / `REC_HW_V1`

Tombol **REC** dan **FOTO** muncul di layar main DOOM, emulator GBA/NES, dan Minecraft (margin kanan; Minecraft: pojok kanan atas).
Rekaman memakai **encoder video hardware bawaan Luckfox** (VENC di RV1103, H.264); screenshot disimpan sebagai PNG.

## Alur
1. Ketuk **REC**: HP mengirim denyut lewat byte [18] paket INPUT (bit2). `rec.h` (di-include `vtx.h`, jadi semua program pengirim frame ikut) mulai menulis
   `<folder data>/.rec/<app>_NNNN.nyxrec`: frame 320x200 berpalet 30 fps (selisih frame + PackBits, ~100-300 KB/dtk) dan PCM yang dikirim ke HP (suara game).
   Selama merekam hanya ada salinan 64 KB per frame dan penulisan ke kartu; **tidak ada encode video di CPU saat main**. Tombol berubah jadi **STOP** (merah).
2. Ketuk **STOP** (atau keluar dari game): rekaman ditutup. Batas: 20 menit, atau berhenti sendiri bila kartu tinggal 16 MB.
3. Setelah game keluar, `updater.sh` (`recpost`) menjalankan `recmux` di latar belakang (prioritas terendah):
   - `recmux` memperbesar frame 2x (640x400, kelipatan 16 syarat VENC) dan mengumpankan RGB888 ke **`rechw`** lewat pipa.
   - `rechw` = RK_MPI_VENC H.264 (CBR 3072 kbps, GOP 2 dtk) pada encoder hardware; pola sama dengan contoh resmi Luckfox (kolam MB DMA, `SendFrame`, `GetStream`).
   - ffmpeg hanya **mengemas** (video `-c:v copy` + audio AAC) ke `<folder data>/videos/<app>_NNNN.mp4`, jadi muncul di daftar video app Emulator dan di Galeri.
   - Bila `rechw` tidak ada, encoder tidak bisa dibuka, atau gagal di tengah jalan, `recmux` otomatis memakai ffmpeg software (mpeg4) supaya rekaman tidak hilang. Log: `recmux: encoder hardware Luckfox (VENC H.264)` atau `... pakai encode software` di `/tmp/splfsd.log`.
4. Ketuk **FOTO**: `<folder data>/Screenshots/<app>_NNNN.png` (320x200, PNG berpalet), tombol hijau sebentar.

## Pasang
Update > Luckfox mengunduh `recmux`, `rechw`, dan `ffmpeg` baru (ffmpeg harus yang baru: butuh muxer mp4, encoder aac/mpeg4, demuxer h264). Program `doom`, `mc`, `emugba`, `emunes` juga harus yang baru (di sanalah `rec.h`). Firmware HP yang baru untuk tombolnya.
Manual: `./recmux -r /userdata/accretion -ff ./ffmpeg -hw ./rechw` (tambah `-sw` untuk memaksa software, `-keep` menyimpan .nyxrec, `-bgr` bila merah/biru tertukar di jalur hardware).

## Build
`make -C firmware/spi_link/recmux recmux CC=arm-rockchip830-linux-uclibcgnueabihf-gcc LDFLAGS=-static` dan
`make -C firmware/spi_link/recmux rechw CC=... SDK=<luckfox_pico_rkmpi_example>` (rechw dinamis terhadap `librockit`; header dan pustaka dari repo contoh Luckfox, lihat `release-luckfox.yml`).

## Status uji
- Di PC (`tests/rec/run.sh`, gcc + ffmpeg): perekam (30 fps, audio, palet berubah, screenshot saat merekam), pengubah, jalur hardware dengan `rechw` palsu berbasis libx264, jalur software, dan jatuh ke software saat `rechw` gagal. Isi video dicocokkan dengan frame asli.
- `rechw.c` dikompilasi (`-fsyntax-only`) terhadap header SDK Luckfox asli. **Belum dijalankan di perangkat**: bila layanan kamera bawaan (rkipc) memegang kanal VENC, `rechw` mencoba kanal 0-3; bila semuanya terpakai ia keluar dengan kode 2 dan `recmux` memakai software.
  Bila warna merah/biru tertukar di MP4 hardware, jalankan `recmux` dengan `-bgr`.
- Suara hanya ikut bila HP sedang membuka speaker/TWS untuk game itu (paket PCM hanya dikirim saat itu).

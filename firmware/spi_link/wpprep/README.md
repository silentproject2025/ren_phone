# wpprep -- cache wallpaper untuk Accretion v3 (WPPIPE_V1)

Program Luckfox yang membuat `/.wpc/<nama>_<W>x<H>.wp` dari wallpaper di folder data: gambar RGB565 yang sudah dipotong pas layar
(gaya cover, dua orientasi) + salinan buram untuk kaca widget Home. HP membacanya langsung (tanpa decode JPEG, tanpa bake blur) dan
memakai jalur JPEG lama kalau cache belum ada. Format dan penamaan: `firmware/phone/wpblur_core.h` (bagian WPPIPE_V1).

    wpprep -r /userdata/accretion -w 480 -h 320     # buat/perbarui cache (dijalankan updater.sh saat HP menulis /.update/WPPREP)
    wpprep -T                                       # hanya uji RGA: 0 = RGA benar, 1 = tidak (dipakai CPU)
    wpprep -r ... -c                                # paksa CPU

* RGA dipakai untuk crop+skala RGB888 -> RGB565. Sebelum dipakai diuji dgn gambar berpita warna dan dibandingkan dgn CPU; menyimpang = CPU.
* Decode JPEG di CPU (stb_image; sumber > 6 MP atau RAM kurang dilewati; sumber rusak/terlalu besar ditandai `<nama>.bad`).
* Build: `arm-rockchip830-linux-uclibcgnueabihf-g++ -O2 -static -Ifirmware/phone -I<librga>/include wpprep.cpp <librga>/libs/Linux/gcc-uclib-armhf/librga.a -lpthread` (toolchain uClibc dari SDK Luckfox + librga versi **uclib**, sama dgn libc di HP; jangan pakai `arm-linux-gnueabihf` / `gcc-armhf` yang glibc) (tambah `-DWPP_NO_RGA` utk CPU saja; CI melakukannya otomatis kalau build RGA gagal).
* Tes: `bash tests/wpprep/run.sh` (PC, dengan librga tiruan di `tests/wpprep/mock`).
* Label foto oleh NPU (GALAI_V1): `wpprep -g` ikut melabeli foto bila build-nya punya NPU (`-DGALAI_RKNN`) dan ada `<folder data>/.bin/gal_cls.rknn` + `gal_cls_labels.txt` (ganti dgn `-m <model> -L <label>`). Hasil: `/.gal/labels.bin`. Penanda `GALAI_NPU_V1` dicetak hanya oleh build dgn NPU. Lihat `firmware/spi_link/galai/README.md`.

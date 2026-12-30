# Accretion v3 - LVGL High Performance (uji)

Firmware terpisah (bukan firmware HP). Build: workflow "Build Accretion v3 LVGL".

Preset: CPU 240 MHz, -O3, flash QIO 80 MHz, PSRAM OPI, SPI layar 80 MHz + DMA,
2 buffer gambar 480x48 di RAM internal, refresh 16 ms, sentuh dibaca tiap 10 ms.

Pasang lewat OTA: app Update -> tambah branch "lvgl" -> Cek update -> Unduh & Pasang.
Balik: tombol "Kembali" di layar, atau tahan BOOT 2 detik. Tekan BOOT singkat: ganti SPI 80/60/40 MHz.
Sesudah balik, pilih lagi channel "main" supaya update HP normal.

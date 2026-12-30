# Accretion v3 - LVGL High Performance (uji)

Firmware terpisah (bukan firmware HP). Build: workflow "Build Accretion v3 LVGL".

Preset: CPU 240 MHz, -O3, flash QIO 80 MHz, PSRAM OPI, SPI layar 80 MHz + DMA,
2 buffer gambar 480x48 di RAM internal, refresh 16 ms, sentuh dibaca tiap 10 ms.

Flash tanpa menghapus pengaturan:
- boot_app0.bin di 0xE000
- firmware-accretion3-lvgl.bin di 0x10000

Layar korup: tekan BOOT untuk turun ke 60 / 40 MHz.
Kembali ke firmware HP: flash ulang firmware accretion3 dengan cara yang sama.

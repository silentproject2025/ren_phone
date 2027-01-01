#pragma once
#define RP_STR_(x) #x
#define RP_STR(x)  RP_STR_(x)   // angka pin -> string (utk teks "cek wiring")
// display_conf.h -- PROFIL LAYAR. Dibaca phone.ino, hw_conf.h, about_renphone.ino.
//
// Default (tanpa flag apa pun) = ILI9341 240x320 + sentuh resistif XPT2046
// -> perilaku LAMA, tidak berubah sama sekali.
//
// Build layar 3,5" : tambahkan  -DRP_DISPLAY_ST7796  ke compiler.cpp.extra_flags
// (sudah dilakukan otomatis oleh job "st7796" di .github/workflows/build-firmware.yml).
//
// Semua nilai di bawah bisa ditimpa lewat -D... tanpa mengedit file ini.
//
// NAMA BOARD (RP_BOARD_NAME, dibaca About Phone): ILI9341 = "Accretion v1", ST7796 = "Accretion v2",
// Aether Board = "Aether Board", ES3C35P = "ES3C35P", Accretion v3 = "Accretion v3" (ST7796 + coprocessor Luckfox, -DRP_BOARD_ACCRETION_V3;
// RP_DISP_ID "accretion3", channel OTA "-accretion3"). Hanya nama tampilan: RP_DISP_ID / RP_CH_SUFFIX (channel OTA,
// pencocokan display= di info.txt) TIDAK berubah. Bisa ditimpa: -DRP_BOARD_NAME='"Nama Lain"'.

// =====================================================================
// AETHER BOARD  (-DRP_BOARD_AETHER)
// ESP32-S3 + layar SPI + sentuh kapasitif FT6336U (I2C 0x38, register sama dgn FT6236)
// + kartu SD lewat SPI yg BERBAGI bus dgn layar (SCK/MOSI/MISO sama, CS beda).
// Dianggap panel ST7796 480x320 (jalur kode kapasitif/ST7796 dipakai ulang).
// Semua nilai bisa ditimpa lewat -D... tanpa mengedit file ini.
// =====================================================================
#if defined(RP_BOARD_AETHER)
  #ifndef RP_DISPLAY_ST7796
  #define RP_DISPLAY_ST7796
  #endif
  #define RP_DISP_ID          "aether"
  #define RP_DISP_NAME        "Aether Board: ST7796 480x320, sentuh FT6336U"
  #ifndef RP_BOARD_NAME
  #define RP_BOARD_NAME       "Aether Board"
  #endif
  #define RP_CH_SUFFIX        "-aether"
  #define RP_PIN_SCLK         12
  #define RP_PIN_MOSI         11
  #define RP_PIN_MISO         13
  #define RP_PIN_TFT_CS       10
  #define RP_PIN_TFT_DC       7
  #define RP_PIN_TFT_RST      4
  #define RP_PIN_TFT_BL       3
  #define RP_SD_SPI           1      // SD lewat SPI (bukan SDMMC) -> SD_MMC dialihkan ke library SD (lihat phone.ino)
  #define RP_PIN_SD_CS        14
  #define RP_SD_FREQ          20000000
  #define RP_TOUCH_SDA        8
  #define RP_TOUCH_SCL        9
  #define RP_TOUCH_RST        5
  #define RP_TOUCH_INT        6      // tidak dipakai (sentuh di-polling), hanya dicatat
  // Bus sensor (MPU6050/INA219, Wire1): default ST7796 (5/4) bentrok dgn RST sentuh/RST layar -> pindah.
  // BATT_ADC_V1: GPIO1 sekarang = ADC baterai (pembagi 10k/10k), jadi SDA bus sensor pindah dari 1 ke 21.
  // Cocokkan dgn kabel MPU6050/INA219 di board-mu; timpa dgn -DRP_SENS_SDA=<pin> kalau beda.
  #ifndef RP_SENS_SDA
  #define RP_SENS_SDA         21
  #endif
  #define RP_SENS_SCL         2
  // Baterai: pembagi 10k x 10k di GPIO1 (ADC1_CH0: aman dipakai bersama WiFi). Rumus + kalibrasi ada di ina219_renphone.ino.
  #ifndef RP_BATT_ADC_PIN
  #define RP_BATT_ADC_PIN     1
  #endif
  #ifndef RP_ST7796_INVERT
  #define RP_ST7796_INVERT    1
  #endif
#endif

// =====================================================================
// ES3C35P  (-DRP_BOARD_ES3C35P)   ES3C35P_V1
// Elecrow / LCDwiki / Hosyond "3.5inch ESP32-S3 Display" (SKU ES3C35P, ES3C35P-NS tanpa speaker).
// ESP32-S3 N16R8 (16 MB flash, 8 MB PSRAM OPI) + layar IPS 320x480 ST77922 lewat QSPI + sentuh kapasitif yang
// menyatu di ST77922 (keluarga Sitronix ST7123, I2C 0x55, alamat register 16 bit) + SD 4-bit + ES8311 + speaker.
// Dianggap panel 480x320 landscape (jalur kode kapasitif/ST7796 dipakai ulang). Semua nilai bisa ditimpa lewat -D...
//
// Tidak ada di board ini: IMU, RTC, kamera. Hardware scroll ST7796 DIMATIKAN (RP_HW_SCROLL=0): tidak diverifikasi di ST77922.
// Audio: ES8311 (I2C 0x18 di bus sentuh) + MCLK 256*fs dari GPIO17 + amplifier speaker (PA) di GPIO1. Driver: es8311_core.h /
// es8311_codec.h (ES3C35P_AUDIO_V1). Mic dan speaker BERBAGI BCLK/WS, jadi tidak boleh terbuka bersamaan sbg dua objek I2S
// (lihat docs/hardware.md); telepon memakai satu objek duplex 16 kHz.
//
// Peta pin (sumber: wiki LCDwiki 3.5inch_ESP32-S3_Display):
//   LCD QSPI : CS 10 | SCLK 12 | D0 11 | D1 13 | D2 14 | D3 9 | RST = EN (bersama reset ESP32) | BL 41 (aktif HIGH)
//   Sentuh   : SDA 38 | SCL 39 | RST 48 | INT 47 | alamat 0x55   (I2C yang sama dipakai codec ES8311 @0x18 + konektor IIC)
//   SD (SDMMC): CLK 5 | CMD 4 | D0 6 | D1 7 | D2 2 | D3 3   (proyek memakai mode 1-bit: CLK/CMD/D0)
//   Audio    : PA enable 1 (aktif LOW) | MCLK 17 | BCLK 18 | WS 21 | DOUT 15 | DIN(mic) 16   (ES8311 @0x18, dipakai ES3C35P_AUDIO_V1)
//   Lain     : LED RGB (WS2812) 40 | ADC baterai 8 | konektor ekspansi IO45/IO46 | konektor serial UART0 RX44/TX43
// =====================================================================
#if defined(RP_BOARD_ES3C35P)
  #ifndef RP_DISPLAY_ST7796
  #define RP_DISPLAY_ST7796
  #endif
  #define RP_PANEL_ST77922    1
  #define RP_DISP_ID          "es3c35p"
  #define RP_DISP_NAME        "ES3C35P: ST77922 QSPI 480x320, sentuh ST77922 (0x55)"
  #ifndef RP_BOARD_NAME
  #define RP_BOARD_NAME       "ES3C35P"
  #endif
  #define RP_CH_SUFFIX        "-es3c35p"
  // layar QSPI: slot pin SPI dipakai ulang sbg IO0/IO1/IO2 (MOSI->IO0, MISO->IO1, DC->IO2); IO3 tetap
  #define RP_PIN_SCLK         12
  #define RP_PIN_MOSI         11     // QSPI D0
  #define RP_PIN_MISO         13     // QSPI D1
  #define RP_PIN_TFT_DC       14     // QSPI D2
  #define RP_PIN_QSPI_IO3     9      // QSPI D3
  #define RP_PIN_TFT_CS       10
  #define RP_PIN_TFT_RST      (-1)   // RST layar tersambung ke EN: butuh reset daya penuh, bukan reset lewat USB
  #define RP_PIN_TFT_BL       41
  // QSPI ST77922: 60 MHz batas atas (80 MHz merusak data di LovyanGFX). Mulai konservatif 40 MHz.
  #ifndef RP_DISP_SPI_FREQ
  #define RP_DISP_SPI_FREQ    40000000
  #endif
  #define RP_DISP_SPI_MAX_MHZ 60
  #ifndef RP_ST7796_INVERT
  #define RP_ST7796_INVERT    1      // panel ini butuh INVON. Warna negatif -> ganti 0
  #endif
  // ---- sentuh ST77922 (bukan FT6236) ----
  #define RP_TOUCH_ST77922    1
  #define RP_TOUCH_ADDR       0x55
  #define RP_TOUCH_SDA        38
  #define RP_TOUCH_SCL        39
  #define RP_TOUCH_RST        48
  #define RP_TOUCH_INT        47     // tidak dipakai (sentuh di-polling), hanya dicatat
  // ---- SD 4-bit di SDMMC (dipakai 1-bit: CLK/CMD/D0) ----
  #define RP_PIN_SD_CLK       5
  #define RP_PIN_SD_CMD       4
  #define RP_PIN_SD_D0        6
  // ---- bus sensor (Wire1): bus IIC board = 38/39 sudah dipakai sentuh -> pakai konektor ekspansi IO45/IO46 ----
  #ifndef RP_SENS_SDA
  #define RP_SENS_SDA         45
  #endif
  #ifndef RP_SENS_SCL
  #define RP_SENS_SCL         46
  #endif
  // ---- baterai: ADC di GPIO8 (ADC1_CH7, aman bersama WiFi). Rasio pembagi belum diketahui -> kalibrasi di Opsi Developer ----
  #ifndef RP_BATT_ADC_PIN
  #define RP_BATT_ADC_PIN     8
  #endif
  // ---- keluaran ----
  #define RP_PIN_NPX          40     // LED RGB WS2812 onboard
  #define RP_PIN_VIB          (-1)   // tidak ada motor getar (GPIO18 dipakai BCLK audio)
  // ---- UART ke ESP32-CAM / koprosesor: konektor serial UART0 (Serial lewat USB-C, jadi UART0 bebas; build wajib CDCOnBoot=cdc) ----
  #define RP_PIN_UART_RX      44
  #define RP_PIN_UART_TX      43
  // ---- audio ES8311 (ES3C35P_AUDIO_V1) ----
  #define RP_CODEC_ES8311     1
  #ifndef RP_CODEC_ADDR
  #define RP_CODEC_ADDR       0x18   // alamat I2C ES8311 (pin CE rendah)
  #endif
  #ifndef RP_PA_ACTIVE_LEVEL
  #define RP_PA_ACTIVE_LEVEL  0      // GPIO1: 0 = amplifier menyala saat LOW (sesuai wiki). Speaker diam padahal codec OK -> coba 1
  #endif
  #ifndef RP_ES8311_DAC_VOL
  #define RP_ES8311_DAC_VOL   0xBF   // reg 0x32: 0xBF = 0 dB (0xFF = +32 dB). Volume musik diatur lewat gain software
  #endif
  #ifndef RP_ES8311_MIC_GAIN
  #define RP_ES8311_MIC_GAIN  4      // reg 0x16: 0..7 = 0,6,..,42 dB (di atas PGA analog 30 dB). Rekaman terlalu keras/pecah -> turunkan
  #endif
  #define RP_PIN_I2S_MCLK     17
  #define RP_PIN_PA_EN        1
  #define AUDIO_I2S_BCLK      18
  #define AUDIO_I2S_LRC       21
  #define AUDIO_I2S_DOUT      15
  #define RP_PIN_MIC_SCK      18
  #define RP_PIN_MIC_WS       21
  #define RP_PIN_MIC_SD       16
  #define RP_HW_SCROLL        0
#endif
#ifndef RP_PANEL_ST77922
#define RP_PANEL_ST77922    0
#endif
// ST7789_V1: layar 2,8" ST7789 320x240 + XPT2046. Pin, UI, dan sentuh = build ILI9341; hanya panelnya beda.
#ifndef RP_PANEL_ST7789
#define RP_PANEL_ST7789     0
#endif
#if RP_PANEL_ST7789 && defined(RP_DISPLAY_ST7796)
  #error "RP_PANEL_ST7789 tidak bisa digabung dengan build ST7796"
#endif
#ifndef RP_ST7789_INVERT
#define RP_ST7789_INVERT    0      // warna negatif (hitam jadi putih) -> 1
#endif
#ifndef RP_ST7789_RGB_ORDER
#define RP_ST7789_RGB_ORDER 0      // merah <-> biru tertukar -> 1
#endif
#ifndef RP_DISP_OFFSET_ROT
#define RP_DISP_OFFSET_ROT  0     // ES3C35P_V1: landscape terbalik/cermin -> coba 1..7 (cfg.offset_rotation LovyanGFX)
#endif
#ifndef RP_TOUCH_ST77922
#define RP_TOUCH_ST77922    0
#endif
#ifndef RP_CODEC_ES8311
#define RP_CODEC_ES8311     0
#endif
// ES3C35P_AUDIO_V1: pin MCLK untuk setPins() ESP_I2S (-1 = tanpa MCLK, perilaku lama semua board lain)
#if RP_CODEC_ES8311
#define RP_I2S_MCLK         RP_PIN_I2S_MCLK
#else
#define RP_I2S_MCLK         (-1)
#endif

// =====================================================================
// ACCRETION v3 rev1  (-DRP_BOARD_ACCRETION_V3 -DRP_BOARD_ACCRETION_V3_R1)   V3R1_V1
// Fitur = Accretion v3, peta pin layar/sentuh mengikuti sketch uji tes_spi80_v3.ino yang sudah jalan.
// Harus di ATAS blok v3 dan blok default supaya nilai di sini yang dipakai.
// Pin GPIO 10 dan 11 sengaja TIDAK dipakai (sketch uji menjadikannya INPUT).
// =====================================================================
#if defined(RP_BOARD_ACCRETION_V3_R1)
  #ifndef RP_BOARD_ACCRETION_V3
  #error "RP_BOARD_ACCRETION_V3_R1 harus dipakai bersama -DRP_BOARD_ACCRETION_V3"
  #endif
  // layar ST7796
  #define RP_PIN_SCLK         18
  #define RP_PIN_MOSI         8
  #define RP_PIN_MISO         16
  #define RP_PIN_TFT_CS       9
  #define RP_PIN_TFT_DC       3
  #define RP_PIN_TFT_RST      12
  #define RP_PIN_TFT_BL       17
  // sentuh FT6236: pola sama dengan sketch uji
  #define RP_TOUCH_SDA        6
  #define RP_TOUCH_SCL        14
  #define RP_TOUCH_RST        7
  #define RP_TOUCH_I2C_HZ     100000
  #define RP_TOUCH_SIMPLE     1          // baca 5 byte dari 0x02, satu jari
  #define RP_TOUCH_POLL_MS    15
  #define RP_MULTITOUCH       0
  // pin yang diatur sketch uji saat boot
  #define RP_PIN_HOLD_HIGH    4          // ditahan HIGH (kemungkinan SD_CS modul layar)
  #define RP_PIN_IN_A         11
  #define RP_PIN_IN_B         10
  #define RP_PIN_IN_C         5          // kemungkinan CTP_INT
  // link Luckfox: CS & HS pindah (9 = CS layar, 8 = MOSI); CLK/MOSI/MISO sama dengan v3
  #define RP_LFX_PIN_CS       13
  #define RP_LFX_PIN_HS       21
  // bus sensor (Wire1)
  #define RP_SENS_SDA         1
  #define RP_SENS_SCL         2
  // speaker & motor getar: tidak ada pin bebas yang pasti aman -> mati; bisa diisi di Opsi Developer
  #define AUDIO_I2S_BCLK      (-1)
  #define AUDIO_I2S_LRC       (-1)
  #define AUDIO_I2S_DOUT      (-1)
  #define RP_SPK_OPTIONAL     1
  #define RP_PIN_VIB          (-1)
#endif
#ifndef RP_TOUCH_SIMPLE
#define RP_TOUCH_SIMPLE     0
#endif
#ifndef RP_TOUCH_POLL_MS
#define RP_TOUCH_POLL_MS    3
#endif
#ifndef RP_SPK_OPTIONAL
#define RP_SPK_OPTIONAL     0
#endif

// =====================================================================
// ACCRETION v3  (-DRP_BOARD_ACCRETION_V3)
// Turunan Accretion v2: ST7796 480x320 + sentuh FT6236, pin layar/sentuh/sensor/mic/UART-CAM SAMA dgn v2
// (diambil dari blok default di bawah). Tambahan: coprocessor Luckfox Pico Mini B lewat SPI
// (S3 = SPI slave di SPI3, Luckfox = master; lihat firmware/spi_link/).
// Kartu SD pindah ke slot TF Luckfox -> pin SD bekas (38/39/40) dipakai jalur SPI link.
// RP_SD_REMOTE=1: S3 TIDAK me-mount SD sendiri (RPC file ke Luckfox menyusul; sementara fallback FFat).
// Varian lain (v1, v2, Aether) tidak berubah sama sekali: semua blok ini hanya aktif dgn flag di atas.
// =====================================================================
#if defined(RP_BOARD_ACCRETION_V3)
  #ifndef RP_DISPLAY_ST7796
  #define RP_DISPLAY_ST7796
  #endif
  #if defined(RP_BOARD_ACCRETION_V3_R1)
  #define RP_DISP_ID          "accretion3r1"
  #define RP_DISP_NAME        "Accretion v3 rev1: ST7796 480x320, sentuh FT6236, coprocessor Luckfox"
  #ifndef RP_BOARD_NAME
  #define RP_BOARD_NAME       "Accretion v3 rev1"
  #endif
  #define RP_CH_SUFFIX        "-accretion3r1"
  #else
  #define RP_DISP_ID          "accretion3"
  #define RP_DISP_NAME        "Accretion v3: ST7796 480x320, sentuh FT6236, coprocessor Luckfox"
  #ifndef RP_BOARD_NAME
  #define RP_BOARD_NAME       "Accretion v3"
  #endif
  #define RP_CH_SUFFIX        "-accretion3"
  #endif
  #define RP_SD_REMOTE        1
  #define RP_LFX_LINK         1
  #ifndef RP_DOOM_LOCAL
  #define RP_DOOM_LOCAL       0          // DOOM_LFX_ONLY_V1: engine Doom ESP32 tidak ikut di-build; DOOM hanya lewat Luckfox
  #endif
  // Link SPI ke Luckfox (S3 = slave). Pin bebas di v2 setelah SD dipindah. Timpa dgn -DRP_LFX_PIN_*=<pin>.
  #ifndef RP_LFX_PIN_CLK
  #define RP_LFX_PIN_CLK      39       // bekas SD CLK
  #endif
  #ifndef RP_LFX_PIN_MOSI
  #define RP_LFX_PIN_MOSI     38       // master -> slave (bekas SD CMD)
  #endif
  #ifndef RP_LFX_PIN_MISO
  #define RP_LFX_PIN_MISO     40       // slave -> master (bekas SD D0)
  #endif
  #ifndef RP_LFX_PIN_CS
  #define RP_LFX_PIN_CS       9        // bekas CS XPT2046 (tidak dipakai di build ST7796)
  #endif
  #ifndef RP_LFX_PIN_HS
  #define RP_LFX_PIN_HS       8        // S3 -> Luckfox: "slave siap" (data-ready)
  #endif
  #ifndef RP_LFX_PIN_AUX
  #define RP_LFX_PIN_AUX      -1       // ATTN: S3 punya permintaan (v3 tanpa pembagi tegangan baterai)
  #endif
#endif

// Pin default (= nilai LAMA yg dulu tertulis langsung di phone.ino -> build non-Aether tidak berubah)
#ifndef RP_PIN_SCLK
#define RP_PIN_SCLK         12
#define RP_PIN_MOSI         11
#define RP_PIN_MISO         13
#define RP_PIN_TFT_CS       10
#define RP_PIN_TFT_DC       2
#define RP_PIN_TFT_RST      14
#define RP_PIN_TFT_BL       21
#endif
#ifndef RP_SD_SPI
#define RP_SD_SPI           0
#endif
#ifndef RP_SD_REMOTE
#define RP_SD_REMOTE        0          // 1 = kartu SD ada di coprocessor (Accretion v3), S3 tidak me-mount SD
#endif
#ifndef RP_DOOM_LOCAL
#define RP_DOOM_LOCAL       1          // DOOM_LFX_ONLY_V1: 1 = engine Doom ESP32 (lib ESP-DOOM) ikut di-build; 0 = hanya via Luckfox
#endif
#ifndef RP_LFX_LINK
#define RP_LFX_LINK         0          // 1 = ada link SPI ke Luckfox (hanya Accretion v3)
#define RP_LFX_PIN_CLK      (-1)
#define RP_LFX_PIN_MOSI     (-1)
#define RP_LFX_PIN_MISO     (-1)
#define RP_LFX_PIN_CS       (-1)
#define RP_LFX_PIN_HS       (-1)
#define RP_LFX_PIN_AUX      (-1)
#endif
#ifndef RP_LFX_HALT_MS
#define RP_LFX_HALT_MS      5000       // LFX_POWER_V1: jeda setelah perintah shutdown ke Luckfox sebelum S3 deep sleep (ms)
#endif

#if defined(RP_DISPLAY_ST7796)
  #ifndef RP_DISP_ID
  #define RP_DISP_ID          "st7796"
  #define RP_DISP_NAME        "ST7796 480x320, sentuh FT6236"
  #endif
  #ifndef RP_BOARD_NAME
  #define RP_BOARD_NAME       "Accretion v2"
  #endif
  #define RP_DISP_NATIVE_W    320          // lebar panel pada rotasi 0 (portrait)
  #define RP_DISP_NATIVE_H    480
  #define RP_TOUCH_CAPACITIVE 1            // FT6236: tidak perlu wizard kalibrasi
  #ifndef RP_CH_SUFFIX
  #define RP_CH_SUFFIX        "-st7796"    // channel OTA terpisah: channel-<branch>-st7796
  #endif

  // ST7796_DIFFPUSH_V1: push() hanya kirim pita baris yg berubah (lihat apply_st7796_diffpush.py).
  // 1 = bawaan (aktif). 0 = push penuh seperti dulu. Layar korup/ada sisa gambar -> coba -DRP_PUSH_DIFF=0 dulu.
  #ifndef RP_PUSH_DIFF
  #define RP_PUSH_DIFF        1
  #endif

  // ---- panel ----
  #ifndef RP_ST7796_INVERT
  #define RP_ST7796_INVERT    1            // default 1 (kebanyakan modul 3,5" ST7796 butuh INVON). Warna negatif/pucat -> ganti 0
  #endif
  #ifndef RP_ST7796_RGB_ORDER
  #define RP_ST7796_RGB_ORDER 0            // merah<->biru tertukar -> ganti 1
  #endif
  #ifndef RP_DISP_SPI_FREQ
  #define RP_DISP_SPI_FREQ    40000000     // fallback first boot (ST7796: mulai 40MHz, naikkan lewat Settings)
  #endif

  // ---- sentuh FT6236 (I2C 0x38) ----
  // Bus ini (Wire, SDA 6 / SCL 7) KHUSUS FT6236. MPU6050/INA219 ada di bus kedua (RP_SENS_*, Wire1) di bawah.
  // RST/INT = -1 artinya tidak dipakai (INT tidak perlu, sentuh di-polling).
  #ifndef RP_TOUCH_SDA
  #define RP_TOUCH_SDA        6            // TOUCH_SDA_GPIO6_V1 (sebelumnya 15)
  #endif
  #ifndef RP_TOUCH_SCL
  #define RP_TOUCH_SCL        7
  #endif
  #ifndef RP_TOUCH_RST
  #define RP_TOUCH_RST        -1
  #endif
  #ifndef RP_TOUCH_ADDR
  #define RP_TOUCH_ADDR       0x38
  #endif
  // TOUCH_PROBE_V1: clock I2C (Hz). Sentuh tidak stabil/kabel panjang -> coba 100000 atau 200000.
  #ifndef RP_TOUCH_I2C_HZ
  #define RP_TOUCH_I2C_HZ     400000
  #endif
  // Kalau sentuhan terbalik/tertukar setelah dites di layar asli, ubah salah satu saja:
  #ifndef RP_TOUCH_SWAP_XY
  #define RP_TOUCH_SWAP_XY    0            // 1 = tukar sumbu X<->Y pada raw chip sentuh (sebelum rotasi)
  #endif
  #ifndef RP_TOUCH_FLIP_X
  #define RP_TOUCH_FLIP_X     0            // 1 = balik sumbu X native (lebar 320, setelah swap, sebelum rotasi)
  #endif
  #ifndef RP_TOUCH_FLIP_Y
  #define RP_TOUCH_FLIP_Y     0            // 1 = balik sumbu Y native (tinggi 480, setelah swap, sebelum rotasi)
  #endif

  // SENS_BUS_V1: bus I2C KEDUA (Wire1) khusus MPU6050 + INA219. Bus 15/7 di atas sekarang
  // eksklusif untuk sentuh FT6236. Pin default = pin SPI sentuh XPT2046 (5/4) yang di build
  // ST7796 tidak dipakai. Wajib ada pull-up 4,7k-10k ke 3V3 (kebanyakan modul MPU6050/INA219 sudah punya).
  // Hindari GPIO 33-37 (PSRAM octal), 26-32 (flash), 19/20 (USB), 0/3/45/46 (strapping).
  #ifndef RP_SENS_SDA
  #define RP_SENS_SDA         5
  #endif
  #ifndef RP_SENS_SCL
  #define RP_SENS_SCL         4
  #endif
  #ifndef RP_SENS_I2C_HZ
  #define RP_SENS_I2C_HZ      400000
  #endif
  #define RP_SENS_WIRE        Wire1
  #if (RP_SENS_SDA==RP_TOUCH_SDA) || (RP_SENS_SDA==RP_TOUCH_SCL) || (RP_SENS_SCL==RP_TOUCH_SDA) || (RP_SENS_SCL==RP_TOUCH_SCL)
    #error "RP_SENS_SDA/SCL tidak boleh sama dengan pin sentuh RP_TOUCH_SDA/SCL (bus terpisah)"
  #endif
  #if defined(RP_BATT_ADC_PIN)   // BATT_ADC_V1
    #if (RP_BATT_ADC_PIN==RP_SENS_SDA) || (RP_BATT_ADC_PIN==RP_SENS_SCL) || (RP_BATT_ADC_PIN==RP_TOUCH_SDA) || (RP_BATT_ADC_PIN==RP_TOUCH_SCL)
      #error "RP_BATT_ADC_PIN bentrok dengan pin bus sensor / sentuh (pindahkan RP_SENS_SDA/SCL atau RP_BATT_ADC_PIN)"
    #endif
  #endif

  // Multi-touch: FT6236 melaporkan 2 jari. 1 = jari kedua dipakai game (DOOM/NES/Inferno).
  #ifndef RP_MULTITOUCH
  #define RP_MULTITOUCH       1
  #endif

  // DOOM: render 1:1 (320x200) di tengah layar 480x320, tanpa scaling.
  #define RP_DOOM_PANEL_W     480
  #define RP_DOOM_PANEL_H     320
  #define RP_DOOM_VIEW_X      80
  #define RP_DOOM_VIEW_Y      60
  // Inferno: lebar maksimum kolom raycaster
  #define RP_INF_MAX_COLS     480
#else
 #if RP_PANEL_ST7789
  #define RP_DISP_ID          "st7789"
  #define RP_DISP_NAME        "ST7789 320x240, sentuh XPT2046"
  #ifndef RP_BOARD_NAME
  #define RP_BOARD_NAME       "Accretion v1 ST7789"
  #endif
 #else
  #define RP_DISP_ID          "ili9341"
  #define RP_DISP_NAME        "ILI9341 320x240, sentuh XPT2046"
  #ifndef RP_BOARD_NAME
  #define RP_BOARD_NAME       "Accretion v1"
  #endif
 #endif
  #define RP_DISP_NATIVE_W    240
  #define RP_DISP_NATIVE_H    320
  #define RP_TOUCH_CAPACITIVE 0
  #define RP_MULTITOUCH       0
  // SENS_BUS_V1: build ILI9341 = perilaku lama (MPU6050 + INA219 di Wire, SDA 15 / SCL 7)
  #ifndef RP_SENS_SDA
  #define RP_SENS_SDA         15
  #endif
  #ifndef RP_SENS_SCL
  #define RP_SENS_SCL         7
  #endif
  #ifndef RP_SENS_I2C_HZ
  #define RP_SENS_I2C_HZ      400000
  #endif
  #define RP_SENS_WIRE        Wire
  #if RP_PANEL_ST7789
  #define RP_CH_SUFFIX        "-st7789"    // channel OTA sendiri, tidak tertukar dgn ILI9341
  #else
  #define RP_CH_SUFFIX        ""
  #endif
  #ifndef RP_PUSH_DIFF
  #define RP_PUSH_DIFF        1            // ILI_DIFFPUSH_V1: hanya kirim baris berubah + async; 0 = perilaku lama
  #endif
  #define RP_DISP_SPI_FREQ    60000000
  #define RP_DOOM_PANEL_W     320
  #define RP_DOOM_PANEL_H     240
  #define RP_DOOM_VIEW_X      0
  #define RP_DOOM_VIEW_Y      20
  #define RP_INF_MAX_COLS     320
#endif

// ---- Accretion v3: pin link Luckfox tidak boleh sama dgn pin lain yang dikenal build ini ----
#if RP_LFX_LINK
  #define RP_LFX_CLASH(p) ((p)==RP_PIN_SCLK || (p)==RP_PIN_MOSI || (p)==RP_PIN_MISO || (p)==RP_PIN_TFT_CS || \
                           (p)==RP_PIN_TFT_DC || (p)==RP_PIN_TFT_RST || (p)==RP_PIN_TFT_BL || \
                           (p)==RP_TOUCH_SDA || (p)==RP_TOUCH_SCL || (p)==RP_SENS_SDA || (p)==RP_SENS_SCL || \
                           (p)==18 || (p)==48 || (p)==47 || (p)==46 || (p)==45 || (p)==41 || (p)==42)
  #if RP_LFX_CLASH(RP_LFX_PIN_CLK) || RP_LFX_CLASH(RP_LFX_PIN_MOSI) || RP_LFX_CLASH(RP_LFX_PIN_MISO) || \
      RP_LFX_CLASH(RP_LFX_PIN_CS)  || RP_LFX_CLASH(RP_LFX_PIN_HS)   || RP_LFX_CLASH(RP_LFX_PIN_AUX)
    #error "Pin link Luckfox (RP_LFX_PIN_*) bentrok dengan pin layar/sentuh/sensor/mic/UART-CAM/getar/Neopixel"
  #endif
#endif

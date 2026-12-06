# PSRAM_BSS_V4 — sisa RAM internal statis yang dipindah ke PSRAM

Sumber: `ram_report` st7796 (RAM internal statis 147.608 B) + pembacaan kode tiap simbol.
Script: `python3 tools/patches/apply_psram_bss4_patch.py [--check] [--warm]` (idempoten; satu anchor meleset → tidak ada berkas berubah).

| Tier | Isi | Hemat (RAM internal) | Risiko performa |
|---|---|---|---|
| 1 (default) | data dingin: string path/nama, cache kecil, state app, heaplog, ebook, gallery, call/SIP, gutenberg, musik (judul/lirik), WIFI_SSID/PASS, dst. — 78 deklarasi | ±10,5 KB (+ sekitar 0,5 KB simbol <56 B yang tak tampil di laporan) | ~nol |
| 2 (`--warm`) | data hangat: baris blur `rowBE` ×3, tabel Home/Settings, state game (Inferno/Maze), `webServer`, `padWs`, host Nyx (`nyxHost/nyxMM/nyxBE`), sprite PPU, antrean AVI — +29 deklarasi | ±11,7 KB | kecil; cache data CPU menyerap. **Ukur dulu** (Nyx Score → PSRAM copy, FPS Home/Settings) |

Total ±22 KB dari 147,6 KB (15 %). Ditambah overlay sebelumnya: TCB dinamis (±10,5 KB saat task idle) dan tabel Doom per-sesi (±4,5 KB).

## Syarat tiap variabel yang dipindah
* nol-init (`.ext_ram.bss` **tidak memuat nilai awal**; `= ""` / `= {0}` aman, `= "/"` atau `= 5` akan hilang diam-diam).
* hanya disentuh `loop()` / task biasa — bukan ISR, bukan `IRAM_ATTR`, bukan buffer DMA.
* tipe struct polos (sudah dicek: tak ada default-member-init, tak ada konstruktor) — kecuali `WebServer`/`WebSocketsServer`, yang diinisialisasi saat runtime (atribut ditaruh sebelum nama, seperti `LGFX_Sprite EXT_RAM_BSS_ATTR x(&display)`).

## Sengaja TIDAK dipindah
| Simbol | Alasan |
|---|---|
| TCB task (`*TCB`, `*Tcb`) | FreeRTOS mewajibkan RAM internal (sudah ditangani `tcbpool.h`) |
| `emjStage`, `nyxLineBuf`, `lineBuf`, `nesPalette`, `nesPalWire` | jalur DMA / render |
| `chsAiSvB/Lmr/SvS/Kil/StAt`, `chsBd` (×2 salinan: sketch + `chess_smp.cpp`) | rekursi pencarian catur, ±9 KB total; juga dikompilasi di PC harness. Kandidat berikutnya **hanya bila** NPS diukur tidak turun |
| `rxb` di `musTask` | dibaca dari UART kamera 2–3 Mbaud, per byte |
| `musEq`, `musWaEq`, `musWaPk` | jalur audio |
| `rxLast`, `wsSub*` | callback audio/WiFi |
| `smM` (1,5 KB) | state allocator SysMem; dipanggil dari semua task, termasuk saat RAM kritis |
| header sprite `canvas`, `homeCache`, `transShot`, `wallpaperImg` | dibaca di setiap panggilan gambar |
| `hwsEng`, `hwsGen` | engine hardware scroll |
| `nesRomList`, `mjpegFileList`, `updFileList`, `vaHist` | array `String` |
| `apps` (1,6 KB), `themes`, `kb*`, `calc*Labels`, `infMap*`, `S_sfx`, `*_defaults_list` | `.data` berinisialisasi: tak bisa ke `.ext_ram.bss` (bisa dibuat `const` → flash, tapi butuh audit const-correctness + kompilasi) |
| `ppu` (nofrendo, 5,3 KB), `intercepts` dst. | emulator/Doom, jalur panas |
| `libespcoredump` (±2,8 KB) | **jangan dimatikan**: `partitions.csv` punya partisi `coredump` |

## Status verifikasi
* Anchor: 107/107 cocok & idempoten pada repo ini (+ overlay `TCB_DYN_V1`/`DOOM_DYN_V1`).
* Bentuk deklarasi: lolos `g++ -fsyntax-only` dengan makro `EXT_RAM_BSS_ATTR` aktif.
* **Belum di-build dengan toolchain ESP32 dan belum dijalankan di HP.** Cek: build → `ram_report` baru (angka `RAM internal statis` turun) → buka Chat, Gallery, Ebook, Call, Settings, Home scroll, Inferno, Remote Control, Gamepad.

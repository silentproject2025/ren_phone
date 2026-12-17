#pragma once

#include "display_conf.h"   // profil layar (ILI9341 default / ST7796) -> ukuran panel & posisi viewport DOOM

// hw_conf.h -- dibaca OTOMATIS oleh DoomGlue.cpp (library ESP-DOOM) lewat
// __has_include("hw_conf.h"). File ini WAJIB ada di folder sketch yang sama
// dengan phone.ino (bukan di dalam folder library), sama seperti pola tiap
// contoh resmi ESP-DOOM (examples/Minimal, examples/CanvasDisplay, dst).
//
// CATATAN PENTING (baca sebelum ubah-ubah):
// - Pin LCD/SD/tombol fisik yg biasanya didefinisikan di sini (DOOM_PIN_*)
//   SENGAJA TIDAK dipakai: ren_phone sudah punya objek `display` (LGFX)
//   sendiri yg dikonfigurasi & di-init di phone.ino (SPI2_HOST, pin sclk=12
//   mosi=11 miso=13 dc=2 cs=10 rst=14). doom_renphone.ino membungkus objek
//   `display` itu langsung (bukan bikin bus SPI baru), jadi DOOM_PIN_LCD_*
//   tidak relevan sama sekali di sini.
// - Input juga BUKAN 8 tombol fisik (SimpleButtons) spt contoh resmi --
//   ren_phone cuma punya 1 titik sentuh (XPT2046), jadi input DOOM
//   diimplementasikan sbg kontrol virtual (joystick kiri + drag-look kanan +
//   tombol TEMBAK/USE/PAUSE/KELUAR) di doom_renphone.ino, pola SAMA PERSIS
//   dgn skema layar-sentuh game "Inferno" yg sudah ada di phone.ino.
// - Audio (DOOM_AUDIO_V1): efek suara lewat speaker/earbuds HP, lihat RP_DOOM_AUDIO di bawah
//   dan RenPhoneDoomPCM di doom_renphone.ino.

// --- Panel & viewport -------------------------------------------------
// ILI9341 320x240 fisik. DOOM dipaksa jalan di ORIENTASI LANDSCAPE selagi
// app ini aktif (doomEnter() menyimpan orientasi lama & memaksa landscape,
// doomExit() mengembalikannya) -- doomgeneric_Create() cuma dipanggil SEKALI
// per sesi app, jadi ukuran panel di bawah ini HARUS konstan compile-time,
// tidak bisa ikut berubah kalau user gonta-ganti orientasi Setting seperti
// app lain (lihat catatan panjang soal ini di doom_renphone.ino).
#define DOOM_PANEL_W       RP_DOOM_PANEL_W   // ILI9341: 320x240 | ST7796: 480x320 (lihat display_conf.h)
#define DOOM_PANEL_H       RP_DOOM_PANEL_H

// DOOM asli selalu render di 320x200 (rasio 320:200 = 8:5). Cuma
// DOOM_VIEWPORT_W yg diisi (mode FILL) -> tinggi konten otomatis mengikuti
// rasio itu (200px), lalu DOOM_VIEWPORT_Y menaruhnya di TENGAH layar
// 240px (240-200=40 -> 20px sisa strip hitam di atas & bawah, bukan bug).
#define DOOM_VIEWPORT_W    320
#define DOOM_VIEWPORT_X    RP_DOOM_VIEW_X    // ST7796: 1:1 di tengah (80,60), tanpa scaling
#define DOOM_VIEWPORT_Y    RP_DOOM_VIEW_Y

// --- Audio (DOOM_AUDIO_V1) ---------------------------------------------
// RP_DOOM_AUDIO 1 = efek suara hidup (bawaan). 0 = bisu seperti dulu (DOOM_NO_AUDIO, DG_PCM tidak diisi).
// RP_DOOM_MUSIC 1 = ditambah musik (DOOM_MUSIC_SYNTH, mus_synth.cpp): lebih berat di CPU/RAM, belum diuji.
#ifndef RP_DOOM_AUDIO
#define RP_DOOM_AUDIO 1
#endif
#ifndef RP_DOOM_MUSIC
#define RP_DOOM_MUSIC 0
#endif
#if !RP_DOOM_AUDIO
#define DOOM_NO_AUDIO
#endif
#if RP_DOOM_AUDIO && RP_DOOM_MUSIC
#define DOOM_MUSIC_SYNTH
#endif

// --- WAD ---
// WAD TIDAK disertakan di sini (isu hak cipta) -- user wajib menaruh file
// WAD miliknya sendiri (mis. doom1.wad shareware, atau WAD retail yg
// dibeli) persis di path ini di kartu SD (root, via SD_MMC yg sudah dipakai
// ren_phone). doomEnter() di doom_renphone.ino akan menampilkan toast error
// yg jelas kalau file ini tidak ditemukan -- tidak bikin hang/crash.
#define DOOM_WAD_PATH      "/doom1.wad"

// --- Warna (jalur cepat DMA) -------------------------------------------
// 1 = tukar kanal R/B (panel BGR + buffer mentah, sama seperti NES). Kalau warna DOOM terbalik
// (merah jadi biru), ganti ke 0 lalu build ulang.
#define DOOM_SWAP_RB       0

// --- Diagnostik & memori ------------------------------------------------
// DOOM_STATS 1 = tampilkan fps/ms/status RAM di strip hitam atas layar (+ Serial tiap 1 detik).
#define DOOM_STATS         1
// DOOM_FPS_ONLY_V1: 0 = hapus 6 baris cyan (pps/gap/wait/dma/drw/unp) di DOOM via Luckfox; hanya "fps N" kuning yang tersisa.
// Ubah ke 1 kalau mau mengukur lagi link SPI.
#define DOOM_LFX_PROF      0
// Sisa heap internal yg DIJAGA (KB) -- framebuffer/colormap/buffer DMA cuma diambil dari RAM
// internal kalau setelah diambil masih sisa segini. Turunkan (mis. 32) kalau HUD menunjukkan
// VB/CM/BAND jatuh ke PSRAM; naikkan kalau WiFi/web gamepad jadi tidak stabil.
#define DOOM_INTERNAL_RESERVE_KB 80

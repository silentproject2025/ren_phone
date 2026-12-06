// =================================================================
// nes_osd_renphone.ino
// Fungsi-fungsi "wajib ada" yang diminta core nofrendo (osd.h), yang
// nilainya sepele/gak butuh hardware khusus Ren Phone -- termasuk juga
// loader ROM dari SD_MMC / LittleFS sbg fallback (karena fork nofrendo ini baca ROM lewat SATU
// pointer buffer penuh, bukan fopen/fread per-bank, lihat komentar di
// osd_getromdata() di bawah).
//
// TAB INI JUGA .ino -- taruh sejajar sama file lain, gak perlu extern.
// =================================================================

extern "C" {
  #include <noftypes.h>
  #include <osd.h>
  #include <nofrendo.h>
  #include <log.h>
}

// -----------------------------------------------------------------
// Path ROM yang lagi mau dimainkan. Diisi oleh nes_app_renphone.ino
// (nesEnter()) SEBELUM task nofrendo_main() di-start -- misal dari
// pilihan user di File Explorer, atau hardcode dulu buat testing.
// -----------------------------------------------------------------
char nesRomPath[160] = "/sdcard/roms/game.nes"; // <- GANTI/atur dari File Explorer

// -----------------------------------------------------------------
// osd_main: dipanggil dari dalam nofrendo_main(). Fork aslinya manggil
// main_loop("builtin", system_autodetect) -- kita ganti "builtin" jadi
// path ROM asli kita, dan system_nes (skip auto-detect, kita udah tau
// ini NES).
// -----------------------------------------------------------------
extern "C" int osd_main(int argc, char *argv[]) {
  extern volatile int nesExitRequested;
  Serial.printf("[NES] osd_main: mulai main_loop path=%s exitFlag=%d\n", nesRomPath, (int)nesExitRequested);
  int r = main_loop(nesRomPath, system_nes);
  Serial.printf("[NES] osd_main: main_loop return=%d\n", r);
  return r;
}

extern "C" int osd_init(void)     { Serial.println("[NES] osd_init dipanggil"); return 0; }
extern "C" void osd_shutdown(void) { }
extern "C" void osd_getmouse(int *x, int *y, int *button) { }

// -----------------------------------------------------------------
// Timer virtual: fork ini (lihat timing.c aslinya) TIDAK pakai timer
// interrupt beneran, cuma itung "tick" dari waktu berjalan / frekuensi
// target (60Hz NES). Kita ganti sumber waktunya ke millis() Arduino.
// -----------------------------------------------------------------
static int nesTimerFreq = 60;

extern "C" int osd_installtimer(int frequency, void *func, int funcsize,
                                 void *counter, int countersize) {
  nesTimerFreq = frequency;
  return 0;
}

extern "C" int osd_nofrendo_ticks(void) {
  return millis() / (1000 / nesTimerFreq);
}

// -----------------------------------------------------------------
// Filename helpers -- disalin apa adanya dari referensi nofrendo,
// gak ada yg perlu diubah utk ESP32.
// -----------------------------------------------------------------
extern "C" void osd_fullname(char *fullname, const char *shortname) {
  strncpy(fullname, shortname, PATH_MAX);
}

extern "C" char *osd_newextension(char *string, char *ext) {
  int l = strlen(string);
  while (l && string[l] != '.') l--;
  if (l) string[l] = 0;
  strcat(string, ext);
  return string;
}

extern "C" int osd_makesnapname(char *filename, int len) {
  return -1; // fitur snapshot PCX dimatikan, gak dipakai
}

// -----------------------------------------------------------------
// osd_getromdata() / osd_unloadromdata()
// PENTING: fork nofrendo ini baca ROM dgn cara BEDA dari nofrendo biasa
// -- rom_load() di nes_rom.c minta SATU pointer ke ISI FILE .nes PENUH
// di RAM (rominfo->rom nantinya nunjuk LANGSUNG ke tengah buffer ini,
// tanpa disalin lagi -- lihat rom_loadrom() di nes_rom.c). Makanya di
// sini kita HARUS baca seluruh file dari SD ke satu buffer malloc,
// bukan cuma buka FILE* biasa.
//
// Buffer ini WAJIB tetap hidup selama game jalan (jangan di-free
// sebelum nesExit()!), makanya disimpan di variabel static di luar
// fungsi supaya nempel sampai osd_unloadromdata() dipanggil manual.
// -----------------------------------------------------------------
static uint8_t *nesRomBuffer = nullptr;

// Baca file ROM penuh ke nesRomBuffer (PSRAM). Dipanggil dari nesPreloadRom() (task UI) --
// ATAU sbg cadangan dari osd_getromdata() kalau belum dipreload.
static const char *nesLoadRomFile() {
  Serial.printf("[NES] baca ROM: path=%s sd=%d ffat=%d\n",
                nesRomPath, (int)sdReady, (int)ffatReady);
  // name di sini sebenarnya path yg sama dgn nesRomPath (diteruskan
  // apa adanya oleh rom_load), tapi kita pakai nesRomPath langsung
  // biar konsisten sama yg di-set nesEnter().
  // Storage aktif (SD atau LittleFS) sudah dipilih di nesEnter() lewat
  // nesPickStorage(); cek lagi di sini buat jaga2.
  if (!sdReady && !ffatReady) {
    Serial.println("[NES] osd_getromdata: SD & LittleFS belum siap");
    return nullptr;
  }

  File f = nesFS().open(nesRomPath, FILE_READ);
  if (!f) {
    Serial.printf("[NES] osd_getromdata: gagal buka ROM %s\n", nesRomPath);
    return nullptr;
  }

  size_t sz = f.size();

  // Prioritaskan PSRAM kalau ada (game MMC1/MMC3 ukurannya bisa
  // ratusan KB) -- fallback ke heap biasa kalau PSRAM gak tersedia
  // (cukup utk game NROM kecil, ~32-40KB).
  if (psramFound()) {
    nesRomBuffer = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM);
  } else {
    nesRomBuffer = (uint8_t*)malloc(sz);
  }

  if (!nesRomBuffer) {
    Serial.printf("[NES] osd_getromdata: RAM kurang buat ROM %u byte\n", (unsigned)sz);
    f.close();
    return nullptr;
  }

  // AETHER_SD_FIX_V1: baca SD-SPI langsung ke PSRAM menghasilkan data NOL (ROM kosong -> layar blank).
  // Baca lewat bounce buffer RAM internal (DMA-capable), lalu salin ke PSRAM. Sama dgn pola di WAD DOOM.
  size_t got = 0;
  {
    const size_t CH = 4096;
    uint8_t* bounce = (uint8_t*)heap_caps_malloc(CH, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    if (!bounce) {
      got = f.read(nesRomBuffer, sz);   // cadangan: perilaku lama
    } else {
      while (got < sz) {
        size_t want = sz - got; if (want > CH) want = CH;
        size_t r = f.read(bounce, want);
        if (r == 0) break;
        memcpy(nesRomBuffer + got, bounce, r);
        got += r;
        if ((got & 0xFFFF) == 0) yield();
      }
      heap_caps_free(bounce);
    }
  }
  f.close();
  Serial.printf("[NES] osd_getromdata: %s, ukuran=%u terbaca=%u header=%02X %02X %02X %02X\n", nesRomPath,
                (unsigned)sz, (unsigned)got, nesRomBuffer[0], nesRomBuffer[1], nesRomBuffer[2], nesRomBuffer[3]);
  return (const char*)nesRomBuffer;
}

// FIX crash "assert failed: spi_flash_disable_interrupts_caches_and_other_cpu ...
// esp_task_stack_is_sane_cache_disabled()": LittleFS itu partisi FLASH internal, jadi tiap baca/tulis
// mematikan cache flash dulu. Task emulator stack-nya di PSRAM (lihat NES_TASK_STACK_BYTES di
// nes_app) -> stack PSRAM tidak bisa diakses saat cache mati -> assert -> reboot. SD card gak
// kena krn bukan lewat flash internal. Solusi: ROM dibaca SEKALI di task UI (stack internal)
// SEBELUM task emulator dibuat, lalu osd_getromdata() cuma mengembalikan buffer yg sudah siap.
bool nesPreloadRom() {
  if (nesRomBuffer) { free(nesRomBuffer); nesRomBuffer = nullptr; }
  if (!sdReady && !ffatReady) return false;
  return nesLoadRomFile() != nullptr;
}

extern "C" const char *osd_getromdata(const char *name) {
  if (nesRomBuffer) {
    Serial.printf("[NES] osd_getromdata: pakai ROM yg sudah dipreload (%s)\n", nesRomPath);
    return (const char*)nesRomBuffer;
  }
  return nesLoadRomFile();   // cadangan (mis. SD & belum dipreload)
}

extern "C" void osd_unloadromdata() {
  if (nesRomBuffer) { free(nesRomBuffer); nesRomBuffer = nullptr; }
}

#!/usr/bin/env python3
"""BOOT_FASTLOCK_V1: masuk ke lock screen lebih cepat setelah loader Luckfox hilang.

Temuan (dari video + kode setup() di firmware/phone/phone.ino):
  1. loadWallpaper() jalan DUA kali saat boot: sekali eksplisit di setup(), lalu sekali lagi di dalam
     applyOrientation(savedOrient,false) beberapa baris di bawahnya. Tiap panggilan = baca cache/JPEG dari
     Luckfox lewat SPI + wpBlurBake + wpDepthLoad + accentRefresh. Yang pertama selalu terbuang.
     -> panggilan eksplisit dihapus; hasil akhir sama karena applyOrientation() memuatnya dgn ukuran final.
  2. Blok exists()/mkdir() folder cache (MJPEG, UPDATE, APOD, NEO, EPIC, IMGLIB) = banyak bolak-balik RPC
     SPI ke Luckfox yang BARU boot, padahal baru dibutuhkan saat app dibuka.
     -> dipindah ke SETELAH bootToLockReveal() (lock screen sudah kelihatan).
  3. Log serial waktu: "[boot] FASTLOCK ..." supaya bisa diukur dari Serial Monitor.

Hanya firmware/phone/phone.ino yang diubah. Jalankan dari root repo:
  python3 apply_boot_fast_lock.py --check
  python3 apply_boot_fast_lock.py
Idempoten. Kalau satu anchor tidak cocok tepat 1x, TIDAK ada file yang diubah.
"""
import pathlib, sys

CHECK = "--check" in sys.argv
MARK = "BOOT_FASTLOCK_V1"
p = pathlib.Path("firmware/phone/phone.ino")
if not p.exists():
    sys.exit("GAGAL: firmware/phone/phone.ino tidak ketemu (jalankan dari root repo)")
s = p.read_text(encoding="utf-8", errors="surrogateescape")
if MARK in s:
    sys.exit("Patch sudah terpasang (BOOT_FASTLOCK_V1).")


def sub(old, new, name):
    global s
    n = s.count(old)
    if n != 1:
        sys.exit(f"GAGAL: anchor '{name}' ketemu {n}x (harus 1x). Tidak ada yang diubah.")
    s = s.replace(old, new, 1)


# 1) hapus loadWallpaper() eksplisit di setup() -- applyOrientation() di bawahnya sudah memuat wallpaper
sub("  loadWallpaper(); // v47: muat wallpaper custom kalau ada (fallback warna solid tema kalau gak ada)\n",
    "  // BOOT_FASTLOCK_V1: loadWallpaper() eksplisit dihapus. applyOrientation(savedOrient,false) di bawah sudah memanggilnya\n"
    "  // (ukuran layar final), jadi yang di sini cuma mengulang baca cache/decode + blur + depth + aksen = ~1 muat terbuang.\n",
    "loadWallpaper setup")

# 2) catat waktu mulai pasca-loader
sub("#if RP_SD_REMOTE\n  bootWaitLuckfox();   // BOOT_LOADER_V1\n#endif\n",
    "#if RP_SD_REMOTE\n  bootWaitLuckfox();   // BOOT_LOADER_V1\n#endif\n"
    "  const uint32_t bfT0 = millis();   // BOOT_FASTLOCK_V1: hitung waktu dari loader selesai sampai lock screen terlihat\n",
    "bfT0")

# 3) pindahkan blok folder cache ke setelah bootToLockReveal()
BLOCK = (
    "  if(sdReady && !SD_MMC.exists(MJPEG_FOLDER)){\n"
    "    SD_MMC.mkdir(MJPEG_FOLDER);\n"
    "  }\n"
    "  if(sdReady && !SD_MMC.exists(UPDATE_FOLDER)){\n"
    "    SD_MMC.mkdir(UPDATE_FOLDER);\n"
    "  }\n"
    "  apodEnsureCacheDir(); // v21: folder cache gambar+terjemahan APOD (/apod_cache)\n"
    "  // v22: folder cache app astronomi tambahan\n"
    "#if !RP_NO_NASAAPPS\n"
    "  neoEnsureCacheDir(); epicEnsureCacheDir(); imgLibEnsureCacheDir();\n"
    "#endif // RP_NO_NASAAPPS\n"
)
sub(BLOCK,
    "  // BOOT_FASTLOCK_V1: blok exists()/mkdir() folder cache dipindah ke bawah (setelah lock screen terlihat).\n",
    "blok folder cache")

sub("  renderCurrentFrame();          // canvas = lock screen; panel masih menampilkan frame boot\n"
    "  bootToLockReveal();            // v124: NyxOS mengecil ke atas -> lock screen membuka dari situ\n"
    "  needRedraw = false;\n",
    "  Serial.printf(\"[boot] FASTLOCK: loader selesai -> siap render %lu ms\\n\", (unsigned long)(millis()-bfT0));\n"
    "  renderCurrentFrame();          // canvas = lock screen; panel masih menampilkan frame boot\n"
    "  Serial.printf(\"[boot] FASTLOCK: render lock screen selesai +%lu ms\\n\", (unsigned long)(millis()-bfT0));\n"
    "  bootToLockReveal();            // v124: NyxOS mengecil ke atas -> lock screen membuka dari situ\n"
    "  needRedraw = false;\n"
    "  Serial.printf(\"[boot] FASTLOCK: lock screen terlihat +%lu ms\\n\", (unsigned long)(millis()-bfT0));\n"
    "  // BOOT_FASTLOCK_V1: pembuatan folder cache (dulu sebelum render lock screen) -- cuma dibutuhkan saat app dibuka.\n"
    + BLOCK,
    "reveal")

if CHECK:
    print("OK (--check): semua anchor cocok 1x, tidak ada file diubah.")
    sys.exit(0)

p.write_text(s, encoding="utf-8", errors="surrogateescape")
print("OK: BOOT_FASTLOCK_V1 terpasang di firmware/phone/phone.ino")

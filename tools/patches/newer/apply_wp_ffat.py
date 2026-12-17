#!/usr/bin/env python3
"""WP_FFAT_V1 (Accretion v3): wallpaper disimpan & dibaca dari FFat. Jalankan dari root repo: python apply_wp_ffat.py"""
import sys, pathlib

P = pathlib.Path("firmware/phone")
files = {n: (P / n).read_text(encoding="utf-8", errors="surrogateescape") for n in ("phone.ino", "theme_renphone.ino")}
if "WP_FFAT_V1" in files["phone.ino"]:
    sys.exit("Patch sudah terpasang.")

def sub(n, old, new):
    c = files[n].count(old)
    if c != 1:
        sys.exit(f"GAGAL: {n}: anchor ketemu {c}x: {old[:70]!r}\nTidak ada file yang diubah.")
    files[n] = files[n].replace(old, new)

H, T = "phone.ino", "theme_renphone.ino"

sub(H, "bool wallpaperFileExists(const char* path){\n",
'''// WP_FFAT_V1: di Accretion v3 salinan di FFat menang atas berkas bernama sama di Luckfox
static bool wpFfatOn(const char* path){
#if RP_SD_REMOTE
  return ffatReady && isWallpaperPath(path) && FFat.exists(path);
#else
  return false;
#endif
}
bool wallpaperFileExists(const char* path){
  if(wpFfatOn(path)) return true;
''')

# deklarasi di LUAR #if RP_SD_REMOTE, karena dipakai juga oleh jalur JPEG semua board
import re
m = re.findall(r"^  if\(!wpPath\) return false;.*$", files[H], re.M)
if len(m) != 1:
    sys.exit("GAGAL: anchor wpPath tidak ketemu. Tidak ada file yang diubah.")
sub(H, m[0], m[0] + "\n  const bool onFfat = wpFfatOn(wpPath);   // WP_FFAT_V1")
sub(H, "if(sdReady && wpcTryLoad(wpPath)){", "if(sdReady && !onFfat && wpcTryLoad(wpPath)){")
sub(H, "if(sdReady) f = SD_MMC.open(wpPath,FILE_READ);\n  else        f = FFat.open(wpPath,FILE_READ);",
       "if(sdReady && !onFfat) f = SD_MMC.open(wpPath,FILE_READ);\n  else                   f = FFat.open(wpPath,FILE_READ);")
sub(H, "if(sdReady) wpCacheSave(wpPath);", "if(sdReady && !onFfat) wpCacheSave(wpPath);\n  if(onFfat && FFat.exists(wpCachePath())) FFat.remove(wpCachePath());   // WP_FFAT_V1: salinan boot tak perlu")
sub(H, "if(sdReady){ wpcRequest();", "if(sdReady && !onFfat){ wpcRequest();")
sub(H, "(!sdReady && isWallpaperPath(filename)))", "((!sdReady || RP_SD_REMOTE) && isWallpaperPath(filename)))")

# app Tema menulis ke Luckfox: buang salinan FFat supaya wallpaper baru tidak tertutup
sub(T, "    if(ok){\n      if(thFsExists(\"/apps/theme/data/wallpaper1.jpg\"))",
'''    if(ok){
#if RP_SD_REMOTE   // WP_FFAT_V1
      if(sdReady && ffatReady && FFat.exists(dst)) FFat.remove(dst);
#endif
      if(thFsExists("/apps/theme/data/wallpaper1.jpg"))''')
sub(T, 'thRm("/wallpaper1.jpg"); thRm("/wallpaper2.jpg");\n',
'''thRm("/wallpaper1.jpg"); thRm("/wallpaper2.jpg");
#if RP_SD_REMOTE   // WP_FFAT_V1
  if(ffatReady){ FFat.remove("/wallpaper1.jpg"); FFat.remove("/wallpaper2.jpg"); }
#endif
''')

for n, t in files.items():
    (P / n).write_text(t, encoding="utf-8", errors="surrogateescape")
print("OK: WP_FFAT_V1 terpasang.")

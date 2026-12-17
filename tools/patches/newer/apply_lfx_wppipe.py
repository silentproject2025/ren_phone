#!/usr/bin/env python3
# WPPIPE_V1: pipeline wallpaper Luckfox (wpprep) + hook di HP. Jalankan dari root repo ren_phone:  python3 apply_lfx_wppipe.py
# Semua edit diperiksa dulu di memori; kalau ada yang tidak cocok, tidak ada file yang diubah.
import os, sys
EDITS = []
NEWFILES = {}
EDITS.append(('firmware/phone/wpblur_core.h', r'''    outBE[i] = wpbSwap(wpbMix(row[bx], cp, a5));
  }
}

#endif
''', r'''    outBE[i] = wpbSwap(wpbMix(row[bx], cp, a5));
  }
}

// =====================================================================
// WPPIPE_V1 -- berkas cache wallpaper buatan Luckfox (program wpprep), dibaca HP tanpa decode JPEG.
// Dipakai bersama oleh HP (phone.ino) dan wpprep.cpp supaya format & penamaan tidak bisa berbeda. Diuji: tests/wpprep.
//   Isi   : [WPC_HDR byte header][gambar W*H piksel RGB565, urutan BIG-endian sprite][salinan buram bw*bh piksel native]
//   Header: 0-3 "RPW1" | 4-5 W | 6-7 H | 8-11 ukuran file sumber | 12 WPB_DIV | 13 WPB_RADIUS | 14 WPB_PASSES | 15 = 0 (little-endian)
//   Nama  : /.wpc/<path sumber tanpa '/' awal, '/' -> '_'>_<W>x<H>.wp   (mis. /.wpc/wallpaper2.jpg_480x320.wp)
// Cache dianggap cocok hanya bila ukuran layar dan ukuran file sumber sama; gambar tetap boleh dipakai walau
// parameter blur beda (wpcBlurMatches() false -> HP membuat salinan buramnya sendiri).
// =====================================================================
#define WPC_HDR 16
static inline size_t wpcImgBytes(int w, int h)  { return (size_t)w * (size_t)h * 2u; }
static inline size_t wpcBlurBytes(int w, int h) { return (size_t)wpbDimW(w) * (size_t)wpbDimH(h) * 2u; }
static inline size_t wpcFileSize(int w, int h)  { return (size_t)WPC_HDR + wpcImgBytes(w, h) + wpcBlurBytes(w, h); }

// 0 = ok, -1 = terpotong (cap kurang)
static inline int wpcName(const char* src, int w, int h, char* out, size_t cap) {
  while (*src == '/') src++;
  int n = snprintf(out, cap, "/.wpc/");
  if (n < 0 || (size_t)n >= cap) return -1;
  size_t i = (size_t)n;
  for (; *src; src++) { if (i + 1 >= cap) return -1; out[i++] = (*src == '/') ? '_' : *src; }
  out[i] = 0;
  int m = snprintf(out + i, cap - i, "_%dx%d.wp", w, h);
  return (m < 0 || (size_t)m >= cap - i) ? -1 : 0;
}
static inline void wpcPut16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void wpcPut32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static inline uint32_t wpcGet16(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static inline uint32_t wpcGet32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

static inline void wpcPutHdr(uint8_t* p, int w, int h, uint32_t srcSize) {
  memcpy(p, "RPW1", 4); wpcPut16(p + 4, (uint32_t)w); wpcPut16(p + 6, (uint32_t)h); wpcPut32(p + 8, srcSize);
  p[12] = (uint8_t)WPB_DIV; p[13] = (uint8_t)WPB_RADIUS; p[14] = (uint8_t)WPB_PASSES; p[15] = 0;
}
// 0 = cache cocok utk layar w x h dan file sumber sebesar srcSize; selain itu jangan dipakai. fileSize = ukuran berkas cache.
static inline int wpcCheckHdr(const uint8_t* p, int w, int h, uint32_t srcSize, size_t fileSize) {
  if (memcmp(p, "RPW1", 4) != 0) return 1;
  if (wpcGet16(p + 4) != (uint32_t)w || wpcGet16(p + 6) != (uint32_t)h) return 2;
  if (wpcGet32(p + 8) != srcSize) return 3;
  const size_t imgOnly = (size_t)WPC_HDR + wpcImgBytes(w, h);
  if (fileSize != imgOnly + wpcBlurBytes(w, h) && fileSize != imgOnly) return 4;
  return 0;
}
// true = salinan buram di berkas dibuat dgn parameter yg sama dgn build ini (boleh dipakai langsung)
static inline int wpcBlurMatches(const uint8_t* p) { return p[12] == (uint8_t)WPB_DIV && p[13] == (uint8_t)WPB_RADIUS && p[14] == (uint8_t)WPB_PASSES; }

#endif
'''))
EDITS.append(('firmware/phone/wpblur_core.h', r'''#include <string.h>
''', r'''#include <string.h>
#include <stdio.h>      // snprintf (wpcName)
'''))
EDITS.append(('firmware/spi_link/luckfox/updater.sh', r'''doom) echo "$BASE/doom" ;; rgatest) echo "$BASE/rga_test" ;;''', r'''doom) echo "$BASE/doom" ;; rgatest) echo "$BASE/rga_test" ;; wpprep) echo "$BASE/wpprep" ;;'''))
EDITS.append(('firmware/spi_link/luckfox/updater.sh', r'''for n in updater splfsd conf doom rgatest; do''', r'''for n in updater splfsd conf doom rgatest wpprep; do'''))
EDITS.append(('firmware/spi_link/luckfox/updater.sh', r'''if [ "$name" = doom ]; then            # program manual: tidak ada uji coba, versi lama ada di doom.old''', r'''if [ "$name" = doom ] || [ "$name" = wpprep ]; then   # program manual: tidak ada uji coba, versi lama ada di <nama>.old'''))
EDITS.append(('firmware/spi_link/luckfox/updater.sh', r'''# ESP32 menulis $UP/PLAY (isi: nama file WAD di $ROOT).''', r'''# WPPREP_V1: tanda utk ESP32 bahwa program wpprep terpasang (/.update/wpp.ok), sama seperti playcap utk doom.
wppcap() {
  if [ -x "$BASE/wpprep" ]; then [ -f "$UP/wpp.ok" ] || echo 1 >"$UP/wpp.ok"; else rm -f "$UP/wpp.ok"; fi
}
# ESP32 menulis $UP/WPPREP (isi: "<lebar> <tinggi>" layar). wpprep menyiapkan cache wallpaper ($ROOT/.wpc) di latar dgn prioritas
# terendah dan TIDAK menghentikan daemon file. Satu proses pada satu waktu (kunci $UP/wpp.run). Double fork supaya tak ada zombie.
wppre() {
  read -r tw th <"$UP/WPPREP"; rm -f "$UP/WPPREP"
  case "$tw$th" in ''|*[!0-9]*) return ;; esac
  [ -x "$BASE/wpprep" ] || return
  [ -f "$UP/wpp.run" ] && return
  touch "$UP/wpp.run"
  N=; command -v nice >/dev/null 2>&1 && N="nice -n 19"
  ( ( $N "$BASE/wpprep" -r "$ROOT" -w "$tw" -h "$th"; rm -f "$UP/wpp.run" ) >>"$LOG" 2>&1 & )
}
# ESP32 menulis $UP/PLAY (isi: nama file WAD di $ROOT).'''))
EDITS.append(('firmware/spi_link/luckfox/updater.sh', r'''mkdir -p "$UP"
''', r'''mkdir -p "$UP"
rm -f "$UP/wpp.run"                      # WPPREP_V1: sisa kunci bila listrik mati saat wpprep jalan
'''))
EDITS.append(('firmware/spi_link/luckfox/updater.sh', r'''  playcap
  [ -f "$UP/PLAY" ] && play
  [ -f "$UP/READY" ] && apply
''', r'''  playcap
  wppcap
  [ -f "$UP/PLAY" ] && play
  [ -f "$UP/READY" ] && apply
  [ -f "$UP/WPPREP" ] && wppre
'''))
EDITS.append(('firmware/phone/ota_check_renphone.ino', r'''  { "rgatest", "rga_test",    "", 0 },   // RGA_OTA_V1
''', r'''  { "rgatest", "rga_test",    "", 0 },   // RGA_OTA_V1
  { "wpprep",  "wpprep",      "", 0 },   // WPPIPE_V1
'''))
EDITS.append(('firmware/phone/ota_check_renphone.ino', r'''strcmp(it.name, "doom") == 0 || strcmp(it.name, "rgatest") == 0)''', r'''strcmp(it.name, "doom") == 0 || strcmp(it.name, "rgatest") == 0 || strcmp(it.name, "wpprep") == 0)'''))
EDITS.append(('firmware/phone/phone.ino', r'''bool wallpaperFileExists(const char* path);
''', r'''bool wallpaperFileExists(const char* path);
#if RP_SD_REMOTE
void wpcInvalidate(const char* srcPath);   // WPPIPE_V1: buang cache wallpaper buatan Luckfox utk file sumber ini
#endif
'''))
EDITS.append(('firmware/phone/phone.ino', r'''    if (isWallpaperPath(fn)) loadWallpaper();   // WALLPAPER_2WAY_V1
''', r'''    if (isWallpaperPath(fn)) {   // WALLPAPER_2WAY_V1
#if RP_SD_REMOTE
      wpcInvalidate(fn.c_str());   // WPPIPE_V1: file sumber berubah -> cache Luckfox usang
#endif
      loadWallpaper();
    }
'''))
EDITS.append(('firmware/phone/phone.ino', r'''  free(buf);
}
#endif
static bool loadWallpaperImpl(){   // ACCENT_WP_V1: dibungkus loadWallpaper() di bawah
  wallpaperReady=false;
''', r'''  free(buf);
}
// WPPIPE_BEGIN
// WPPIPE_V1: cache wallpaper buatan Luckfox (program wpprep; format & penamaan di wpblur_core.h). Isinya gambar RGB565 yang SUDAH
// dipotong pas layar + salinan buram untuk kaca widget Home, jadi HP tidak decode JPEG dan tidak bake blur. Cache tidak ada / usang /
// rusak -> wpcTryLoad() gagal dengan tenang (tanpa menyentuh apa pun) dan jalur JPEG lama dipakai; setelah itu wpcRequest() meminta
// Luckfox menyiapkannya. Cuma tipe primitif di parameter fungsi (aturan prototipe otomatis arduino-cli, lihat gallery_renphone.ino).
static bool wpcTryLoad(const char* srcPath){
  if(!sdReady) return false;
  char cp[200];
  if(wpcName(srcPath, SCR_W, SCR_H, cp, sizeof cp)!=0) return false;
  File sf = SD_MMC.open(srcPath, FILE_READ);
  if(!sf) return false;
  const uint32_t srcSize = (uint32_t)sf.size();
  sf.close();
  File c = SD_MMC.open(cp, FILE_READ);
  if(!c) return false;
  uint8_t h[WPC_HDR];
  if(c.read(h, WPC_HDR)!=WPC_HDR || wpcCheckHdr(h, SCR_W, SCR_H, srcSize, (size_t)c.size())!=0){ c.close(); return false; }
  const size_t imgB = wpcImgBytes(SCR_W, SCR_H);
  wallpaperImg.setPsram(true);
  if(!wallpaperImg.createSprite(SCR_W,SCR_H)){ c.close(); return false; }
  uint8_t* dst = (uint8_t*)wallpaperImg.getBuffer();   // sprite 16-bit = big-endian (swap565), sama dgn isi berkas
  if(!dst || wallpaperImg.getColorDepth()!=16){ wallpaperImg.deleteSprite(); c.close(); return false; }
  size_t got = 0;
  while(got<imgB){ size_t r=c.read(dst+got, (imgB-got)>8192 ? 8192 : (imgB-got)); if(!r) break; got+=r; }
  if(got!=imgB){ wallpaperImg.deleteSprite(); c.close(); return false; }
#if WP_BLUR_CARD
  const size_t blurB = wpcBlurBytes(SCR_W, SCR_H);
  if(wpcBlurMatches(h) && (size_t)c.size()==(size_t)WPC_HDR+imgB+blurB && wpbDimW(SCR_W)<=WPB_MAX_W &&
     heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >= blurB+1200000UL){   // sisakan PSRAM utk Doom/NES/dll, sama dgn wpBlurBake()
    uint16_t* b=(uint16_t*)heap_caps_malloc(blurB, MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(b){
      size_t g2 = 0;
      while(g2<blurB){ size_t r=c.read(((uint8_t*)b)+g2, (blurB-g2)>8192 ? 8192 : (blurB-g2)); if(!r) break; g2+=r; }
      if(g2==blurB){ wpbBuf=b; wpbBw=wpbDimW(SCR_W); wpbBh=wpbDimH(SCR_H); wpbReady=true; }
      else heap_caps_free(b);   // gagal baca -> wpBlurBake() membuatnya sendiri
    }
  }
#endif
  c.close();
  return true;
}
// Minta Luckfox menyiapkan cache (menulis /.update/WPPREP berisi ukuran layar). Hanya bila program wpprep terpasang (tanda /.update/wpp.ok).
static void wpcRequest(){
  if(!sdReady || !SD_MMC.exists("/.update/wpp.ok") || SD_MMC.exists("/.update/WPPREP")) return;
  char b[24]; const int n=snprintf(b, sizeof b, "%d %d\n", SCR_W, SCR_H);
  SD_MMC.remove("/.update/WPPREP.tmp");
  File f = SD_MMC.open("/.update/WPPREP.tmp", "w");   // tulis ke .tmp lalu rename: updater.sh tidak pernah membaca file setengah jadi
  if(!f) return;
  f.write((const uint8_t*)b, (size_t)n);
  f.close();
  SD_MMC.rename("/.update/WPPREP.tmp", "/.update/WPPREP");
}
// Buang cache dua orientasi utk file sumber ini (dipanggil setelah wallpaper diganti). Sisanya dibersihkan wpprep.
void wpcInvalidate(const char* srcPath){
  if(!sdReady) return;
  char n[200];
  if(wpcName(srcPath, SCR_W, SCR_H, n, sizeof n)==0) SD_MMC.remove(n);
  if(wpcName(srcPath, SCR_H, SCR_W, n, sizeof n)==0) SD_MMC.remove(n);
}
// WPPIPE_END
#endif
static bool loadWallpaperImpl(){   // ACCENT_WP_V1: dibungkus loadWallpaper() di bawah
  const uint32_t tWp0=millis();   // WPPIPE_V1: waktu muat utk log serial
  wallpaperReady=false;
'''))
EDITS.append(('firmware/phone/phone.ino', r'''  if(!wpPath) return false;                  // gak ada sumber valid -> Home Screen balik ke warna solid tema, WAJAR bukan error
''', r'''  if(!wpPath) return false;                  // gak ada sumber valid -> Home Screen balik ke warna solid tema, WAJAR bukan error
#if RP_SD_REMOTE
  if(sdReady && wpcTryLoad(wpPath)){   // WPPIPE_V1: cache dari Luckfox -> tanpa decode JPEG
    if(!wpbReady) wpBlurBake();
    wallpaperReady=true;
    if(ffatReady && !FFat.exists(wpCachePath())) wpCacheSave(wpPath);   // salinan JPEG utk boot saat Luckfox belum siap
    Serial.printf("WPPIPE: cache dipakai (%lu ms)\n", (unsigned long)(millis()-tWp0));
    needRedrawNow();
    return true;
  }
#endif
'''))
EDITS.append(('firmware/phone/phone.ino', r'''  if(sdReady) wpCacheSave(wpPath);   // LFX_WPCACHE_V1
''', r'''  if(sdReady) wpCacheSave(wpPath);   // LFX_WPCACHE_V1
  if(sdReady){ wpcRequest(); Serial.printf("WPPIPE: jalur JPEG (%lu ms)\n", (unsigned long)(millis()-tWp0)); }   // WPPIPE_V1
'''))
EDITS.append(('firmware/phone/theme_renphone.ino', r'''    ok = thSaveFile(dst, thBuf, thLen);          // thBuf sudah JPEG baseline (progresif di-encode di worker)
''', r'''    ok = thSaveFile(dst, thBuf, thLen);          // thBuf sudah JPEG baseline (progresif di-encode di worker)
#if RP_SD_REMOTE
    if(ok) wpcInvalidate(dst);                   // WPPIPE_V1: cache Luckfox utk file ini usang
#endif
'''))
EDITS.append(('.github/workflows/release-luckfox.yml', r'''"firmware/spi_link/rga_test/**", ".github/workflows/release-luckfox.yml" ]''', r'''"firmware/spi_link/rga_test/**", "firmware/spi_link/wpprep/**", "firmware/phone/wpblur_core.h", "firmware/phone/stb_image.h", ".github/workflows/release-luckfox.yml" ]'''))
EDITS.append(('.github/workflows/release-luckfox.yml', r'''      - name: Build (ARM statis)
''', r'''      - name: Tes wpprep (PC)
        continue-on-error: true
        run: |
          pip install pillow
          bash tests/wpprep/run.sh
      - name: Build (ARM statis)
'''))
EDITS.append(('.github/workflows/release-luckfox.yml', r'''      - name: Publikasikan
''', r'''      - name: Build wpprep (cache wallpaper; RGA kalau bisa, kalau tidak CPU saja)
        continue-on-error: true
        run: |
          sudo apt-get install -y g++-arm-linux-gnueabihf
          if [ ! -d /tmp/librga ]; then
            git clone https://codeberg.org/airockchip/librga.git /tmp/librga
            git -C /tmp/librga checkout 562b2cd11b2e639b27a2a7f26f3798f77d17299f
          fi || true
          F="-O2 -static -Wno-format-truncation -Ifirmware/phone"
          arm-linux-gnueabihf-g++ $F -I/tmp/librga/include firmware/spi_link/wpprep/wpprep.cpp \
            /tmp/librga/libs/Linux/gcc-armhf/librga.a -lpthread -o out/wpprep || {
            echo "::warning::wpprep dengan RGA gagal dibuild -> versi CPU saja"
            arm-linux-gnueabihf-g++ $F -DWPP_NO_RGA firmware/spi_link/wpprep/wpprep.cpp -o out/wpprep
          }
      - name: Publikasikan
'''))
EDITS.append(('.github/workflows/release-luckfox.yml', r'''          [ -f out/doom ] && arm-linux-gnueabihf-strip out/doom
''', r'''          [ -f out/doom ] && arm-linux-gnueabihf-strip out/doom
          [ -f out/rga_test ] && arm-linux-gnueabihf-strip out/rga_test
          [ -f out/wpprep ] && arm-linux-gnueabihf-strip out/wpprep
'''))
EDITS.append(('.github/workflows/release-luckfox.yml', r'''splfsd:splfsd doom:doom; do''', r'''splfsd:splfsd doom:doom rgatest:rga_test wpprep:wpprep; do'''))
EDITS.append(('tests/splink/test_updater.sh', r'''fake "$T/new" v5; good splfsd                # daemon file hidup lagi dan updater tetap sehat
''', r'''# WPPREP_V1: wpprep terpasang lewat OTA (tanpa uji coba, seperti doom); ESP32 menulis WPPREP -> jalan sekali di latar dgn argumen benar
printf '#!/bin/sh\necho "$@" >>"%s/wpp.args"\nsleep 4\n' "$T" >"$T/new"; good wpprep doom; [ -x "$T/wpprep" ] || die "wpprep tidak terpasang"
n=0; while [ ! -f "$UP/wpp.ok" ] && [ $n -lt 10 ]; do sleep 1; n=$((n+1)); done
[ -f "$UP/wpp.ok" ] || die "wpp.ok tidak muncul"
echo "480 320" >"$UP/WPPREP"; n=0; while [ ! -f "$T/wpp.args" ] && [ $n -lt 10 ]; do sleep 1; n=$((n+1)); done
grep -q -- "-r $ROOT -w 480 -h 320" "$T/wpp.args" || die "argumen wpprep: $(cat "$T/wpp.args" 2>/dev/null)"
[ -f "$UP/wpp.run" ] || die "kunci wpp.run tidak ada saat wpprep jalan"
echo "480 320" >"$UP/WPPREP"; sleep 2                      # permintaan kedua saat masih jalan: dibuang, tidak menjalankan dua proses
[ ! -f "$UP/WPPREP" ] || die "WPPREP tidak dihapus"
[ "$(wc -l <"$T/wpp.args")" = 1 ] || die "wpprep jalan dua kali sekaligus"
n=0; while [ -f "$UP/wpp.run" ] && [ $n -lt 12 ]; do sleep 1; n=$((n+1)); done
[ ! -f "$UP/wpp.run" ] || die "wpp.run tidak dilepas"
echo '48x 320' >"$UP/WPPREP"; sleep 3                       # ukuran tak valid ditolak
[ "$(wc -l <"$T/wpp.args")" = 1 ] || die "ukuran tak valid seharusnya ditolak"
fake "$T/new" v5; good splfsd                # daemon file hidup lagi dan updater tetap sehat
'''))
EDITS.append(('CHANGELOG.md', r'''## Unreleased
''', r'''## Unreleased
- New: **wallpaper pipeline on Accretion v3** (WPPIPE_V1). A new Luckfox program, `wpprep` (`firmware/spi_link/wpprep`), decodes the wallpaper JPEG, crops it "cover" style to the exact screen size for both orientations (so one `wallpaper.jpg` gives a correct landscape and portrait image) and writes `/.wpc/<name>_<W>x<H>.wp`: a ready RGB565 image plus the blurred copy used behind Home widgets. The phone loads that file straight into the wallpaper sprite (no JPEG decode, no blur bake on the ESP32-S3) and falls back to the old JPEG path whenever the cache is missing, stale or damaged; after a JPEG load it asks the Luckfox to prepare the cache by writing `/.update/WPPREP` (only when `/.update/wpp.ok` says `wpprep` is installed). The scaling uses the RGA when it works: `wpprep` first scales a synthetic striped test image with the RGA and compares it with the CPU result, and silently switches to the CPU if the RGA fails or gives different colours (`wpprep -T` runs only that check). JPEG decoding is always on the CPU (stb_image, sources above 6 MP are skipped and marked `.bad`). Installed like the DOOM program through *Update > Luckfox* (new `wpprep` item); `updater.sh` runs it in the background at lowest priority, one at a time, without stopping the file daemon. The phone logs `WPPIPE:` lines on the serial port with the load time of each path. The cache format is shared through `wpblur_core.h` (`wpcName`, `wpcCheckHdr`, ...). Tests: `bash tests/wpprep/run.sh` (needs `pip install pillow`; includes a mock RGA that is healthy, swaps channels or fails) and the updater test. Not yet tested on a device. Script: `apply_lfx_wppipe.py`
- Fixed: the Luckfox release workflow never listed the RGA test (`rga_test`) in `info.txt`, so the phone could not offer it; it is now published together with `wpprep`.
'''))
NEWFILES['firmware/spi_link/wpprep/wpprep.cpp'] = r'''// =====================================================================
// wpprep.cpp -- menyiapkan cache wallpaper untuk Accretion v3 (jalan di Luckfox)   // WPPREP_V1
// =====================================================================
// Pakai:  wpprep -r /userdata/accretion [-w 480 -h 320] [-c] [-T] [-v]
//   -r  folder data (sama dgn splfsd)        -w -h  ukuran layar HP (urutan bebas; dua orientasi dibuat)
//   -c  jangan pakai RGA (CPU saja)          -T     hanya uji RGA lalu keluar (0 = RGA beres, 1 = tidak)
//
// Apa yang dikerjakan: untuk tiap orientasi (landscape/portrait) program memilih file wallpaper dgn urutan yg
// SAMA seperti HP (wallpaperResolve): app Theme > wallpaper2/1.jpg > wallpaper.jpg, men-decode JPEG, memotong gaya
// "cover" (tengah) tepat sebesar layar, lalu menulis /.wpc/<nama>_<W>x<H>.wp berisi gambar RGB565 siap pakai
// (urutan big-endian sprite) + salinan buram widget Home. HP tinggal membaca berkas itu: tanpa decode JPEG, tanpa
// bake blur. Format & penamaan ada di wpblur_core.h (WPPIPE_V1), dipakai bersama oleh HP dan program ini.
//
// RGA dipakai utk crop+skala (RGB888 -> RGB565). Sebelum dipakai, RGA diuji dgn gambar sintetis berpita warna dan
// hasilnya dibandingkan dgn skala CPU; kalau menyimpang (kanal tertukar, urutan byte salah, perintah gagal) seluruh
// pekerjaan dialihkan ke CPU, jadi hasil tidak pernah rusak hanya karena RGA belum teruji di board.
// Decode JPEG tetap di CPU (RV1103 tidak punya decoder JPEG).
//
// Berkas ditulis ke .tmp lalu di-rename. Sumber yang tak bisa diproses (terlalu besar / rusak / RAM kurang)
// ditandai <nama>.bad berisi ukuran sumber, supaya tidak dicoba lagi sampai file sumbernya berubah.
// =====================================================================
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#include "stb_image.h"
#include "wpblur_core.h"
#ifndef WPP_NO_RGA
#include "im2d.hpp"
#include "rga.h"
#endif

#define WPP_MAX_SRC_BYTES (8u * 1024u * 1024u)
#define WPP_MAX_PIXELS    6000000ull          // RGB888 6 MP = 18 MB; RAM Luckfox Pico Mini B cuma 64 MB
#define WPP_SELFTEST_TOL  10.0                // selisih rata-rata maksimum (skala 0..255) RGA vs CPU

static int g_verbose = 0;
#define LOG(...) do { printf("wpprep: " __VA_ARGS__); printf("\n"); fflush(stdout); } while (0)

static double now_ms() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }

static uint8_t* read_all(const char* path, size_t cap, size_t* n) {
  FILE* f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
  if (sz <= 0 || (size_t)sz > cap) { fclose(f); return NULL; }
  uint8_t* b = (uint8_t*)malloc((size_t)sz);
  if (!b || fread(b, 1, (size_t)sz, f) != (size_t)sz) { free(b); fclose(f); return NULL; }
  fclose(f); *n = (size_t)sz; return b;
}
static long mem_avail_kb() {
  FILE* f = fopen("/proc/meminfo", "r"); if (!f) return -1;
  char l[128]; long v = -1;
  while (fgets(l, sizeof l, f)) if (!strncmp(l, "MemAvailable:", 13)) { v = strtol(l + 13, NULL, 10); break; }
  fclose(f); return v;
}
static bool file_size(const char* path, uint32_t* out) {
  struct stat st; if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return false;
  *out = (uint32_t)st.st_size; return true;
}
static inline uint16_t to565(uint32_t r, uint32_t g, uint32_t b) { return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)); }

// ---- geometri "cover": potong bagian tengah sumber supaya rasionya sama dgn target ----
static void cover_rect(int w, int h, int W, int H, int* cx, int* cy, int* cw, int* ch) {
  if ((int64_t)w * H >= (int64_t)h * W) { *ch = h; *cw = (int)(((int64_t)h * W + H / 2) / H); if (*cw > w) *cw = w; if (*cw < 1) *cw = 1; }
  else                                   { *cw = w; *ch = (int)(((int64_t)w * H + W / 2) / W); if (*ch > h) *ch = h; if (*ch < 1) *ch = 1; }
  *cx = (w - *cw) / 2; *cy = (h - *ch) / 2;
}

// ---- skala CPU (rata-rata kotak; perbesaran = terdekat). rgb: stride dlm piksel. out: W*H RGB565 native ----
static void cpu_scale(const uint8_t* rgb, int stride, int cx, int cy, int cw, int ch, int W, int H, uint16_t* out) {
  for (int dy = 0; dy < H; dy++) {
    int y0 = cy + (int)((int64_t)dy * ch / H), y1 = cy + (int)((int64_t)(dy + 1) * ch / H); if (y1 <= y0) y1 = y0 + 1;
    for (int dx = 0; dx < W; dx++) {
      int x0 = cx + (int)((int64_t)dx * cw / W), x1 = cx + (int)((int64_t)(dx + 1) * cw / W); if (x1 <= x0) x1 = x0 + 1;
      uint32_t r = 0, g = 0, b = 0, n = 0;
      for (int y = y0; y < y1; y++) {
        const uint8_t* p = rgb + ((size_t)y * (size_t)stride + (size_t)x0) * 3;
        for (int x = x0; x < x1; x++, p += 3) { r += p[0]; g += p[1]; b += p[2]; n++; }
      }
      out[(size_t)dy * W + dx] = to565(r / n, g / n, b / n);
    }
  }
}

#ifndef WPP_NO_RGA
static bool rga_scale(const uint8_t* rgb, int w, int h, int stride, int cx, int cy, int cw, int ch, int W, int H, uint16_t* out) {
  rga_buffer_t s = wrapbuffer_virtualaddr_t((void*)rgb, w, h, stride, h, RK_FORMAT_RGB_888);
  rga_buffer_t d = wrapbuffer_virtualaddr_t((void*)out, W, H, W, H, RK_FORMAT_RGB_565);
  rga_buffer_t pat; memset(&pat, 0, sizeof pat);
  im_rect sr = { cx, cy, cw, ch }, dr = { 0, 0, W, H }, pr; memset(&pr, 0, sizeof pr);
  return improcess(s, d, pat, sr, dr, pr, IM_SYNC) == IM_STATUS_SUCCESS;
}
#endif

static double diff565(const uint16_t* a, const uint16_t* b, size_t n) {
  double sum = 0;
  for (size_t i = 0; i < n; i++) {
    int ar = (a[i] >> 11) & 31, ag = (a[i] >> 5) & 63, ab = a[i] & 31, br = (b[i] >> 11) & 31, bg = (b[i] >> 5) & 63, bb = b[i] & 31;
    sum += abs(((ar << 3) | (ar >> 2)) - ((br << 3) | (br >> 2))) + abs(((ag << 2) | (ag >> 4)) - ((bg << 2) | (bg >> 4))) +
           abs(((ab << 3) | (ab >> 2)) - ((bb << 3) | (bb >> 2)));
  }
  return n ? sum / (3.0 * (double)n) : 0;
}

// Uji RGA: gambar 128x96 berpita merah/hijau/biru (dgn gradasi vertikal) diperkecil 2x, lalu dibandingkan dgn CPU.
static bool rga_selftest() {
#ifdef WPP_NO_RGA
  LOG("RGA tidak ikut dikompilasi (WPP_NO_RGA) -> CPU");
  return false;
#else
  const int sw = 128, sh = 96, W = 64, H = 48;
  uint8_t* src = (uint8_t*)malloc((size_t)sw * sh * 3);
  uint16_t* a = (uint16_t*)calloc((size_t)W * H, 2);
  uint16_t* b = (uint16_t*)calloc((size_t)W * H, 2);
  if (!src || !a || !b) { free(src); free(a); free(b); return false; }
  for (int y = 0; y < sh; y++) for (int x = 0; x < sw; x++) {
    uint8_t* p = src + ((size_t)y * sw + x) * 3; int band = x * 3 / sw, v = y * 40 / sh;
    p[0] = band == 0 ? 210 + v / 2 : 20 + v; p[1] = band == 1 ? 190 + v : 30 + v; p[2] = band == 2 ? 215 + v / 2 : 25 + v;
  }
  cpu_scale(src, sw, 0, 0, sw, sh, W, H, a);
  double t0 = now_ms();
  bool ok = rga_scale(src, sw, sh, sw, 0, 0, sw, sh, W, H, b);
  double ms = now_ms() - t0, d = ok ? diff565(a, b, (size_t)W * H) : -1;
  free(src); free(a); free(b);
  if (!ok) { LOG("uji RGA: perintah gagal -> CPU"); return false; }
  LOG("uji RGA: selisih rata-rata %.2f/255 (batas %.0f), %.2f ms -> %s", d, WPP_SELFTEST_TOL, ms, d <= WPP_SELFTEST_TOL ? "RGA dipakai" : "MENYIMPANG, pakai CPU");
  return d <= WPP_SELFTEST_TOL;
#endif
}

// ---- satu sumber JPEG yang sudah di-decode (dipakai bersama oleh dua orientasi) ----
struct Decoded { char path[256]; uint8_t* rgb; int w, h, stride; bool failed; };
static void dec_free(Decoded* d) { free(d->rgb); d->rgb = NULL; d->path[0] = 0; d->failed = false; }

static void write_bad(const char* root, const char* name, uint32_t srcSize) {
  char p[1100]; snprintf(p, sizeof p, "%s%s.bad", root, name);
  FILE* f = fopen(p, "wb"); if (f) { fprintf(f, "%u\n", srcSize); fclose(f); }
}
static bool is_bad(const char* root, const char* name, uint32_t srcSize) {
  char p[1100], l[32]; snprintf(p, sizeof p, "%s%s.bad", root, name);
  FILE* f = fopen(p, "rb"); if (!f) return false;
  bool same = fgets(l, sizeof l, f) && (uint32_t)strtoul(l, NULL, 10) == srcSize;
  fclose(f); return same;
}
static bool cache_valid(const char* root, const char* name, int W, int H, uint32_t srcSize) {
  char p[1100]; snprintf(p, sizeof p, "%s%s", root, name);
  struct stat st; uint8_t h[WPC_HDR];
  if (stat(p, &st) != 0) return false;
  FILE* f = fopen(p, "rb"); if (!f) return false;
  bool ok = fread(h, 1, sizeof h, f) == sizeof h && wpcCheckHdr(h, W, H, srcSize, (size_t)st.st_size) == 0 && wpcBlurMatches(h);
  fclose(f); return ok;
}

// true = Decoded siap. false = gagal/dilewati (failed=true bila sumbernya memang tak bisa diproses -> tandai .bad)
static bool ensure_decoded(Decoded* d, const char* root, const char* src, bool useRga) {
  if (!strcmp(d->path, src)) return d->rgb != NULL;
  dec_free(d); snprintf(d->path, sizeof d->path, "%s", src);
  char full[1100]; snprintf(full, sizeof full, "%s%s", root, src);
  size_t n = 0; uint8_t* jpg = read_all(full, WPP_MAX_SRC_BYTES, &n);
  if (!jpg) { LOG("%s: tak bisa dibaca / > %u byte", src, WPP_MAX_SRC_BYTES); d->failed = true; return false; }
  int w = 0, h = 0, c = 0;
  if (!stbi_info_from_memory(jpg, (int)n, &w, &h, &c) || w <= 0 || h <= 0 || (uint64_t)w * h > WPP_MAX_PIXELS) {
    LOG("%s: bukan JPEG yang didukung atau > %llu piksel", src, WPP_MAX_PIXELS); free(jpg); d->failed = true; return false;
  }
  const int stride = (useRga && (w & 15)) ? ((w + 15) & ~15) : w;     // RGA butuh stride rata; salinan berlapis hanya bila perlu
  const long need = (long)((n + (size_t)w * h * 3 + (stride != w ? (size_t)stride * h * 3 : 0)) / 1024) + 2048, avail = mem_avail_kb();
  if (avail > 0 && need > avail * 85 / 100) { LOG("%s: RAM kurang (perlu ~%ld KB, ada %ld KB) -> dilewati", src, need, avail); free(jpg); return false; }
  double t0 = now_ms();
  uint8_t* rgb = stbi_load_from_memory(jpg, (int)n, &w, &h, &c, 3);
  free(jpg);
  if (!rgb) { LOG("%s: decode gagal (%s)", src, stbi_failure_reason()); d->failed = true; return false; }
  if (stride != w) {
    uint8_t* pad = (uint8_t*)malloc((size_t)stride * h * 3);
    if (!pad) { stbi_image_free(rgb); LOG("%s: RAM kurang utk salinan stride", src); return false; }
    for (int y = 0; y < h; y++) memcpy(pad + (size_t)y * stride * 3, rgb + (size_t)y * w * 3, (size_t)w * 3);
    stbi_image_free(rgb); rgb = pad;
  }
  d->rgb = rgb; d->w = w; d->h = h; d->stride = stride;
  LOG("%s: decode %dx%d %.0f ms", src, w, h, now_ms() - t0);
  return true;
}

static bool write_cache(const char* root, const char* name, const uint16_t* nat, int W, int H, uint32_t srcSize) {
  const size_t pix = (size_t)W * H, imgB = wpcImgBytes(W, H), blurB = wpcBlurBytes(W, H);
  const int bw = wpbDimW(W), bh = wpbDimH(H);
  if (bw > WPB_MAX_W) { LOG("lebar salinan buram %d > %d", bw, WPB_MAX_W); return false; }
  uint16_t* be = (uint16_t*)malloc(imgB); uint16_t* a = (uint16_t*)malloc(blurB); uint16_t* b = (uint16_t*)malloc(blurB);
  int32_t* sums = (int32_t*)malloc((size_t)bw * 3 * sizeof(int32_t));
  bool ok = false;
  if (be && a && b && sums) {
    for (size_t i = 0; i < pix; i++) be[i] = wpbSwap(nat[i]);
    wpbDownscaleBE(be, W, H, a);
    wpbBlur(a, b, bw, bh, WPB_RADIUS, WPB_PASSES, sums);
    uint8_t hdr[WPC_HDR]; wpcPutHdr(hdr, W, H, srcSize);
    char p[1100], t[1110]; snprintf(p, sizeof p, "%s%s", root, name); snprintf(t, sizeof t, "%s.tmp", p);
    FILE* f = fopen(t, "wb");
    if (f) {
      ok = fwrite(hdr, 1, sizeof hdr, f) == sizeof hdr && fwrite(be, 1, imgB, f) == imgB && fwrite(a, 1, blurB, f) == blurB;
      ok = (fflush(f) == 0) && ok;
      if (ok) fsync(fileno(f));
      ok = (fclose(f) == 0) && ok;
      ok = ok && rename(t, p) == 0;
      if (!ok) unlink(t);
    }
  }
  free(be); free(a); free(b); free(sums);
  return ok;
}

struct Job { char src[256]; int W, H; };

static bool exists_file(const char* root, const char* rel) { char p[1100]; uint32_t s; snprintf(p, sizeof p, "%s%s", root, rel); return file_size(p, &s); }

// Sama dgn wallpaperResolve() di phone.ino: Theme > wallpaper2/1.jpg > wallpaper.jpg
static bool resolve(const char* root, bool landscape, char* out, size_t cap) {
  const char* cand[3] = { landscape ? "/apps/theme/data/wallpaper2.jpg" : "/apps/theme/data/wallpaper1.jpg",
                          landscape ? "/wallpaper2.jpg" : "/wallpaper1.jpg", "/wallpaper.jpg" };
  for (int i = 0; i < 3; i++) if (exists_file(root, cand[i])) { snprintf(out, cap, "%s", cand[i]); return true; }
  return false;
}

static void clean_stale(const char* root, char names[][300], int nn) {
  char dir[1100]; snprintf(dir, sizeof dir, "%s/.wpc", root);
  DIR* d = opendir(dir); if (!d) return;
  struct dirent* e;
  while ((e = readdir(d)) != NULL) {
    if (e->d_name[0] == '.') continue;
    char rel[300]; snprintf(rel, sizeof rel, "/.wpc/%s", e->d_name);
    bool keep = false; for (int i = 0; i < nn; i++) if (!strcmp(names[i], rel)) { keep = true; break; }
    if (!keep) { char p[1000]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name); if (unlink(p) == 0) LOG("buang usang: %s", e->d_name); }
  }
  closedir(d);
}

int main(int argc, char** argv) {
  const char* root = NULL; int W = 480, H = 320, opt; bool cpuOnly = false, selftest = false;
  while ((opt = getopt(argc, argv, "r:w:h:cTv")) != -1) {
    switch (opt) {
      case 'r': root = optarg; break; case 'w': W = atoi(optarg); break; case 'h': H = atoi(optarg); break;
      case 'c': cpuOnly = true; break; case 'T': selftest = true; break; case 'v': g_verbose = 1; break;
      default: fprintf(stderr, "pakai: %s -r <folder> [-w 480 -h 320] [-c] [-T] [-v]\n", argv[0]); return 2;
    }
  }
  setvbuf(stdout, NULL, _IOLBF, 0);
  if (selftest) return rga_selftest() ? 0 : 1;
  if (!root || W < 16 || H < 16 || W > 2000 || H > 2000) { fprintf(stderr, "pakai: %s -r <folder> [-w 480 -h 320]\n", argv[0]); return 2; }
  size_t rl = strlen(root); char rootBuf[600]; snprintf(rootBuf, sizeof rootBuf, "%s", root);
  while (rl > 1 && rootBuf[rl - 1] == '/') rootBuf[--rl] = 0;
  root = rootBuf;

  char wdir[1100]; snprintf(wdir, sizeof wdir, "%s/.wpc", root);
  if (mkdir(wdir, 0755) != 0 && errno != EEXIST) { perror(wdir); return 1; }
  const int LW = W > H ? W : H, LH = W > H ? H : W;    // landscape LW x LH, portrait LH x LW
  Job jobs[2]; int nj = 0;
  { char s[256]; if (resolve(root, true, s, sizeof s))  { snprintf(jobs[nj].src, 256, "%s", s); jobs[nj].W = LW; jobs[nj].H = LH; nj++; }
    if (resolve(root, false, s, sizeof s)) { snprintf(jobs[nj].src, 256, "%s", s); jobs[nj].W = LH; jobs[nj].H = LW; nj++; } }

  bool useRga = !cpuOnly && rga_selftest();
  char keep[8][300]; int nk = 0;
  Decoded dec; memset(&dec, 0, sizeof dec);
  for (int i = 0; i < nj; i++) {
    char name[300]; if (wpcName(jobs[i].src, jobs[i].W, jobs[i].H, name, sizeof name) != 0) continue;
    char badn[310]; snprintf(badn, sizeof badn, "%s.bad", name);
    if (nk + 2 <= 8) { snprintf(keep[nk++], 300, "%s", name); snprintf(keep[nk++], 300, "%s", badn); }
    char full[1100]; uint32_t srcSize; snprintf(full, sizeof full, "%s%s", root, jobs[i].src);
    if (!file_size(full, &srcSize)) continue;
    if (cache_valid(root, name, jobs[i].W, jobs[i].H, srcSize)) { LOG("%s -> %dx%d sudah terbaru", jobs[i].src, jobs[i].W, jobs[i].H); continue; }
    if (is_bad(root, name, srcSize)) { LOG("%s: ditandai tak bisa diproses (.bad)", jobs[i].src); continue; }
    if (!ensure_decoded(&dec, root, jobs[i].src, useRga)) { if (dec.failed) write_bad(root, name, srcSize); continue; }

    int cx, cy, cw, ch; cover_rect(dec.w, dec.h, jobs[i].W, jobs[i].H, &cx, &cy, &cw, &ch);
    uint16_t* nat = (uint16_t*)malloc((size_t)jobs[i].W * jobs[i].H * 2);
    if (!nat) { LOG("RAM kurang"); continue; }
    double t0 = now_ms(); const char* how = "CPU"; bool done = false;
#ifndef WPP_NO_RGA
    if (useRga && rga_scale(dec.rgb, dec.w, dec.h, dec.stride, cx, cy, cw, ch, jobs[i].W, jobs[i].H, nat)) { done = true; how = "RGA"; }
    else if (useRga) LOG("RGA gagal utk %s -> CPU", jobs[i].src);
#endif
    if (!done) cpu_scale(dec.rgb, dec.stride, cx, cy, cw, ch, jobs[i].W, jobs[i].H, nat);
    double ts = now_ms() - t0; t0 = now_ms();
    bool ok = write_cache(root, name, nat, jobs[i].W, jobs[i].H, srcSize);
    LOG("%s -> %dx%d: skala %s %.0f ms, tulis %.0f ms %s", jobs[i].src, jobs[i].W, jobs[i].H, how, ts, now_ms() - t0, ok ? "OK" : "GAGAL");
    free(nat);
  }
  dec_free(&dec);
  clean_stale(root, keep, nk);
  return 0;
}
'''
NEWFILES['firmware/spi_link/wpprep/README.md'] = r'''# wpprep -- cache wallpaper untuk Accretion v3 (WPPIPE_V1)

Program Luckfox yang membuat `/.wpc/<nama>_<W>x<H>.wp` dari wallpaper di folder data: gambar RGB565 yang sudah dipotong pas layar
(gaya cover, dua orientasi) + salinan buram untuk kaca widget Home. HP membacanya langsung (tanpa decode JPEG, tanpa bake blur) dan
memakai jalur JPEG lama kalau cache belum ada. Format dan penamaan: `firmware/phone/wpblur_core.h` (bagian WPPIPE_V1).

    wpprep -r /userdata/accretion -w 480 -h 320     # buat/perbarui cache (dijalankan updater.sh saat HP menulis /.update/WPPREP)
    wpprep -T                                       # hanya uji RGA: 0 = RGA benar, 1 = tidak (dipakai CPU)
    wpprep -r ... -c                                # paksa CPU

* RGA dipakai untuk crop+skala RGB888 -> RGB565. Sebelum dipakai diuji dgn gambar berpita warna dan dibandingkan dgn CPU; menyimpang = CPU.
* Decode JPEG di CPU (stb_image; sumber > 6 MP atau RAM kurang dilewati; sumber rusak/terlalu besar ditandai `<nama>.bad`).
* Build: `arm-linux-gnueabihf-g++ -O2 -static -Ifirmware/phone -I<librga>/include wpprep.cpp librga.a -lpthread` (tambah `-DWPP_NO_RGA` utk CPU saja; CI melakukannya otomatis kalau build RGA gagal).
* Tes: `bash tests/wpprep/run.sh` (PC, dengan librga tiruan di `tests/wpprep/mock`).
'''
NEWFILES['tests/wpprep/run.sh'] = r'''#!/bin/bash
# Tes wpprep (cache wallpaper Luckfox) di PC. Butuh g++ dan python3 + Pillow (pip install pillow).  Pakai: bash tests/wpprep/run.sh
set -e
R=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
F="-O2 -Wno-unused-function -Wno-format-truncation -I$R/firmware/phone"
g++ $F -I"$R/tests/wpprep" "$R/tests/wpprep/test_wpc.cpp" -o "$T/test_wpc"; "$T/test_wpc"
g++ $F -DWPP_NO_RGA "$R/firmware/spi_link/wpprep/wpprep.cpp" -o "$T/wpprep_cpu"
g++ $F -I"$R/tests/wpprep/mock" "$R/firmware/spi_link/wpprep/wpprep.cpp" -o "$T/wpprep_mock"
python3 "$R/tests/wpprep/test_wpprep.py" "$T/wpprep_cpu" "$T/wpprep_mock"
# salinan buram di berkas nyata
mkdir "$T/root"; python3 - "$T/root/wallpaper.jpg" <<'PY'
import sys; from PIL import Image
im = Image.effect_mandelbrot((640, 480), (-2.2, -1.5, 0.8, 1.5), 40).convert("RGB"); im.save(sys.argv[1], "JPEG", quality=90)
PY
"$T/wpprep_cpu" -r "$T/root" -w 480 -h 320 >/dev/null
"$T/test_wpc" "$T/root/.wpc/wallpaper.jpg_480x320.wp" 480 320
# kode di HP (blok WPPIPE_BEGIN..END di phone.ino) terhadap berkas nyata buatan wpprep
sed -n '/WPPIPE_BEGIN/,/WPPIPE_END/p' "$R/firmware/phone/phone.ino" >"$T/s3block.inc"
[ -s "$T/s3block.inc" ] || { echo "GAGAL: blok WPPIPE tidak ada di phone.ino"; exit 1; }
g++ $F -Wno-format-truncation -DS3BLOCK="\"$T/s3block.inc\"" "$R/tests/wpprep/test_s3load.cpp" -o "$T/test_s3load"
"$T/test_s3load" "$T/root"
'''
NEWFILES['tests/wpprep/test_wpprep.py'] = r'''#!/usr/bin/env python3
"""Tes wpprep di PC. Pakai: python3 test_wpprep.py <wpprep_cpu> <wpprep_mock>   (dipanggil oleh run.sh)"""
import os, struct, subprocess, sys, tempfile, shutil
from PIL import Image

CPU, MOCK = sys.argv[1], sys.argv[2]
RED, GREEN, BLUE = (230, 20, 20), (20, 200, 40), (30, 40, 230)

def die(msg): print("GAGAL:", msg); sys.exit(1)
def make_src(path, w=1600, h=1200, stripe_h=60, stripe_w=200):
    im = Image.new("RGB", (w, h), GREEN)
    im.paste(RED, (0, 0, w, stripe_h)); im.paste(RED, (0, h - stripe_h, w, h))      # pita atas/bawah merah
    im.paste(BLUE, (0, 0, stripe_w, h)); im.paste(BLUE, (w - stripe_w, 0, w, h))   # pita kiri/kanan biru
    im.paste(RED, (0, 0, stripe_w, stripe_h))
    im.save(path, "JPEG", quality=92)
def run(exe, root, *args, env=None):
    e = dict(os.environ); e.update(env or {})
    r = subprocess.run([exe, "-r", root, *args], capture_output=True, text=True, env=e)
    if r.returncode != 0: die(f"{exe} keluar {r.returncode}: {r.stdout}{r.stderr}")
    return r.stdout
def load(path, W, H):
    d = open(path, "rb").read()
    if d[:4] != b"RPW1": die("magic salah")
    w, h, ssz = struct.unpack_from("<HHI", d, 4)
    if (w, h) != (W, H): die(f"ukuran header {w}x{h}")
    img = d[16:16 + W * H * 2]; blur = d[16 + W * H * 2:]
    bw, bh = (W + d[12] - 1) // d[12], (H + d[12] - 1) // d[12]
    if len(img) != W * H * 2 or len(blur) != bw * bh * 2: die("panjang bagian salah")
    px = lambda x, y: struct.unpack_from(">H", img, (y * W + x) * 2)[0]        # big-endian sprite
    return d, ssz, px
def near(c565, rgb, tol=14):
    r, g, b = (c565 >> 11) << 3, ((c565 >> 5) & 63) << 2, (c565 & 31) << 3
    return abs(r - rgb[0]) <= tol and abs(g - rgb[1]) <= tol and abs(b - rgb[2]) <= tol

def check_outputs(root, tag):
    wp = os.path.join(root, ".wpc")
    # landscape 480x320: crop tengah vertikal 1066 dari 1200 baris -> pita merah atas/bawah (60 px) terpotong, pita biru kiri/kanan tetap (60 px lebar)
    d, ssz, px = load(os.path.join(wp, "wallpaper.jpg_480x320.wp"), 480, 320)
    if ssz != os.path.getsize(os.path.join(root, "wallpaper.jpg")): die("ukuran sumber di header salah")
    if not near(px(240, 160), GREEN): die(f"{tag}: tengah landscape bukan hijau")
    if not near(px(240, 2), GREEN) or not near(px(240, 317), GREEN): die(f"{tag}: pita merah atas/bawah seharusnya terpotong (cover)")
    if not near(px(10, 160), BLUE) or not near(px(470, 160), BLUE): die(f"{tag}: pita biru kiri/kanan seharusnya terlihat")
    # portrait 320x480: crop tengah horizontal 800 dari 1600 kolom -> pita biru terpotong, pita merah atas/bawah tetap (24 px)
    d, ssz, px = load(os.path.join(wp, "wallpaper.jpg_320x480.wp"), 320, 480)
    if not near(px(160, 240), GREEN): die(f"{tag}: tengah portrait bukan hijau")
    if not near(px(2, 240), GREEN) or not near(px(317, 240), GREEN): die(f"{tag}: pita biru seharusnya terpotong (cover)")
    if not near(px(160, 5), RED) or not near(px(160, 474), RED): die(f"{tag}: pita merah atas/bawah portrait seharusnya terlihat")

for exe, label, env in ((CPU, "cpu", {}), (MOCK, "rga-tiruan", {}), (MOCK, "rga-tiruan-kanal-tertukar", {"WPPMOCK_SWAP": "1"}), (MOCK, "rga-tiruan-gagal", {"WPPMOCK_FAIL": "1"})):
    root = tempfile.mkdtemp(prefix="wpp_")
    try:
        make_src(os.path.join(root, "wallpaper.jpg"))
        out = run(exe, root, "-w", "480", "-h", "320", env=env)
        check_outputs(root, label)
        if label == "rga-tiruan" and "RGA dipakai" not in out: die("RGA tiruan sehat seharusnya dipakai:\n" + out)
        if label == "rga-tiruan-kanal-tertukar" and "MENYIMPANG" not in out: die("RGA tertukar kanal seharusnya terdeteksi:\n" + out)
        if label == "rga-tiruan-gagal" and "perintah gagal" not in out: die("RGA gagal seharusnya terdeteksi:\n" + out)
        # jalankan lagi: tidak ada yang dikerjakan ulang
        f = os.path.join(root, ".wpc", "wallpaper.jpg_480x320.wp"); m1 = os.stat(f).st_mtime_ns
        out2 = run(exe, root, "-w", "320", "-h", "480", env=env)           # urutan -w/-h terbalik = hasil sama
        if os.stat(f).st_mtime_ns != m1 or "sudah terbaru" not in out2: die("run kedua seharusnya tidak menulis ulang:\n" + out2)
        # sumber berubah -> cache dibuat ulang dgn ukuran sumber baru
        make_src(os.path.join(root, "wallpaper.jpg"), 1700, 1200)
        run(exe, root, "-w", "480", "-h", "320", env=env)
        _, ssz, _ = load(f, 480, 320)
        if ssz != os.path.getsize(os.path.join(root, "wallpaper.jpg")): die("cache tidak diperbarui saat sumber berubah")
        # file usang dibuang; wallpaper per orientasi mengalahkan wallpaper.jpg dan hanya orientasinya yg dibuat
        open(os.path.join(root, ".wpc", "lama.wp"), "wb").write(b"x")
        make_src(os.path.join(root, "wallpaper2.jpg"), 800, 600)
        run(exe, root, "-w", "480", "-h", "320", env=env)
        names = sorted(os.listdir(os.path.join(root, ".wpc")))
        want = ["wallpaper.jpg_320x480.wp", "wallpaper2.jpg_480x320.wp"]
        if names != want: die(f"isi .wpc salah: {names} seharusnya {want}")
        # sumber terlalu besar -> .bad, tidak dicoba lagi; sumber rusak -> .bad
        shutil.rmtree(os.path.join(root, ".wpc")); os.remove(os.path.join(root, "wallpaper2.jpg"))
        make_src(os.path.join(root, "wallpaper.jpg"), 3000, 2200)
        out = run(exe, root, "-w", "480", "-h", "320", env=env)
        if not os.path.exists(os.path.join(root, ".wpc", "wallpaper.jpg_480x320.wp.bad")): die("sumber 6.6 MP seharusnya ditandai .bad:\n" + out)
        out = run(exe, root, "-w", "480", "-h", "320", env=env)
        if ".bad" not in out: die("run kedua seharusnya melewati yang .bad")
        open(os.path.join(root, "wallpaper.jpg"), "wb").write(b"bukan jpeg")
        run(exe, root, "-w", "480", "-h", "320", env=env)
        # tema menang atas root
        os.makedirs(os.path.join(root, "apps", "theme", "data"))
        make_src(os.path.join(root, "apps", "theme", "data", "wallpaper2.jpg"), 960, 640)
        run(exe, root, "-w", "480", "-h", "320", env=env)
        if not os.path.exists(os.path.join(root, ".wpc", "apps_theme_data_wallpaper2.jpg_480x320.wp")): die("wallpaper app Theme seharusnya dipakai")
    finally:
        shutil.rmtree(root, ignore_errors=True)
    print("  lulus:", label)
# -T: hanya uji RGA
r = subprocess.run([MOCK, "-T"], capture_output=True, text=True)
if r.returncode != 0: die("-T pada RGA tiruan sehat seharusnya 0:\n" + r.stdout)
r = subprocess.run([MOCK, "-T"], capture_output=True, text=True, env=dict(os.environ, WPPMOCK_SWAP="1"))
if r.returncode == 0: die("-T pada RGA tertukar kanal seharusnya 1")
print("LULUS test_wpprep")
'''
NEWFILES['tests/wpprep/test_wpc.cpp'] = r'''// Tes format cache (wpblur_core.h, WPPIPE_V1) + salinan buram di berkas buatan wpprep.   Pakai: test_wpc [berkas.wp W H]
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "wpblur_core.h"
int main(int argc, char** argv) {
  char n[200];
  assert(wpcName("/wallpaper2.jpg", 480, 320, n, sizeof n) == 0 && !strcmp(n, "/.wpc/wallpaper2.jpg_480x320.wp"));
  assert(wpcName("/apps/theme/data/wallpaper1.jpg", 320, 480, n, sizeof n) == 0 && !strcmp(n, "/.wpc/apps_theme_data_wallpaper1.jpg_320x480.wp"));
  char tiny[12]; assert(wpcName("/wallpaper2.jpg", 480, 320, tiny, sizeof tiny) != 0);
  uint8_t h[WPC_HDR]; wpcPutHdr(h, 480, 320, 123456);
  const size_t sz = wpcFileSize(480, 320);
  assert(sz == 16 + 480 * 320 * 2 + wpbDimW(480) * wpbDimH(320) * 2);
  assert(wpcCheckHdr(h, 480, 320, 123456, sz) == 0 && wpcBlurMatches(h));
  assert(wpcCheckHdr(h, 480, 320, 123456, 16 + 480 * 320 * 2) == 0);     // tanpa salinan buram pun gambar boleh dipakai
  assert(wpcCheckHdr(h, 320, 480, 123456, sz) != 0);                     // layar lain
  assert(wpcCheckHdr(h, 480, 320, 123457, sz) != 0);                     // sumber berubah
  assert(wpcCheckHdr(h, 480, 320, 123456, sz - 1) != 0);                 // terpotong
  h[0] = 'X'; assert(wpcCheckHdr(h, 480, 320, 123456, sz) != 0);
  h[0] = 'R'; h[12]++; assert(wpcBlurMatches(h) == 0);
  if (argc == 4) {                                                       // salinan buram di berkas = hasil wpbDownscaleBE + wpbBlur pada gambarnya
    int W = atoi(argv[2]), H = atoi(argv[3]); FILE* f = fopen(argv[1], "rb"); assert(f);
    size_t tot = wpcFileSize(W, H); uint8_t* d = (uint8_t*)malloc(tot); assert(fread(d, 1, tot, f) == tot); fclose(f);
    int bw = wpbDimW(W), bh = wpbDimH(H); size_t bb = (size_t)bw * bh * 2;
    uint16_t* a = (uint16_t*)malloc(bb); uint16_t* b = (uint16_t*)malloc(bb); int32_t* s = (int32_t*)malloc(bw * 3 * 4);
    wpbDownscaleBE((const uint16_t*)(d + WPC_HDR), W, H, a); wpbBlur(a, b, bw, bh, WPB_RADIUS, WPB_PASSES, s);
    assert(memcmp(a, d + WPC_HDR + wpcImgBytes(W, H), bb) == 0);
    printf("  salinan buram di berkas sama dgn hitungan HP\n");
  }
  printf("LULUS test_wpc\n"); return 0;
}
'''
NEWFILES['tests/wpprep/mock/im2d.hpp'] = r'''#pragma once
// Tiruan minimal librga utk tes di PC: improcess() = crop + skala rata-rata kotak, RGB888 -> RGB565.
// Variabel lingkungan: WPPMOCK_FAIL=1 -> perintah gagal; WPPMOCK_SWAP=1 -> kanal merah/biru tertukar (RGA "rusak").
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define RK_FORMAT_RGB_888 1
#define RK_FORMAT_RGB_565 2
#define IM_SYNC 1
typedef enum { IM_STATUS_FAILED = 0, IM_STATUS_SUCCESS = 1 } IM_STATUS;
typedef struct { int x, y, width, height; } im_rect;
typedef struct { void* vir_addr; int width, height, wstride, hstride, format; } rga_buffer_t;
static inline rga_buffer_t wrapbuffer_virtualaddr_t(void* p, int w, int h, int ws, int hs, int f) { rga_buffer_t b = { p, w, h, ws, hs, f }; return b; }
static inline IM_STATUS improcess(rga_buffer_t s, rga_buffer_t d, rga_buffer_t, im_rect sr, im_rect dr, im_rect, int) {
  if (getenv("WPPMOCK_FAIL")) return IM_STATUS_FAILED;
  if (s.format != RK_FORMAT_RGB_888 || d.format != RK_FORMAT_RGB_565 || dr.width != d.width || dr.height != d.height) return IM_STATUS_FAILED;
  const bool swap = getenv("WPPMOCK_SWAP") != NULL;
  const uint8_t* src = (const uint8_t*)s.vir_addr; uint16_t* out = (uint16_t*)d.vir_addr;
  for (int dy = 0; dy < dr.height; dy++) {
    int y0 = sr.y + (int)((long long)dy * sr.height / dr.height), y1 = sr.y + (int)((long long)(dy + 1) * sr.height / dr.height); if (y1 <= y0) y1 = y0 + 1;
    for (int dx = 0; dx < dr.width; dx++) {
      int x0 = sr.x + (int)((long long)dx * sr.width / dr.width), x1 = sr.x + (int)((long long)(dx + 1) * sr.width / dr.width); if (x1 <= x0) x1 = x0 + 1;
      unsigned r = 0, g = 0, b = 0, n = 0;
      for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) { const uint8_t* p = src + ((size_t)y * s.wstride + x) * 3; r += p[0]; g += p[1]; b += p[2]; n++; }
      r /= n; g /= n; b /= n; if (swap) { unsigned t = r; r = b; b = t; }
      out[(size_t)dy * d.wstride + dx] = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }
  }
  return IM_STATUS_SUCCESS;
}
'''
NEWFILES['tests/wpprep/mock/rga.h'] = r'''#pragma once   // mock librga (tes di PC) -- sengaja kosong, semua ada di im2d.hpp tiruan
'''
NEWFILES['tests/wpprep/test_s3load.cpp'] = r'''// Tes kode HP (blok WPPIPE di phone.ino: wpcTryLoad / wpcRequest / wpcInvalidate) dgn File, SD_MMC, sprite tiruan.
// run.sh mengekstrak blok itu dari phone.ino ke berkas yang di-include lewat -DS3BLOCK.  Pakai: test_s3load <folder data> (berisi wallpaper.jpg + .wpc dari wpprep)
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include "wpblur_core.h"
#define FILE_READ "r"
#define WP_BLUR_CARD 1
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
static void* heap_caps_malloc(size_t n, int) { return malloc(n); }
static void heap_caps_free(void* p) { free(p); }
static size_t heap_caps_get_free_size(int) { return 100u * 1024 * 1024; }
static std::string gRoot;
struct File {
  FILE* f = NULL;
  File() {}
  explicit File(FILE* x) : f(x) {}
  operator bool() const { return f != NULL; }
  size_t size() { long p = ftell(f); fseek(f, 0, SEEK_END); long s = ftell(f); fseek(f, p, SEEK_SET); return (size_t)s; }
  size_t read(uint8_t* b, size_t n) { return fread(b, 1, n, f); }
  size_t write(const uint8_t* b, size_t n) { return fwrite(b, 1, n, f); }
  void close() { if (f) fclose(f); f = NULL; }
};
static struct { 
  File open(const char* p, const char* m) { return File(fopen((gRoot + p).c_str(), m)); }
  bool exists(const char* p) { struct stat st; return stat((gRoot + p).c_str(), &st) == 0; }
  bool remove(const char* p) { return ::remove((gRoot + p).c_str()) == 0; }
  bool rename(const char* a, const char* b) { return ::rename((gRoot + a).c_str(), (gRoot + b).c_str()) == 0; }
} SD_MMC;
static struct {
  uint8_t* buf = NULL;
  void setPsram(bool) {}
  bool createSprite(int w, int h) { buf = (uint8_t*)calloc((size_t)w * h, 2); return buf != NULL; }
  void deleteSprite() { free(buf); buf = NULL; }
  void* getBuffer() { return buf; }
  int getColorDepth() { return 16; }
} wallpaperImg;
static bool sdReady = true;
static int SCR_W = 480, SCR_H = 320;
static uint16_t* wpbBuf = NULL; static int wpbBw = 0, wpbBh = 0; static bool wpbReady = false;
#include S3BLOCK

static std::string slurp(const std::string& p) { FILE* f = fopen(p.c_str(), "rb"); assert(f); std::string s; char b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n); fclose(f); return s; }
int main(int argc, char** argv) {
  assert(argc == 2); gRoot = argv[1];
  const std::string cf = slurp(gRoot + "/.wpc/wallpaper.jpg_480x320.wp");
  // cache cocok -> gambar & salinan buram persis isi berkas
  assert(wpcTryLoad("/wallpaper.jpg"));
  assert(memcmp(wallpaperImg.buf, cf.data() + WPC_HDR, wpcImgBytes(480, 320)) == 0);
  assert(wpbReady && wpbBw == 240 && wpbBh == 160 && memcmp(wpbBuf, cf.data() + WPC_HDR + wpcImgBytes(480, 320), wpcBlurBytes(480, 320)) == 0);
  wallpaperImg.deleteSprite(); wpbReady = false; free(wpbBuf); wpbBuf = NULL;
  // orientasi lain: wpprep membuat dua orientasi sekaligus -> portrait juga ada
  SCR_W = 320; SCR_H = 480; assert(wpcTryLoad("/wallpaper.jpg") && wallpaperImg.buf); wallpaperImg.deleteSprite(); wpbReady = false; free(wpbBuf); wpbBuf = NULL;
  // ukuran layar yang tak pernah dibuat -> false, tidak menyisakan sprite
  SCR_W = 400; SCR_H = 300; assert(!wpcTryLoad("/wallpaper.jpg") && wallpaperImg.buf == NULL); SCR_W = 480; SCR_H = 320;
  // sumber berubah ukuran -> cache usang -> false
  { FILE* f = fopen((gRoot + "/wallpaper.jpg").c_str(), "ab"); fputc(0, f); fclose(f); }
  assert(!wpcTryLoad("/wallpaper.jpg") && wallpaperImg.buf == NULL && !wpbReady);
  // berkas cache terpotong -> false
  { std::string t = cf.substr(0, cf.size() / 2); FILE* f = fopen((gRoot + "/.wpc/wallpaper.jpg_480x320.wp").c_str(), "wb"); fwrite(t.data(), 1, t.size(), f); fclose(f); }
  { FILE* f = fopen((gRoot + "/wallpaper.jpg").c_str(), "r+b"); fseek(f, -1, SEEK_END); if (ftruncate(fileno(f), ftell(f)) != 0) abort(); fclose(f); }   // kembalikan ukuran sumber
  assert(!wpcTryLoad("/wallpaper.jpg") && wallpaperImg.buf == NULL);
  // SD belum siap -> false
  sdReady = false; assert(!wpcTryLoad("/wallpaper.jpg")); sdReady = true;
  // gambar saja tanpa salinan buram (parameter blur beda): gambar dipakai, wpbReady tetap false -> HP bake sendiri
  { std::string t = cf.substr(0, WPC_HDR + wpcImgBytes(480, 320)); t[12] = (char)(WPB_DIV + 1);
    FILE* f = fopen((gRoot + "/.wpc/wallpaper.jpg_480x320.wp").c_str(), "wb"); fwrite(t.data(), 1, t.size(), f); fclose(f); }
  assert(wpcTryLoad("/wallpaper.jpg") && wallpaperImg.buf && !wpbReady);
  assert(memcmp(wallpaperImg.buf, cf.data() + WPC_HDR, wpcImgBytes(480, 320)) == 0);
  wallpaperImg.deleteSprite();
  // wpcRequest: hanya bila wpp.ok ada; tidak menimpa permintaan yang menunggu; isi = ukuran layar
  mkdir((gRoot + "/.update").c_str(), 0755);
  wpcRequest(); assert(!SD_MMC.exists("/.update/WPPREP"));
  { File f = SD_MMC.open("/.update/wpp.ok", "w"); f.write((const uint8_t*)"1", 1); f.close(); }
  wpcRequest(); assert(SD_MMC.exists("/.update/WPPREP") && !SD_MMC.exists("/.update/WPPREP.tmp"));
  assert(slurp(gRoot + "/.update/WPPREP") == "480 320\n");
  SCR_W = 320; SCR_H = 480; wpcRequest(); assert(slurp(gRoot + "/.update/WPPREP") == "480 320\n"); SCR_W = 480; SCR_H = 320;
  // wpcInvalidate: buang cache dua orientasi
  { File f = SD_MMC.open("/.wpc/wallpaper.jpg_320x480.wp", "w"); f.write((const uint8_t*)"x", 1); f.close(); }
  wpcInvalidate("/wallpaper.jpg");
  assert(!SD_MMC.exists("/.wpc/wallpaper.jpg_480x320.wp") && !SD_MMC.exists("/.wpc/wallpaper.jpg_320x480.wp"));
  printf("LULUS test_s3load\n"); return 0;
}
'''

files = sorted({f for f, _, _ in EDITS})
src = {}
for f in files:
    if not os.path.exists(f): sys.exit("Jalankan dari root repo ren_phone (tidak ada %s)." % f)
    src[f] = open(f, encoding="utf-8", newline="").read()
if "WPPIPE_V1" in src["firmware/phone/phone.ino"]: sys.exit("Patch sudah terpasang.")
for f, old, new in EDITS:
    c = src[f].count(old)
    if c != 1: sys.exit("GAGAL: di %s teks yang dicari muncul %d kali (harus 1):\n%s" % (f, c, old[:160]))
    src[f] = src[f].replace(old, new, 1)
for f in files:
    open(f, "w", encoding="utf-8", newline="").write(src[f])
for p, text in NEWFILES.items():
    os.makedirs(os.path.dirname(p), exist_ok=True)
    open(p, "w", encoding="utf-8", newline="").write(text)
    if p.endswith(".sh"): os.chmod(p, 0o755)
print("Selesai: %d file diubah, %d file baru." % (len(files), len(NEWFILES)))
print("Tes PC: pip install pillow && bash tests/wpprep/run.sh && sh tests/splink/test_updater.sh")

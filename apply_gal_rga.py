#!/usr/bin/env python3
# GALRGA_V1: thumbnail, versi pas layar, dan zoom tajam Galeri dibuat Luckfox (wpprep -g / -z).
# Jalankan dari root repo ren_phone SETELAH apply_lfx_wppipe.py:  python3 apply_gal_rga.py
import os, sys
E = []; N = {}
def rep(f, old, new): E.append((f, old, new))

N['firmware/phone/galcache_core.h'] = r'''#ifndef GALCACHE_CORE_H
#define GALCACHE_CORE_H
// GALRGA_V1: nama & format cache Galeri, dipakai bersama oleh HP dan wpprep (Luckfox).
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define GC_THUMB     72
#define GC_HDR       16
#define GC_ZOOM_X10  25      // harus sama dgn GAL_ZOOM_MAXF (2.5)
static inline uint64_t gcKey64(const char* path, uint32_t size, uint32_t mtime) {
  uint64_t h = 1469598103934665603ULL;
  for (const char* p = path; *p; p++) { h ^= (uint8_t)*p; h *= 1099511628211ULL; }
  uint32_t v[2] = { size, mtime };
  const uint8_t* b = (const uint8_t*)v;
  for (int i = 0; i < 8; i++) { h ^= b[i]; h *= 1099511628211ULL; }
  return h;
}
static inline void gcViewPath(char* out, int cap, uint64_t k, int W, int H) {
  snprintf(out, cap, "/.gview/%08lx%08lx_%dx%d.gv", (unsigned long)(k >> 32), (unsigned long)(k & 0xFFFFFFFFULL), W, H);
}
#define GC_ZOOM_PATH "/.gview/zoom.gzm"
// header: "RGV1" | w u16 | h u16 | key u64 (semua little-endian); isi: w*h RGB565 urutan sprite (byte tertukar)
static inline void gcPutHdr(uint8_t* p, int w, int h, uint64_t k) {
  memset(p, 0, GC_HDR); memcpy(p, "RGV1", 4);
  p[4] = (uint8_t)w; p[5] = (uint8_t)(w >> 8); p[6] = (uint8_t)h; p[7] = (uint8_t)(h >> 8);
  for (int i = 0; i < 8; i++) p[8 + i] = (uint8_t)(k >> (8 * i));
}
static inline int gcReadHdr(const uint8_t* p, int* w, int* h, uint64_t k) {
  if (memcmp(p, "RGV1", 4) != 0) return 0;
  uint64_t got = 0; for (int i = 0; i < 8; i++) got |= (uint64_t)p[8 + i] << (8 * i);
  *w = p[4] | (p[5] << 8); *h = p[6] | (p[7] << 8);
  return got == k && *w > 0 && *h > 0;
}
#endif
'''

N['firmware/spi_link/wpprep/galprep.h'] = r'''// GALRGA_V1: mode galeri wpprep. Di-include oleh wpprep.cpp (memakai decoder, RGA, dan cpu_scale miliknya).
#include <sys/statvfs.h>
#define GP_MIN_FREE (16ull * 1024 * 1024)   // sisakan ruang flash

static bool gp_scale(const Decoded* d, int cx, int cy, int cw, int ch, int W, int H, uint16_t* out, bool useRga) {
#ifndef WPP_NO_RGA
  if (useRga) {
    const int AW = (W + 15) & ~15;                       // RGA butuh stride rata
    uint16_t* t = (uint16_t*)malloc((size_t)AW * H * 2);
    if (t) {
      rga_buffer_t s = wrapbuffer_virtualaddr_t((void*)d->rgb, d->w, d->h, d->stride, d->h, RK_FORMAT_RGB_888);
      rga_buffer_t o = wrapbuffer_virtualaddr_t((void*)t, W, H, AW, H, RK_FORMAT_RGB_565);
      rga_buffer_t pat; memset(&pat, 0, sizeof pat);
      im_rect sr = { cx, cy, cw, ch }, dr = { 0, 0, W, H }, pr; memset(&pr, 0, sizeof pr);
      bool ok = improcess(s, o, pat, sr, dr, pr, IM_SYNC) == IM_STATUS_SUCCESS;
      if (ok) for (int y = 0; y < H; y++) memcpy(out + (size_t)y * W, t + (size_t)y * AW, (size_t)W * 2);
      free(t);
      if (ok) return true;
    }
  }
#endif
  (void)useRga;
  cpu_scale(d->rgb, d->stride, cx, cy, cw, ch, W, H, out);
  return true;
}

static bool gp_write(const char* path, const uint8_t* hdr, size_t hn, uint16_t* px, size_t n) {
  for (size_t i = 0; i < n; i++) px[i] = wpbSwap(px[i]);
  char t[1200]; snprintf(t, sizeof t, "%s.tmp", path);
  FILE* f = fopen(t, "wb"); if (!f) return false;
  bool ok = fwrite(hdr, 1, hn, f) == hn && fwrite(px, 2, n, f) == n;
  ok = (fclose(f) == 0) && ok && rename(t, path) == 0;
  if (!ok) unlink(t);
  return ok;
}

static void gp_thumb_path(const char* root, uint64_t k, char* out, size_t cap) {
  snprintf(out, cap, "%s/.thumbs", root); mkdir(out, 0755);
  snprintf(out, cap, "%s/.thumbs/%02x", root, (unsigned)(k >> 56)); mkdir(out, 0755);
  snprintf(out, cap, "%s/.thumbs/%02x/%08lx%08lx.th", root, (unsigned)(k >> 56), (unsigned long)(k >> 32), (unsigned long)(k & 0xFFFFFFFFULL));
}

static void gp_fit(int iw, int ih, int W, int H, int* tw, int* th) {   // sama dgn viewer di HP
  float rx = (float)iw / W, ry = (float)ih / H, r = rx > ry ? rx : ry;
  *tw = iw; *th = ih;
  if (r > 1.0f) { *tw = (int)(iw / r + 0.5f); *th = (int)(ih / r + 0.5f); }
  if (*tw < 1) *tw = 1;
  if (*th < 1) *th = 1;
}

static void gp_one(const char* root, const char* rel, int W, int H, bool useRga) {
  char full[1100], tp[1100], vp[1100], name[96]; uint32_t size;
  snprintf(full, sizeof full, "%s%s", root, rel);
  if (!file_size(full, &size)) return;
  const uint64_t k = gcKey64(rel, size, 0);
  gp_thumb_path(root, k, tp, sizeof tp);
  gcViewPath(name, sizeof name, k, W, H); snprintf(vp, sizeof vp, "%s%s", root, name);
  const bool haveT = access(tp, F_OK) == 0;
  if (haveT && access(vp, F_OK) == 0) return;
  // ukuran dicek dari header dulu: gambar kecil tidak butuh versi pas layar, jadi tak perlu decode ulang
  if (haveT) {
    static uint8_t probe[65536]; FILE* f = fopen(full, "rb"); if (!f) return;
    size_t n = fread(probe, 1, sizeof probe, f); fclose(f);
    int w, h, c; if (stbi_info_from_memory(probe, (int)n, &w, &h, &c) && (uint64_t)w * h <= 2ull * W * H) return;
  }
  Decoded d; memset(&d, 0, sizeof d);
  if (!ensure_decoded(&d, root, rel, useRga)) { dec_free(&d); return; }
  if (!haveT) {
    const int cs = d.w < d.h ? d.w : d.h;
    static uint16_t th[GC_THUMB * GC_THUMB];
    gp_scale(&d, (d.w - cs) / 2, (d.h - cs) / 2, cs, cs, GC_THUMB, GC_THUMB, th, useRga);
    const uint8_t mg[4] = { 'N', 'T', 'H', '1' };
    gp_write(tp, mg, 4, th, GC_THUMB * GC_THUMB);
  }
  struct statvfs sv;
  const bool room = statvfs(root, &sv) == 0 && (uint64_t)sv.f_bavail * sv.f_frsize > GP_MIN_FREE;
  if (room && (uint64_t)d.w * d.h > 2ull * W * H && access(vp, F_OK) != 0) {
    int tw, th; gp_fit(d.w, d.h, W, H, &tw, &th);
    uint16_t* px = (uint16_t*)malloc((size_t)tw * th * 2);
    if (px) {
      gp_scale(&d, 0, 0, d.w, d.h, tw, th, px, useRga);
      uint8_t hdr[GC_HDR]; gcPutHdr(hdr, tw, th, k);
      gp_write(vp, hdr, GC_HDR, px, (size_t)tw * th);
      free(px);
    }
  }
  dec_free(&d);
}

static void gp_walk(const char* root, const char* rel, int depth, int* left, int W, int H, bool useRga) {
  char dir[1100]; snprintf(dir, sizeof dir, "%s%s", root, rel);
  DIR* d = opendir(dir); if (!d) return;
  struct dirent* e;
  while (*left > 0 && (e = readdir(d)) != NULL) {
    const char* nm = e->d_name;
    if (nm[0] == '.' || !strcasecmp(nm, "memo") || !strcasecmp(nm, "music") || !strcasecmp(nm, "update") || !strcasecmp(nm, "roms")) continue;
    char r[256]; if (snprintf(r, sizeof r, "%s/%s", rel, nm) >= (int)sizeof r) continue;
    char full[1100]; snprintf(full, sizeof full, "%s%s", root, r);
    struct stat st; if (stat(full, &st) != 0) continue;
    if (S_ISDIR(st.st_mode)) { if (depth < 4) gp_walk(root, r, depth + 1, left, W, H, useRga); continue; }
    const char* x = strrchr(nm, '.');
    if (!x || (strcasecmp(x, ".jpg") && strcasecmp(x, ".jpeg") && strcasecmp(x, ".png") && strcasecmp(x, ".bmp"))) continue;
    (*left)--;
    gp_one(root, r, W, H, useRga);
  }
  closedir(d);
}

// gambar sumber utk zoom: seluas layar x 2.5, tidak pernah melebihi piksel asli
static int gp_zoom(const char* root, const char* rel, int W, int H, bool useRga) {
  char full[1100], out[1100]; uint32_t size;
  snprintf(full, sizeof full, "%s%s", root, rel);
  snprintf(out, sizeof out, "%s%s", root, GC_ZOOM_PATH);
  unlink(out);
  if (!file_size(full, &size)) return 1;
  Decoded d; memset(&d, 0, sizeof d);
  if (!ensure_decoded(&d, root, rel, useRga)) { dec_free(&d); return 1; }
  int tw, th; gp_fit(d.w, d.h, W, H, &tw, &th);
  const int zw = tw * GC_ZOOM_X10 / 10, zh = th * GC_ZOOM_X10 / 10;
  int rc = 1;
  uint16_t* px = (d.w > tw * 6 / 5) ? (uint16_t*)malloc((size_t)zw * zh * 2) : NULL;   // sumber kecil: tak ada detail tambahan
  if (px) {
    gp_scale(&d, 0, 0, d.w, d.h, zw, zh, px, useRga);
    uint8_t hdr[GC_HDR]; gcPutHdr(hdr, zw, zh, gcKey64(rel, size, 0));
    rc = gp_write(out, hdr, GC_HDR, px, (size_t)zw * zh) ? 0 : 1;
    free(px);
  }
  dec_free(&d);
  return rc;
}
'''

W = 'firmware/spi_link/wpprep/wpprep.cpp'
rep(W, '#define STBI_ONLY_JPEG\n', '#define STBI_ONLY_JPEG\n#define STBI_ONLY_PNG\n#define STBI_ONLY_BMP\n')
rep(W, '#include "wpblur_core.h"\n', '#include "wpblur_core.h"\n#include "galcache_core.h"\n#include <strings.h>\n')
rep(W, 'int main(int argc, char** argv) {\n', '#include "galprep.h"\n\nint main(int argc, char** argv) {\n  const char* zoom = NULL; bool gallery = false;\n')
rep(W, 'getopt(argc, argv, "r:w:h:cTv")', 'getopt(argc, argv, "r:w:h:cTvgz:")')
rep(W, "      case 'r': root = optarg; break;", "      case 'g': gallery = true; break; case 'z': zoom = optarg; break;\n      case 'r': root = optarg; break;")
rep(W, '  root = rootBuf;\n\n', '''  root = rootBuf;

  if (gallery || zoom) {                                  // GALRGA_V1
    printf("wpprep: GALRGA_V1\\n");   // penanda ini dicari updater.sh
    char gv[1100]; snprintf(gv, sizeof gv, "%s/.gview", root);
    if (mkdir(gv, 0755) != 0 && errno != EEXIST) { perror(gv); return 1; }
    const bool rga = !cpuOnly && rga_selftest();
    if (zoom) return gp_zoom(root, zoom, W, H, rga);
    int left = 1000; gp_walk(root, "", 0, &left, W, H, rga);
    return 0;
  }
''')

U = 'firmware/spi_link/luckfox/updater.sh'
rep(U, 'vers()    { for n', 'galcap()  { if [ -x "$BASE/wpprep" ] && grep -q GALRGA_V1 "$BASE/wpprep" 2>/dev/null; then echo 1 >"$UP/gal.ok"; else rm -f "$UP/gal.ok"; fi; }\nvers()    { galcap; for n')
rep(U, '# ESP32 menulis $UP/PLAY (isi: nama file WAD', '''# GALRGA_V1: $UP/GALPREP = "<lebar> <tinggi>"; $UP/GALZOOM = baris 1 "<lebar> <tinggi>", baris 2 path foto.
galre() {
  [ -f "$UP/wpp.run" ] && return        # tunggu wallpaper selesai; permintaan tetap ada
  [ -f "$UP/gal.run" ] && return
  read -r tw th <"$UP/GALPREP"; rm -f "$UP/GALPREP"
  case "$tw$th" in ''|*[!0-9]*) return ;; esac
  [ -f "$UP/gal.ok" ] || return
  touch "$UP/gal.run"
  N=; command -v nice >/dev/null 2>&1 && N="nice -n 19"
  ( ( $N "$BASE/wpprep" -g -r "$ROOT" -w "$tw" -h "$th"; rm -f "$UP/gal.run" ) >>"$LOG" 2>&1 & )
}
galzoom() {
  { read -r tw th; IFS= read -r zp; } <"$UP/GALZOOM"; rm -f "$UP/GALZOOM"
  case "$tw$th" in ''|*[!0-9]*) return ;; esac
  case "$zp" in /*) ;; *) return ;; esac
  case "$zp" in *..*) return ;; esac
  [ -f "$UP/gal.ok" ] || return
  ( "$BASE/wpprep" -z "$zp" -r "$ROOT" -w "$tw" -h "$th" >>"$LOG" 2>&1 & )
}
# ESP32 menulis $UP/PLAY (isi: nama file WAD''')
rep(U, '  [ -f "$UP/WPPREP" ] && wppre\n', '  [ -f "$UP/WPPREP" ] && wppre\n  [ -f "$UP/GALZOOM" ] && galzoom\n  [ -f "$UP/GALPREP" ] && galre\n')
rep(U, 'rm -f "$UP/wpp.run"                      #', 'rm -f "$UP/wpp.run" "$UP/gal.run" "$UP/GALZOOM" #')

G = 'firmware/phone/gallery_renphone.ino'
rep(G, '#include <sys/stat.h>\n', '#include <sys/stat.h>\n#include "galcache_core.h"\n')
rep(G, 'static void galViewFree() {\n', '''#if RP_SD_REMOTE   // GALRGA_V1
static void galItemStat(int idx);
static void galItemPath(char* out, int cap, int idx);
static uint16_t* galHi = nullptr;          // jendela zoom tajam (seukuran layar, PSRAM)
static int      galHiState = 0;            // 0 diam, 1 menunggu Luckfox, 2 memuat baris, 3 siap, -1 tak tersedia
static int      galHiIdx = -1, galHiRow = 0, galHiW = 0, galHiH = 0;
static float    galHiPx = 0, galHiPy = 0;
static unsigned long galHiT = 0, galHiPoll = 0;
static void galRequest(const char* name, const char* body) {
  if (!sdReady || !SD_MMC.exists("/.update/gal.ok")) return;
  char dst[32], tmp[36];
  snprintf(dst, sizeof(dst), "/.update/%s", name); snprintf(tmp, sizeof(tmp), "%s.tmp", dst);
  SD_MMC.remove(tmp);
  File f = SD_MMC.open(tmp, "w"); if (!f) return;
  f.write((const uint8_t*)body, strlen(body)); f.close();
  SD_MMC.remove(dst); SD_MMC.rename(tmp, dst);
}
static bool galLoadView(int idx) {         // versi pas layar buatan Luckfox -> galView
  galItemStat(idx);
  char p[GAL_PATH_MAX], vp[64]; galItemPath(p, sizeof(p), idx);
  uint64_t k = gcKey64(p, galItems[idx].size, galItems[idx].mtime);
  gcViewPath(vp, sizeof(vp), k, SCR_W, SCR_H);
  if (!SD_MMC.exists(vp)) return false;
  File f = SD_MMC.open(vp, FILE_READ); if (!f) return false;
  uint8_t h[GC_HDR]; int w = 0, hh = 0;
  bool ok = f.read(h, GC_HDR) == GC_HDR && gcReadHdr(h, &w, &hh, k) && w <= SCR_W && hh <= SCR_H;
  uint16_t* buf = (uint16_t*)galView.getBuffer();
  const int ox = (SCR_W - w) / 2, oy = (SCR_H - hh) / 2;
  for (int y = 0; ok && y < hh; y++) ok = f.read((uint8_t*)(buf + (size_t)(oy + y) * SCR_W + ox), w * 2) == (size_t)(w * 2);
  f.close();
  if (ok) { galDecW = w; galDecH = hh; } else galView.fillSprite(0x0000);
  return ok;
}
static void galHiFree() { if (galHi) heap_caps_free(galHi); galHi = nullptr; galHiState = 0; galHiIdx = -1; }
static bool galHiShown() { return galHiState == 3 && galHiIdx == galViewIdx && fabsf(galPx - galHiPx) < 0.5f && fabsf(galPy - galHiPy) < 0.5f; }
// dipanggil tiap loop saat jari diam: minta gambar zoom, lalu muat jendelanya sedikit demi sedikit
static void galHiStep() {
  if (galZ < GAL_ZOOM_MAXF - 0.01f || !galViewReady || galViewIdx < 0) return;
  char p[GAL_PATH_MAX]; galItemPath(p, sizeof(p), galViewIdx);
  galItemStat(galViewIdx);
  const uint64_t k = gcKey64(p, galItems[galViewIdx].size, galItems[galViewIdx].mtime);
  if (galHiIdx != galViewIdx) {                          // foto baru di-zoom
    galHiIdx = galViewIdx; galHiState = -1;
    if (!SD_MMC.exists("/.update/gal.ok")) return;
    char body[GAL_PATH_MAX + 24];
    snprintf(body, sizeof(body), "%d %d\\n%s\\n", SCR_W, SCR_H, p);
    SD_MMC.remove(GC_ZOOM_PATH);
    galRequest("GALZOOM", body);
    galHiState = 1; galHiT = millis(); galHiPoll = 0;
    return;
  }
  if (galHiState == 1) {
    if (millis() - galHiT > 20000) { galHiState = -1; return; }
    if (millis() - galHiPoll < 500) return;
    galHiPoll = millis();
    if (!SD_MMC.exists(GC_ZOOM_PATH)) return;
    galHiState = 2; galHiPx = 1e9f;
  }
  if (galHiState != 2 && !(galHiState == 3 && !galHiShown())) return;
  if (galPx != galHiPx || galPy != galHiPy) { galHiPx = galPx; galHiPy = galPy; galHiRow = 0; galHiState = 2; }
  if (!galHi) galHi = (uint16_t*)heap_caps_malloc((size_t)SCR_W * SCR_H * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!galHi) { galHiState = -1; return; }
  File f = SD_MMC.open(GC_ZOOM_PATH, FILE_READ);
  uint8_t h[GC_HDR];
  if (!f || f.read(h, GC_HDR) != GC_HDR || !gcReadHdr(h, &galHiW, &galHiH, k)) { if (f) f.close(); galHiState = -1; return; }
  const int x0 = (int)lroundf(-SCR_W * 0.5f - galPx + galHiW * 0.5f);    // piksel file di pojok kiri-atas layar
  const int y0 = (int)lroundf(-SCR_H * 0.5f - galPy + galHiH * 0.5f);
  for (int n = 0; n < 32 && galHiRow < SCR_H; n++, galHiRow++) {
    uint16_t* dst = galHi + (size_t)galHiRow * SCR_W;
    memset(dst, 0, SCR_W * 2);
    const int sy = y0 + galHiRow, sx = x0 > 0 ? x0 : 0, dx = sx - x0;
    int len = galHiW - sx; if (len > SCR_W - dx) len = SCR_W - dx;
    if (sy < 0 || sy >= galHiH || len <= 0) continue;
    f.seek(GC_HDR + ((size_t)sy * galHiW + sx) * 2);
    if (f.read((uint8_t*)(dst + dx), len * 2) != (size_t)(len * 2)) { galHiState = -1; break; }
  }
  f.close();
  if (galHiState == 2 && galHiRow >= SCR_H) { galHiState = 3; needRedraw = true; }
}
#endif
static void galViewFree() {\n#if RP_SD_REMOTE\n  galHiFree();\n#endif\n''')
# pastikan deklarasi yang dipakai blok di atas sudah ada
rep(G, '  bool ok = (galItems[galViewIdx].kind == 1) ? galDecodeBmpView(p) : galDecodeJpegView(p);\n', '''#if RP_SD_REMOTE   // GALRGA_V1: pakai cache Luckfox kalau ada
  galHiIdx = -1; galHiState = 0;
  bool ok = galLoadView(galViewIdx) || ((galItems[galViewIdx].kind == 1) ? galDecodeBmpView(p) : galDecodeJpegView(p));
#else
  bool ok = (galItems[galViewIdx].kind == 1) ? galDecodeBmpView(p) : galDecodeJpegView(p);
#endif
''')
rep(G, '    s.fillSprite(0x0000);\n    galView.pushRotateZoom(&s, SCR_W * 0.5f + galPx', '''#if RP_SD_REMOTE
    if (galHiShown()) { s.pushImage(0, 0, SCR_W, SCR_H, (lgfx::swap565_t*)galHi); return; }
#endif
    s.fillSprite(0x0000);
    galView.pushRotateZoom(&s, SCR_W * 0.5f + galPx''')
rep(G, '    galViewPointer(touched, wasT, tx, ty);\n', '    galViewPointer(touched, wasT, tx, ty);\n#if RP_SD_REMOTE\n    if (!touched) galHiStep();\n#endif\n')
rep(G, '  memset(galSlotState, 0, sizeof(galSlotState));\n\n  if (galPendingPath[0]) {\n', '''  memset(galSlotState, 0, sizeof(galSlotState));
#if RP_SD_REMOTE   // GALRGA_V1: minta Luckfox menyiapkan thumbnail di latar
  { char b[24]; snprintf(b, sizeof(b), "%d %d\\n", SCR_W, SCR_H); galRequest("GALPREP", b); }
#endif

  if (galPendingPath[0]) {
''')
rep(G, '  if (SD_MMC.exists(cp)) SD_MMC.remove(cp);\n  uint32_t tag', '''  if (SD_MMC.exists(cp)) SD_MMC.remove(cp);
#if RP_SD_REMOTE
  { char vp[64]; gcViewPath(vp, sizeof(vp), key, SCR_W, SCR_H); SD_MMC.remove(vp);
    gcViewPath(vp, sizeof(vp), key, SCR_H, SCR_W); SD_MMC.remove(vp); }
#endif
  uint32_t tag''')

Y = '.github/workflows/release-luckfox.yml'
rep(Y, '"firmware/phone/wpblur_core.h", ', '"firmware/phone/wpblur_core.h", "firmware/phone/galcache_core.h", ')

rep('CHANGELOG-accretion-v3.md', '## Unreleased\n', '## Unreleased\n- New (GALRGA_V1, not yet tested on a device): `wpprep` prepares Gallery thumbnails and screen-sized copies on the Luckfox, and a sharp image for the double-tap zoom. Script: `apply_gal_rga.py`\n')

src = {}
for f, o, n in E:
    if f not in src: src[f] = open(f, encoding='utf-8', newline='').read()
    if 'GALRGA_V1' in open(f, encoding='utf-8').read(): sys.exit('Sudah pernah dipasang: ' + f)
    if src[f].count(o) != 1: sys.exit('GAGAL, tidak cocok (%d) di %s: %r' % (src[f].count(o), f, o[:60]))
    src[f] = src[f].replace(o, n)
for f, t in list(src.items()) + list(N.items()):
    open(f, 'w', encoding='utf-8', newline='').write(t)
print('Selesai:', len(src), 'file diubah,', len(N), 'file baru')

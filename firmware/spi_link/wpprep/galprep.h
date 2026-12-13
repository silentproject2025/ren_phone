// GALRGA_V1: mode galeri wpprep. Di-include oleh wpprep.cpp (memakai decoder, RGA, dan cpu_scale miliknya).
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

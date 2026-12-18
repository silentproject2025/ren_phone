// GALRGA_V1: mode galeri wpprep. Di-include oleh wpprep.cpp (memakai decoder, RGA, dan cpu_scale miliknya).
#include <sys/statvfs.h>
#include "smartcrop_core.h"   // SMARTCROP_V1
#include "../galai/galai_npu.h"   // GALAI_V1: label foto oleh NPU (RV1103)
#define GP_MIN_FREE (16ull * 1024 * 1024)   // sisakan ruang flash

static bool gp_scale(const Decoded* d, int cx, int cy, int cw, int ch, int W, int H, uint16_t* out, bool useRga) {
#ifndef WPP_NO_RGA
  if (useRga && rga_scale(d->rgb, d->stride, cx, cy, cw, ch, W, H, out)) return true;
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

// ---- GALAI_V1: pelabel foto. Label disimpan di <root>/.gal/labels.bin (format: firmware/phone/gallabel_core.h), dibaca HP. ----
// Dua putaran: (1) putaran biasa -- foto yang toh didecode utk thumbnail/versi layar ikut dilabeli; (2) putaran label -- foto lama
// yang sudah punya thumbnail didecode HANYA utk dilabeli, setelah semua thumbnail baru selesai (yang ditunggu pengguna).
static bool g_gaOn = false, g_gaForce = false;
static int  g_gaNew = 0;
static const char* g_gaRoot = "";
static bool ga_setup(const char* root, const char* model, const char* labels) {
#ifdef GALAI_HAS_NPU
  if (access(model, R_OK) != 0 || access(labels, R_OK) != 0) { LOG("GALAI: model/label belum ada (%s) -> tanpa label", model); return false; }
  if (!ga_load_labels(labels)) { LOG("GALAI: berkas label tidak sah: %s", labels); return false; }
  if (!ga_npu_open(model)) return false;
  g_gaRoot = root; ga_index_load(root);
  LOG("GALAI: NPU aktif, %u label tersimpan", (unsigned)ga_n);
  g_gaOn = true; return true;
#else
  (void)root; (void)model; (void)labels; LOG("GALAI: dibuild tanpa NPU -> tanpa label"); return false;
#endif
}
static void ga_note(const GlRec* r) {
  if (!ga_put(r)) { LOG("GALAI: indeks penuh (%d)", GL_MAX); return; }
  g_gaNew++;
  if (g_gaNew % 10 == 0) ga_index_save(g_gaRoot);          // simpan berkala: listrik mati tidak menghilangkan semuanya
}
static void ga_mark_none(uint64_t key) { GlRec r; memset(&r, 0, sizeof r); r.key = key; r.cls = GL_NONE; ga_note(&r); }
static void ga_label(const Decoded* d, uint64_t key) {
  static uint8_t in[GA_IN * GA_IN * 3];
  double t0 = now_ms(); int cls = 0, pct = 0;
  if (!ga_cover224(d->rgb, d->stride, d->w, d->h, in) || ga_npu_run(in, &cls, &pct) != 0) { LOG("GALAI: inferensi gagal (dicoba lagi lain kali)"); return; }
  GlRec r; memset(&r, 0, sizeof r); r.key = key; r.cls = GL_NONE;
  if (cls >= 0 && cls < ga_nlab && pct >= GL_MIN_PCT) { r.cls = (uint16_t)cls; r.pct = (uint8_t)pct; r.cat = ga_cats[cls]; memcpy(r.name, ga_names[cls], GL_NAME); }
  LOG("GALAI: %s %d%% (%.0f ms)", r.cls == GL_NONE ? "(tak yakin)" : r.name, pct, now_ms() - t0);
  ga_note(&r);
}
// complete = penelusuran menjangkau semua foto -> label foto yang sudah tak ada boleh dibuang
static void ga_finish(bool complete) {
  if (!g_gaOn) return;
  uint32_t seen = 0, gone = 0; for (uint32_t i = 0; i < ga_n; i++) seen += ga_seen[i];
  if (complete && seen > 0) gone = ga_prune();
  if (g_gaNew > 0 || gone > 0) { LOG("GALAI: %d label baru, %u dibuang, total %u -> %s", g_gaNew, (unsigned)gone, (unsigned)ga_n, ga_index_save(g_gaRoot) ? "tersimpan" : "GAGAL simpan"); }
}

static void gp_one(const char* root, const char* rel, int W, int H, bool useRga) {
  char full[1100], tp[1100], vp[1100], name[96]; uint32_t size;
  snprintf(full, sizeof full, "%s%s", root, rel);
  if (!file_size(full, &size)) return;
  const uint64_t k = gcKey64(rel, size, 0);
  if (g_gaOn) ga_touch(k);                                             // GALAI_V1
  const bool wantLab = g_gaOn && !ga_has(k), forceLab = wantLab && g_gaForce;
  gp_thumb_path(root, k, tp, sizeof tp);
  gcViewPath(name, sizeof name, k, W, H); snprintf(vp, sizeof vp, "%s%s", root, name);
  char fcp[1100]; snprintf(fcp, sizeof fcp, "%s", tp);   // SMARTCROP_V1: pendamping .fc (titik fokus); tanpa .fc = thumbnail lama (crop tengah) -> dibuat ulang
  { size_t fn = strlen(fcp); if (fn > 3) memcpy(fcp + fn - 2, "fc", 2); }
  const bool haveT = access(tp, F_OK) == 0 && access(fcp, F_OK) == 0;
  if (!forceLab && haveT && access(vp, F_OK) == 0) return;
  // ukuran dicek dari header dulu: gambar kecil tidak butuh versi pas layar, jadi tak perlu decode ulang
  if (haveT && !forceLab) {
    static uint8_t probe[65536]; FILE* f = fopen(full, "rb"); if (!f) return;
    size_t n = fread(probe, 1, sizeof probe, f); fclose(f);
    int w, h, c; if (stbi_info_from_memory(probe, (int)n, &w, &h, &c) && (uint64_t)w * h <= 2ull * W * H) return;
  }
  Decoded d; memset(&d, 0, sizeof d);
  if (!ensure_decoded(&d, root, rel, useRga)) { if (wantLab && d.failed) ga_mark_none(k); dec_free(&d); return; }
  if (!haveT) {
    ScCrop sc; scCompute(d.rgb, d.stride, d.w, d.h, &sc);   // SMARTCROP_V1: jendela persegi mengikuti subjek (tengah bila tak ada)
    static uint16_t th[GC_THUMB * GC_THUMB];
    gp_scale(&d, sc.x, sc.y, sc.s, sc.s, GC_THUMB, GC_THUMB, th, useRga);
    const uint8_t mg[4] = { 'N', 'T', 'H', '1' };
    if (gp_write(tp, mg, 4, th, GC_THUMB * GC_THUMB)) {
      uint8_t fc[SC_FC_LEN]; scPutFc(fc, &sc);
      FILE* ff = fopen(fcp, "wb"); if (ff) { fwrite(fc, 1, SC_FC_LEN, ff); fclose(ff); }
    }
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
  if (wantLab) ga_label(&d, k);                                        // GALAI_V1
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

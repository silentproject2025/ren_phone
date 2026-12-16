// VIDTH_V1: thumbnail daftar video, dibuat Luckfox. Di-include oleh wpprep.cpp setelah galprep.h.
// Format & nama HARUS sama dgn aviThumbGet() di avi_renphone.ino: /.thumbs/<hash>.th, "NTH2" + durasi ms + 64x48.
#define VT_W 64
#define VT_H 48
#define VT_MAX_FRAME (512u * 1024u)

static uint32_t vt_key(const char* name, uint32_t size) {   // = aviMakeKey
  uint32_t h = 2166136261u;
  for (const char* p = name; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
  h ^= size; h *= 16777619u;
  return h ? h : 1;
}
static uint32_t vt_le32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

// ambil frame ke-(total/10) dgn menelusuri chunk movi; kalau video pendek/rusak, frame terakhir yg ketemu
static uint8_t* vt_avi_frame(FILE* f, size_t* len, uint32_t* durMs) {
  uint8_t h[12]; uint32_t us = 0, total = 0, seen = 0, csz = 0; long pos = 12, best = -1;
  if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "AVI ", 4)) return NULL;
  for (int guard = 0; guard < 200000; guard++) {
    if (fseek(f, pos, SEEK_SET) || fread(h, 1, 8, f) != 8) break;
    const uint32_t n = vt_le32(h + 4);
    if (!memcmp(h, "LIST", 4)) { pos += 12; continue; }          // masuk ke dalam LIST
    if (!memcmp(h, "idx1", 4)) break;
    if (!memcmp(h, "avih", 4)) {
      uint8_t a[20];
      if (fread(a, 1, 20, f) == 20) { us = vt_le32(a); total = vt_le32(a + 16); }
    } else if (h[2] == 'd' && (h[3] == 'c' || h[3] == 'b') && n > 0 && n <= VT_MAX_FRAME) {
      best = pos + 8; csz = n;
      if (seen++ >= total / 10) break;
    }
    if (n > 0x7FFFFFF0u - (uint32_t)pos) break;
    pos += 8 + (long)n + (n & 1);
  }
  *durMs = (uint32_t)((uint64_t)total * us / 1000u);
  if (best < 0 || fseek(f, best, SEEK_SET)) return NULL;
  uint8_t* buf = (uint8_t*)malloc(csz);
  if (buf && fread(buf, 1, csz, f) != csz) { free(buf); return NULL; }
  *len = csz; return buf;
}

static void vt_one(const char* root, const char* name, bool avi, bool useRga) {
  char full[1100], out[1100], tmp[1120]; uint32_t size, dur = 0;
  snprintf(full, sizeof full, "%s/%s", root, name);
  if (!file_size(full, &size)) return;
  snprintf(out, sizeof out, "%s/.thumbs", root); mkdir(out, 0755);
  snprintf(out, sizeof out, "%s/.thumbs/%08lx.th", root, (unsigned long)vt_key(name, size));
  if (access(out, F_OK) == 0) return;
  FILE* f = fopen(full, "rb"); if (!f) return;
  uint8_t* jpg = NULL; size_t len = 0;
  if (avi) jpg = vt_avi_frame(f, &len, &dur);
  else if ((jpg = (uint8_t*)malloc(VT_MAX_FRAME)) != NULL) len = fread(jpg, 1, VT_MAX_FRAME, f);
  fclose(f);
  int w = 0, h = 0, c = 0;
  uint8_t* rgb = NULL;
  if (jpg && len && stbi_info_from_memory(jpg, (int)len, &w, &h, &c) && (uint64_t)w * h <= WPP_MAX_PIXELS)
    rgb = stbi_load_from_memory(jpg, (int)len, &w, &h, &c, 3);
  free(jpg);
  if (!rgb) { LOG("%s: frame tak bisa didecode, biar HP yang coba", name); return; }
  Decoded d; memset(&d, 0, sizeof d); d.rgb = rgb; d.w = w; d.h = h; d.stride = w;
  if (w & 15) useRga = false;                                   // RGA butuh stride rata
  int dw = VT_W, dh = (int)((int64_t)VT_W * h / w);
  if (dh > VT_H) { dh = VT_H; dw = (int)((int64_t)VT_H * w / h); }
  if (dw < 1) dw = 1;
  if (dh < 1) dh = 1;
  static uint16_t small_[VT_W * VT_H], px[VT_W * VT_H];
  gp_scale(&d, 0, 0, w, h, dw, dh, small_, useRga);
  memset(px, 0, sizeof px);
  for (int y = 0; y < dh; y++)
    memcpy(px + ((VT_H - dh) / 2 + y) * VT_W + (VT_W - dw) / 2, small_ + y * dw, (size_t)dw * 2);
  stbi_image_free(rgb);
  const uint8_t hd[12] = { 'N', 'T', 'H', '2', (uint8_t)dur, (uint8_t)(dur >> 8), (uint8_t)(dur >> 16), (uint8_t)(dur >> 24), VT_W, 0, VT_H, 0 };
  gp_write(out, hd, 12, px, VT_W * VT_H);                        // menukar byte + tulis .tmp lalu rename
}

static void vt_all(const char* root, bool useRga) {
  DIR* d = opendir(root); if (!d) return;
  struct dirent* e;
  while ((e = readdir(d)) != NULL) {
    const char* x = strrchr(e->d_name, '.');
    if (e->d_name[0] == '.' || !x) continue;
    const bool avi = !strcasecmp(x, ".avi");
    if (avi || !strcasecmp(x, ".mjpeg")) vt_one(root, e->d_name, avi, useRga);
  }
  closedir(d);
}

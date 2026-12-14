// GALEDIT_V1: layar edit foto di penampil Galeri (hasil penuh diproses wpprep di Luckfox).
// Di-include oleh gallery_renphone.ino di dalam blok RP_SD_REMOTE.
#include "galedit_core.h"

static bool      geOn = false, geBusy = false, geDirty = true;
static GeParams  geP;
static int       geTab = 0, geSel = GE_BRIGHT, gePw = 0, gePh = 0, geOw = 0, geOh = 0;
static uint16_t* geSrc = nullptr;            // salinan foto seukuran layar (PSRAM)
static uint16_t* geOut = nullptr;            // preview hasil edit
static uint32_t  geId = 0;
static unsigned long geT0 = 0, gePoll = 0;
static char      geDst[GAL_PATH_MAX];

#define GE_BTN_H 28
static int geOptY() { return SCR_H - 62; }   // strip paling bawah dibiarkan utk home indicator
static int geTabY() { return geOptY() - 32; }

static void geClose() {
  if (geSrc) heap_caps_free(geSrc);
  if (geOut) heap_caps_free(geOut);
  geSrc = geOut = nullptr; geOn = false; geBusy = false; needRedraw = true;
}

static void geOpen() {
  if (galViewIdx < 0 || galViewIdx >= galItemCount || !galViewReady || galViewPending) return;
  if (galItems[galViewIdx].kind == 2) { showToast(RPTR("Video tidak bisa diedit")); return; }
  if (!sdReady || !SD_MMC.exists("/.update/edit.ok")) { showToast(RPTR("Perbarui wpprep & updater Luckfox dulu"), 2200); return; }
  // ukuran gambar di galView: "contain" tanpa memperbesar, di tengah layar
  float rx = (float)galViewW / SCR_W, ry = (float)galViewH / SCR_H, r = rx > ry ? rx : ry;
  gePw = galViewW; gePh = galViewH;
  if (r > 1.0f) { gePw = (int)(galViewW / r + 0.5f); gePh = (int)(galViewH / r + 0.5f); }
  gePw = ge_clamp(gePw, 1, SCR_W); gePh = ge_clamp(gePh, 1, SCR_H);
  geSrc = (uint16_t*)heap_caps_malloc((size_t)gePw * gePh * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  geOut = (uint16_t*)heap_caps_malloc((size_t)SCR_W * SCR_H * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!geSrc || !geOut) { geClose(); showToast(RPTR("PSRAM tidak cukup")); return; }
  const uint16_t* v = (const uint16_t*)galView.getBuffer();
  const int ox = (SCR_W - gePw) / 2, oy = (SCR_H - gePh) / 2;
  for (int y = 0; y < gePh; y++) memcpy(geSrc + (size_t)y * gePw, v + (size_t)(oy + y) * SCR_W + ox, gePw * 2);
  memset(&geP, 0, sizeof(geP)); geP.scrW = SCR_W; geP.scrH = SCR_H;
  galZ = 1.0f; galPx = 0; galPy = 0;
  geOn = true; geBusy = false; geDirty = true; geTab = 0; geSel = GE_BRIGHT; needRedraw = true;
}

static inline void geRgb(uint16_t be, uint8_t* c) {
  const uint16_t p = (uint16_t)((be >> 8) | (be << 8));
  c[0] = (uint8_t)(((p >> 11) << 3) | (p >> 13));
  c[1] = (uint8_t)((((p >> 5) & 63) << 2) | ((p >> 9) & 3));
  c[2] = (uint8_t)(((p & 31) << 3) | ((p >> 2) & 7));
}

static void geRender() {
  geDirty = false;
  GeGeom g; ge_geom(&geP, gePw, gePh, &g);
  const int aw = SCR_W - 8, ah = geTabY() - 14 - 32;
  float s = (float)aw / g.cw; if ((float)ah / g.ch < s) s = (float)ah / g.ch;
  geOw = ge_clamp((int)(g.cw * s), 1, aw); geOh = ge_clamp((int)(g.ch * s), 1, ah);
  GeLevels l = { 0, 255 };
  if (geP.v[GE_AUTO]) {
    uint32_t hist[256] = { 0 };
    for (int i = 0; i < gePw * gePh; i++) { uint8_t c[3]; geRgb(geSrc[i], c); hist[ge_luma(c[0], c[1], c[2])]++; }
    ge_levels(hist, gePw * gePh, &l);
  }
  for (int y = 0; y < geOh; y++) for (int x = 0; x < geOw; x++) {
    int sx, sy; ge_map(&geP, &g, x * g.cw / geOw, y * g.ch / geOh, &sx, &sy);
    uint8_t c[3]; geRgb(geSrc[sy * gePw + sx], c);
    ge_color(&geP, &l, c);
    const uint16_t p = (uint16_t)(((c[0] >> 3) << 11) | ((c[1] >> 2) << 5) | (c[2] >> 3));
    geOut[y * geOw + x] = (uint16_t)((p >> 8) | (p << 8));
  }
}

static int geOptions(const char** lbl, bool* on) {
  static const char* const RATIO[] = { "Asli", "1:1", "4:3", "16:9", "Layar" };
  static const char* const FILT[]  = { "Asli", "B&W", "Sepia", "Hangat", "Dingin", "Neg" };
  for (int i = 0; i < 7; i++) on[i] = false;
  if (geTab == 0) { lbl[0] = "Kiri"; lbl[1] = "Kanan"; lbl[2] = "Cermin"; lbl[3] = "Balik"; lbl[4] = "Reset";
                    on[2] = geP.v[GE_FLIPH]; on[3] = geP.v[GE_FLIPV]; return 5; }
  if (geTab == 1) { lbl[0] = RATIO[geP.v[GE_CROP]]; lbl[1] = geP.v[GE_POS] < 0 ? "Awal" : geP.v[GE_POS] > 0 ? "Akhir" : "Tengah";
                    lbl[2] = "1/2"; on[0] = geP.v[GE_CROP]; on[2] = geP.v[GE_HALF]; return 3; }
  if (geTab == 2) { lbl[0] = "Terang"; lbl[1] = "Kontras"; lbl[2] = "Warna"; lbl[3] = "-"; lbl[4] = "+"; lbl[5] = "Auto"; lbl[6] = "Tajam";
                    on[geSel - GE_BRIGHT] = true; on[5] = geP.v[GE_AUTO]; on[6] = geP.v[GE_SHARP]; return 7; }
  for (int i = 0; i < 6; i++) lbl[i] = FILT[i];
  on[geP.v[GE_FILTER]] = true; return 6;
}

static void geChip(LGFX_Sprite& s, int x, int y, int w, const char* t, bool on) {
  nyxAaRR(s, x, y, w, GE_BTN_H, 7, on ? T().accent : 0x2124);
  s.setTextColor(0xFFFF); s.setCursor(x + (w - s.textWidth(t)) / 2, y + 10); s.print(t);
}

static void geDraw(LGFX_Sprite& s) {
  if (geDirty) geRender();
  s.fillSprite(0x0000); s.setTextSize(1);
  s.pushImage((SCR_W - geOw) / 2, 32 + (geTabY() - 46 - geOh) / 2, geOw, geOh, (lgfx::swap565_t*)geOut);
  geChip(s, 4, 2, 60, "Batal", false);
  geChip(s, SCR_W - 64, 2, 60, "Simpan", true);
  static const char* const TABS[] = { "Putar", "Potong", "Atur", "Filter" };
  for (int i = 0; i < 4; i++) geChip(s, i * SCR_W / 4 + 2, geTabY(), SCR_W / 4 - 4, TABS[i], i == geTab);
  const char* lbl[7]; bool on[7]; const int n = geOptions(lbl, on);
  for (int i = 0; i < n; i++) geChip(s, i * SCR_W / n + 1, geOptY(), SCR_W / n - 2, lbl[i], on[i]);
  if (geTab == 2) { char b[12]; snprintf(b, sizeof(b), "%+d", geP.v[geSel]);
                    s.setTextColor(0xBDF7); s.setCursor(SCR_W / 2 - s.textWidth(b) / 2, geTabY() - 11); s.print(b); }
  if (geBusy) {
    nyxAaRR(s, SCR_W / 2 - 62, SCR_H / 2 - 16, 124, 30, 8, 0x1082);
    s.setTextColor(0xFFFF); s.setCursor(SCR_W / 2 - s.textWidth("Menyimpan...") / 2, SCR_H / 2 - 5); s.print("Menyimpan...");
  }
  nyxAaRR(s, SCR_W / 2 - 48, SCR_H - 6, 96, 4, 2, 0x8410);
  drawToast(s);
}

static void geSave() {
  char src[GAL_PATH_MAX]; galItemPath(src, sizeof(src), galViewIdx);
  char stem[36]; strncpy(stem, galItems[galViewIdx].name, 35); stem[35] = 0;   // nama Galeri maks 43 karakter
  char* dot = strrchr(stem, '.'); if (dot) *dot = 0;
  int i = 1;
  for (; i < 100; i++) {
    char name[44]; snprintf(name, sizeof(name), "%s_e%d.jpg", stem, i);
    galJoin(geDst, sizeof(geDst), galCurDir, name);
    if (!SD_MMC.exists(geDst)) break;
  }
  if (i >= 100) { showToast(RPTR("Terlalu banyak salinan")); return; }
  geId = (uint32_t)esp_random();
  char body[2 * GAL_PATH_MAX + 96];
  ge_format(body, sizeof(body), geId, &geP, src, geDst);
  SD_MMC.remove("/.update/gedit.res");
  SD_MMC.remove("/.update/GALEDIT.tmp");
  File f = SD_MMC.open("/.update/GALEDIT.tmp", "w");
  const bool ok = f && f.write((const uint8_t*)body, strlen(body)) == strlen(body);
  if (f) f.close();
  if (!ok || !SD_MMC.rename("/.update/GALEDIT.tmp", "/.update/GALEDIT")) { showToast(RPTR("Gagal menyimpan")); vibError(); return; }
  geBusy = true; geT0 = millis(); gePoll = millis(); needRedraw = true;
}

static void geFinish() {
  const char* name = strrchr(geDst, '/'); name = name ? name + 1 : geDst;
  char want[44]; strncpy(want, name, 43); want[43] = 0;
  geClose();
  galLoadItems(); galAdjInvalidate(); galAlbumsDirty = true;
  int idx = -1;
  for (int i = 0; i < galItemCount; i++) if (!strcmp(galItems[i].name, want)) { idx = i; break; }
  galViewIdx = idx >= 0 ? idx : 0; galViewPending = galItemCount > 0; galSnapReady = false;
  showToast(RPTR("Tersimpan sebagai salinan baru")); vibSuccess(); needRedraw = true;
}

// dipanggil tiap loop selagi menunggu Luckfox
static void gePollResult() {
  if (!geBusy || millis() - gePoll < 700) return;
  gePoll = millis();
  char r[48] = "";
  File f = SD_MMC.open("/.update/gedit.res", FILE_READ);
  if (f) { const int n = (int)f.read((uint8_t*)r, sizeof(r) - 1); r[n > 0 ? n : 0] = 0; f.close(); }
  unsigned long id = 0; char st[8] = "", why[12] = "";
  if (sscanf(r, "%lu %7s %11s", &id, st, why) >= 2 && id == geId) {
    if (!strcmp(st, "OK")) { geFinish(); return; }
    geBusy = false; needRedraw = true; vibError();
    showToast(!strcmp(why, "ram") ? "RAM Luckfox kurang" : !strcmp(why, "ruang") ? "Ruang Luckfox hampir penuh" :
              !strcmp(why, "format") ? "Foto terlalu besar / tidak didukung" : "Gagal mengedit foto", 2500);
    return;
  }
  if (millis() - geT0 > 90000UL) { geBusy = false; needRedraw = true; showToast(RPTR("Luckfox tidak menjawab"), 2200); vibError(); }
}

static void geTap(int x, int y) {
  if (y < 34) {
    if (x < 76) geClose();
    else if (x > SCR_W - 76 && !geBusy) geSave();
    return;
  }
  if (geBusy) return;
  if (y >= geTabY() && y < geTabY() + GE_BTN_H) { geTab = ge_clamp(x * 4 / SCR_W, 0, 3); needRedraw = true; return; }
  if (y < geOptY() || y >= geOptY() + GE_BTN_H) return;
  const char* lbl[7]; bool on[7]; const int n = geOptions(lbl, on);
  const int i = ge_clamp(x * n / SCR_W, 0, n - 1);
  int* v = geP.v;
  if (geTab == 0) {
    if (i < 2) {   // cermin diterapkan setelah putaran, jadi sumbunya ikut bertukar
      v[GE_ROT] = (v[GE_ROT] + (i ? 1 : 3)) & 3;
      const int t = v[GE_FLIPH]; v[GE_FLIPH] = v[GE_FLIPV]; v[GE_FLIPV] = t;
    }
    else if (i == 2) v[GE_FLIPH] ^= 1;
    else if (i == 3) v[GE_FLIPV] ^= 1;
    else memset(geP.v, 0, sizeof(geP.v));
  } else if (geTab == 1) {
    if (i == 0) v[GE_CROP] = (v[GE_CROP] + 1) % 5;
    else if (i == 1) v[GE_POS] = v[GE_POS] >= 1 ? -1 : v[GE_POS] + 1;
    else { v[GE_HALF] ^= 1; showToast(v[GE_HALF] ? "Hasil diperkecil 1/2" : "Ukuran penuh"); }
  } else if (geTab == 2) {
    if (i < 3) geSel = GE_BRIGHT + i;
    else if (i < 5) v[geSel] = ge_clamp(v[geSel] + (i == 3 ? -1 : 1), -3, 3);
    else v[i == 5 ? GE_AUTO : GE_SHARP] ^= 1;
  } else v[GE_FILTER] = i;
  geDirty = true; needRedraw = true;
}

static void gePointer(bool touched, bool wasT, int tx, int ty) {
  if (touched) { if (!wasT) { galPtrDown = true; galPtrSx = tx; galPtrSy = ty; } return; }
  if (wasT && galPtrDown) { galPtrDown = false; geTap(galPtrSx, galPtrSy); }
}

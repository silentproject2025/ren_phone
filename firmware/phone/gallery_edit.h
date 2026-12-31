// GALEDIT_V2: editor foto ala HP di penampil Galeri (hasil penuh diproses wpprep di Luckfox).
// Di-include oleh gallery_renphone.ino di dalam blok RP_SD_REMOTE.
//  * Atur   : pilih Terang/Kontras/Warna/Hangat/Tajam lalu GESER slider (halus, -100..100); ketuk nilai = reset
//  * Potong : tarik sudut/sisi kotak, geser isinya; chip rasio (Bebas, 1:1, 4:3, 16:9, Layar)
//             + "Smart Crop": satu ketukan, kotak otomatis mengikuti subjek (ikut rasio terpilih); hasil disimpan di folder "Smart Crop"
//  * Filter : deretan thumbnail yang bisa digeser + slider intensitas
//  * Putar  : kiri/kanan/cermin/balik
//  * Tahan foto = lihat versi asli; panah atas = Undo/Redo
// Catatan arduino-cli: semua fungsi di sini ada di header, jadi tidak ikut dibuatkan prototipe otomatis.
#include "galedit_core.h"
#include "smartcrop_core.h"   // SMARTCROP_EDIT_V1

enum { GE_TAB_ROT, GE_TAB_CROP, GE_TAB_ADJ, GE_TAB_FILT };
enum { GK_NONE, GK_TAP, GK_SLIDER, GK_STRIP, GK_CROP, GK_CMP };

static bool      geOn = false, geBusy = false, geDirty = true, geLo = false, geCompare = false;
EXT_RAM_BSS_ATTR static GeParams  geP;
static GeLevels  geLvl = { 0, 255 };
static int       geTab = GE_TAB_ADJ, geAdj = 0, geRatio = 0, geStripX = 0;
static int       gePw = 0, gePh = 0, geOw = 0, geOh = 0, gePx = 0, gePy = 0;
static uint16_t* geSrc = nullptr;            // salinan foto seukuran layar (PSRAM)
static uint16_t* geOut = nullptr;            // preview hasil edit
static uint16_t* geThumb = nullptr;          // thumbnail filter (GE_FILTERS x GE_TH x GE_TH)
static uint32_t  geId = 0;
static unsigned long geT0 = 0, gePoll = 0;
static EXT_RAM_BSS_ATTR char      geDst[GAL_PATH_MAX];
#define GE_SC_DIR   "/Smart Crop"             // SMARTCROP_EDIT_V1: hasil Smart Crop dikumpulkan di satu album
#define GE_SC_TITLE "Smart Crop"
static bool      geSmart = false;             // Smart Crop dipakai di sesi edit ini
static bool      geSavedSc = false;           // salinan yang sedang disimpan masuk ke folder Smart Crop

#define GE_HIST  20
static GeParams  geHist[GE_HIST] EXT_RAM_BSS_ATTR;
static int       geHN = 0, geHI = 0;

static bool      geDown = false, geMoved = false;
static int       geKind = GK_NONE, geHandle = 0, geSx = 0, geSy = 0, geLx = 0, geLy = 0, geStripX0 = 0;
static int       geCr0[4] = { 0, 0, 1000, 1000 };

#define GE_TOP_H   30
#define GE_TAB_H   38
#define GE_CTX_H   70
#define GE_TH      38
#define GE_PITCH   (GE_TH + 8)
#define GE_MINC    60                         // kotak potong minimal 6% (per-mil)
static int geTabY() { return SCR_H - 8 - GE_TAB_H; }
static int geCtxY() { return geTabY() - 4 - GE_CTX_H; }
static int geVY0()  { return GE_TOP_H + 2; }
static int geVY1()  { return geCtxY() - 4; }

static const int   geAdjIdx[5]  = { GE_BRIGHT, GE_CONTRAST, GE_SAT, GE_WARM, GE_SHARP };
static const char* const geAdjName[6] = { "Terang", "Kontras", "Warna", "Hangat", "Tajam", "Otomatis" };
static const char* const geFiltName[GE_FILTERS] = { "Asli", "B&W", "Sepia", "Hangat", "Dingin", "Neg", "Cerah", "Pudar" };
static const char* const geRatioName[5] = { "Bebas", "1:1", "4:3", "16:9", "Layar" };

static void geClose() {
  if (geSrc) heap_caps_free(geSrc);
  if (geOut) heap_caps_free(geOut);
  if (geThumb) heap_caps_free(geThumb);
  geSrc = geOut = geThumb = nullptr; geSmart = false; geOn = false; geBusy = false; geDown = false; needRedraw = true;
}

static inline void geRgb(uint16_t be, uint8_t* c) {
  const uint16_t p = (uint16_t)((be >> 8) | (be << 8));
  c[0] = (uint8_t)(((p >> 11) << 3) | (p >> 13));
  c[1] = (uint8_t)((((p >> 5) & 63) << 2) | ((p >> 9) & 3));
  c[2] = (uint8_t)(((p & 31) << 3) | ((p >> 2) & 7));
}
static inline uint16_t geBe(const uint8_t* c) {
  const uint16_t p = (uint16_t)(((c[0] >> 3) << 11) | ((c[1] >> 2) << 5) | (c[2] >> 3));
  return (uint16_t)((p >> 8) | (p << 8));
}

// ---------- riwayat (Undo/Redo) ----------
static void geCommit() {
  if (geHN > 0 && !memcmp(geHist[geHI].v, geP.v, sizeof(geP.v))) return;
  if (geHI < geHN - 1) geHN = geHI + 1;                                   // buang jalur Redo
  if (geHN == GE_HIST) { memmove(geHist, geHist + 1, sizeof(GeParams) * (GE_HIST - 1)); geHN--; }
  geHist[geHN++] = geP; geHI = geHN - 1;
}
static void geHistGo(int to) {
  if (to < 0 || to >= geHN) return;
  geHI = to; geP = geHist[geHI]; geRatio = 0; geDirty = true; needRedraw = true;
}
static bool geChanged() {
  GeParams z; ge_reset(&z); z.scrW = geP.scrW; z.scrH = geP.scrH;
  return memcmp(z.v, geP.v, sizeof(z.v)) != 0;
}

// ---------- Smart Crop (SMARTCROP_EDIT_V1) ----------
static bool geCropped() {
  return geP.v[GE_CX0] != 0 || geP.v[GE_CY0] != 0 || geP.v[GE_CX1] != 1000 || geP.v[GE_CY1] != 1000;
}
static float geRatioR(int ri) {                      // lebar/tinggi kotak untuk chip rasio; Bebas dan 1:1 = persegi
  const int tw = (geP.v[GE_ROT] & 1) ? gePh : gePw, th = (geP.v[GE_ROT] & 1) ? gePw : gePh;
  const bool land = tw >= th;
  if (ri == 2) return land ? 4.0f / 3 : 3.0f / 4;
  if (ri == 3) return land ? 16.0f / 9 : 9.0f / 16;
  if (ri == 4) return (float)SCR_W / SCR_H;
  return 1.0f;
}
// Cari subjek pada foto (sudah diputar/dicermin seperti tampilan), lalu taruh kotak potong di sana.
// true = subjek ditemukan; false = foto rata, kotak ditaruh di tengah. Kalau memori kurang, kotak tidak diubah.
static bool geSmartApply() {
  GeParams pv = geP;
  pv.v[GE_CX0] = 0; pv.v[GE_CY0] = 0; pv.v[GE_CX1] = 1000; pv.v[GE_CY1] = 1000;
  GeGeom g; ge_geom(&pv, gePw, gePh, &g);
  const int tw = g.tw, th = g.th, mx = tw > th ? tw : th;
  int sw = mx > 192 ? tw * 192 / mx : tw, sh = mx > 192 ? th * 192 / mx : th;
  if (sw < 16 || sh < 16) return false;
  uint8_t* buf = (uint8_t*)heap_caps_malloc((size_t)sw * sh * 3, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf) { showToast(RPTR("Memori kurang untuk Smart Crop")); return false; }
  for (int y = 0; y < sh; y++) for (int x = 0; x < sw; x++) {
    int sx, sy; ge_map(&pv, &g, x * tw / sw, y * th / sh, &sx, &sy);
    geRgb(geSrc[(size_t)sy * gePw + sx], buf + ((size_t)y * sw + x) * 3);
  }
  ScCrop c; const bool found = scCompute(buf, sw, sw, sh, &c);
  heap_caps_free(buf);
  int box[4]; scBox(&c, sw, sh, tw, th, geRatioR(geRatio), GE_MINC, box);
  for (int i = 0; i < 4; i++) geP.v[GE_CX0 + i] = box[i];
  return found;
}

// ---------- thumbnail filter: pusat foto, persegi, tiap filter diterapkan SEKALI saat dibuka ----------
static void geBuildThumbs() {
  if (!geThumb) return;
  static uint8_t base[GE_TH * GE_TH * 3] EXT_RAM_BSS_ATTR;
  const int side = gePw < gePh ? gePw : gePh, ox = (gePw - side) / 2, oy = (gePh - side) / 2;
  for (int y = 0; y < GE_TH; y++) for (int x = 0; x < GE_TH; x++)
    geRgb(geSrc[(size_t)(oy + y * side / GE_TH) * gePw + ox + x * side / GE_TH], base + (y * GE_TH + x) * 3);
  GeParams tp; ge_reset(&tp); const GeLevels full = { 0, 255 };
  for (int f = 0; f < GE_FILTERS; f++) {
    tp.v[GE_FILTER] = f;
    for (int i = 0; i < GE_TH * GE_TH; i++) { uint8_t c[3] = { base[i * 3], base[i * 3 + 1], base[i * 3 + 2] }; ge_color(&tp, &full, c);
                                              geThumb[(size_t)f * GE_TH * GE_TH + i] = geBe(c); }
  }
}

static void geOpen() {
  if (galViewIdx < 0 || galViewIdx >= galItemCount || !galViewReady || galViewPending) return;
  if (galItems[galViewIdx].kind == 2) { showToast(RPTR("Video tidak bisa diedit")); return; }
  char cap = 0;                                // updater V2 menulis "2"; "1" = wpprep lama (format beda)
  if (sdReady && SD_MMC.exists("/.update/edit.ok")) { File f = SD_MMC.open("/.update/edit.ok", FILE_READ); if (f) { f.read((uint8_t*)&cap, 1); f.close(); } }
  if (cap != '2') { showToast(RPTR("Perbarui wpprep & updater Luckfox dulu"), 2200); return; }
  // ukuran gambar di galView: "contain" tanpa memperbesar, di tengah layar
  float rx = (float)galViewW / SCR_W, ry = (float)galViewH / SCR_H, r = rx > ry ? rx : ry;
  gePw = galViewW; gePh = galViewH;
  if (r > 1.0f) { gePw = (int)(galViewW / r + 0.5f); gePh = (int)(galViewH / r + 0.5f); }
  gePw = ge_clamp(gePw, 1, SCR_W); gePh = ge_clamp(gePh, 1, SCR_H);
  geSrc = (uint16_t*)heap_caps_malloc((size_t)gePw * gePh * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  geOut = (uint16_t*)heap_caps_malloc((size_t)SCR_W * SCR_H * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  geThumb = (uint16_t*)heap_caps_malloc((size_t)GE_FILTERS * GE_TH * GE_TH * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!geSrc || !geOut || !geThumb) { geClose(); showToast(RPTR("PSRAM tidak cukup")); return; }
  const uint16_t* v = (const uint16_t*)galView.getBuffer();
  const int ox = (SCR_W - gePw) / 2, oy = (SCR_H - gePh) / 2;
  for (int y = 0; y < gePh; y++) memcpy(geSrc + (size_t)y * gePw, v + (size_t)(oy + y) * SCR_W + ox, gePw * 2);
  uint32_t hist[256] = { 0 };                  // level otomatis dihitung SEKALI (bukan tiap render)
  for (int i = 0; i < gePw * gePh; i++) { uint8_t c[3]; geRgb(geSrc[i], c); hist[ge_luma(c[0], c[1], c[2])]++; }
  ge_levels(hist, (uint32_t)gePw * gePh, &geLvl);
  geBuildThumbs();
  ge_reset(&geP); geP.scrW = SCR_W; geP.scrH = SCR_H;
  geHN = 1; geHI = 0; geHist[0] = geP;
  galZ = 1.0f; galPx = 0; galPy = 0;
  geOn = true; geBusy = false; geDirty = true; geLo = false; geCompare = false; geDown = false;
  geTab = GE_TAB_ADJ; geAdj = 0; geRatio = 0; geStripX = 0; geSmart = false; needRedraw = true;
}

// ---------- render preview ----------
// Tab Potong menampilkan gambar PENUH (kotak potong digambar di atasnya, luar kotak digelapkan);
// tab lain menampilkan hasil potong. geLo = render separuh resolusi selagi jari menggeser.
static void geRender() {
  geDirty = false;
  GeParams pv = geP;
  const bool crop = (geTab == GE_TAB_CROP) && !geCompare;
  if (geCompare) { ge_reset(&pv); }
  else if (crop) { pv.v[GE_CX0] = 0; pv.v[GE_CY0] = 0; pv.v[GE_CX1] = 1000; pv.v[GE_CY1] = 1000; }
  GeGeom g; ge_geom(&pv, gePw, gePh, &g);
  const int aw = SCR_W - 16, ah = geVY1() - geVY0() - 4;
  float s = (float)aw / g.cw; if ((float)ah / g.ch < s) s = (float)ah / g.ch;
  geOw = ge_clamp((int)(g.cw * s), 1, aw); geOh = ge_clamp((int)(g.ch * s), 1, ah);
  gePx = (SCR_W - geOw) / 2; gePy = geVY0() + 2 + (ah - geOh) / 2;
  const int st = geLo ? 2 : 1;
  const int dx0 = geP.v[GE_CX0] * geOw / 1000, dx1 = geP.v[GE_CX1] * geOw / 1000;
  const int dy0 = geP.v[GE_CY0] * geOh / 1000, dy1 = geP.v[GE_CY1] * geOh / 1000;
  for (int y = 0; y < geOh; y += st) {
    const int sy0 = y * g.ch / geOh;
    for (int x = 0; x < geOw; x += st) {
      int sx, sy; ge_map(&pv, &g, x * g.cw / geOw, sy0, &sx, &sy);
      uint8_t c[3]; geRgb(geSrc[sy * gePw + sx], c);
      if (!geCompare) ge_color(&pv, &geLvl, c);
      if (crop && (x < dx0 || x >= dx1 || y < dy0 || y >= dy1)) { c[0] = c[0] * 2 / 5; c[1] = c[1] * 2 / 5; c[2] = c[2] * 2 / 5; }
      const uint16_t p = geBe(c);
      for (int j = 0; j < st && y + j < geOh; j++) for (int i = 0; i < st && x + i < geOw; i++) geOut[(y + j) * geOw + x + i] = p;
    }
  }
}

// ---------- gambar ----------
static void geChip(LGFX_Sprite& s, int x, int y, int w, int h, const char* t, bool on, bool en = true) {
  nyxAaRR(s, x, y, w, h, 7, on ? T().accent : 0x2124);
  s.setTextColor(en ? 0xFFFF : 0x7BEF); s.setCursor(x + (w - s.textWidth(t)) / 2, y + (h - 8) / 2); s.print(t);
}
static void geIconRot(LGFX_Sprite& s, int cx, int cy, int dir, uint16_t col) {   // kartu + panah putar
  s.drawRect(cx - 5, cy - 6, 10, 14, col);
  s.drawFastHLine(cx - 6, cy - 10, 12, col);
  if (dir > 0) nyxAaTri(s, cx + 6, cy - 13, cx + 6, cy - 7, cx + 10, cy - 10, col);
  else         nyxAaTri(s, cx - 6, cy - 13, cx - 6, cy - 7, cx - 10, cy - 10, col);
}
static void geIconFlip(LGFX_Sprite& s, int cx, int cy, bool vert, uint16_t col) {
  if (!vert) { s.drawTriangle(cx - 2, cy - 7, cx - 2, cy + 7, cx - 10, cy + 7, col); nyxAaTri(s, cx + 2, cy - 7, cx + 2, cy + 7, cx + 10, cy + 7, col); s.drawFastVLine(cx, cy - 9, 3, col); s.drawFastVLine(cx, cy + 6, 3, col); }
  else       { s.drawTriangle(cx - 7, cy - 2, cx + 7, cy - 2, cx + 7, cy - 10, col); nyxAaTri(s, cx - 7, cy + 2, cx + 7, cy + 2, cx + 7, cy + 10, col); s.drawFastHLine(cx - 9, cy, 3, col); s.drawFastHLine(cx + 6, cy, 3, col); }
}
static void geIconTab(LGFX_Sprite& s, int tab, int cx, int cy, uint16_t col) {
  if (tab == GE_TAB_ROT) { geIconRot(s, cx, cy + 3, 1, col); return; }
  if (tab == GE_TAB_CROP) {
    s.fillRect(cx - 7, cy - 4, 9, 2, col); s.fillRect(cx - 4, cy - 7, 2, 9, col);
    s.fillRect(cx - 2, cy + 3, 9, 2, col); s.fillRect(cx + 2, cy - 2, 2, 9, col); return;
  }
  if (tab == GE_TAB_ADJ) {
    s.fillRect(cx - 8, cy - 5, 16, 2, col); s.fillRect(cx - 8, cy, 16, 2, col); s.fillRect(cx - 8, cy + 5, 16, 2, col);
    nyxAaCircle(s, cx - 3, cy - 4, 3, col); nyxAaCircle(s, cx + 4, cy + 1, 3, col); nyxAaCircle(s, cx - 2, cy + 6, 3, col); return;
  }
  nyxAaCircleRing(s, cx - 4, cy, 6, col); nyxAaCircleRing(s, cx + 4, cy, 6, col); nyxAaCircleRing(s, cx, cy - 1, 6, col);
}

static bool geSliderInfo(int* x0, int* x1, int* cy, int* top, int* prm) {
  const int c0 = geCtxY();
  if (geTab == GE_TAB_ADJ && geAdj < 5) { *x0 = 14; *x1 = SCR_W - 60; *cy = c0 + 50; *top = c0 + 34; *prm = geAdjIdx[geAdj]; return true; }
  if (geTab == GE_TAB_FILT && geP.v[GE_FILTER] > 0) { *x0 = 66; *x1 = SCR_W - 60; *cy = c0 + 60; *top = c0 + 51; *prm = GE_FSTR; return true; }
  return false;
}
static inline int geParMin(int prm) { return (prm == GE_SHARP || prm == GE_FSTR) ? 0 : -100; }

static void geDrawSlider(LGFX_Sprite& s) {
  int x0, x1, cy, top, prm;
  const int c0 = geCtxY();
  if (!geSliderInfo(&x0, &x1, &cy, &top, &prm)) {
    s.setTextColor(0x8410);
    const char* h = RPTR("Pilih filter, lalu atur kekuatannya");
    s.setCursor((SCR_W - s.textWidth(h)) / 2, c0 + 56); s.print(h);
    return;
  }
  const int mn = geParMin(prm), v = geP.v[prm], span = x1 - x0;
  const int kx = x0 + (v - mn) * span / (100 - mn), zx = x0 + (0 - mn) * span / (100 - mn);
  nyxAaRR(s, x0, cy - 2, span, 4, 2, 0x39E7);
  if (mn < 0) { const int a = kx < zx ? kx : zx, b = kx < zx ? zx : kx; if (b > a) nyxAaRR(s, a, cy - 2, b - a, 4, 2, T().accent); s.fillRect(zx - 1, cy - 6, 2, 12, 0x8410); }
  else if (kx > x0) nyxAaRR(s, x0, cy - 2, kx - x0, 4, 2, T().accent);
  nyxAaCircle(s, kx, cy, 9, 0xFFFF); nyxAaCircle(s, kx, cy, 6, T().accent);
  char b[12];
  if (mn < 0 && v > 0) snprintf(b, sizeof(b), "+%d", v); else snprintf(b, sizeof(b), "%d", v);
  s.setTextColor(v != 0 && mn < 0 ? 0xFFFF : 0xBDF7); s.setCursor(SCR_W - 30 - s.textWidth(b) / 2, cy - 4); s.print(b);
  if (geTab == GE_TAB_FILT) { s.setTextColor(0xBDF7); s.setCursor(8, cy - 4); s.print("Kekuatan"); }
}

static void geDrawCtx(LGFX_Sprite& s) {
  const int c0 = geCtxY();
  if (geTab == GE_TAB_ROT) {
    static const char* const L[5] = { "Kiri", "Kanan", "Cermin", "Balik", "Reset" };
    for (int i = 0; i < 5; i++) {
      const int w = SCR_W / 5, x = i * w + 3;
      const bool on = (i == 2 && geP.v[GE_FLIPH]) || (i == 3 && geP.v[GE_FLIPV]);
      nyxAaRR(s, x, c0 + 6, w - 6, 56, 8, on ? T().accent : 0x2124);
      if (i < 2) geIconRot(s, x + (w - 6) / 2, c0 + 26, i ? 1 : -1, 0xFFFF);
      else if (i < 4) geIconFlip(s, x + (w - 6) / 2, c0 + 24, i == 3, 0xFFFF);
      else { nyxAaCircleRing(s, x + (w - 6) / 2, c0 + 24, 8, 0xFFFF); s.fillRect(x + (w - 6) / 2 - 3, c0 + 15, 8, 4, 0x2124); nyxAaTri(s, x + (w - 6) / 2 + 5, c0 + 13, x + (w - 6) / 2 + 5, c0 + 20, x + (w - 6) / 2 - 2, c0 + 17, 0xFFFF); }
      s.setTextColor(0xFFFF); s.setCursor(x + (w - 6 - s.textWidth(RPTR(L[i]))) / 2, c0 + 46); s.print(RPTR(L[i]));
    }
  } else if (geTab == GE_TAB_CROP) {
    for (int i = 0; i < 5; i++) geChip(s, i * SCR_W / 5 + 3, c0 + 4, SCR_W / 5 - 6, 28, RPTR(geRatioName[i]), i == geRatio);
    geChip(s, 3, c0 + 38, SCR_W / 3 - 6, 28, "Smart Crop", geSmart);
    geChip(s, SCR_W / 3 + 3, c0 + 38, SCR_W / 3 - 6, 28, geP.v[GE_HALF] ? RPTR("Hasil: 1/2") : RPTR("Hasil: penuh"), geP.v[GE_HALF] != 0);
    geChip(s, 2 * SCR_W / 3 + 3, c0 + 38, SCR_W / 3 - 6, 28, RPTR("Reset potong"), false);
  } else if (geTab == GE_TAB_ADJ) {
    for (int i = 0; i < 6; i++) {
      const bool on = (i < 5) ? (i == geAdj) : geP.v[GE_AUTO] != 0;
      geChip(s, i * SCR_W / 6 + 2, c0 + 2, SCR_W / 6 - 4, 26, RPTR(geAdjName[i]), on);
      if (i < 5 && geP.v[geAdjIdx[i]] != 0 && i != geAdj) nyxAaCircle(s, i * SCR_W / 6 + SCR_W / 12, c0 + 31, 2, T().accent);   // titik = sudah diubah
    }
    geDrawSlider(s);
  } else {
    for (int f = 0; f < GE_FILTERS; f++) {
      const int x = 8 + f * GE_PITCH - geStripX;
      if (x + GE_TH < 0 || x > SCR_W) continue;
      if (f == geP.v[GE_FILTER]) nyxAaRR(s, x - 2, c0 - 1, GE_TH + 4, GE_TH + 4, 6, T().accent);
      s.pushImage(x, c0 + 1, GE_TH, GE_TH, (lgfx::swap565_t*)(geThumb + (size_t)f * GE_TH * GE_TH));
      s.setTextColor(f == geP.v[GE_FILTER] ? 0xFFFF : 0xBDF7); s.setCursor(x + (GE_TH - s.textWidth(RPTR(geFiltName[f]))) / 2, c0 + GE_TH + 5); s.print(RPTR(geFiltName[f]));
    }
    geDrawSlider(s);
  }
}

static void geDrawCrop(LGFX_Sprite& s) {
  const int x0 = gePx + geP.v[GE_CX0] * geOw / 1000, x1 = gePx + geP.v[GE_CX1] * geOw / 1000;
  const int y0 = gePy + geP.v[GE_CY0] * geOh / 1000, y1 = gePy + geP.v[GE_CY1] * geOh / 1000;
  const int w = x1 - x0, h = y1 - y0;
  s.drawRect(x0, y0, w, h, 0xFFFF);
  s.drawFastVLine(x0 + w / 3, y0 + 1, h - 2, 0xBDF7); s.drawFastVLine(x0 + 2 * w / 3, y0 + 1, h - 2, 0xBDF7);
  s.drawFastHLine(x0 + 1, y0 + h / 3, w - 2, 0xBDF7); s.drawFastHLine(x0 + 1, y0 + 2 * h / 3, w - 2, 0xBDF7);
  const int L = 16, T3 = 3;                                          // siku sudut
  s.fillRect(x0 - 1, y0 - 1, L, T3, 0xFFFF);          s.fillRect(x0 - 1, y0 - 1, T3, L, 0xFFFF);
  s.fillRect(x1 - L + 1, y0 - 1, L, T3, 0xFFFF);      s.fillRect(x1 - T3 + 1, y0 - 1, T3, L, 0xFFFF);
  s.fillRect(x0 - 1, y1 - T3 + 1, L, T3, 0xFFFF);     s.fillRect(x0 - 1, y1 - L + 1, T3, L, 0xFFFF);
  s.fillRect(x1 - L + 1, y1 - T3 + 1, L, T3, 0xFFFF); s.fillRect(x1 - T3 + 1, y1 - L + 1, T3, L, 0xFFFF);
  if (geRatio == 0) {                                                // pegangan sisi hanya di mode bebas
    s.fillRect((x0 + x1) / 2 - 9, y0 - 1, 18, T3, 0xFFFF); s.fillRect((x0 + x1) / 2 - 9, y1 - T3 + 1, 18, T3, 0xFFFF);
    s.fillRect(x0 - 1, (y0 + y1) / 2 - 9, T3, 18, 0xFFFF); s.fillRect(x1 - T3 + 1, (y0 + y1) / 2 - 9, T3, 18, 0xFFFF);
  }
}

static void geDraw(LGFX_Sprite& s) {
  if (geDirty) geRender();
  s.fillSprite(0x0000); s.setTextSize(1);
  s.pushImage(gePx, gePy, geOw, geOh, (lgfx::swap565_t*)geOut);
  if (geTab == GE_TAB_CROP && !geCompare) geDrawCrop(s);
  if (geCompare) { nyxAaRR(s, gePx + 6, gePy + 6, 44, 18, 9, 0x2124); s.setTextColor(0xFFFF); s.setCursor(gePx + 28 - s.textWidth("Asli") / 2, gePy + 11); s.print("Asli"); }
  // bar atas
  geChip(s, 4, 3, 58, 24, RPTR("Batal"), false);
  geChip(s, SCR_W - 66, 3, 62, 24, RPTR("Simpan"), true, geChanged());
  const int ux = SCR_W / 2 - 38, rx = SCR_W / 2 + 4;
  const bool cu = geHI > 0, cr = geHI < geHN - 1;
  nyxAaRR(s, ux, 3, 34, 24, 7, 0x2124); nyxAaRR(s, rx, 3, 34, 24, 7, 0x2124);
  nyxAaTri(s, ux + 12, 15, ux + 21, 9, ux + 21, 21, cu ? 0xFFFF : 0x5AEB);
  nyxAaTri(s, rx + 22, 15, rx + 13, 9, rx + 13, 21, cr ? 0xFFFF : 0x5AEB);
  // konteks + bar tab
  geDrawCtx(s);
  static const char* const TABS[4] = { "Putar", "Potong", "Atur", "Filter" };
  for (int i = 0; i < 4; i++) {
    const int w = SCR_W / 4, x = i * w, on = (i == geTab);
    if (on) nyxAaRR(s, x + 4, geTabY(), w - 8, GE_TAB_H, 9, 0x2124);
    const uint16_t col = on ? (uint16_t)T().accent : (uint16_t)0xBDF7;
    geIconTab(s, i, x + w / 2, geTabY() + 13, col);
    s.setTextColor(col); s.setCursor(x + (w - s.textWidth(RPTR(TABS[i]))) / 2, geTabY() + 27); s.print(RPTR(TABS[i]));
  }
  if (geBusy) {
    nyxAaRR(s, SCR_W / 2 - 62, SCR_H / 2 - 16, 124, 30, 8, 0x1082);
    s.setTextColor(0xFFFF); s.setCursor(SCR_W / 2 - s.textWidth(RPTR("Menyimpan...")) / 2, SCR_H / 2 - 5); s.print(RPTR("Menyimpan..."));
  }
  nyxAaRR(s, SCR_W / 2 - 48, SCR_H - 6, 96, 4, 2, 0x8410);
  drawToast(s);
}

// ---------- simpan ----------
static void geSave() {
  if (!geChanged()) { showToast(RPTR("Belum ada perubahan")); return; }
  char src[GAL_PATH_MAX]; galItemPath(src, sizeof(src), galViewIdx);
  char stem[36]; strncpy(stem, galItems[galViewIdx].name, 34); stem[34] = 0;   // nama Galeri maks 43 karakter (+ "_sc99.jpg")
  char* dot = strrchr(stem, '.'); if (dot) *dot = 0;
  const bool sc = geSmart && geCropped();            // Smart Crop terpakai -> salinan masuk folder "Smart Crop"
  if (sc && !SD_MMC.exists(GE_SC_DIR) && !SD_MMC.mkdir(GE_SC_DIR)) { showToast(RPTR("Gagal membuat folder Smart Crop")); vibError(); return; }
  int i = 1;
  for (; i < 100; i++) {
    char name[44]; snprintf(name, sizeof(name), sc ? "%s_sc%d.jpg" : "%s_e%d.jpg", stem, i);
    galJoin(geDst, sizeof(geDst), sc ? GE_SC_DIR : galCurDir, name);
    if (!SD_MMC.exists(geDst)) break;
  }
  geSavedSc = sc;
  if (i >= 100) { showToast(RPTR("Terlalu banyak salinan")); return; }
  geId = (uint32_t)esp_random();
  char body[2 * GAL_PATH_MAX + 160];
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
  const bool toSc = geSavedSc; geSavedSc = false;
  geClose();
  if (toSc) {                                        // tampilkan hasilnya di dalam album Smart Crop
    strncpy(galCurDir, GE_SC_DIR, 63); galCurDir[63] = 0;
    strncpy(galCurTitle, GE_SC_TITLE, 23); galCurTitle[23] = 0;
    galScrollY = 0; galScrollVel = 0; galPressIdx = -1;
  }
  galLoadItems(); galAdjInvalidate(); galAlbumsDirty = true;
  int idx = -1;
  for (int i = 0; i < galItemCount; i++) if (!strcmp(galItems[i].name, want)) { idx = i; break; }
  galViewIdx = idx >= 0 ? idx : 0; galViewPending = galItemCount > 0; galSnapReady = false;
  showToast(toSc ? RPTR("Tersimpan di folder Smart Crop") : RPTR("Tersimpan sebagai salinan baru")); vibSuccess(); needRedraw = true;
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
    showToast(!strcmp(why, "ram") ? RPTR("RAM Luckfox kurang") : !strcmp(why, "ruang") ? RPTR("Ruang Luckfox hampir penuh") :
              !strcmp(why, "format") ? RPTR("Foto terlalu besar / tidak didukung") : RPTR("Gagal mengedit foto"), 2500);
    return;
  }
  if (millis() - geT0 > 90000UL) { geBusy = false; needRedraw = true; showToast(RPTR("Luckfox tidak menjawab"), 2200); vibError(); }
}

// ---------- kotak potong ----------
static void geCropSetRatio(int ri) {                 // rasio terkunci -> kotak terbesar di tengah
  geRatio = ri;
  int* v = geP.v;
  if (ri == 0) return;
  const int tw = (v[GE_ROT] & 1) ? gePh : gePw, th = (v[GE_ROT] & 1) ? gePw : gePh;
  const bool land = tw >= th;
  float R = 1.0f;
  if (ri == 2) R = land ? 4.0f / 3 : 3.0f / 4; else if (ri == 3) R = land ? 16.0f / 9 : 9.0f / 16; else if (ri == 4) R = (float)SCR_W / SCR_H;
  const float k = (float)tw / ((float)th * R);       // tinggi per-mil per lebar per-mil
  float w = 1000, h = 1000 * k;
  if (h > 1000) { h = 1000; w = 1000 / k; }
  v[GE_CX0] = (int)((1000 - w) / 2); v[GE_CX1] = v[GE_CX0] + (int)w;
  v[GE_CY0] = (int)((1000 - h) / 2); v[GE_CY1] = v[GE_CY0] + (int)h;
}
static void geCropReset() { geP.v[GE_CX0] = 0; geP.v[GE_CY0] = 0; geP.v[GE_CX1] = 1000; geP.v[GE_CY1] = 1000; geRatio = 0; }

// bit handle: 1 kiri, 2 kanan, 4 atas, 8 bawah; 15 = geser seluruh kotak; 0 = di luar
static int geCropHit(int tx, int ty) {
  const int x0 = gePx + geP.v[GE_CX0] * geOw / 1000, x1 = gePx + geP.v[GE_CX1] * geOw / 1000;
  const int y0 = gePy + geP.v[GE_CY0] * geOh / 1000, y1 = gePy + geP.v[GE_CY1] * geOh / 1000;
  const int RC = 26, RE = 16;
  const bool nl = abs(tx - x0) <= RC, nr = abs(tx - x1) <= RC, nt = abs(ty - y0) <= RC, nb = abs(ty - y1) <= RC;
  if ((nl || nr) && (nt || nb)) {                    // sudut: pilih yang terdekat
    const bool left = abs(tx - x0) <= abs(tx - x1), top = abs(ty - y0) <= abs(ty - y1);
    return (left ? 1 : 2) | (top ? 4 : 8);
  }
  if (geRatio == 0) {
    if (ty >= y0 - RE && ty <= y1 + RE) { if (abs(tx - x0) <= RE) return 1; if (abs(tx - x1) <= RE) return 2; }
    if (tx >= x0 - RE && tx <= x1 + RE) { if (abs(ty - y0) <= RE) return 4; if (abs(ty - y1) <= RE) return 8; }
  }
  if (tx >= x0 && tx <= x1 && ty >= y0 && ty <= y1) return 15;
  return 0;
}
static void geCropDrag(int tx, int ty) {
  int* v = geP.v;
  const int dxp = (tx - geSx) * 1000 / (geOw > 0 ? geOw : 1), dyp = (ty - geSy) * 1000 / (geOh > 0 ? geOh : 1);
  int a0 = geCr0[0], b0 = geCr0[1], a1 = geCr0[2], b1 = geCr0[3];
  if (geHandle == 15 || (geRatio != 0 && !((geHandle & 3) && (geHandle & 12)))) {          // geser seluruh kotak
    const int w = a1 - a0, h = b1 - b0;
    a0 = ge_clamp(a0 + dxp, 0, 1000 - w); b0 = ge_clamp(b0 + dyp, 0, 1000 - h); a1 = a0 + w; b1 = b0 + h;
  } else if (geRatio == 0) {
    if (geHandle & 1) a0 = ge_clamp(a0 + dxp, 0, a1 - GE_MINC);
    if (geHandle & 2) a1 = ge_clamp(a1 + dxp, a0 + GE_MINC, 1000);
    if (geHandle & 4) b0 = ge_clamp(b0 + dyp, 0, b1 - GE_MINC);
    if (geHandle & 8) b1 = ge_clamp(b1 + dyp, b0 + GE_MINC, 1000);
  } else {                                           // sudut dengan rasio terkunci: sudut lawan jadi jangkar
    const int tw = (v[GE_ROT] & 1) ? gePh : gePw, th = (v[GE_ROT] & 1) ? gePw : gePh;
    const bool land = tw >= th;
    float R = 1.0f;
    if (geRatio == 2) R = land ? 4.0f / 3 : 3.0f / 4; else if (geRatio == 3) R = land ? 16.0f / 9 : 9.0f / 16; else if (geRatio == 4) R = (float)SCR_W / SCR_H;
    const float k = (float)tw / ((float)th * R);
    const int ax = (geHandle & 1) ? geCr0[2] : geCr0[0], ay = (geHandle & 4) ? geCr0[3] : geCr0[1];
    const int px = ((geHandle & 1) ? geCr0[0] : geCr0[2]) + dxp, py = ((geHandle & 4) ? geCr0[1] : geCr0[3]) + dyp;
    float w = (float)abs(px - ax), h = (float)abs(py - ay);
    if (h / k > w) w = h / k;
    h = w * k;
    const int sx = (geHandle & 1) ? -1 : 1, sy = (geHandle & 4) ? -1 : 1;
    const float mw = sx > 0 ? (float)(1000 - ax) : (float)ax, mh = sy > 0 ? (float)(1000 - ay) : (float)ay;
    float sc = 1.0f; if (w > mw) sc = mw / w; if (h * sc > mh) sc = mh / h;
    w *= sc; h *= sc;
    if (w < GE_MINC) { w = GE_MINC; h = w * k; if (h > mh) { h = mh; w = h / k; } }
    const int ex = ax + sx * (int)w, ey = ay + sy * (int)h;
    a0 = ax < ex ? ax : ex; a1 = ax < ex ? ex : ax; b0 = ay < ey ? ay : ey; b1 = ay < ey ? ey : ay;
  }
  v[GE_CX0] = a0; v[GE_CY0] = b0; v[GE_CX1] = a1; v[GE_CY1] = b1;
}

// ---------- slider ----------
static void geSetSlider(int tx) {
  int x0, x1, cy, top, prm;
  if (!geSliderInfo(&x0, &x1, &cy, &top, &prm)) return;
  const int mn = geParMin(prm);
  int val = mn + (ge_clamp(tx, x0, x1) - x0) * (100 - mn) / (x1 - x0);
  if (mn < 0 && abs(val) <= 3) val = 0;              // magnet di nol
  if (val != geP.v[prm]) { geP.v[prm] = val; geDirty = true; needRedraw = true; }
}

// ---------- sentuhan ----------
static void geTap(int x, int y) {
  if (y < GE_TOP_H) {
    if (x < 66) { vibTap(); geClose(); return; }
    if (x > SCR_W - 70) { vibTap(); geSave(); return; }
    if (x >= SCR_W / 2 - 40 && x < SCR_W / 2 + 2) { vibTap(); geHistGo(geHI - 1); return; }
    if (x >= SCR_W / 2 + 2 && x < SCR_W / 2 + 40) { vibTap(); geHistGo(geHI + 1); return; }
    return;
  }
  if (y >= geTabY() && y < geTabY() + GE_TAB_H) {
    const int t = ge_clamp(x * 4 / SCR_W, 0, 3);
    if (t != geTab) { geTab = t; geDirty = true; needRedraw = true; vibTap(); }
    return;
  }
  const int c0 = geCtxY();
  if (y < c0 || y >= c0 + GE_CTX_H) return;
  int* v = geP.v;
  if (geTab == GE_TAB_ROT) {
    const int i = ge_clamp(x * 5 / SCR_W, 0, 4);
    if (i < 2) {                                     // cermin diterapkan setelah putaran, jadi sumbunya ikut bertukar
      v[GE_ROT] = (v[GE_ROT] + (i ? 1 : 3)) & 3;
      const int t = v[GE_FLIPH]; v[GE_FLIPH] = v[GE_FLIPV]; v[GE_FLIPV] = t;
      geCropReset();
      if (geSmart) geSmartApply();                   // putar -> cari ulang subjek di arah baru
    } else if (i == 2) {
      v[GE_FLIPH] ^= 1; const int a = v[GE_CX0]; v[GE_CX0] = 1000 - v[GE_CX1]; v[GE_CX1] = 1000 - a;
    } else if (i == 3) {
      v[GE_FLIPV] ^= 1; const int a = v[GE_CY0]; v[GE_CY0] = 1000 - v[GE_CY1]; v[GE_CY1] = 1000 - a;
    } else { v[GE_ROT] = v[GE_FLIPH] = v[GE_FLIPV] = 0; geCropReset(); }
  } else if (geTab == GE_TAB_CROP) {
    if (y < c0 + 36) {
      geCropSetRatio(ge_clamp(x * 5 / SCR_W, 0, 4));
      if (geSmart) geSmartApply();                   // ganti rasio -> kotak pintar menyesuaikan
    } else if (x < SCR_W / 3) {
      if (geSmart) { geSmart = false; geCropReset(); showToast(RPTR("Smart Crop mati")); }
      else {
        geSmart = true;
        showToast(geSmartApply() ? RPTR("Smart Crop: kotak mengikuti subjek") : RPTR("Tidak ada subjek jelas, dipotong di tengah"), 1800);
      }
    } else if (x < 2 * SCR_W / 3) { v[GE_HALF] ^= 1; showToast(v[GE_HALF] ? RPTR("Hasil diperkecil 1/2") : RPTR("Ukuran penuh")); }
    else { geCropReset(); geSmart = false; }
  } else if (geTab == GE_TAB_ADJ) {
    if (y < c0 + 32) {
      const int i = ge_clamp(x * 6 / SCR_W, 0, 5);
      if (i < 5) geAdj = i; else v[GE_AUTO] ^= 1;
    } else {                                         // ketuk angka = reset nilai itu
      int x0, x1, cy, top, prm;
      if (geSliderInfo(&x0, &x1, &cy, &top, &prm) && x > x1 + 4) v[prm] = 0;
    }
  } else {
    int x0, x1, cy, top, prm;
    if (geSliderInfo(&x0, &x1, &cy, &top, &prm) && y >= top) { if (x > x1 + 4) v[prm] = 100; }
  }
  vibTap(); geCommit(); geDirty = true; needRedraw = true;
}

static void geTouchDown(int tx, int ty) {
  geDown = true; geMoved = false; geSx = geLx = tx; geSy = geLy = ty; geKind = GK_TAP; geHandle = 0;
  int x0, x1, cy, top, prm;
  if (ty >= geCtxY() && ty < geCtxY() + GE_CTX_H) {
    if (geSliderInfo(&x0, &x1, &cy, &top, &prm) && ty >= top && tx <= x1 + 6) { geKind = GK_SLIDER; geLo = true; geSetSlider(tx); return; }
    if (geTab == GE_TAB_FILT && ty < geCtxY() + 51) { geKind = GK_STRIP; geStripX0 = geStripX; return; }
    return;
  }
  if (ty >= geVY0() && ty < geVY1()) {
    if (geTab == GE_TAB_CROP) {
      geHandle = geCropHit(tx, ty);
      if (geHandle) { geKind = GK_CROP; for (int i = 0; i < 4; i++) geCr0[i] = geP.v[GE_CX0 + i]; }
      else geKind = GK_NONE;
    } else { geKind = GK_CMP; geCompare = true; geDirty = true; needRedraw = true; }
  }
}

static void geTouchMove(int tx, int ty) {
  geLx = tx; geLy = ty;
  if (abs(tx - geSx) > 8 || abs(ty - geSy) > 8) geMoved = true;
  if (geKind == GK_SLIDER) { geSetSlider(tx); }
  else if (geKind == GK_STRIP && geMoved) {
    const int mx = GE_FILTERS * GE_PITCH + 8 - SCR_W;
    const int ns = ge_clamp(geStripX0 - (tx - geSx), 0, mx > 0 ? mx : 0);
    if (ns != geStripX) { geStripX = ns; needRedraw = true; }
  } else if (geKind == GK_CROP) { geCropDrag(tx, ty); geLo = true; geDirty = true; needRedraw = true; }
}

static void geTouchUp() {
  geDown = false;
  if (geKind == GK_SLIDER || geKind == GK_CROP) { geLo = false; geDirty = true; geCommit(); needRedraw = true; }
  else if (geKind == GK_STRIP && !geMoved) {
    const int f = (geSx - 8 + geStripX) / GE_PITCH;
    if (f >= 0 && f < GE_FILTERS && ((geSx - 8 + geStripX) % GE_PITCH) < GE_TH + 4) {
      geP.v[GE_FILTER] = f; if (f > 0 && geP.v[GE_FSTR] == 0) geP.v[GE_FSTR] = 100;
      vibTap(); geCommit(); geDirty = true; needRedraw = true;
    }
  } else if (geKind == GK_CMP) { geCompare = false; geDirty = true; needRedraw = true; }
  else if (geKind == GK_TAP && !geMoved) geTap(geSx, geSy);
  geKind = GK_NONE;
}

static void gePointer(bool touched, bool wasT, int tx, int ty) {
  if (geBusy) return;
  if (touched) { if (!wasT) geTouchDown(tx, ty); else if (geDown) geTouchMove(tx, ty); }
  else if (wasT && geDown) geTouchUp();
}

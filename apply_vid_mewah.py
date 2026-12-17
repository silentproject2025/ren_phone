#!/usr/bin/env python3
"""VID_MEWAH_V1: UI/UX app Video dibuat lebih mewah & modern.

  * Panel kontrol kaca (anti-alias): pil judul, tombol bulat, slider kapsul, lembar bawah, tombol play ember
  * OSD berbentuk pil di tengah atas (ikon cerah / volume / loncat / kunci + bar)
  * Ketuk 2x tepi kiri/kanan = -/+10 dtk (beruntun), kunci layar (tahan 0,9 dtk utk buka),
    kecepatan 0.5x-2x (hanya video tanpa suara: jam utama = audio TWS)
  * Dialog "Lanjut" = kartu kaca di atas frame video yg digelapkan; layar loading = kartu kaca + cincin komet
  * Daftar video: judul besar + jumlah, thumbnail sudut membulat, lencana format, kapsul progres, play aksen
Jalankan dari root repo:  python apply_vid_mewah.py
"""
import pathlib, sys

AV = pathlib.Path("firmware/phone/avi_renphone.ino")
PH = pathlib.Path("firmware/phone/phone.ino")
DOC = pathlib.Path("docs/features/media.md")
MARK = "VID_MEWAH_V1"
for p in (AV, PH):
    if not p.exists():
        sys.exit(f"File tidak ketemu: {p} (jalankan dari root repo ren_phone)")
txt = {p: p.read_text(encoding="utf-8", errors="surrogateescape") for p in (AV, PH)}
if any(MARK in t for t in txt.values()):
    sys.exit("Patch sudah terpasang.")

def sub(p, old, new):
    n = txt[p].count(old)
    if n != 1:
        sys.exit(f"GAGAL: anchor ketemu {n}x: {old[:80]!r}\nTidak ada file yang diubah.")
    txt[p] = txt[p].replace(old, new)

def block(p, start, end, new):
    """ganti [start, end) dengan new; start & end harus unik."""
    t = txt[p]
    if t.count(start) != 1 or t.count(end) != 1:
        sys.exit(f"GAGAL: penanda blok tidak unik/ketemu: {start[:60]!r} .. {end[:60]!r}\nTidak ada file yang diubah.")
    a, b = t.index(start), t.index(end)
    if b <= a:
        sys.exit(f"GAGAL: urutan blok salah: {start[:60]!r}")
    txt[p] = t[:a] + new + t[b:]

B_STATE = r"""// =====================================================================
//  VID_MEWAH_V1 -- tampilan pemutar video "mewah": palet hitam + ember (selaras ikon api boot),
//  tombol kaca anti-alias (digambar di sprite), OSD berbentuk pil, ketuk 2x tepi = +/-10 dtk,
//  kunci layar, kecepatan (video tanpa suara), latar frame video di dialog Lanjut & layar loading.
//  Primitif anti-alias HANYA dipakai pada sprite (membaca piksel latar lewat readPixel);
//  jangan dipanggil langsung ke `display` (baca balik panel lambat / tidak didukung).
// =====================================================================
#define AVI_RGB(r,g,b)   ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define AVI_ACC      AVI_RGB(255, 138, 36)     // aksen ember
#define AVI_ACC2     AVI_RGB(255, 208, 140)    // sorot emas
#define AVI_SHEET    AVI_RGB(14, 14, 18)       // lembar bawah / kartu
#define AVI_PILL     AVI_RGB(10, 10, 14)       // pil & tombol di atas video
#define AVI_GLASS    AVI_RGB(26, 26, 32)       // tombol kaca
#define AVI_GLASS_H  AVI_RGB(46, 46, 56)       // tombol kaca aktif / ditekan / lintasan
#define AVI_RING     AVI_RGB(56, 56, 68)       // garis tepi tipis
#define AVI_TXT2     AVI_RGB(150, 150, 164)    // teks sekunder
#define AVI_CARD_COL AVI_SHEET
#define AVI_OSD_W    188
#define AVI_OSD_H    42
#define AVI_OSD_Y    10
#define AVI_DIM_K    70                        // kecerahan latar video saat dialog / loading (0..255)

// prototipe dari nyxextras_renphone.ino (urutan kompilasi antar .ino tidak dijamin)
void nyxAaCircle(lgfx::LGFXBase&, int, int, int, uint16_t);
void nyxAaCircleRing(lgfx::LGFXBase&, int, int, int, uint16_t);
void nyxAaRR(lgfx::LGFXBase&, int, int, int, int, int, uint16_t);
void nyxAaRRRing(lgfx::LGFXBase&, int, int, int, int, int, uint16_t);
uint16_t lerpColor565(uint16_t c1, uint16_t c2, float t);

static bool     aviDimOn = false;             // frame video digelapkan (latar dialog / loading)
static int      aviOsdKind = 0;               // ikon OSD: 1 cerah 2 volume 3 maju 4 mundur 5 kunci 6 buka 7 kecepatan
static int      aviOsdX = 0;                  // posisi X OSD (di tengah atas)
static int      aviSeekDir = 1;               // arah loncatan terakhir (+1 / -1) utk ikon OSD
static bool     aviLocked = false;            // layar terkunci (semua gestur mati kecuali tahan utk buka)
static bool     aviReqLock = false;           // diset panel: kunci setelah panel ditutup
static int      aviSpd100 = 100;              // kecepatan putar x100 (hanya tanpa jam audio)
static int      aviSpdIdx = 2;
static const uint16_t aviSpdTab[6] = { 50, 75, 100, 125, 150, 200 };
static const char* const aviSpdLbl[6] = { "0.5x", "0.75x", "1x", "1.25x", "1.5x", "2x" };
// geometri panel tambahan
static int pnSH = 100, pnTopH = 44, pnBtnY = 22, pnCloseX = 0, pnHomeX = 0, pnZoomX = 0, pnLockX = 0, pnMoreX = 0;

// jam dinding dgn kecepatan: waktu video = (millis - T0 - jeda) * kecepatan / 100
static unsigned long aviWallT0For(uint32_t ms) {
  uint32_t sp = aviSpd100 > 0 ? (uint32_t)aviSpd100 : 100;
  return millis() - (unsigned long)(((uint64_t)ms * 100ULL) / sp);
}

"""
B_OSD = r"""// ---- warna ----
#define AVI_GRAY   0x8410
#define AVI_DARK   0x4208
#define AVI_TRACK  0x2104

static void aviBarWake();

// ---- primitif anti-alias utk SPRITE (VID_MEWAH_V1) ----
static inline void aviAaPx(lgfx::LGFXBase& g, int x, int y, uint16_t col, float a) {
  if (a <= 0.02f) return;
  if (x < 0 || y < 0 || x >= g.width() || y >= g.height()) return;
  if (a >= 0.98f) { g.drawPixel(x, y, col); return; }
  g.drawPixel(x, y, lerpColor565((uint16_t)g.readPixel(x, y), col, a));
}
// garis tebal berujung bulat
static void aviAaLine(lgfx::LGFXBase& g, float x0, float y0, float x1, float y1, float wd, uint16_t col) {
  float hw = wd * 0.5f;
  int ix0 = (int)floorf(fminf(x0, x1) - hw - 1.0f), ix1 = (int)ceilf(fmaxf(x0, x1) + hw + 1.0f);
  int iy0 = (int)floorf(fminf(y0, y1) - hw - 1.0f), iy1 = (int)ceilf(fmaxf(y0, y1) + hw + 1.0f);
  float dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy;
  for (int y = iy0; y <= iy1; y++) {
    for (int x = ix0; x <= ix1; x++) {
      float px = (float)x + 0.5f - x0, py = (float)y + 0.5f - y0;
      float t = l2 > 0.0f ? (px * dx + py * dy) / l2 : 0.0f;
      if (t < 0.0f) t = 0.0f; else if (t > 1.0f) t = 1.0f;
      float ex = px - t * dx, ey = py - t * dy;
      float a = hw + 0.5f - sqrtf(ex * ex + ey * ey);
      if (a > 1.0f) a = 1.0f;
      if (a > 0.0f) aviAaPx(g, x, y, col, a);
    }
  }
}
// segitiga terisi, supersampel 3x3
static void aviAaTri(lgfx::LGFXBase& g, float ax, float ay, float bx, float by, float cx, float cy, uint16_t col) {
  int x0 = (int)floorf(fminf(ax, fminf(bx, cx))), x1 = (int)ceilf(fmaxf(ax, fmaxf(bx, cx)));
  int y0 = (int)floorf(fminf(ay, fminf(by, cy))), y1 = (int)ceilf(fmaxf(ay, fmaxf(by, cy)));
  for (int y = y0; y <= y1; y++) {
    for (int x = x0; x <= x1; x++) {
      int hit = 0;
      for (int sy = 0; sy < 3; sy++) for (int sx = 0; sx < 3; sx++) {
        float px = (float)x + ((float)sx + 0.5f) / 3.0f, py = (float)y + ((float)sy + 0.5f) / 3.0f;
        float d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
        float d2 = (px - cx) * (by - cy) - (bx - cx) * (py - cy);
        float d3 = (px - ax) * (cy - ay) - (cx - ax) * (py - ay);
        bool neg = (d1 < 0) || (d2 < 0) || (d3 < 0), pos = (d1 > 0) || (d2 > 0) || (d3 > 0);
        if (!(neg && pos)) hit++;
      }
      if (hit) aviAaPx(g, x, y, col, (float)hit / 9.0f);
    }
  }
}
// teks di tengah (otomatis turun ke ukuran 1 kalau kelebihan lebar)
static void aviGText(LGFX_Sprite& g, const char* t, int cx, int y, int size, uint16_t col) {
  g.setTextSize(size);
  if (size > 1 && g.textWidth(t) > g.width() - 8) g.setTextSize(1);
  g.setTextColor(col);
  g.setCursor(cx - g.textWidth(t) / 2, y);
  g.print(t);
  g.setTextSize(1);
}

// ---- ikon (sprite) ----
static void aviIcSun(LGFX_Sprite& g, int cx, int cy, uint16_t col) {
  nyxAaCircle(g, cx, cy, 4, col);
  for (int k = 0; k < 8; k++) {
    float a = (float)k * 0.785398f, c = cosf(a), s = sinf(a);
    aviAaLine(g, (float)cx + c * 7.0f, (float)cy + s * 7.0f, (float)cx + c * 10.0f, (float)cy + s * 10.0f, 1.6f, col);
  }
}
static void aviIcSpk(LGFX_Sprite& g, int cx, int cy, bool muted, uint16_t col) {
  g.fillRect(cx - 9, cy - 3, 4, 7, col);
  aviAaTri(g, (float)(cx - 5), (float)cy - 3.5f, (float)(cx + 1), (float)cy - 8.0f, (float)(cx + 1), (float)cy + 8.0f, col);
  aviAaTri(g, (float)(cx - 5), (float)cy - 3.5f, (float)(cx + 1), (float)cy + 8.0f, (float)(cx - 5), (float)cy + 3.5f, col);
  if (muted) {
    aviAaLine(g, (float)(cx + 5), (float)(cy - 4), (float)(cx + 11), (float)(cy + 4), 1.8f, col);
    aviAaLine(g, (float)(cx + 11), (float)(cy - 4), (float)(cx + 5), (float)(cy + 4), 1.8f, col);
  } else {
    aviAaLine(g, (float)(cx + 4), (float)(cy - 3), (float)(cx + 6.5f), (float)cy, 1.6f, col);
    aviAaLine(g, (float)(cx + 6.5f), (float)cy, (float)(cx + 4), (float)(cy + 3), 1.6f, col);
    aviAaLine(g, (float)(cx + 7), (float)(cy - 6), (float)(cx + 10.5f), (float)cy, 1.6f, col);
    aviAaLine(g, (float)(cx + 10.5f), (float)cy, (float)(cx + 7), (float)(cy + 6), 1.6f, col);
  }
}
// dir +1 = '>' , -1 = '<'
static void aviIcChev(LGFX_Sprite& g, int cx, int cy, int dir, int sz, float wd, uint16_t col) {
  float h = (float)sz * 0.5f * (float)dir;
  aviAaLine(g, (float)cx - h, (float)(cy - sz), (float)cx + h, (float)cy, wd, col);
  aviAaLine(g, (float)cx + h, (float)cy, (float)cx - h, (float)(cy + sz), wd, col);
}
static void aviIcLock(LGFX_Sprite& g, int cx, int cy, bool locked, uint16_t col, uint16_t bg) {
  nyxAaRR(g, cx - 6, cy - 1, 12, 9, 2, col);
  g.fillRect(cx - 1, cy + 2, 2, 3, bg);
  aviAaLine(g, (float)(cx - 4), (float)(cy - 1), (float)(cx - 4), (float)(cy - 4), 1.6f, col);
  aviAaLine(g, (float)(cx - 4), (float)(cy - 4), (float)(cx - 2), (float)(cy - 7), 1.6f, col);
  aviAaLine(g, (float)(cx - 2), (float)(cy - 7), (float)(cx + 2), (float)(cy - 7), 1.6f, col);
  if (locked) {
    aviAaLine(g, (float)(cx + 2), (float)(cy - 7), (float)(cx + 4), (float)(cy - 4), 1.6f, col);
    aviAaLine(g, (float)(cx + 4), (float)(cy - 4), (float)(cx + 4), (float)(cy - 1), 1.6f, col);
  } else {
    aviAaLine(g, (float)(cx + 2), (float)(cy - 7), (float)(cx + 4), (float)(cy - 5), 1.6f, col);
  }
}
static void aviIcX(LGFX_Sprite& g, int cx, int cy, uint16_t col) {
  aviAaLine(g, (float)(cx - 5), (float)(cy - 5), (float)(cx + 5), (float)(cy + 5), 1.8f, col);
  aviAaLine(g, (float)(cx + 5), (float)(cy - 5), (float)(cx - 5), (float)(cy + 5), 1.8f, col);
}
static void aviIcHome(LGFX_Sprite& g, int cx, int cy, uint16_t col) {
  aviAaLine(g, (float)(cx - 8), (float)cy, (float)cx, (float)(cy - 7), 1.7f, col);
  aviAaLine(g, (float)cx, (float)(cy - 7), (float)(cx + 8), (float)cy, 1.7f, col);
  aviAaLine(g, (float)(cx - 5.5f), (float)(cy - 1), (float)(cx - 5.5f), (float)(cy + 7), 1.7f, col);
  aviAaLine(g, (float)(cx + 5.5f), (float)(cy - 1), (float)(cx + 5.5f), (float)(cy + 7), 1.7f, col);
  aviAaLine(g, (float)(cx - 5.5f), (float)(cy + 7), (float)(cx + 5.5f), (float)(cy + 7), 1.7f, col);
}

// ---- OSD berbentuk pil di tengah atas: ikon + teks + bar opsional ----
// Digambar ke sprite lalu di-push SEKALI per frame (0x0000 = transparan) -> tdk berkedip.
static void aviOsdRender(LGFX_Sprite& g) {
  const int W = AVI_OSD_W, H = AVI_OSD_H;
  g.fillSprite(0x0000);
  nyxAaRR(g, 0, 0, W, H, H / 2, AVI_PILL);
  nyxAaRRRing(g, 0, 0, W, H, H / 2, AVI_RING);
  nyxAaCircle(g, 22, H / 2, 15, AVI_GLASS_H);
  const int ic = 22, iy = H / 2;
  switch (aviOsdKind) {
    case 1: aviIcSun(g, ic, iy, AVI_ACC2); break;
    case 2: aviIcSpk(g, ic - 1, iy, aviOsdBar == 0, AVI_ACC2); break;
    case 4: aviIcChev(g, ic - 4, iy, -1, 5, 2.0f, AVI_ACC2); aviIcChev(g, ic + 3, iy, -1, 5, 2.0f, AVI_ACC2); break;
    case 5: aviIcLock(g, ic, iy + 1, true, AVI_ACC2, AVI_GLASS_H); break;
    case 6: aviIcLock(g, ic, iy + 1, false, AVI_ACC2, AVI_GLASS_H); break;
    default: aviIcChev(g, ic - 3, iy, 1, 5, 2.0f, AVI_ACC2); aviIcChev(g, ic + 4, iy, 1, 5, 2.0f, AVI_ACC2); break;
  }
  g.setTextColor(TFT_WHITE);
  g.setTextSize(2);
  g.setCursor(46, aviOsdBar >= 0 ? 7 : 13);
  g.print(aviOsdTxt);
  g.setTextSize(1);
  if (aviOsdBar >= 0) {
    const int bx = 46, bw = W - 62, by = 28;
    nyxAaRR(g, bx, by, bw, 5, 2, AVI_GLASS_H);
    int fw = aviOsdBar * bw / 100;
    if (fw >= 5) nyxAaRR(g, bx, by, fw, 5, 2, AVI_ACC);
    else if (fw > 0) g.fillRect(bx, by, fw, 5, AVI_ACC);
  }
}
static void aviOsdPush() {
  if (!aviOsdSprOk) return;                          // sprite gagal dibuat -> tanpa OSD (video tetap normal)
  if (aviOsdDirty) { aviOsdRender(aviOsdSpr); aviOsdDirty = false; }
  aviOsdSpr.pushSprite(aviOsdX, AVI_OSD_Y, (uint16_t)0x0000);
}
static void aviOsdSetTxt(const char* txt, int pct) {
  snprintf(aviOsdTxt, sizeof(aviOsdTxt), "%s", txt);
  aviOsdBar = pct > 100 ? 100 : pct;
  aviOsdOn = true;
  aviOsdDirty = true;
  aviBarWake();
  aviOsdUntil = millis() + 1200;
  aviOsdPush();
}
// loncat: teks = waktu tujuan, ikon = arah terakhir (aviSeekDir)
static void aviOsdSet(const char* prefix, uint32_t ms) {
  (void)prefix;
  uint32_t s = ms / 1000, dur = aviDurMs();
  char b[24];
  snprintf(b, sizeof(b), "%02u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
  aviOsdKind = aviSeekDir >= 0 ? 3 : 4;
  aviOsdSetTxt(b, dur ? (int)(((uint64_t)ms * 100ULL) / dur) : -1);
}
// garis progres tipis di tepi bawah. Video di-clip supaya tdk menimpanya, jadi
// cukup digambar saat berubah (bukan tiap frame) -> tdk berkedip.
static void aviDrawMiniBar(bool force) {
  uint32_t dur = aviDurMs();
  if (!dur) return;
  int W = display.width(), H = display.height();
  uint32_t cur = aviCurMs > dur ? dur : aviCurMs;
  int fw = (int)(((uint64_t)cur * (uint32_t)W) / dur);
  if (!force && !aviBarDirty && fw == aviBarFw) return;
  display.fillRect(fw, H - 3, W - fw, 3, AVI_TRACK);
  if (fw > 0) display.fillRect(0, H - 3, fw, 3, AVI_ACC);
  aviBarFw = fw; aviBarDirty = false;
}
static void aviBarWake() {            // munculkan garis progres, sembunyi lagi setelah AVI_BAR_HIDE_MS
  aviBarUntil = millis() + AVI_BAR_HIDE_MS;
  if (!aviBarShow) { aviBarShow = true; aviBarDirty = true; }
}
static void aviOsdTick() {           // dipanggil setelah tiap frame tampil
  if (aviBarShow && (long)(millis() - aviBarUntil) > 0) {
    aviBarShow = false;              // video tdk di-clip lagi -> frame berikut menimpa garisnya
    if (aviOffX > 0 || aviOffY > 0) display.fillRect(0, display.height() - 3, display.width(), 3, TFT_BLACK);
  }
  if (aviBarShow) aviDrawMiniBar(false);
  if (!aviOsdOn) return;
  if (millis() < aviOsdUntil) aviOsdPush();
  else {
    aviOsdOn = false;                // frame yg baru tampil sudah menimpa area OSD
    if (aviOffX > 0 || aviOffY > 0) display.fillRect(aviOsdX, AVI_OSD_Y, AVI_OSD_W, AVI_OSD_H, TFT_BLACK);   // video tdk full-layar: bersihkan manual
  }
}

"""
B_SPLASH = r"""// ---- layar pembuka ----
// AVI_LOADER_V1: loading app Video = cincin 3 komet (sama dgn loading boot, boot_loader_core.h) + ikon play di tengah.
// Digambar ke sprite 49x49 lalu di-push 1x per frame. Ikut berputar selama proses blocking lewat aviLoaderTick()
// (dipanggil dari loop pengisian antrean, pembuatan indeks, dan tunggu BT di musExtBegin lewat musExtWaitHook).
// VID_MEWAH_V1: loader duduk di dalam KARTU kaca (aviCardSpr) di atas frame video yg digelapkan;
// latar sprite loader = warna kartu (aviLdBg) supaya persegi sprite tak kelihatan.
static LGFX_Sprite EXT_RAM_BSS_ATTR aviLdSpr(&display);
static bool          aviLdOn = false, aviLdSprOk = false;
static int           aviLdCx = 0, aviLdCy = 0;
static unsigned long aviLdT0 = 0, aviLdLast = 0;
static uint16_t      aviLdBg = 0x0000;
static uint8_t       aviLdPlay[22 * 22] EXT_RAM_BSS_ATTR;   // cakupan AA segitiga play (0..255)

// kartu kaca (dipakai juga oleh dialog Lanjut)
static LGFX_Sprite EXT_RAM_BSS_ATTR aviCardSpr(&display);
static bool aviCardOk = false;
static int  aviCardX = 0, aviCardY = 0, aviCardW = 0, aviCardH = 0;
static bool aviSpHints = false;
static char aviSpInfo[48] EXT_RAM_BSS_ATTR;
static char aviSpStat[40] EXT_RAM_BSS_ATTR;

static void aviCardFree() {
  if (aviCardOk) { aviCardSpr.deleteSprite(); aviCardOk = false; }
}
static bool aviCardMake(int w, int h) {
  aviCardFree();
  aviCardSpr.setColorDepth(16);
  aviCardSpr.setPsram(true);
  aviCardOk = aviCardSpr.createSprite(w, h);
  if (!aviCardOk) { aviCardSpr.setPsram(false); aviCardOk = aviCardSpr.createSprite(w, h); }
  return aviCardOk;
}

static void aviLoaderRender(float fade) {
  if (!aviLdSprOk) return;
  const int E = BL_EXT;
  const float t = (float)(millis() - aviLdT0) / 1000.0f;
  BlParams p; blParams(t, p);
  const uint16_t c0 = bootRGB(250, 62, 4), c1 = bootRGB(255, 205, 185);
  aviLdSpr.fillSprite(aviLdBg);
  for (int y = -E; y <= E; y++) for (int x = -E; x <= E; x++) {
    float m; float a = blPixel((float)x, (float)y, p, &m) * fade;
    if (a <= 0.01f) continue;
    aviLdSpr.drawPixel(E + x, E + y, lerpColor565(aviLdBg, lerpColor565(c0, c1, m), a));
  }
  for (int y = 0; y < 22; y++) for (int x = 0; x < 22; x++) {
    uint8_t q = aviLdPlay[y * 22 + x];
    if (q) aviLdSpr.drawPixel(E - 11 + x, E - 11 + y, lerpColor565(aviLdBg, 0xFFFF, (float)q / 255.0f * fade * 0.9f));
  }
  aviLdSpr.pushSprite(aviLdCx - E, aviLdCy - E);
}
static void aviLoaderTick() {
  if (!aviLdOn) return;
  unsigned long now = millis();
  if (now - aviLdLast < 16) return;
  aviLdLast = now;
  float fade = (float)(now - aviLdT0) / 250.0f; if (fade > 1.0f) fade = 1.0f;
  aviLoaderRender(fade);
}
static void aviLoaderEnd(bool fade) {
  if (!aviLdOn) { aviCardFree(); return; }
  if (fade) {
    unsigned long f0 = millis();
    for (;;) { float k = 1.0f - (float)(millis() - f0) / 180.0f; if (k <= 0.0f) break; aviLoaderRender(k); delay(1); }
  }
  aviLdOn = false;
  musExtWaitHook = nullptr;
  if (aviLdSprOk) { aviLdSpr.deleteSprite(); aviLdSprOk = false; }
  aviCardFree();
}
static void aviLoaderBegin(int cx, int cy) {
  if (aviLdOn) aviLoaderEnd(false);
  const int S = 2 * BL_EXT + 1;
  aviLdSpr.setColorDepth(16); aviLdSpr.setPsram(false);
  aviLdSprOk = aviLdSpr.createSprite(S, S);
  if (!aviLdSprOk) { aviLdSpr.setPsram(true); aviLdSprOk = aviLdSpr.createSprite(S, S); }
  if (!aviLdSprOk) return;
  // segitiga play (sedikit digeser ke kanan supaya pusat visualnya di tengah cincin), 4x4 supersampel
  const float ax = -3.5f, ay = -6.0f, bx = -3.5f, by = 6.0f, qx = 6.5f, qy = 0.0f;
  for (int y = 0; y < 22; y++) for (int x = 0; x < 22; x++) {
    int hit = 0;
    for (int sy = 0; sy < 4; sy++) for (int sx = 0; sx < 4; sx++) {
      float px = (float)(x - 11) + ((float)sx + 0.5f) / 4.0f, py = (float)(y - 11) + ((float)sy + 0.5f) / 4.0f;
      float d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
      float d2 = (px - qx) * (by - qy) - (bx - qx) * (py - qy);
      float d3 = (px - ax) * (qy - ay) - (qx - ax) * (py - ay);
      bool neg = (d1 < 0) || (d2 < 0) || (d3 < 0), pos = (d1 > 0) || (d2 > 0) || (d3 > 0);
      if (!(neg && pos)) hit++;
    }
    aviLdPlay[y * 22 + x] = (uint8_t)(hit * 255 / 16);
  }
  aviLdCx = cx; aviLdCy = cy; aviLdT0 = millis(); aviLdLast = 0; aviLdOn = true;
  musExtWaitHook = aviLoaderTick;
  aviLoaderTick();
}

// gambar isi kartu ke sprite lalu push 1x (cincin loader digambar terpisah di atasnya)
static void aviCardRender() {
  if (!aviCardOk) return;
  LGFX_Sprite& g = aviCardSpr;
  g.fillSprite(0x0000);
  nyxAaRR(g, 0, 0, aviCardW, aviCardH, 18, AVI_CARD_COL);
  nyxAaRRRing(g, 0, 0, aviCardW, aviCardH, 18, AVI_RING);
  g.drawFastHLine(26, 1, aviCardW - 52, AVI_RGB(44, 44, 54));          // kilau tipis di tepi atas
  const int cx = aviCardW / 2;
  aviGText(g, aviTitle, cx, 73, 2, TFT_WHITE);
  aviGText(g, aviSpInfo, cx, 95, 1, AVI_TXT2);
  aviGText(g, aviSpStat, cx, 109, 1, AVI_ACC);
  if (aviSpHints) {
    g.drawFastHLine(30, 126, aviCardW - 60, AVI_RING);
    aviGText(g, RPTR("Ketuk 2x tepi: -/+10 dtk"), cx, 136, 1, AVI_TXT2);
    aviGText(g, RPTR("Usap atas/bawah: cerah|volume"), cx, 148, 1, AVI_TXT2);
    aviGText(g, RPTR("Ketuk: panel | Tahan: stop"), cx, 160, 1, AVI_TXT2);
  }
  g.pushSprite(aviCardX, aviCardY, (uint16_t)0x0000);
}
static void aviSplashStatus(const char* msg) {
  snprintf(aviSpStat, sizeof(aviSpStat), "%s", msg);
  if (aviCardOk) { aviCardRender(); return; }
  int W = display.width();
  display.fillRect(0, aviSplashY - 2, W, 14, TFT_BLACK);
  aviTextC(msg, W / 2, aviSplashY, 1, AVI_GRAY);
}
static void aviSplash(const char* status, bool hints) {
  int W = display.width(), H = display.height();
  if (aviLdOn) aviLoaderEnd(false);                      // loader + kartu lama dibuang dulu (aviLoaderEnd ikut membebaskan kartu)
  aviCardFree();
  if (!aviDimOn) display.fillScreen(TFT_BLACK);          // ada latar frame video -> biarkan
  aviSpHints = hints;
  aviCardW = (W - 32 > 260) ? 260 : W - 32;
  aviCardH = hints ? 172 : 132;
  aviCardX = (W - aviCardW) / 2;
  aviCardY = (H - aviCardH) / 2 - 6;
  if (aviCardY < 4) aviCardY = 4;
  {
    char dt[12];
    uint32_t dms = (uint32_t)(((uint64_t)aviTotalFrames * aviUsPerFrame) / 1000ULL);
    aviFmtTime(dt, sizeof(dt), dms);
    uint32_t fps10 = aviUsPerFrame ? (uint32_t)(10000000ULL / aviUsPerFrame) : 0;
    snprintf(aviSpInfo, sizeof(aviSpInfo), "%ux%u | %u.%u fps | %s", (unsigned)aviW, (unsigned)aviH,
             (unsigned)(fps10 / 10), (unsigned)(fps10 % 10), dt);
  }
  snprintf(aviSpStat, sizeof(aviSpStat), "%s", status);
  aviCardMake(aviCardW, aviCardH);
  aviLdBg = aviCardOk ? AVI_CARD_COL : (uint16_t)0x0000;
  int cx = aviCardOk ? aviCardX + aviCardW / 2 : W / 2;
  int cy = aviCardOk ? aviCardY + 38 : H / 2 - 40;
  aviCardRender();
  aviLoaderBegin(cx, cy);                         // AVI_LOADER_V1; gagal alokasi sprite -> ikon lama di bawah
  if (aviCardOk) return;
  // cadangan tanpa sprite kartu: tampilan polos seperti dulu
  if (!aviLdOn) {
    display.drawCircle(cx, cy, 28, TFT_WHITE);
    display.drawCircle(cx, cy, 27, TFT_WHITE);
    display.fillTriangle(cx - 8, cy - 13, cx - 8, cy + 13, cx + 15, cy, TFT_WHITE);
  }
  aviTextC(aviTitle, cx, cy + 42, 2, TFT_WHITE);
  aviTextC(aviSpInfo, cx, cy + 62, 1, AVI_GRAY);
  aviSplashY = cy + 78;
  aviSplashStatus(status);
}

"""
B_PANEL = r"""// =====================================================================
//  PANEL KONTROL (muncul saat ketuk = pause)  -- VID_MEWAH_V1
//   atas   : pil judul (nama + resolusi/fps) | tombol bulat Zoom, Home, Tutup
//   kiri   : slider cerah | kanan: slider volume (kapsul kaca, isi ember)
//   bawah  : lembar gelap: bar progres (geser), waktu, deret tombol
//            [kunci] [-10] [PLAY] [+10] [kecepatan]
//  Semua digambar ke sprite (anti-alias) lalu di-push; sprite dibuat saat panel
//  dibuka & dibebaskan saat ditutup. Piksel 0x0000 = transparan -> video tetap tampak.
// =====================================================================
static LGFX_Sprite EXT_RAM_BSS_ATTR aviPnTop(&display);    // pw x pnTopH
static LGFX_Sprite EXT_RAM_BSS_ATTR aviPnBar(&display);    // pw x 52  (tepi lembar + waktu + bar progres)
static LGFX_Sprite EXT_RAM_BSS_ATTR aviPnTr(&display);     // pw x (pnSH-52)  (deret tombol)
static LGFX_Sprite EXT_RAM_BSS_ATTR aviPnSl(&display);     // 30 x pnSlH  (dipakai bergantian utk 2 slider)

static void aviPanelLayout() {
  pnW = display.width(); pnH = display.height();
  pnTopH = 44; pnBtnY = 22;
  pnSH   = (pnH >= 300) ? 120 : 100;
  pnBy0  = pnH - pnSH;
  pnBarX = 16;
  pnBarW = pnW - 32;
  pnBarY = pnBy0 + 38;                           // pusat lintasan progres
  pnCy   = pnBy0 + 52 + (pnSH - 52) / 2;         // pusat deret tombol
  int sp = (pnW >= 300) ? 58 : 46;
  pnPlayX = pnW / 2;
  pnBackX = pnPlayX - sp;  pnFwdX = pnPlayX + sp;
  pnLockX = pnPlayX - 2 * sp;  pnMoreX = pnPlayX + 2 * sp;
  pnCloseX = pnW - 22;  pnHomeX = pnW - 56;  pnZoomX = pnW - 90;
  pnSlY  = pnTopH + 6;
  pnSlH  = pnBy0 - 8 - pnSlY;
  if (pnSlH < 50) pnSlH = 50;
  pnSlBX = 8;
  pnSlVX = pnW - 38;
}
static bool aviNear(int x, int y, int cx, int cy, int r) {
  int dx = x - cx, dy = y - cy;
  return dx * dx + dy * dy <= r * r;
}
static int aviBriPct() { return brightness * 100 / 255; }
static int aviVolPct() { return aviVolCur * 100 / 127; }

static void aviPnFree() {
  aviPnTop.deleteSprite(); aviPnBar.deleteSprite(); aviPnTr.deleteSprite(); aviPnSl.deleteSprite();
}
static bool aviPnMake(LGFX_Sprite& s, int w, int h) {
  s.setColorDepth(16);
  s.setPsram(true);
  if (s.createSprite(w, h)) return true;
  s.setPsram(false);
  return s.createSprite(w, h);
}
static bool aviPnAlloc() {
  bool ok = aviPnMake(aviPnTop, pnW, pnTopH) && aviPnMake(aviPnBar, pnW, 52) &&
            aviPnMake(aviPnTr, pnW, pnSH - 52) && aviPnMake(aviPnSl, 30, pnSlH);
  if (!ok) aviPnFree();
  return ok;
}

// rentang vertikal lintasan slider (koordinat sprite slider)
static void aviSlSpan(int* t0, int* t1) {
  bool shortSl = pnSlH < 110;
  *t0 = shortSl ? 30 : 34;
  *t1 = shortSl ? pnSlH - 10 : pnSlH - 26;
}
static void aviPnDrawSl(int which, int pct) {            // which 0 = cerah, 1 = volume
  LGFX_Sprite& g = aviPnSl;
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  const int h = pnSlH;
  g.fillSprite(0x0000);
  nyxAaRR(g, 0, 0, 30, h, 15, AVI_PILL);
  nyxAaRRRing(g, 0, 0, 30, h, 15, AVI_RING);
  if (which) aviIcSpk(g, 14, 16, pct == 0, TFT_WHITE);
  else       aviIcSun(g, 15, 16, TFT_WHITE);
  int t0, t1;
  aviSlSpan(&t0, &t1);
  int th = t1 - t0;
  nyxAaRR(g, 11, t0, 8, th, 4, AVI_GLASS_H);
  int fh = th * pct / 100;
  if (fh > 0) {
    int fh2 = fh < 8 ? 8 : fh;
    nyxAaRR(g, 11, t1 - fh2, 8, fh2, 4, AVI_ACC);
  }
  nyxAaCircle(g, 15, t1 - fh, 8, lerpColor565(AVI_PILL, AVI_ACC, 0.28f));      // kilau
  nyxAaCircle(g, 15, t1 - fh, 5, TFT_WHITE);
  if (h >= 110) {
    char b[8];
    snprintf(b, sizeof(b), "%d", pct);
    aviGText(g, b, 15, h - 17, 1, AVI_TXT2);
  }
}
static int aviSliderPct(int y) {                          // posisi sentuh -> persen
  int t0, t1;
  aviSlSpan(&t0, &t1);
  int p = (pnSlY + t1 - y) * 100 / (t1 - t0);
  return p < 0 ? 0 : (p > 100 ? 100 : p);
}

static void aviPnDrawTop() {
  LGFX_Sprite& g = aviPnTop;
  g.fillSprite(0x0000);
  int leftBtn = (aviZoomCan ? pnZoomX : pnHomeX) - 17;
  int tw = leftBtn - 16;
  if (tw > 60) {
    nyxAaRR(g, 8, 6, tw, 32, 16, AVI_PILL);
    nyxAaRRRing(g, 8, 6, tw, 32, 16, AVI_RING);
    nyxAaCircle(g, 22, 22, 3, AVI_ACC);
    int maxc = (tw - 38) / 6;
    if (maxc < 4) maxc = 4;
    char tt[40];
    snprintf(tt, sizeof(tt), "%.*s", maxc > 39 ? 39 : maxc, aviTitle);
    g.setTextSize(1);
    g.setTextColor(TFT_WHITE);
    g.setCursor(32, 12);
    g.print(tt);
    uint32_t fps10 = aviUsPerFrame ? (uint32_t)(10000000ULL / aviUsPerFrame) : 0;
    char st[48];
    snprintf(st, sizeof(st), "%ux%u | %u.%u fps", (unsigned)aviW, (unsigned)aviH, (unsigned)(fps10 / 10), (unsigned)(fps10 % 10));
    char s2[40];
    snprintf(s2, sizeof(s2), "%.*s", maxc > 39 ? 39 : maxc, st);
    g.setTextColor(AVI_TXT2);
    g.setCursor(32, 23);
    g.print(s2);
  }
  nyxAaCircle(g, pnCloseX, pnBtnY, 15, AVI_PILL);
  nyxAaCircleRing(g, pnCloseX, pnBtnY, 15, AVI_RING);
  aviIcX(g, pnCloseX, pnBtnY, TFT_WHITE);
  nyxAaCircle(g, pnHomeX, pnBtnY, 15, AVI_PILL);
  nyxAaCircleRing(g, pnHomeX, pnBtnY, 15, AVI_RING);
  aviIcHome(g, pnHomeX, pnBtnY, TFT_WHITE);
  if (aviZoomCan) {
    bool on = aviZoomActive;
    nyxAaCircle(g, pnZoomX, pnBtnY, 15, on ? AVI_ACC : AVI_PILL);
    if (!on) nyxAaCircleRing(g, pnZoomX, pnBtnY, 15, AVI_RING);
    g.setTextSize(1);
    g.setTextColor(on ? (uint16_t)TFT_BLACK : (uint16_t)TFT_WHITE);
    g.setCursor(pnZoomX - 2, pnBtnY - 3);
    g.print("Z");
  }
}

static void aviPnDrawBar(uint32_t ms) {                   // tepi lembar + waktu + bar progres
  LGFX_Sprite& g = aviPnBar;
  uint32_t dur = aviDurMs();
  char a[12], b[12];
  aviFmtTime(a, sizeof(a), ms);
  aviFmtTime(b, sizeof(b), dur);
  g.fillSprite(0x0000);
  nyxAaRR(g, 0, 0, pnW, 80, 22, AVI_SHEET);                // lebih tinggi dari sprite -> sudut bawah terpotong
  nyxAaRR(g, pnW / 2 - 14, 7, 28, 4, 2, AVI_RING);         // pegangan
  g.setTextSize(1);
  g.setTextColor(TFT_WHITE);
  g.setCursor(pnBarX, 17);
  g.print(a);
  g.setTextColor(AVI_TXT2);
  g.setCursor(pnBarX + pnBarW - g.textWidth(b), 17);
  g.print(b);
  const int ty = 38;                                       // pusat lintasan (koordinat sprite)
  nyxAaRR(g, pnBarX, ty - 3, pnBarW, 6, 3, AVI_GLASS_H);
  int fw = dur ? (int)(((uint64_t)(ms > dur ? dur : ms) * (uint32_t)pnBarW) / dur) : 0;
  if (fw >= 6) {
    nyxAaRR(g, pnBarX, ty - 3, fw, 6, 3, AVI_ACC);
    if (fw > 10) g.drawFastHLine(pnBarX + 4, ty - 2, fw - 8, AVI_ACC2);   // kilau tipis
  } else if (fw > 0) {
    g.fillRect(pnBarX, ty - 3, fw, 6, AVI_ACC);
  }
  nyxAaCircle(g, pnBarX + fw, ty, 11, lerpColor565(AVI_SHEET, AVI_ACC, 0.22f));
  nyxAaCircle(g, pnBarX + fw, ty, 7, TFT_WHITE);
}

static void aviPnDrawTr() {                               // deret tombol
  LGFX_Sprite& g = aviPnTr;
  const int h = pnSH - 52, cy = h / 2;
  g.fillSprite(AVI_SHEET);
  // kunci layar
  nyxAaCircle(g, pnLockX, cy, 16, AVI_GLASS);
  nyxAaCircleRing(g, pnLockX, cy, 16, AVI_RING);
  aviIcLock(g, pnLockX, cy + 1, false, TFT_WHITE, AVI_GLASS);
  // -10 / +10
  bool sk = aviCkN > 0;
  uint16_t fc = sk ? (uint16_t)TFT_WHITE : (uint16_t)AVI_DARK;
  g.setTextSize(1);
  nyxAaCircle(g, pnBackX, cy, 17, AVI_GLASS);
  nyxAaCircleRing(g, pnBackX, cy, 17, AVI_RING);
  aviIcChev(g, pnBackX - 8, cy, -1, 4, 1.7f, fc);
  g.setTextColor(fc);
  g.setCursor(pnBackX - 2, cy - 3);
  g.print("10");
  nyxAaCircle(g, pnFwdX, cy, 17, AVI_GLASS);
  nyxAaCircleRing(g, pnFwdX, cy, 17, AVI_RING);
  aviIcChev(g, pnFwdX + 8, cy, 1, 4, 1.7f, fc);
  g.setTextColor(fc);
  g.setCursor(pnFwdX - 10, cy - 3);
  g.print("10");
  // PLAY (tombol utama, aksen ember + kilau lembut)
  nyxAaCircle(g, pnPlayX, cy, 24, lerpColor565(AVI_SHEET, AVI_ACC, 0.20f));
  nyxAaCircle(g, pnPlayX, cy, 20, AVI_ACC);
  nyxAaCircleRing(g, pnPlayX, cy, 20, lerpColor565(AVI_ACC, AVI_ACC2, 0.6f));
  aviAaTri(g, (float)(pnPlayX - 6), (float)(cy - 9), (float)(pnPlayX - 6), (float)(cy + 9), (float)(pnPlayX + 10), (float)cy, AVI_PILL);
  // kecepatan (aktif hanya utk video tanpa jam audio)
  bool dis = aviAudioClk;
  nyxAaRR(g, pnMoreX - 22, cy - 13, 44, 26, 13, dis ? (uint16_t)AVI_SHEET : (uint16_t)AVI_GLASS);
  nyxAaRRRing(g, pnMoreX - 22, cy - 13, 44, 26, 13, AVI_RING);
  const char* lb = aviSpdLbl[aviSpdIdx];
  g.setTextColor(dis ? (uint16_t)AVI_DARK : (aviSpdIdx != 2 ? (uint16_t)AVI_ACC : (uint16_t)TFT_WHITE));
  g.setCursor(pnMoreX - g.textWidth(lb) / 2, cy - 3);
  g.print(lb);
}

static void aviPnPushSl(int which) {
  aviPnDrawSl(which, which ? aviVolPct() : aviBriPct());
  aviPnSl.pushSprite(which ? pnSlVX : pnSlBX, pnSlY, (uint16_t)0x0000);
}
static void aviPnPushBar(uint32_t ms) {
  aviPnDrawBar(ms);
  aviPnBar.pushSprite(0, pnBy0, (uint16_t)0x0000);
}
static void aviPnPushTr() {
  aviPnDrawTr();
  aviPnTr.pushSprite(0, pnBy0 + 52);
}
static void aviPnFull(uint32_t ms) {
  aviPnDrawTop();
  aviPnTop.pushSprite(0, 0, (uint16_t)0x0000);
  aviPnPushBar(ms);
  aviPnPushTr();
  aviPnPushSl(0);
  aviPnPushSl(1);
}

static void aviDoSeek(uint32_t ms, bool osd);
static void aviResumeStore(uint32_t ms);

// loncat saat panel terbuka: tetap PAUSE di frame tujuan
static uint32_t aviPanelSeek(uint32_t ms, unsigned long* pauseStart) {
  uint32_t dur = aviDurMs();
  if (dur > 2000 && ms > dur - 2000) ms = dur - 2000;
  aviDoSeek(ms, false);
  if (aviVqCount >= 1) {
    int sl = aviVqHead;
    if (aviVqSize[sl] > 0) aviShowFrame(aviVq + (size_t)sl * aviSlotSize, aviVqSize[sl]);
  }
  if (aviAudioClk) musExtPause(true);
  *pauseStart = millis();
  return ms;
}

// sesi pause: kembali kalau lanjut main atau aviReqStop (Tutup / Home) diset; aviReqLock = kunci layar setelah lanjut
static void aviRunPanel(uint32_t vt) {
  aviPanelLayout();
  if (!aviPnAlloc()) { showToast(RPTR("RAM kurang utk panel")); return; }
  unsigned long pauseStart = millis();
  if (aviAudioClk) musExtPause(true);
  aviReqStop = false; aviReqHome = false; aviReqLock = false;
  uint32_t shown = vt;
  aviPnFull(shown);
  aviResumeStore(vt);                              // simpan posisi saat pause

  lgfx::touch_point_t tp;
  while (getInputPoint(tp)) delay(10);             // tunggu jari ketukan pertama lepas
  bool resume = false;
  while (!resume && !aviReqStop) {
    if (getInputPoint(tp)) {
      int x = (int)tp.x, y = (int)tp.y;
      if (aviNear(x, y, pnCloseX, pnBtnY, 20))        { aviReqStop = true; }
      else if (aviNear(x, y, pnHomeX, pnBtnY, 20))    { aviReqStop = true; aviReqHome = true; }
      else if (aviZoomCan && aviNear(x, y, pnZoomX, pnBtnY, 20)) {
        aviZoomPref = !aviZoomPref;                // zoom nyala/mati; frame tampil ulang sesuai mode baru
        aviZoomPrefSave();
        aviZoomSetup();
        aviScaleReady = false;
        display.fillScreen(TFT_BLACK);
        if (aviVqCount >= 1 && aviVqSize[aviVqHead] > 0) aviShowFrame(aviVq + (size_t)aviVqHead * aviSlotSize, aviVqSize[aviVqHead]);
        aviPnFull(shown);
      }
      else if (aviNear(x, y, pnPlayX, pnCy, 30))      { resume = true; }
      else if (aviNear(x, y, pnLockX, pnCy, 24))      { aviReqLock = true; resume = true; }
      else if (aviCkN > 0 && aviNear(x, y, pnBackX, pnCy, 25)) {
        shown = aviPanelSeek(shown > AVI_SEEK_STEP_MS ? shown - AVI_SEEK_STEP_MS : 0, &pauseStart);
        aviPnFull(shown);
      }
      else if (aviCkN > 0 && aviNear(x, y, pnFwdX, pnCy, 25)) {
        shown = aviPanelSeek(shown + AVI_SEEK_STEP_MS, &pauseStart);
        aviPnFull(shown);
      }
      else if (x >= pnMoreX - 26 && x <= pnMoreX + 26 && y >= pnCy - 20 && y <= pnCy + 20) {
        if (aviAudioClk) {
          showToast(RPTR("Kecepatan hanya utk video tanpa suara"));
        } else {
          aviSpdIdx = (aviSpdIdx + 1) % 6;
          aviSpd100 = aviSpdTab[aviSpdIdx];
          aviPausedAccum = 0;                        // rebase jam dinding: waktu video tetap 'shown' saat lanjut
          aviT0 = pauseStart - (unsigned long)(((uint64_t)shown * 100ULL) / (uint64_t)aviSpd100);
          aviPnPushTr();
        }
      }
      else if (aviCkN > 0 && y >= pnBarY - 16 && y <= pnBarY + 16 && x >= pnBarX - 12 && x <= pnBarX + pnBarW + 12) {
        // geser bar progres, lepas jari = loncat (tetap pause)
        uint32_t dur = aviDurMs(), sel = shown;
        int lastPx = -1;
        while (getInputPoint(tp)) {
          int px = (int)tp.x - pnBarX;
          if (px < 0) px = 0;
          if (px > pnBarW) px = pnBarW;
          if (px != lastPx) {
            lastPx = px;
            sel = (uint32_t)(((uint64_t)dur * (uint32_t)px) / (uint32_t)pnBarW);
            aviPnPushBar(sel);
          }
          delay(8);
        }
        shown = aviPanelSeek(sel, &pauseStart);
        aviPnFull(shown);
      }
      else if (y >= pnSlY && y <= pnSlY + pnSlH && x >= pnSlBX - 4 && x <= pnSlBX + 34) {
        while (getInputPoint(tp)) {                 // slider kecerahan
          int p = aviSliderPct((int)tp.y);
          aviSetBri(p * 255 / 100);
          aviPnPushSl(0);
          delay(8);
        }
      }
      else if (y >= pnSlY && y <= pnSlY + pnSlH && x >= pnSlVX - 4 && x <= pnSlVX + 34) {
        while (getInputPoint(tp)) {                 // slider volume
          int p = aviSliderPct((int)tp.y);
          aviVolApply(p * 127 / 100, false);
          aviPnPushSl(1);
          delay(8);
        }
        aviVolFlush();
      }
      else if (y < pnBy0 && y > pnTopH) { resume = true; }       // ketuk area video = lanjut
      else { while (getInputPoint(tp)) delay(10); }              // sentuh area kosong lembar bawah
      if (!resume) while (getInputPoint(tp)) delay(10);
    }
    if (wifiConnected && webServerRunning) webServer.handleClient();
    delay(5);
  }
  while (getInputPoint(tp)) delay(10);
  aviPnFree();
  if (!aviReqStop) {
    if (aviAudioClk) musExtPause(false);
    if (aviOffX > 0 || aviOffY > 0) display.fillScreen(TFT_BLACK);   // video full-layar: frame berikut menimpa panel, tanpa kedip hitam
    aviBarShow = true; aviBarDirty = true; aviBarUntil = millis() + AVI_BAR_HIDE_MS;
    aviPausedAccum += millis() - pauseStart;
  }
}

"""
B_ASK = r"""// VID_MEWAH_V1: dialog Lanjut = kartu kaca di atas frame video (titik lanjut) yg digelapkan.
// pressed: 0 normal | 1 "Dari awal" ditekan | 2 "Lanjutkan" ditekan
static void aviAskRender(int cw, int ch, uint32_t ms, uint32_t dur, int pressed) {
  LGFX_Sprite& g = aviCardSpr;
  g.fillSprite(0x0000);
  nyxAaRR(g, 0, 0, cw, ch, 20, AVI_CARD_COL);
  nyxAaRRRing(g, 0, 0, cw, ch, 20, AVI_RING);
  g.drawFastHLine(30, 1, cw - 60, AVI_RGB(44, 44, 54));
  const int cx = cw / 2;
  aviGText(g, RPTR("LANJUT MENONTON"), cx, 16, 1, AVI_ACC);
  aviGText(g, aviTitle, cx, 32, 2, TFT_WHITE);
  char a[12], b[12], bb[16];
  aviFmtTime(a, sizeof(a), ms);
  aviFmtTime(b, sizeof(b), dur);
  snprintf(bb, sizeof(bb), " / %s", b);
  g.setTextSize(2);
  int w1 = g.textWidth(a), w2 = g.textWidth(bb);
  int sx = cx - (w1 + w2) / 2;
  g.setTextColor(TFT_WHITE); g.setCursor(sx, 62); g.print(a);
  g.setTextColor(AVI_TXT2);  g.setCursor(sx + w1, 62); g.print(bb);
  g.setTextSize(1);
  // progres
  const int bx = 22, bw = cw - 44, by = 92;
  nyxAaRR(g, bx, by, bw, 5, 2, AVI_GLASS_H);
  int fw = dur ? (int)(((uint64_t)ms * (uint32_t)bw) / dur) : 0;
  if (fw >= 5) nyxAaRR(g, bx, by, fw, 5, 2, AVI_ACC);
  else if (fw > 0) g.fillRect(bx, by, fw, 5, AVI_ACC);
  nyxAaCircle(g, bx + fw, by + 2, 9, lerpColor565(AVI_CARD_COL, AVI_ACC, 0.25f));
  nyxAaCircle(g, bx + fw, by + 2, 5, TFT_WHITE);
  // tombol
  const int bh = 44, byb = 114, gap = 10, bw2 = (cw - 44 - gap) / 2;
  const int ts = (bw2 >= 112) ? 2 : 1;
  const int ty = byb + (bh - 8 * ts) / 2;
  nyxAaRR(g, 22, byb, bw2, bh, 22, pressed == 1 ? (uint16_t)AVI_GLASS_H : (uint16_t)AVI_GLASS);
  nyxAaRRRing(g, 22, byb, bw2, bh, 22, AVI_RING);
  aviGText(g, RPTR("Dari awal"), 22 + bw2 / 2, ty, ts, TFT_WHITE);
  nyxAaRR(g, 22 + bw2 + gap, byb, bw2, bh, 22, pressed == 2 ? (uint16_t)AVI_ACC2 : (uint16_t)AVI_ACC);
  aviGText(g, RPTR("Lanjutkan"), 22 + bw2 + gap + bw2 / 2, ty, ts, AVI_PILL);
}

static bool aviAskResume(uint32_t ms) {
  aviLoaderEnd(false);   // AVI_LOADER_V1: dialog ini menggambar layar sendiri
  int W = display.width(), H = display.height();
  uint32_t dur = aviDurMs();
  const int cw = (W - 28 > 280) ? 280 : W - 28, ch = 176;
  const int cx0 = (W - cw) / 2, cy0 = (H - ch) / 2;
  const int byb = 114, bh = 44;
  lgfx::touch_point_t tp;
  while (getInputPoint(tp)) delay(10);              // tunggu jari dari menu terangkat

  if (aviCardMake(cw, ch)) {
    if (!aviDimOn) display.fillScreen(TFT_BLACK);
    aviAskRender(cw, ch, ms, dur, 0);
    aviCardSpr.pushSprite(cx0, cy0, (uint16_t)0x0000);
    while (true) {
      if (getInputPoint(tp)) {
        int x = (int)tp.x - cx0, y = (int)tp.y - cy0;
        if (y >= byb - 10 && y <= byb + bh + 10) {
          bool lanjut = (x >= cw / 2);
          aviAskRender(cw, ch, ms, dur, lanjut ? 2 : 1);          // umpan balik tekan
          aviCardSpr.pushSprite(cx0, cy0, (uint16_t)0x0000);
          while (getInputPoint(tp)) delay(10);
          delay(70);
          aviCardFree();
          return lanjut;
        }
      }
      if (wifiConnected && webServerRunning) webServer.handleClient();
      delay(10);
    }
  }

  // cadangan tanpa sprite: dialog polos
  char a[12], b[12], tt[28];
  aviFmtTime(a, sizeof(a), ms);
  aviFmtTime(b, sizeof(b), dur);
  snprintf(tt, sizeof(tt), "%s / %s", a, b);
  display.fillScreen(TFT_BLACK);
  aviTextC(RPTR("Lanjutkan menonton?"), W / 2, H / 2 - 70, 2, TFT_WHITE);
  aviTextC(tt, W / 2, H / 2 - 44, 2, AVI_GRAY);
  int bw = (W - 50) / 2, by = H / 2 + 6;
  display.drawRoundRect(20, by, bw, 50, 12, TFT_WHITE);
  display.fillRoundRect(30 + bw, by, bw, 50, 12, TFT_WHITE);
  aviTextC(RPTR("Dari awal"), 20 + bw / 2, by + 18, 2, TFT_WHITE);
  aviTextC(RPTR("Lanjutkan"), 30 + bw + bw / 2, by + 18, 2, TFT_BLACK);
  while (true) {
    if (getInputPoint(tp)) {
      int x = (int)tp.x, y = (int)tp.y;
      if (y >= by - 8 && y <= by + 58) {
        bool lanjut = (x >= 25 + bw);
        while (getInputPoint(tp)) delay(10);
        return lanjut;
      }
    }
    if (wifiConnected && webServerRunning) webServer.handleClient();
    delay(10);
  }
}

"""
B_LIST = r"""// VID_MEWAH_V1: daftar video kartu kaca: judul besar + jumlah, thumbnail sudut membulat, lencana format
// (AVI / MP4 / MJPEG), bar "Lanjut" di thumbnail + kapsul progres, tombol play aksen.
// Hitbox (Scan, kartu, Prev/Next) TIDAK berubah -> mjpegTouch() dipakai apa adanya.
static void mjRoundThumbMask(LGFX_Sprite& s, int x, int y, int w, int h, int r, const uint16_t bgc[4][64]){
  if(r > 8) r = 8;
  for(int j=0;j<r;j++) for(int i=0;i<r;i++){
    float u = i + 0.5f, v = j + 0.5f;
    float dx = r - u, dy = r - v;
    float cov = r + 0.5f - sqrtf(dx*dx + dy*dy);
    if(cov >= 1.0f) continue;
    if(cov < 0.0f) cov = 0.0f;
    int px[4] = { x+i, x+w-1-i, x+i,       x+w-1-i };
    int py[4] = { y+j, y+j,     y+h-1-j,   y+h-1-j };
    for(int k=0;k<4;k++){
      uint16_t cur = (uint16_t)s.readPixel(px[k], py[k]);
      s.drawPixel(px[k], py[k], lerpColor565(bgc[k][j*r+i], cur, cov));
    }
  }
}

void drawMjpegPlayer(LGFX_Sprite& s){
  iosBackdrop(s); drawStatusBar(s);

  // judul besar + jumlah video / halaman
  s.setTextSize(2); s.setTextColor(0xFBE0);
  s.setCursor(10,24); s.print("Video");
  s.setTextSize(1);
  int itemsPerPage = mjpegItemsPerPage();
  if(sdReady && mjpegFileCount > 0){
    char cn[32];
    int pages = (mjpegFileCount + itemsPerPage - 1) / itemsPerPage;
    if(pages > 1) snprintf(cn,sizeof(cn),"%d video  |  %d/%d", mjpegFileCount, mjpegScrollPage+1, pages);
    else          snprintf(cn,sizeof(cn),"%d video", mjpegFileCount);
    s.setTextColor(T().subtext); s.setCursor(78,28); s.print(cn);
  }

  // tombol Scan (pil, hitbox sama seperti sebelumnya)
  nyxAaRR(s,SCR_W-70,24,64,18,9,T().surface2);
  nyxAaRRRing(s,SCR_W-70,24,64,18,9,blend565(T().surface2,0xFFFF,40));
  s.setTextColor(T().accent); s.setCursor(SCR_W-70+32-(int)(strlen(RPTR("Scan"))*3),29); s.print(RPTR("Scan"));

  int listY = 44;
  int startIdx = mjpegScrollPage * itemsPerPage;

  if(!sdReady){
    nyxAaCircle(s, SCR_W/2, 96, 26, T().surface2);
    s.setTextColor(T().danger); s.setTextSize(2);
    s.setCursor(SCR_W/2 - (int)strlen(RPTR("SD Card Tdk Siap"))*6, 138);
    s.print(RPTR("SD Card Tdk Siap"));
    s.setTextSize(1);
  } else if(mjpegFileCount == 0){
    int cx = SCR_W/2, cy = 100;
    nyxAaCircle(s, cx, cy, 30, T().surface2);
    nyxAaCircleRing(s, cx, cy, 30, blend565(T().surface2,0xFFFF,40));
    s.fillTriangle(cx-8, cy-12, cx-8, cy+12, cx+13, cy, T().accent);
    s.setTextColor(T().text); s.setTextSize(1);
    const char* l1 = RPTR("Tidak ada file video");
    s.setCursor(cx - (int)strlen(l1)*3, 148); s.print(l1);
    s.setTextColor(T().subtext);
    const char* l2 = RPTR("Taruh file di root SD Card,");
    s.setCursor(cx - (int)strlen(l2)*3, 164); s.print(l2);
    const char* l3 = RPTR("lalu ketuk [Scan].");
    s.setCursor(cx - (int)strlen(l3)*3, 176); s.print(l3);
  } else {
    bool anyMissing = false;
    for(int i=0; i<itemsPerPage && (startIdx+i)<mjpegFileCount; i++){
      int idx = startIdx+i;
      int itemY = listY + i*MJ_CARD_P;
      uint32_t dur = mjpegThumbDur[idx];
      uint32_t res = mjpegResumeMs[idx];
      iosRR(s,4,itemY,SCR_W-8,MJ_CARD_H,10,T().surface);
      if(res > 0) nyxAaRR(s,4,itemY+12,3,MJ_CARD_H-24,1,T().accent);   // penanda 'sedang ditonton'

      // thumbnail 64x48, sudut membulat
      int tx = 9, ty = itemY + 1, tr = 6;
      uint16_t bgc[4][64];
      for(int j=0;j<tr;j++) for(int i2=0;i2<tr;i2++){
        bgc[0][j*tr+i2] = (uint16_t)s.readPixel(tx+i2,                 ty+j);
        bgc[1][j*tr+i2] = (uint16_t)s.readPixel(tx+MJ_TH_W-1-i2,       ty+j);
        bgc[2][j*tr+i2] = (uint16_t)s.readPixel(tx+i2,                 ty+MJ_TH_H-1-j);
        bgc[3][j*tr+i2] = (uint16_t)s.readPixel(tx+MJ_TH_W-1-i2,       ty+MJ_TH_H-1-j);
      }
      if(mjpegThumbBuf && mjpegThumbSt[idx] == 1){
        s.pushImage(tx, ty, MJ_TH_W, MJ_TH_H, (lgfx::swap565_t*)(mjpegThumbBuf + (size_t)idx * (MJ_TH_W*MJ_TH_H)));
      } else {
        s.fillRect(tx, ty, MJ_TH_W, MJ_TH_H, 0x2104);
        s.setTextColor(T().subtext); s.setTextSize(1);
        s.setCursor(tx + 22, ty + 20);
        s.print(mjpegThumbSt[idx] == 2 ? "[V]" : "...");
        if(mjpegThumbBuf && mjpegThumbSt[idx] == 0) anyMissing = true;
      }
      // pil durasi di pojok kanan bawah thumbnail
      if(dur > 0){
        char db[12]; uint32_t ds = dur/1000;
        if(ds >= 3600) snprintf(db,sizeof(db),"%u:%02u:%02u",(unsigned)(ds/3600),(unsigned)((ds/60)%60),(unsigned)(ds%60));
        else           snprintf(db,sizeof(db),"%u:%02u",(unsigned)(ds/60),(unsigned)(ds%60));
        int bw = (int)strlen(db)*6 + 6;
        nyxAaRR(s, tx + MJ_TH_W - bw - 3, ty + MJ_TH_H - 15, bw, 11, 5, 0x0000);
        s.setTextColor(0xFFFF); s.setTextSize(1);
        s.setCursor(tx + MJ_TH_W - bw, ty + MJ_TH_H - 13);
        s.print(db);
      }
      // garis progres ditonton di dasar thumbnail
      if(dur > 0 && res > 0){
        int fw = (int)(((uint64_t)(res > dur ? dur : res) * MJ_TH_W) / dur);
        s.fillRect(tx, ty + MJ_TH_H - 3, MJ_TH_W, 3, 0x4208);
        if(fw > 0) s.fillRect(tx, ty + MJ_TH_H - 3, fw, 3, T().accent);
      }
      mjRoundThumbMask(s, tx, ty, MJ_TH_W, MJ_TH_H, tr, bgc);

      // teks kanan: nama, lencana format + ukuran, status
      int x0 = 80;
      int maxc = (SCR_W - x0 - 38) / 6;
      String fn = mjpegFileList[idx];
      String low = fn; low.toLowerCase();
      int dot = fn.lastIndexOf('.');
      if(dot > 0) fn = fn.substring(0, dot);                       // ekstensi sudah ada di lencana
      if((int)fn.length() > maxc) fn = fn.substring(0, maxc-2) + "..";
      s.setTextSize(1);
      s.setTextColor(T().text); s.setCursor(x0, itemY + 6); s.print(fn.c_str());

      const char* fmt = low.endsWith(".avi") ? "AVI" : (low.endsWith(".mjpeg") ? "MJPEG" :
                        low.endsWith(".mp4") ? "MP4" : low.endsWith(".mkv") ? "MKV" : low.endsWith(".mov") ? "MOV" : "M4V");
      uint16_t fc = low.endsWith(".avi") ? T().accent : (vidIsLfx(low) ? (uint16_t)0x5D1F : T().subtext);
      int fbw = (int)strlen(fmt)*6 + 8;
      nyxAaRRRing(s, x0, itemY + 18, fbw, 12, 5, fc);
      s.setTextColor(fc); s.setCursor(x0 + 4, itemY + 21); s.print(fmt);

      char info[24];
      uint32_t kb = mjpegFileSizes[idx] / 1024;
      if(kb >= 1024) snprintf(info,sizeof(info),"%u.%u MB",(unsigned)(kb/1024),(unsigned)((kb%1024)*10/1024));
      else           snprintf(info,sizeof(info),"%u KB",(unsigned)kb);
      s.setTextColor(T().subtext); s.setCursor(x0 + fbw + 6, itemY + 21); s.print(info);

      if(res > 0){
        uint32_t rs = res/1000;
        char rb[28]; snprintf(rb,sizeof(rb),"Lanjut %02u:%02u",(unsigned)(rs/60),(unsigned)(rs%60));
        s.setTextColor(T().accent); s.setCursor(x0, itemY + 36); s.print(rb);
        int cbx = x0 + (int)strlen(rb)*6 + 8, cbw = SCR_W - 40 - cbx;
        if(dur > 0 && cbw > 14){                                    // kapsul progres kecil
          nyxAaRR(s, cbx, itemY + 38, cbw, 4, 2, blend565(T().surface,0xFFFF,50));
          int pf = (int)(((uint64_t)(res > dur ? dur : res) * cbw) / dur);
          if(pf >= 4) nyxAaRR(s, cbx, itemY + 38, pf, 4, 2, T().accent);
          else if(pf > 0) s.fillRect(cbx, itemY + 38, pf, 4, T().accent);
        }
      } else {
        nyxAaCircle(s, x0 + 2, itemY + 40, 2, low.endsWith(".avi") ? T().accent : T().subtext);
        s.setTextColor(T().subtext); s.setCursor(x0 + 9, itemY + 36);
        s.print(vidIsLfx(low) ? "Diputar di Luckfox" : low.endsWith(".avi") ? "Belum ditonton" : "MJPEG tanpa suara");
      }

      // tombol play bundar di kanan (aksen)
      int cx = SCR_W - 22, cy = itemY + MJ_CARD_H/2;
      nyxAaCircle(s, cx, cy, 14, blend565(T().surface,T().accent,60));
      nyxAaCircle(s, cx, cy, 11, T().accent);
      s.fillTriangle(cx-3, cy-6, cx-3, cy+6, cx+6, cy, T().bg);
    }
    mjpegThumbWant = anyMissing;                      // loop() akan membuat thumbnail berikutnya
  }

  int pageY = backY() - 2;
  if(mjpegScrollPage > 0){
    nyxAaRR(s,SCR_W-120,pageY,54,22,11,T().surface2);
    nyxAaRRRing(s,SCR_W-120,pageY,54,22,11,blend565(T().surface2,0xFFFF,40));
    s.setTextColor(T().text);s.setCursor(SCR_W-110,pageY+7);s.print(RPTR("< Prev"));
  }
  if((mjpegScrollPage+1)*itemsPerPage < mjpegFileCount){
    nyxAaRR(s,SCR_W-60,pageY,54,22,11,T().surface2);
    nyxAaRRRing(s,SCR_W-60,pageY,54,22,11,blend565(T().surface2,0xFFFF,40));
    s.setTextColor(T().text);s.setCursor(SCR_W-52,pageY+7);s.print(RPTR("Next >"));
  }

  drawBack(s);
  drawToast(s);
}

"""

B_DIM = r"""// VID_MEWAH_V1: gelapkan frame (data format swap565 / big-endian) -- latar dialog Lanjut & layar loading
static void aviDimSwapped(uint16_t* p, size_t n) {
  const uint32_t k = AVI_DIM_K;
  for (size_t i = 0; i < n; i++) {
    uint16_t v = p[i];
    v = (uint16_t)((v >> 8) | (v << 8));
    uint32_t r = (((v >> 11) & 31) * k) >> 8, g = (((v >> 5) & 63) * k) >> 8, b = ((v & 31) * k) >> 8;
    v = (uint16_t)((r << 11) | (g << 5) | b);
    p[i] = (uint16_t)((v >> 8) | (v << 8));
  }
}
"""
B_DIMDRAW = r"""static int aviDimDraw(JPEGDRAW* d) {
  aviDimSwapped((uint16_t*)d->pPixels, (size_t)d->iWidth * (size_t)d->iHeight);
  display.pushImage(d->x, d->y, d->iWidth, d->iHeight, (lgfx::swap565_t*)d->pPixels);
  return 1;
}

"""
B_BACKDROP = r"""// VID_MEWAH_V1: gambar 1 frame di titik 'ms' (digelapkan) sbg latar dialog Lanjut / layar loading.
// Antrean dikosongkan lagi sesudahnya (aviPlayFile memanggil aviSetPos sendiri).
static void aviBackdrop(uint32_t ms) {
  aviDimOn = false;
  if (!aviJpeg || aviSlotN < 3) return;
  aviSetPos(ms);
  unsigned long t0 = millis();
  int guard = 0;
  while (!aviEof && aviVqCount < 3 && millis() - t0 < 1200 && guard++ < 400) {
    if (aviPump() == 0) break;
  }
  for (int i = 0; i < aviVqCount; i++) {
    int sl = (aviVqHead + i) % aviSlotN;
    if (aviVqSize[sl] == 0) continue;
    display.fillScreen(TFT_BLACK);
    aviDimOn = true;
    if (!aviShowFrame(aviVq + (size_t)sl * aviSlotSize, aviVqSize[sl])) {
      aviDimOn = false;
      display.fillScreen(TFT_BLACK);
    }
    break;
  }
  aviSetPos(ms);
}

"""

# ================= avi_renphone.ino =================
sub(AV, "// ---- metadata file ----\n", B_STATE + "// ---- metadata file ----\n")

# jam dinding dgn kecepatan
sub(AV, "  return (uint32_t)(millis() - aviT0 - aviPausedAccum);\n}",
    "  uint32_t el = (uint32_t)(millis() - aviT0 - aviPausedAccum);\n"
    "  return aviSpd100 == 100 ? el : (uint32_t)(((uint64_t)el * (uint32_t)aviSpd100) / 100ULL);\n}")

# gelapkan frame
sub(AV, "static bool aviZoomShow(const uint8_t* data, uint32_t size) {", B_DIM + "static bool aviZoomShow(const uint8_t* data, uint32_t size) {")
sub(AV, "  display.pushImage(aviOffX, aviOffY, dw, dh, (lgfx::swap565_t*)aviZoomOut);\n  return true;",
        "  if (aviDimOn) aviDimSwapped(aviZoomOut, (size_t)dw * (size_t)dh);\n"
        "  display.pushImage(aviOffX, aviOffY, dw, dh, (lgfx::swap565_t*)aviZoomOut);\n  return true;")
sub(AV, "static bool aviShowFrame(const uint8_t* data, uint32_t size) {", B_DIMDRAW + "static bool aviShowFrame(const uint8_t* data, uint32_t size) {")
sub(AV, "  if (!aviJpeg->openRAM((uint8_t*)data, (int)size, mjpegDrawCallback)) return false;",
        "  if (!aviJpeg->openRAM((uint8_t*)data, (int)size, aviDimOn ? aviDimDraw : mjpegDrawCallback)) return false;")

# OSD + primitif + ikon
block(AV, "// ---- warna ----\n", "// ---- cerah & volume ----\n", B_OSD)
# loader + kartu loading
block(AV, "// ---- layar pembuka ----\n", "// ---- ikon ----\n", B_SPLASH)
# ikon lama + panel kontrol
block(AV, "// ---- ikon ----\n", "static void aviFreeAll() {\n", B_PANEL)

# backdrop + seek jam dinding
sub(AV, "// loncat ke 'ms' saat memutar: restart audio di CAM + isi ulang antrean\nstatic void aviDoSeek(uint32_t ms, bool osd) {",
        B_BACKDROP + "// loncat ke 'ms' saat memutar: restart audio di CAM + isi ulang antrean\nstatic void aviDoSeek(uint32_t ms, bool osd) {")
sub(AV, "  aviT0 = millis() - aviWallOriginMs;\n  aviPausedAccum = 0;\n  aviCurMs = aviWallOriginMs;\n  if (osd) aviOsdSet(\"Cari\", ms);            // perpanjang",
        "  aviT0 = aviWallT0For(aviWallOriginMs);\n  aviPausedAccum = 0;\n  aviCurMs = aviWallOriginMs;\n  if (osd) aviOsdSet(\"Cari\", ms);            // perpanjang")

# dialog Lanjut
block(AV, "static bool aviAskResume(uint32_t ms) {\n",
      "// =====================================================================\n//  THUMBNAIL utk daftar video (dipanggil phone.ino)\n", B_ASK)

# ---- aviPlayFile ----
sub(AV, "  aviOsdOn = false; aviOsdBar = -1; aviOsdDirty = false;\n",
        "  aviOsdOn = false; aviOsdBar = -1; aviOsdDirty = false;\n"
        "  aviOsdKind = 0; aviLocked = false; aviReqLock = false; aviSeekDir = 1; aviDimOn = false;   // VID_MEWAH_V1\n"
        "  aviSpdIdx = 2; aviSpd100 = 100;\n")
sub(AV, "  aviOsdSprOk = false;\n  aviOsdSpr.setColorDepth(16);\n  aviOsdSpr.setPsram(false);\n"
        "  if (aviOsdSpr.createSprite(150, 34)) aviOsdSprOk = true;\n"
        "  else { aviOsdSpr.setPsram(true); if (aviOsdSpr.createSprite(150, 34)) aviOsdSprOk = true; }\n",
        "  aviOsdSprOk = false;\n  aviOsdSpr.setColorDepth(16);\n  aviOsdSpr.setPsram(true);        // VID_MEWAH_V1: OSD pil 188x42 -> PSRAM dulu (hemat RAM internal)\n"
        "  if (aviOsdSpr.createSprite(AVI_OSD_W, AVI_OSD_H)) aviOsdSprOk = true;\n"
        "  else { aviOsdSpr.setPsram(false); if (aviOsdSpr.createSprite(AVI_OSD_W, AVI_OSD_H)) aviOsdSprOk = true; }\n"
        "  aviOsdX = (display.width() - AVI_OSD_W) / 2; if (aviOsdX < 0) aviOsdX = 0;\n")
sub(AV, "    if (saved >= AVI_RESUME_MIN_MS && saved + AVI_RESUME_TAIL_MS <= dur) {\n      if (aviAskResume(saved)) startMs = saved;\n    }\n  }\n  aviSetPos(startMs);\n  aviSplash(\"Memuat...\", true);",
        "    if (saved >= AVI_RESUME_MIN_MS && saved + AVI_RESUME_TAIL_MS <= dur) {\n"
        "      aviBackdrop(saved);                         // VID_MEWAH_V1: frame di titik lanjut jadi latar dialog\n"
        "      if (aviAskResume(saved)) startMs = saved;\n    }\n  }\n"
        "  aviBackdrop(startMs);                           // latar layar loading = frame awal yg akan diputar\n"
        "  aviSetPos(startMs);\n  aviSplash(\"Memuat...\", true);")
sub(AV, "  aviLoaderEnd(true);   // AVI_LOADER_V1: cincin memudar, sprite dibebaskan\n  display.fillScreen(TFT_BLACK);\n  aviT0 = millis() - aviWallOriginMs;\n",
        "  aviLoaderEnd(true);   // AVI_LOADER_V1: cincin memudar, sprite dibebaskan\n  aviDimOn = false;\n  display.fillScreen(TFT_BLACK);\n  aviT0 = aviWallT0For(aviWallOriginMs);\n")
sub(AV, "      aviT0 = millis() - aviCurMs; aviPausedAccum = 0;\n",
        "      aviT0 = aviWallT0For(aviCurMs); aviPausedAccum = 0;\n")
sub(AV, "  unsigned long tsT0 = 0;\n\n  while (!stopReq) {",
        "  unsigned long tsT0 = 0;\n"
        "  bool tapPend = false; int tapPendZone = 0, chainZone = 0;      // VID_MEWAH_V1: ketuk 2x tepi\n"
        "  unsigned long tapPendAt = 0, chainUntil = 0;\n\n  while (!stopReq) {")

TOUCH = r"""    // 4. sentuhan  (VID_MEWAH_V1: ketuk 2x tepi = +/-10 dtk beruntun, kunci layar)
    if (tapPend && !tsAct && millis() - tapPendAt > 290) {            // ketukan tunggal di tepi & tak ada ketukan ke-2 -> panel
      tapPend = false;
      aviRunPanel(aviNowMs());
      if (aviReqStop) { stopReq = true; goHome = aviReqHome; }
      if (aviReqLock && !stopReq) { aviReqLock = false; aviLocked = true; aviOsdKind = 5; aviOsdSetTxt(RPTR("Terkunci"), -1); }
      lastSave = millis();
      lastTouchChk = millis();
    }
    if (!stopReq && (tsAct || millis() - lastTouchChk >= 40)) {
      lastTouchChk = millis();
      lgfx::touch_point_t tp;
      bool touching = getInputPoint(tp);
      if (aviLocked) {
        if (touching) {                               // tahan 0,9 dtk utk membuka kunci
          if (!tsAct) { tsAct = true; tsMode = 0; tsT0 = millis(); }
          unsigned long held = millis() - tsT0;
          int pc = (int)(held * 100UL / 900UL); if (pc > 100) pc = 100;
          aviOsdKind = 5; aviOsdSetTxt(RPTR("Tahan buka"), pc);
          if (held >= 900) {
            aviLocked = false; tsAct = false;
            while (getInputPoint(tp)) delay(10);
            aviOsdKind = 6; aviOsdSetTxt(RPTR("Terbuka"), -1);
          }
        } else if (tsAct) {
          tsAct = false;
        }
      } else if (touching) {
        if (!tsAct) {
          tsAct = true; tsMode = 0; tsX0 = (int)tp.x; tsY0 = (int)tp.y; tsT0 = millis(); tsDx = 0;
          aviBarWake();
        } else {
          int dx = (int)tp.x - tsX0, dy = (int)tp.y - tsY0;
          int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
          tsDx = dx;
          if (tsMode == 0) {
            bool nearBottom = tsY0 > H - 40;
            if (nearBottom && -dy > 28)               tsMode = 4;
            else if (adx > 40 && adx > ady * 2)       tsMode = 1;
            else if (ady > 16 && ady > adx * 2) {
              tsMode = (tsX0 < W / 2) ? 2 : 3;
              tsBase = (tsMode == 2) ? brightness : aviVolCur;
              tsY0 = (int)tp.y;                       // titik awal geser = di sini (tdk loncat)
            }
            else if (adx < 12 && ady < 12 && millis() - tsT0 >= 600) tsMode = 5;
          }
          if (tsMode == 2 || tsMode == 3) {
            int span = H * 55 / 100;
            int dv = tsY0 - (int)tp.y;                // geser ke atas = naik
            char b[20];
            if (tsMode == 2) {
              aviSetBri(tsBase + dv * 245 / span);
              snprintf(b, sizeof(b), "%d%%", aviBriPct());
              aviOsdKind = 1; aviOsdSetTxt(b, aviBriPct());
            } else {
              aviVolApply(tsBase + dv * 127 / span, false);
              snprintf(b, sizeof(b), "%d%%", aviVolPct());
              aviOsdKind = 2; aviOsdSetTxt(b, aviVolPct());
            }
          }
          if (tsMode == 4) { stopReq = true; goHome = true; }
          if (tsMode == 5) { stopReq = true; }
        }
      } else if (tsAct) {                             // jari lepas
        tsAct = false;
        if (tsMode == 3) aviVolFlush();
        if (tsMode == 0) {                            // ketuk
          int zone = (tsX0 < W * 38 / 100) ? 1 : ((tsX0 > W * 62 / 100) ? 2 : 0);   // 1 = kiri, 2 = kanan, 0 = tengah
          unsigned long nowT = millis();
          bool chain = (chainUntil != 0 && (long)(chainUntil - nowT) > 0 && zone == chainZone);
          bool dbl = (tapPend && nowT - tapPendAt <= 290 && zone != 0 && zone == tapPendZone);
          if (zone != 0 && aviCkN > 0 && (chain || dbl)) {      // ketuk 2x (dan ketukan beruntun) = loncat 10 dtk
            tapPend = false; chainZone = zone; chainUntil = nowT + 550;
            aviSeekDir = (zone == 2) ? 1 : -1;
            uint32_t cur = aviNowMs();
            uint32_t to = (zone == 2) ? cur + AVI_SEEK_STEP_MS : (cur > AVI_SEEK_STEP_MS ? cur - AVI_SEEK_STEP_MS : 0);
            aviDoSeek(to, true);
            lastSave = millis();
          } else if (zone != 0 && aviCkN > 0) {                 // mungkin awal ketukan ganda: tunggu dulu
            tapPend = true; tapPendAt = nowT; tapPendZone = zone;
          } else {                                              // tengah / tanpa indeks -> panel langsung
            tapPend = false;
            aviRunPanel(vt);
            if (aviReqStop) { stopReq = true; goHome = aviReqHome; }
            if (aviReqLock && !stopReq) { aviReqLock = false; aviLocked = true; aviOsdKind = 5; aviOsdSetTxt(RPTR("Terkunci"), -1); }
            lastSave = millis();
          }
          lastTouchChk = millis();
        } else if (tsMode == 1) {                     // usap kanan/kiri -> loncat +/-10 dtk
          tapPend = false;
          if (aviCkN > 0) {
            aviSeekDir = (tsDx > 0) ? 1 : -1;
            uint32_t to = (tsDx > 0) ? vt + AVI_SEEK_STEP_MS : (vt > AVI_SEEK_STEP_MS ? vt - AVI_SEEK_STEP_MS : 0);
            aviDoSeek(to, true);
            lastSave = millis();
          }
          lastTouchChk = millis();
        } else {
          tapPend = false;
        }
      }
    }

"""
block(AV, "    // 4. sentuhan\n", "    // 5. simpan posisi berkala (tiap 30 dtk)\n", TOUCH)

sub(AV, "  aviFile.close();\n  aviFreeAll();\n  if (aviOsdSprOk) { aviOsdSpr.deleteSprite(); aviOsdSprOk = false; }\n",
        "  aviFile.close();\n  aviFreeAll();\n  aviDimOn = false; aviLocked = false; aviCardFree();     // VID_MEWAH_V1\n"
        "  if (aviOsdSprOk) { aviOsdSpr.deleteSprite(); aviOsdSprOk = false; }\n")

# ================= phone.ino (daftar video) =================
block(PH, "void drawMjpegPlayer(LGFX_Sprite& s){\n", "void mjpegTouch(int x,int y,bool held,bool isNew){\n", B_LIST)

AV.write_text(txt[AV], encoding="utf-8", errors="surrogateescape")
PH.write_text(txt[PH], encoding="utf-8", errors="surrogateescape")

# ================= dokumentasi =================
if DOC.exists():
    d = DOC.read_text(encoding="utf-8")
    old_tbl = "| Tap | Opens the control panel and pauses. |\n"
    if old_tbl in d and MARK not in d:
        d = d.replace(old_tbl,
            "| Tap (centre) | Opens the control panel and pauses. |\n"
            "| Double-tap left / right edge | Back / forward 10 seconds (keep tapping to repeat). A single tap on an edge opens the panel after a short wait. |\n")
        d = d.replace("| Swipe up from the bottom edge | Return to Home. |\n",
            "| Swipe up from the bottom edge | Return to Home. |\n"
            "| Locked screen: hold 0.9 s | Unlock (lock button is in the control panel). |\n\n"
            "<!-- VID_MEWAH_V1 -->\n"
            "**Look and feel.** Glass-style control panel with an ember accent (pill title, round buttons, capsule brightness/volume sliders, big play button), "
            "a pill OSD at the top centre, a *Continue?* card drawn over the dimmed video frame, and the comet loader inside a glass card. "
            "The speed chip (0.5x to 2x) works only for videos without sound, because the audio clock on the TWS is the master clock; with sound it is greyed out. "
            "The video list shows a big title with the video count, rounded thumbnails, a format badge (AVI / MP4 / MJPEG) and a small *Continue* progress capsule.\n")
        DOC.write_text(d, encoding="utf-8")

print("OK: VID_MEWAH_V1 terpasang.")
print("  - firmware/phone/avi_renphone.ino  (panel, OSD, gestur, kunci, kecepatan, dialog Lanjut, loading)")
print("  - firmware/phone/phone.ino         (daftar video)")
print("Build firmware seperti biasa lalu coba: buka video -> ketuk 2x tepi, ketuk tengah (panel), tombol gembok.")

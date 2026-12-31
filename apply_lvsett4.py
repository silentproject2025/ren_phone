#!/usr/bin/env python3
# apply_lvsett4.py -- LVSETT_V4: seluruh Setting lewat LVGL dengan tampilan lama. Tanpa berkas sumber baru.
# Jalankan dari akar repo ren_phone. Aman diulang; kalau ada yang tidak cocok, tidak ada file yang diubah.
import sys, pathlib
BLOCK = r'''// LVSETT_V4: SEMUA halaman Setting lewat LVGL. LVGL mengurus scroll + sentuhan; isi baris digambar pelukis lama
// (settBuildLayout + settDrawRows), jadi tampilannya sama dan baris baru otomatis ikut.
#define LVS_STRIP 128
static lv_obj_t *sBg, *sSc, *sList, *sHi;
static lv_image_dsc_t sBgDsc;
static uint8_t *sBgBuf = nullptr;
static String* sKbFor = nullptr;
static int sDrag = -1, sDragX = 0, sTapX = 0, sTapY = 0;
static bool sTap = false, sDragged = false, sDragEnd = false, sTouchWas = false;
static uint32_t sSig = 0, sBgMs = 0, sAnimMs = 0;

static void settFree();
static int settRowOf(int cy) {
  for (int i = 0; i < settRowN; i++) if (settRG[i] > 0 && cy >= settRY[i] && cy < settRY[i] + settRH[i]) return i;
  return -1;
}
// latar (wallpaper buram + status bar + Kembali / keyboard), sama seperti layar lama
static void settPaintBg() {
  if (!sBgBuf) return;
  LGFX_Sprite s;
  s.setPsram(true); s.setColorDepth(16);
  if (!s.createSprite(SCR_W, SCR_H)) return;
  glassBackdrop(s); drawStatusBar(s);
  if (!kbVisible) drawBack(s);
  const uint16_t* src = (const uint16_t*)s.getBuffer();
  uint16_t* dst = (uint16_t*)sBgBuf;
  for (int i = 0; i < SCR_W * SCR_H; i++) dst[i] = __builtin_bswap16(src[i]);
  s.deleteSprite();
  lv_image_cache_drop(&sBgDsc);
  lv_obj_invalidate(sBg);
  sBgMs = millis();
}
// ===== baris Setting sebagai widget LVGL, posisi sama dengan layar lama (hit-test settTap tetap berlaku) =====
#if LV_FONT_MONTSERRAT_12
#define LVS_F12 (&lv_font_montserrat_12)
#else
#define LVS_F12 (&lv_font_montserrat_14)
#endif
#define LVS_F14 (&lv_font_montserrat_14)
#define LVS_F20 (&lv_font_montserrat_20)
static lv_obj_t *sKb, *sTa, *sBri, *sBriTx, *sHue, *sPrev;
struct SettIcon { lv_image_dsc_t d; uint8_t* buf; };
static SettIcon sIcon[96];
static uint8_t *sPrevBuf = nullptr, *sAvaBuf = nullptr;
static lv_image_dsc_t sPrevDsc, sAvaDsc;
static int sPrevH = 0;

static lv_color_t K(uint16_t c) { return lvh::C(c); }
static lv_obj_t* sBox(lv_obj_t* par, int x, int y, int w, int h, int r, uint16_t col, int opa = 255) {
  lv_obj_t* o = lv_obj_create(par);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y); lv_obj_set_size(o, w, h);
  lv_obj_set_style_radius(o, r, 0);
  lv_obj_set_style_bg_color(o, K(col), 0);
  lv_obj_set_style_bg_opa(o, opa, 0);
  lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  return o;
}
// teks: al 0 kiri (x = tepi kiri), 1 tengah (x = tepi kiri kotak), 2 kanan (x = tepi kanan)
static lv_obj_t* sText(lv_obj_t* par, const char* t, int x, int cy, int w, uint16_t col, const lv_font_t* f = LVS_F14, int al = 0) {
  lv_obj_t* l = lv_label_create(par);
  lv_obj_set_style_text_font(l, f, 0);
  lv_obj_set_style_text_color(l, K(col), 0);
  lv_obj_set_size(l, max(w, 12), lv_font_get_line_height(f));
  lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(l, al == 1 ? LV_TEXT_ALIGN_CENTER : al == 2 ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT, 0);
  lv_label_set_text(l, t);
  lv_obj_set_pos(l, al == 2 ? x - max(w, 12) : x, cy - lv_font_get_line_height(f) / 2);
  return l;
}
static const lv_font_t* sFit(const char* t, int w) {
  lv_point_t p; lv_text_get_size(&p, t, LVS_F14, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return p.x <= w ? LVS_F14 : LVS_F12;
}
static void sTwo(const char* a, const char* b, int x, int cy, int w) {   // judul + keterangan
  sText(sList, a, x, cy - 7, w, T().text, sFit(a, w));
  sText(sList, b, x, cy + 9, w, T().subtext, LVS_F12);
}
static void sArrow(int xr, int cy) { sText(sList, LV_SYMBOL_RIGHT, xr, cy, 14, T().subtext, LVS_F12, 2); }
static void sSwitch(int x, int y, bool on) {
  sBox(sList, x, y, 36, 20, 10, on ? IOS_GREEN : T().surface2);
  sBox(sList, x + (on ? 18 : 2), y + 2, 16, 16, LV_RADIUS_CIRCLE, 0xFFFF);
}
static void sSeg(int sx, int sy, int sw, const char* const* it, int n, int sel) {
  sBox(sList, sx, sy, sw, 22, 11, T().surface2);
  const int seg = sw / n;
  if (sel >= 0) sBox(sList, sx + 2 + sel * seg, sy + 2, seg - 4, 18, 9, T().accent);
  for (int k = 0; k < n; k++) sText(sList, it[k], sx + k * seg, sy + 11, seg, k == sel ? 0xFFFF : T().subtext, LVS_F12, 1);
}
static void sStepper(int sx, int sy, int sw, const char* v) {
  sBox(sList, sx, sy, sw, 22, 11, T().surface2);
  sText(sList, "-", sx + 4, sy + 10, 20, T().accent, LVS_F14, 1);
  sText(sList, v, sx + 22, sy + 11, sw - 44, T().text, LVS_F12, 1);
  sText(sList, "+", sx + sw - 24, sy + 11, 20, T().accent, LVS_F14, 1);
}
static void sBars(int x, int base, int lvl) {
  for (int i = 0; i < 3; i++) { const int h = 3 + i * 3; sBox(sList, x + i * 5, base - h, 3, h, 1, i < lvl ? T().text : T().divider); }
}
static bool sSnap(LGFX_Sprite& s, uint8_t*& buf, lv_image_dsc_t& d, int r) {   // sprite kecil -> gambar LVGL
  const int w = s.width(), h = s.height();
  if (!buf) buf = (uint8_t*)heap_caps_malloc((size_t)w * h * 3, MALLOC_CAP_SPIRAM);
  if (!buf) return false;
  const uint16_t* src = (const uint16_t*)s.getBuffer();
  for (int i = 0; i < w * h; i++) ((uint16_t*)buf)[i] = __builtin_bswap16(src[i]);
  uint8_t* al = buf + (size_t)w * h * 2;   // alpha: persegi bersudut bulat, tepi halus
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
    const float dx = fmaxf(fmaxf(r - (x + 0.5f), (x + 0.5f) - (w - r)), 0.0f), dy = fmaxf(fmaxf(r - (y + 0.5f), (y + 0.5f) - (h - r)), 0.0f);
    const float a = r + 0.5f - sqrtf(dx * dx + dy * dy);
    al[y * w + x] = a >= 1 ? 255 : a <= 0 ? 0 : (uint8_t)(a * 255);
  }
  lvh::setDsc(d, buf, w, h, LV_COLOR_FORMAT_RGB565A8);
  d.header.stride = w * 2; d.data_size = (uint32_t)w * h * 3;
  lv_image_cache_drop(&d);
  return true;
}
static void sChipAt(int type, int x, int y, uint16_t under) {   // chip ikon asli (ikon pack)
  if (type < 0 || type >= 96) return;
  SettIcon& ic = sIcon[type];
  LGFX_Sprite s;
  s.setColorDepth(16);
  if (!s.createSprite(22, 23)) return;
  s.fillScreen(under); settChip(s, type, 0, 0);
  const bool ok = sSnap(s, ic.buf, ic.d, 6);
  s.deleteSprite();
  if (!ok) return;
  lv_obj_t* im = lv_image_create(sList);
  lv_image_set_src(im, &ic.d);
  lv_obj_set_pos(im, x, y);
}
static void sPetPreview(int y, int h) {
  const int w = SCR_W - 20;
  if (sPrevH != h && sPrevBuf) { lv_image_cache_drop(&sPrevDsc); heap_caps_free(sPrevBuf); sPrevBuf = nullptr; }
  LGFX_Sprite s;
  s.setPsram(true); s.setColorDepth(16);
  if (!s.createSprite(w, h)) return;
  s.fillScreen(T().surface); s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  petSettDraw(s, SR_PETPREV, 0, 0, w, h);
  const bool ok = sSnap(s, sPrevBuf, sPrevDsc, 14);
  s.deleteSprite();
  if (!ok) return;
  sPrevH = h;
  if (!sPrev) { sPrev = lv_image_create(sList); lv_obj_set_pos(sPrev, 10, y); }
  lv_image_set_src(sPrev, &sPrevDsc);
  lv_obj_invalidate(sPrev);
}
static uint32_t sHueRgb(int x, int x0, int x1) {
  const float h6 = (float)(x - x0) / (x1 - x0) * 0.999f * 6.0f;
  auto ch = [h6](float n) { float k = fmodf(n + h6, 6.0f); float m = fminf(k, 4.0f - k); m = m < 0 ? 0 : m > 1 ? 1 : m; return (uint32_t)(255 * (1.0f - 0.8f * m)); };
  return (ch(5) << 16) | (ch(3) << 8) | ch(1);
}
static void sHuePos() {
  if (!sHue) return;
  const int x0 = 82, x1 = SCR_W - 26;
  int best = x0; long bd = 1L << 30;
  for (int x = x0; x <= x1; x += 2) {
    const uint32_t c = sHueRgb(x, x0, x1);
    const long r = (long)(c >> 16) - (long)(petCfg.color >> 16), g = (long)((c >> 8) & 255) - (long)((petCfg.color >> 8) & 255), b = (long)(c & 255) - (long)(petCfg.color & 255);
    if (r * r + g * g + b * b < bd) { bd = r * r + g * g + b * b; best = x; }
  }
  lv_obj_set_x(sHue, best - 8);
  lv_obj_set_style_bg_color(sHue, lv_color_hex(petCfg.color), 0);
}
static void sPetChips(int y, const char* title, const char* const* nm, int n, int cols, uint32_t bits) {
  const int x = 10, w = SCR_W - 20, bw = (w - 16) / cols;
  sText(sList, title, x + 14, y + 10, w - 28, T().subtext, LVS_F12);
  for (int i = 0; i < n; i++) {
    const int bx = x + 8 + (i % cols) * bw + 2, by = y + 18 + (i / cols) * 22;
    const bool on = (bits >> i) & 1;
    sBox(sList, bx, by, bw - 4, 19, 9, on ? T().accent : T().surface2);
    sText(sList, nm[i], bx, by + 10, bw - 4, on ? 0xFFFF : T().subtext, LVS_F12, 1);
  }
}
static void sPet(int type, int ry, int rh) {
  const bool id = uiLang == LANG_ID;
  const int x = 10, w = SCR_W - 20, cy = ry + rh / 2;
  auto L = [id](const char* a, const char* b) { return id ? a : b; };
  auto tog = [&](const char* t, bool on) { sText(sList, t, x + 14, cy, w - 76, T().text); sSwitch(x + w - 50, ry + (rh - 20) / 2, on); };
  auto seg = [&](const char* t, const char* a, const char* b, const char* c, int sel) {
    const char* it[3] = { a, b, c };
    sText(sList, t, x + 14, ry + 14, w - 28, T().text);
    sSeg(x + 10, ry + rh - 26, ((w - 20) / 3) * 3, it, 3, sel);
  };
  switch (type) {
    case SR_PETPREV: sPetPreview(ry, rh); break;
    case SR_PETON: tog(L("Tampilkan pet", "Show pet"), petCfg.on); break;
    case SR_PETCOL: {
      static const uint32_t SW[8] = {0x3CEBFF, 0x5AFFAA, 0xFFDC3C, 0xFF9640, 0xFF5A8C, 0xB478FF, 0x5A8CFF, 0xF0F4FF};
      const int step = (w - 16) / 8;
      for (int i = 0; i < 8; i++) {
        const int cx = x + 8 + step * i + step / 2;
        if (SW[i] == petCfg.color) sBox(sList, cx - step / 2, cy - step / 2, step / 2 * 2, step / 2 * 2, LV_RADIUS_CIRCLE, T().text);
        lv_obj_t* c = sBox(sList, cx - step / 2 + 3, cy - step / 2 + 3, step / 2 * 2 - 6, step / 2 * 2 - 6, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(c, lv_color_hex(SW[i]), 0);
      }
    } break;
    case SR_PETHUE: {
      const int x0 = 82, x1 = x + w - 16;
      sText(sList, L("Bebas", "Custom"), x + 14, cy, x0 - x - 22, T().text);
      for (int k = 0; k < 6; k++) {
        const int a = x0 + (x1 - x0) * k / 6, b = x0 + (x1 - x0) * (k + 1) / 6;
        lv_obj_t* o = sBox(sList, a, cy - 3, b - a, 7, 0, 0);
        lv_obj_set_style_bg_color(o, lv_color_hex(sHueRgb(a, x0, x1)), 0);
        lv_obj_set_style_bg_grad_color(o, lv_color_hex(sHueRgb(b, x0, x1)), 0);
        lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_HOR, 0);
      }
      sHue = sBox(sList, x0, cy - 8, 16, 16, LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_border_width(sHue, 2, 0); lv_obj_set_style_border_color(sHue, lv_color_white(), 0);
      sHuePos();
    } break;
    case SR_PETSHAPE: seg(L("Bentuk mata", "Eye shape"), L("Bulat", "Round"), L("Lembut", "Soft"), L("Kotak", "Square"), petCfg.shape); break;
    case SR_PETEYE: seg(L("Besar mata", "Eye size"), L("Kecil", "Small"), "Normal", L("Besar", "Big"), petCfg.eye); break;
    case SR_PETSIZE: seg(L("Ukuran pet", "Pet size"), "Mini", L("Sedang", "Medium"), L("Besar", "Big"), petCfg.size); break;
    case SR_PETSPEED: seg(L("Gerakan", "Motion"), L("Pelan", "Slow"), "Normal", L("Cepat", "Fast"), petCfg.speed); break;
    case SR_PETMOUTH: tog(L("Mulut", "Mouth"), petCfg.mouth); break;
    case SR_PETDECO: tog(L("Hiasan (hati, not, dll)", "Decorations"), petCfg.deco); break;
    case SR_PETFREQ: seg(L("Sering muncul", "How often"), L("Jarang", "Rare"), "Normal", L("Sering", "Often"), petCfg.freq); break;
    case SR_PETDUR: seg(L("Lama tampil", "Duration"), "4s", "6s", "10s", petCfg.dur); break;
    case SR_PETAOD: tog(L("Muncul di AOD", "Show on AOD"), petCfg.aod); break;
    case SR_PETACTS: {
      const char* i1[7] = {"Lirik", "Kedip", "Ketawa", "Cinta", "Ngantuk", "Siul", "Kaget"};
      const char* e1[7] = {"Look", "Wink", "Laugh", "Love", "Sleepy", "Whistle", "Wow"};
      sPetChips(ry, L("Tingkah santai", "Idle animations"), id ? i1 : e1, 7, 4, petCfg.acts);
    } break;
    case SR_PETEVT: {
      const char* i1[5] = {"Musik", "Charger", "Baterai", "WiFi", "Foto layar"};
      const char* e1[5] = {"Music", "Charger", "Battery", "WiFi", "Shot"};
      const uint8_t mask[5] = {1 << 0, (1 << 1) | (1 << 2), 1 << 3, 1 << 4, 1 << 5};
      uint32_t bits = 0;
      for (int i = 0; i < 5; i++) if (petCfg.events & mask[i]) bits |= 1u << i;
      sPetChips(ry, L("Bereaksi saat", "Reacts to"), id ? i1 : e1, 5, 3, bits);
    } break;
    case SR_PETRESET: sText(sList, L("Kembalikan ke bawaan", "Reset to default"), x, cy, w, T().danger, LVS_F14, 1); break;
  }
}
static void sRow(int i) {
  const bool id = uiLang == LANG_ID;
  const int cx = 10, cw = SCR_W - 20, ry = settRY[i], rh = settRH[i], t = settRT[i];
  const int my = ry + rh / 2, xr = cx + cw - 14;
  int xl = cx + 14;
  if (t >= SR_PETPREV && t <= SR_PETRESET) { sPet(t, ry, rh); return; }
  if (settHasChip(t)) {
    xl = cx + 44;
    sChipAt(t == SR_CAT ? settCatRep(settRA[i]) : t, cx + 12, t == SR_THEME ? ry + 8 : ry + (rh - 22) / 2, T().surface);
  }
  auto nav = [&](const char* a, const char* v, uint16_t col) {
    const int vw = v[0] ? min(110, (xr - xl) / 2) : 0;
    sText(sList, a, xl, my, xr - xl - vw - 18, col);
    if (v[0]) sText(sList, v, xr - 14, my, vw, T().subtext, LVS_F12, 2);
    sArrow(xr, my);
  };
  auto sw = [&](const char* a, const char* b, bool on) {
    if (b) sTwo(a, b, xl, my, xr - 44 - xl); else sText(sList, a, xl, my, xr - 44 - xl, T().text);
    sSwitch(xr - 36, ry + (rh - 20) / 2, on);
  };
  auto seg = [&](const char* a, const char* b, int w, const char* const* it, int n, int sel) {
    if (b) sTwo(a, b, xl, my, xr - w - 6 - xl); else sText(sList, a, xl, my, xr - w - 4 - xl, T().text, sFit(a, xr - w - 4 - xl));
    sSeg(xr - w, ry + (rh - 22) / 2, w, it, n, sel);
  };
  auto step = [&](const char* a, const char* b, int w, const char* v) { sTwo(a, b, xl, my, xr - w - 6 - xl); sStepper(xr - w, ry + (rh - 22) / 2, w, v); };
  auto button = [&](const char* a) { sText(sList, a, cx, my, cw, T().accent, LVS_F14, 1); };
  switch (t) {
    case SR_TITLE: sText(sList, settRL[i], cx + 2, my, cw, T().text, LVS_F20); break;
    case SR_SEARCH: {
      sBox(sList, cx, ry + 2, cw, rh - 4, LV_RADIUS_CIRCLE, T().surface2);
      const bool has = settQuery.length() > 0;
      { lv_obj_t* o = sBox(sList, cx + 12, my - 7, 11, 11, LV_RADIUS_CIRCLE, 0, 0); lv_obj_set_style_border_width(o, 2, 0); lv_obj_set_style_border_color(o, K(T().subtext), 0);
        static const lv_point_precise_t pt[2] = {{0, 0}, {4, 4}};
        lv_obj_t* ln = lv_line_create(sList); lv_line_set_points(ln, pt, 2); lv_obj_set_pos(ln, cx + 21, my + 2);
        lv_obj_set_style_line_width(ln, 2, 0); lv_obj_set_style_line_color(ln, K(T().subtext), 0); }
      sText(sList, has ? settQuery.c_str() : RPTR("Cari pengaturan"), cx + 34, my, cw - 66, has ? T().text : T().subtext);
      if (has) sText(sList, LV_SYMBOL_CLOSE, cx + cw - 12, my, 18, T().subtext, LVS_F14, 2);
    } break;
    case SR_QUICK: {
      const int gap = 8, tw = (cw - 2 * gap) / 3;
      const bool wf = WiFi.status() == WL_CONNECTED;
      for (int k = 0; k < 3; k++) {
        const int tx = cx + k * (tw + gap);
        const bool on = k == 0 ? wf : (k == 1 && autoRotateEnabled);
        sBox(sList, tx, ry + 2, tw, rh - 4, 14, on ? T().accent : T().surface, on ? 110 : 215);
        sChipAt(k == 0 ? SR_SCAN : k == 1 ? SR_ROT : SR_THEME, tx + 10, ry + 9, T().surface);
        const String v = k == 0 ? (wf ? WiFi.SSID() : String(RPTR("Mati"))) : k == 1 ? String(autoRotateEnabled ? RPTR("Aktif") : RPTR("Mati")) : String(themes[themeIdx].name);
        sText(sList, k == 0 ? "Wi-Fi" : k == 1 ? RPTR("Rotasi") : RPTR("Tema"), tx + 10, ry + rh - 24, tw - 16, T().text, LVS_F12);
        sText(sList, v.c_str(), tx + 10, ry + rh - 11, tw - 16, T().subtext, LVS_F12);
      }
    } break;
    case SR_OWNER: {
      LGFX_Sprite s;
      s.setColorDepth(16);
      const int acx = cx + 14 + 18;
      if (s.createSprite(48, 48)) {
        s.fillScreen(T().surface); ownerDrawAvatar(s, 24, 24, 22);
        if (sSnap(s, sAvaBuf, sAvaDsc, 24)) { lv_obj_t* im = lv_image_create(sList); lv_image_set_src(im, &sAvaDsc); lv_obj_set_pos(im, acx - 24, my - 24); }
        s.deleteSprite();
      }
      sText(sList, ownerName(), acx + 32, my - 10, xr - 22 - acx - 32, T().text, LVS_F20);
      sText(sList, RPTR("Ketuk untuk atur profil"), acx + 32, my + 12, xr - 18 - acx - 32, T().subtext, LVS_F12);
      sArrow(xr, my);
    } break;
    case SR_CAT: {
      const int p = settRA[i];
      char v[40] = "";
      if (p == 1) strlcpy(v, themes[themeIdx].name, sizeof(v));
      else if (p == 2) snprintf(v, sizeof(v), "%dMHz", SPI_OC_OPTIONS[spiOcIdx]);
      else if (p == 3) strlcpy(v, WiFi.status() == WL_CONNECTED ? WiFi.SSID().c_str() : RPTR("Mati"), sizeof(v));
      else if (p == 6) { petCfgLoad(); strlcpy(v, petCfg.on ? (id ? "Aktif" : "On") : (id ? "Mati" : "Off"), sizeof(v)); }
      else if (p == 5) otaVersionLabel(v, sizeof(v));
      nav(settPageName(p), v, T().text);
    } break;
    case SR_FOOT: {
      char vl[16], fb[48]; otaVersionLabel(vl, sizeof(vl)); snprintf(fb, sizeof(fb), "NyxOS %s%s", vl, RP_LIBS_PROFILE == 2 ? "  HI-PERF" : "");
      sText(sList, "Accretion Phone", cx, ry + 12, cw, T().subtext, LVS_F12, 1);
      sText(sList, fb, cx, ry + 28, cw, T().subtext, LVS_F12, 1);
    } break;
    case SR_BRIGHT: {
      sText(sList, RPTR("Kecerahan"), xl, my, cx + 122 - xl, T().text);
      sBri = lv_slider_create(sList);
      lv_obj_set_pos(sBri, cx + 128, my - 2); lv_obj_set_size(sBri, cw - 178, 4);
      lv_obj_remove_flag(sBri, LV_OBJ_FLAG_CLICKABLE);
      lv_slider_set_range(sBri, 10, 255); lv_slider_set_value(sBri, brightness, LV_ANIM_OFF);
      lv_obj_set_style_bg_color(sBri, K(T().surface2), LV_PART_MAIN); lv_obj_set_style_bg_opa(sBri, LV_OPA_COVER, LV_PART_MAIN);
      lv_obj_set_style_bg_color(sBri, K(T().accent), LV_PART_INDICATOR);
      lv_obj_set_style_bg_color(sBri, lv_color_white(), LV_PART_KNOB);
      char bb[8]; snprintf(bb, sizeof(bb), "%d%%", brightness * 100 / 255);
      sBriTx = sText(sList, bb, xr, my, 40, T().subtext, LVS_F12, 2);
    } break;
    case SR_THEME: {
      sText(sList, RPTR("Tema"), xl, ry + 19, 42, T().text);
      const int x0 = cx + 90, st = (cw - 98) / THEME_COUNT;
      for (int k = 0; k < THEME_COUNT; k++) {
        const int tx = x0 + st * k + st / 2, ty = ry + 19;
        lv_obj_t* o = sBox(sList, tx - 8, ty - 8, 16, 16, LV_RADIUS_CIRCLE, themes[k].bg);
        lv_obj_set_style_border_width(o, 1, 0); lv_obj_set_style_border_color(o, K(T().subtext), 0);
        sBox(sList, tx - 3, ty - 3, 7, 7, LV_RADIUS_CIRCLE, themes[k].accent);
        if (k == themeIdx) { lv_obj_t* r = sBox(sList, tx - 11, ty - 11, 22, 22, LV_RADIUS_CIRCLE, 0, 0); lv_obj_set_style_border_width(r, 2, 0); lv_obj_set_style_border_color(r, K(T().accent), 0); }
      }
      sText(sList, themes[themeIdx].name, x0, ry + 40, st * THEME_COUNT, T().subtext, LVS_F12, 1);
    } break;
    case SR_FONT: nav("Font", uiFontNames[uiFontIdx], T().text); break;
    case SR_LANG: nav(RPTR("Bahasa"), langName(uiLang), T().text); break;
    case SR_HOMEEDIT: nav(RPTR("Atur Layar Home"), "", T().text); break;
    case SR_WALL: nav("Wallpaper", "", T().text); break;
    case SR_BACKUP: nav(RPTR("Backup & Restore"), "", T().text); break;
    case SR_ABOUT: { char vl[16]; otaVersionLabel(vl, sizeof(vl)); nav(RPTR("About Phone"), vl, T().text); } break;
    case SR_CLKSTYLE: nav(RPTR("Gaya Jam"), clkStyleName(clkStyle), T().text); break;
    case SR_LOCKSCR: nav(RPTR("Kunci Layar"), lockcredModeLabel(), T().text); break;
    case SR_DEVOPT: nav(RPTR("Opsi Developer"), rpPinBootState == 1 ? LV_SYMBOL_WARNING : "", T().text); break;
    case SR_POWER: nav(RPTR("Daya (Matikan / Mulai Ulang)"), "", T().danger); break;
    case SR_FACTORY:
      if (millis() < settFactArmUntil) sText(sList, RPTR("Ketuk lagi: HAPUS SEMUA"), xl, my, xr - xl, T().danger);
      else nav(RPTR("Reset Pabrik"), "", T().danger);
      break;
    case SR_ROT: sw(RPTR("Rotasi Otomatis"), nullptr, autoRotateEnabled); break;
#if defined(RP_BOARD_ACCRETION_V3)
    case SR_CCGL: sw(id ? "CC meluncur" : "Gliding CC", id ? "Sekali usap" : "One swipe", ccGlideOn()); break;
    case SR_SWIPE: {
      const int m = lvhSwipeModeGet();
      const char* it[4] = {id ? "Tirai" : "Wipe", id ? "Geser" : "Slide", id ? "Instan" : "Instant", id ? "Efek" : "Auto"};
      seg(id ? "Animasi" : "Animation", nullptr, 180, it, 4, m);
    } break;
#endif
    case SR_ICST: { const char* it[3] = {RPTR("Warna"), RPTR("Hitam"), RPTR("Putih")}; seg(RPTR("Gaya Ikon"), nullptr, 150, it, 3, iconStyleGet()); } break;
    case SR_ACCENT: { const char* it[2] = {RPTR("Tema"), "Wallpaper"}; seg(RPTR("Warna Aksen"), nullptr, 150, it, 2, accentModeGet()); } break;
#if RP_LFX_LINK
    case SR_ZOPEN: case SR_ZCLOSE: {
      char v[10]; snprintf(v, sizeof(v), "%d ms", t == SR_ZOPEN ? navCfgOpen : navCfgClose);
      step(t == SR_ZOPEN ? RPTR("Durasi Buka") : RPTR("Durasi Tutup"), RPTR("Kecil = cepat"), 108, v);
    } break;
#endif
    case SR_SPI: {
      char a[8], b[8]; snprintf(a, sizeof(a), "%dMHz", SPI_OC_OPTIONS[0]); snprintf(b, sizeof(b), "%dMHz", SPI_OC_OPTIONS[1]);
      const char* it[2] = {a, b};
      seg("SPI Overclock", spiOcPendingIdx != spiOcIdx ? RPTR("Belum diterapkan") : RPTR("Kecepatan layar"), 108, it, 2, spiOcPendingIdx);
    } break;
    case SR_HWS: { const char* it[3] = {RPTR("Mati"), "Auto", RPTR("Balik")}; seg("Scroll HW", nullptr, 150, it, 3, hwsModeGet()); } break;
    case SR_KBTAP: { char v[8]; snprintf(v, sizeof(v), "%+d", kbTapDy); step(RPTR("Offset ketuk"), "Keyboard (px)", 84, v); } break;
    case SR_KBSIZE: { char v[8]; snprintf(v, sizeof(v), "%d%%", kbSizePct); step(RPTR("Ukuran keyboard"), RPTR("Tinggi tuts (%)"), 84, v); } break;
    case SR_KBSTYLE: {
      const char* it[5] = {id ? "Kaca" : "Glass", id ? "Kotak" : "Square", id ? "Bulat" : "Round", id ? "Garis" : "Outline", id ? "Polos" : "Plain"};
      sText(sList, id ? "Model tombol keyboard" : "Keyboard key style", cx + 14, ry + 14, cw - 28, T().text);
      sSeg(cx + 10, ry + rh - 26, ((cw - 20) / 5) * 5, it, 5, kbStyleGet());
    } break;
    case SR_BLURSCR: sw(id ? "Blur saat scroll" : "Blur while scrolling", id ? "Bisa patah-patah" : "May stutter", rpBlurScroll); break;
    case SR_FXLITE: sw(RPTR("Efek Visual Ringan"), nullptr, rpFxLite); break;
    case SR_HEAPLOG: sw("Heaplog (RAM)", rpHLWanted() != rpHLBootOn() ? RPTR("Setelah restart") : RPTR("Log RAM saat boot"), rpHLWanted()); break;
    case SR_SPIAPPLY: button(RPTR("Terapkan & Mulai Ulang")); break;
    case SR_CONNECT: button(RPTR("Sambungkan")); break;
    case SR_SCAN: sText(sList, wifiScanning ? RPTR("Memindai") : RPTR("Pindai Jaringan"), xl, my, xr - xl - 30, wifiScanning ? T().subtext : T().accent);
      if (wifiScanning) { lv_obj_t* sp = lv_spinner_create(sList); lv_obj_set_size(sp, 18, 18); lv_obj_set_pos(sp, xr - 18, my - 9); lv_obj_remove_flag(sp, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_arc_width(sp, 3, LV_PART_MAIN); lv_obj_set_style_arc_width(sp, 3, LV_PART_INDICATOR); }
      break;
    case SR_NONET: sText(sList, RPTR("Tidak ada jaringan. Ketuk Pindai."), xl, my, xr - xl, T().subtext, LVS_F12); break;
    case SR_NOHIT: sText(sList, RPTR("Tidak ada hasil"), cx, my, cw, T().subtext, LVS_F14, 1); break;
    case SR_WSTAT: {
      const bool on = WiFi.status() == WL_CONNECTED;
      sBox(sList, cx + 18, my - 5, 10, 10, LV_RADIUS_CIRCLE, on ? T().good : T().divider);
      if (on) {
        char sb[32]; const int rs = WiFi.RSSI(); snprintf(sb, sizeof(sb), "%s  %d dBm", RPTR("Terhubung"), rs);
        sTwo(WiFi.SSID().c_str(), sb, cx + 44, my, xr - cx - 66);
        sBars(xr - 14, my + 4, rs > -60 ? 3 : rs > -75 ? 2 : 1);
      } else sTwo(RPTR("Tidak tersambung"), RPTR("Pilih jaringan di bawah"), cx + 44, my, xr - cx - 44);
    } break;
    case SR_WIFI: {
      const int w = settRA[i];
      const bool sel = settSSID == scannedWifis[w].ssid;
      if (sel) sText(sList, LV_SYMBOL_OK, xl - 2, my, 16, T().accent, LVS_F12);
      sText(sList, String(scannedWifis[w].ssid).c_str(), xl + 18, my, xr - xl - 40, sel ? T().accent : T().text);
      sBars(xr - 14, my + 4, scannedWifis[w].rssi > -60 ? 3 : scannedWifis[w].rssi > -75 ? 2 : 1);
    } break;
    case SR_SSID: sText(sList, "SSID", xl, my, 60, T().text);
      sText(sList, settSSID.length() ? settSSID.c_str() : RPTR("Ketuk untuk isi"), xr, my, xr - xl - 70, kbVisible && settFocus == 0 ? T().accent : T().subtext, LVS_F12, 2);
      break;
    case SR_PASS: {
      sText(sList, RPTR("Kata Sandi"), xl, my, 90, T().text);
      char m[20] = ""; const int n = min((int)settPass.length(), 18);
      for (int k = 0; k < n; k++) m[k] = settShowPass ? settPass[k] : '*';
      m[n] = 0;
      sText(sList, n ? m : RPTR("Ketuk untuk isi"), xr - 46, my, xr - 46 - xl - 94, kbVisible && settFocus == 1 ? T().accent : T().subtext, LVS_F12, 2);
      sText(sList, settShowPass ? (id ? RPTR("Tutup") : "Hide") : (id ? RPTR("Lihat") : RPTR("Show")), xr, my, 40, T().accent, LVS_F12, 2);
    } break;
    case SR_MPU: sText(sList, RPTR("Kalibrasi Sensor Gerak"), xl, my, xr - xl - (mpuReady ? 0 : 96), mpuReady ? T().accent : T().subtext);
      if (!mpuReady) sText(sList, RPTR("Tidak terdeteksi"), xr, my, 92, T().subtext, LVS_F12, 2);
      break;
    case SR_TCAL:
#if RP_TOUCH_CAPACITIVE
      sText(sList, RPTR("Kalibrasi Tepi Sentuh"), xl, my, xr - xl, T().text);
#else
      sText(sList, millis() < settTcalArmUntil ? RPTR("Ketuk lagi") : RPTR("Kalibrasi Layar Sentuh"), xl, my, xr - xl, T().danger);
#endif
      break;
  }
}
static void settRows() {
  lv_obj_clean(sList);
  sBri = sBriTx = sHue = sPrev = nullptr;
  // kartu per grup (kaca tembus + garis tepi tipis) dan pemisah antar baris
  for (int i = 0; i < settRowN;) {
    const int g = settRG[i]; int j = i;
    if (g) while (j + 1 < settRowN && settRG[j + 1] == g) j++;
    if (g && settRT[i] != SR_SEARCH && settRT[i] != SR_QUICK) {
      lv_obj_t* c = sBox(sList, 10, settRY[i], SCR_W - 20, settRY[j] + settRH[j] - settRY[i], 14, T().surface, 215);
      lv_obj_set_style_border_width(c, 1, 0); lv_obj_set_style_border_color(c, lv_color_white(), 0); lv_obj_set_style_border_opa(c, 28, 0);
      for (int k = i; k < j; k++) {
        const int lx = settHasChip(settRT[k]) ? 54 : 24;
        sBox(sList, lx, settRY[k] + settRH[k], SCR_W - 10 - lx, 1, 0, T().divider);
      }
    }
    i = j + 1;
  }
  for (int i = 0; i < settRowN; i++) sRow(i);
}
static void onSettKb(lv_event_t* e) {
  const lv_event_code_t c = lv_event_get_code(e);
  if (c == LV_EVENT_VALUE_CHANGED) { if (kbTarget) *kbTarget = lv_textarea_get_text(sTa); }
  else if (c == LV_EVENT_READY || c == LV_EVENT_CANCEL) { kbVisible = false; kbTarget = nullptr; settFocus = -1; }
}
static void settKbSync() {
  if (!kbVisible || !kbTarget) { if (!lv_obj_has_flag(sKb, LV_OBJ_FLAG_HIDDEN)) { lv_obj_add_flag(sKb, LV_OBJ_FLAG_HIDDEN); sKbFor = nullptr; } return; }
  if (sKbFor != kbTarget) {
    sKbFor = kbTarget;
    lv_obj_remove_event_cb(sTa, onSettKb);
    lv_textarea_set_text(sTa, kbTarget->c_str());
    lv_obj_add_event_cb(sTa, onSettKb, LV_EVENT_VALUE_CHANGED, NULL);
  }
  lv_obj_set_pos(sKb, 0, kbY()); lv_obj_set_size(sKb, SCR_W, SCR_H - kbY());
  const int st = kbStyleGet();   // model tombol, sama seperti di Catatan
  lv_obj_set_style_radius(sKb, st == 1 ? 0 : (st == 2 ? LV_RADIUS_CIRCLE : 8), LV_PART_ITEMS);
  lv_obj_set_style_border_width(sKb, st == 3 ? 2 : 0, LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(sKb, st >= 3 ? LV_OPA_TRANSP : LV_OPA_COVER, LV_PART_ITEMS);
  lv_obj_remove_flag(sKb, LV_OBJ_FLAG_HIDDEN);
}
static uint32_t settSig() {
  uint32_t h = 2166136261u;
  auto mix = [&h](uint32_t v) { h = (h ^ v) * 16777619u; };
  auto str = [&mix](const String& s) { mix(s.length()); for (unsigned i = 0; i < s.length(); i++) mix((uint8_t)s[i]); };
  mix(settPage); mix(settTotalH); mix(settRowN); mix(themeIdx); mix(T().accent); mix(uiLang); mix(wallpaperReady);
  mix(WiFi.status()); mix(scannedWifiNum); mix(wifiScanning); mix(autoRotateEnabled); mix(settShowPass);
  mix(kbVisible); mix(settFocus); mix(kbStyleGet()); mix(millis() < settFactArmUntil); mix(millis() < settTcalArmUntil);
  str(settQuery); str(settSSID); str(settPass);
  return h;
}
static void settFree() {
  if (sBgBuf) { lv_image_cache_drop(&sBgDsc); heap_caps_free(sBgBuf); sBgBuf = nullptr; }
  for (auto& ic : sIcon) if (ic.buf) { lv_image_cache_drop(&ic.d); heap_caps_free(ic.buf); ic.buf = nullptr; }
  if (sPrevBuf) { lv_image_cache_drop(&sPrevDsc); heap_caps_free(sPrevBuf); sPrevBuf = nullptr; }
  if (sAvaBuf) { lv_image_cache_drop(&sAvaDsc); heap_caps_free(sAvaBuf); sAvaBuf = nullptr; }
  sKbFor = nullptr; sDrag = -1; sTap = sDragged = sDragEnd = false;
}
static void settSync(bool force = false) {
  if (!sList) return;
  if (settJumpCode) {   // dari tahan-lama tile Control Center
    settQuery = ""; settScroll = 0;
    settPage = settJumpCode == 1 ? 3 : (settJumpCode == 2 || settJumpCode == 3) ? 1 : 4;
    settJumpCode = 0;
  }
  if (wifiScanning) checkWifiScanComplete();
  settBuildLayout();
  const uint32_t sig = settSig();
  if (!force && sig == sSig) {
    if (millis() - sBgMs > 5000) settPaintBg();
    return;
  }
  sSig = sig;
  const int top = settAreaTop(), vis = settAreaBot() - top;
  const int h = max(settTotalH, vis);
  lv_obj_set_size(sSc, SCR_W, vis);
  lv_obj_set_size(sList, SCR_W, h);
  if (kbVisible) {   // kolom yang sedang diisi tetap di atas keyboard
    const int want = settFocus == 2 ? SR_SEARCH : settFocus == 0 ? SR_SSID : SR_PASS;
    for (int i = 0; i < settRowN; i++) if (settRT[i] == want) {
      const int bottom = settRY[i] + settRH[i] + 10;
      if (bottom - (int)settScroll > vis) settScroll = bottom - vis;
    }
  }
  settScroll = constrain(settScroll, 0.0f, settMaxScroll());
  settRows();
  settKbSync();
  lv_obj_update_layout(sSc);
  lv_obj_scroll_to_y(sSc, (int)settScroll, LV_ANIM_OFF);
  settPaintBg();
}
static void onSettScroll(lv_event_t* e) {
  if (lv_event_get_code(e) == LV_EVENT_SCROLL_BEGIN) { lv_obj_add_flag(sHi, LV_OBJ_FLAG_HIDDEN); return; }
  settScroll = constrain((float)lv_obj_get_scroll_y(sSc), 0.0f, settMaxScroll());
}
// hanya mencatat; aksinya dijalankan settRun() di luar lv_timer_handler
static void onSettList(lv_event_t* e) {
  const lv_event_code_t code = lv_event_get_code(e);
  lv_point_t p; lv_indev_get_point(lv_indev_active(), &p);
  lv_area_t a; lv_obj_get_coords(sList, &a);
  const int cy = p.y - a.y1;
  if (code == LV_EVENT_PRESSED) {
    sDragged = false;
    const int r = settRowOf(cy);
    if (r < 0) return;
    if (settRT[r] == SR_BRIGHT || (settRT[r] == SR_PETHUE && p.x >= 74)) {
      sDrag = settRT[r]; sDragX = p.x; sDragged = true;
      lv_obj_remove_flag(sSc, LV_OBJ_FLAG_SCROLLABLE);
    } else if (settPressable(settRT[r])) {
      lv_obj_set_pos(sHi, 13, settRY[r] + 1);
      lv_obj_set_size(sHi, SCR_W - 26, settRH[r] - 2);
      lv_obj_remove_flag(sHi, LV_OBJ_FLAG_HIDDEN);
    }
  } else if (code == LV_EVENT_PRESSING) {
    if (sDrag >= 0) sDragX = p.x;
  } else if (code == LV_EVENT_CLICKED) {
    if (!sDragged) { sTapX = p.x; sTapY = cy; sTap = true; }
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    lv_obj_add_flag(sHi, LV_OBJ_FLAG_HIDDEN);
    if (sDrag >= 0) { sDragEnd = true; lv_obj_add_flag(sSc, LV_OBJ_FLAG_SCROLLABLE); }
  }
}
static void buildSett() {
  sSig = 0; sDrag = -1; sTap = sDragged = sDragEnd = false;
  lv_obj_set_style_bg_color(scr, lvh::C(T().bg), 0);
  sBgBuf = (uint8_t*)heap_caps_malloc((size_t)SCR_W * SCR_H * 2, MALLOC_CAP_SPIRAM);
  sBg = lv_image_create(scr);
  if (sBgBuf) {
    memset(sBgBuf, 0, (size_t)SCR_W * SCR_H * 2);
    lvh::setDsc(sBgDsc, sBgBuf, SCR_W, SCR_H, LV_COLOR_FORMAT_RGB565);
    lv_image_set_src(sBg, &sBgDsc);
  }
  sSc = lv_obj_create(scr);
  lv_obj_remove_style_all(sSc);
  lv_obj_set_pos(sSc, 0, settAreaTop());
  lv_obj_set_size(sSc, SCR_W, settAreaBot() - settAreaTop());
  lv_obj_set_scroll_dir(sSc, LV_DIR_VER);
  lv_obj_remove_flag(sSc, LV_OBJ_FLAG_SCROLL_ELASTIC);
  lv_obj_set_style_width(sSc, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_pad_right(sSc, 2, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(sSc, LV_OPA_COVER, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(sSc, lvh::C(T().accent), LV_PART_SCROLLBAR);
  lv_obj_add_event_cb(sSc, onSettScroll, LV_EVENT_SCROLL_BEGIN, NULL);
  lv_obj_add_event_cb(sSc, onSettScroll, LV_EVENT_SCROLL, NULL);
  sList = lv_obj_create(sSc);
  lv_obj_remove_style_all(sList);
  lv_obj_remove_flag(sList, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(sList, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(sList, onSettList, LV_EVENT_ALL, NULL);
  sHi = lv_obj_create(sSc);
  lv_obj_remove_style_all(sHi);
  lv_obj_set_style_radius(sHi, 9, 0);
  lv_obj_set_style_bg_color(sHi, lvh::C(T().text), 0);
  lv_obj_set_style_bg_opa(sHi, 34, 0);
  lv_obj_remove_flag(sHi, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(sHi, LV_OBJ_FLAG_HIDDEN);
  sTa = lv_textarea_create(scr);
  lv_textarea_set_one_line(sTa, true);
  lv_textarea_set_max_length(sTa, 63);
  lv_obj_add_flag(sTa, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(sTa, onSettKb, LV_EVENT_VALUE_CHANGED, NULL);
  sKb = lv_keyboard_create(scr);
  lv_obj_set_align(sKb, LV_ALIGN_TOP_LEFT);
  lv_keyboard_set_textarea(sKb, sTa);
  lvh::kbBig(sKb);
  lv_obj_add_event_cb(sKb, onSettKb, LV_EVENT_READY, NULL);
  lv_obj_add_event_cb(sKb, onSettKb, LV_EVENT_CANCEL, NULL);
  lv_obj_add_flag(sKb, LV_OBJ_FLAG_HIDDEN);
  settSync(true);
}
// sentuhan di luar daftar: keyboard dan tombol Kembali
static void settTouch(bool touched, int tx, int ty) {
  const bool isNew = touched && !sTouchWas;
  sTouchWas = touched;
  if (!isNew) return;
  if (kbVisible) {
    if (ty < kbY() - 2) { kbVisible = false; kbTarget = nullptr; settFocus = -1; lv_indev_wait_release(lvh::indev); }
  } else if (isBack(tx, ty)) { backReq = true; lv_indev_wait_release(lvh::indev); }
}
static void settRun() {
  if (curScreen() != SCR_SETTINGS) return;
  bool force = false;
  if (sDrag >= 0) {
    if (sDrag == SR_BRIGHT) settSetBrightnessFromX(sDragX); else petHueFromX(sDragX);
    if (sBri) {
      lv_slider_set_value(sBri, brightness, LV_ANIM_OFF);
      char bb[8]; snprintf(bb, sizeof(bb), "%d%%", brightness * 100 / 255);
      if (strcmp(lv_label_get_text(sBriTx), bb)) lv_label_set_text(sBriTx, bb);
    }
    if (sDrag == SR_PETHUE) sHuePos();
    if (sDragEnd) { const bool hue = sDrag == SR_PETHUE; if (hue) petCfgSave(); sDrag = -1; sDragEnd = false; force = hue; }
  }
  if (sTap) {
    sTap = false; force = true;
    settBuildLayout();
    settTap(sTapX, sTapY + settAreaTop() - (int)settScroll);
    if (curScreen() != SCR_SETTINGS) return;   // pindah ke sub-layar
    if (clkPickOpen || clkEditOpen) { settOld = true; settFromLv = true; drop(); needRedraw = true; return; }
  }
  settSync(force);
  if (sPrev && millis() - sAnimMs >= 60) {   // pratinjau Pet bergerak
    sAnimMs = millis();
    for (int i = 0; i < settRowN; i++)
      if (settRT[i] == SR_PETPREV && settRY[i] + settRH[i] > settScroll) sPetPreview(settRY[i], settRH[i]);
  }
}
'''
P = pathlib.Path("firmware/phone")
files = {n: (P / n).read_text(encoding="utf-8") for n in ("lvtools.h", "phone.ino", "lv_conf_phone.h")}
if "LVSETT_V4" in files["lvtools.h"]:
    sys.exit("LVSETT_V4 sudah terpasang.")

def rep(name, old, new):
    n = files[name].count(old)
    if n != 1: sys.exit("GAGAL: %s: ditemukan %d kali: %r" % (name, n, old[:70]))
    files[name] = files[name].replace(old, new)

def cut(name, start, end, new):
    t = files[name]
    a, b = t.find(start), t.find(end)
    if a < 0 or b <= a: sys.exit("GAGAL: %s: blok tidak ditemukan: %r" % (name, start))
    files[name] = t[:a] + new + t[b:]

h = "lvtools.h"
cut(h, "static int settTab = 0;", "static void build() {\n  builtW", BLOCK)
rep(h, "static lv_obj_t *calcOut, *calcPrev, *calcPad;", "static lv_obj_t *calcOut, *calcPrev, *calcPad;\nstatic void settFree();")
rep(h, "  if (builtFor == SCR_SETTINGS) return;\n", "  if (builtFor == SCR_SETTINGS) { settSync(); return; }\n")
rep(h, "  lv_obj_delete(scr);\n  scr = nullptr; lvtOpen = false;\n",
       "  lv_obj_delete(scr);\n  scr = nullptr; lvtOpen = false;\n  sList = sSc = sBg = sHi = nullptr; settFree();\n")
# sentuhan Setting + gambar ulang panel setelah overlay/toast hilang
rep(h, "  lvh::tDown = touched;\n  if (touched) { lvh::tX = tx; lvh::tY = ty; }\n",
       "  lvh::tDown = touched;\n  if (touched) { lvh::tX = tx; lvh::tY = ty; }\n"
       "  if (lvt::builtFor == SCR_SETTINGS) { if (resumed) lvt::sTouchWas = touched; lvt::settTouch(touched, tx, ty); }\n"
       "  { static bool wasPlain = true; if (plain && !wasPlain) lvhPanelDirty = true; wasPlain = plain; }\n")
rep(h, "const int limit = lvt::builtFor == SCR_NOTEPAD ? SCR_H - lvh::kbBigH(SCR_H) : SCR_H - 16;",
       "const int limit = lvt::builtFor == SCR_NOTEPAD ? SCR_H - lvh::kbBigH(SCR_H) : (lvt::builtFor == SCR_SETTINGS && kbVisible) ? kbY() : SCR_H - 16;")

rep("lv_conf_phone.h", "#define LV_FONT_MONTSERRAT_14 1\n", "#define LV_FONT_MONTSERRAT_12 1\n#define LV_FONT_MONTSERRAT_14 1\n")
m = "phone.ino"
rep(m, "SR_PETRESET /* PET_SETT_V1 */ };", "SR_PETRESET /* PET_SETT_V1 */, SR_KBSTYLE };")
rep(m, "SADD(SR_KBSIZE,38);", "SADD(SR_KBSIZE,38); SADD(SR_KBSTYLE,52);")
rep(m, '    case SR_ABOUT:    return "about tentang', '    case SR_KBSTYLE:  return "keyboard model tombol gaya key style";\n    case SR_ABOUT:    return "about tentang')
rep(m, "    case SR_KBSIZE: {   // KB_SIZE_V1\n      int sw=84", "    case SR_KBSTYLE: {\n      const int seg=(cw-20)/5, k=(x-cx-10)/seg;\n      if(x>=cx+10 && k<5){ kbStyleSet(k); needRedraw=true; }\n      } break;\n    case SR_KBSIZE: {   // KB_SIZE_V1\n      int sw=84")
rep(m, "int cx=10, cw=SCR_W-20; int x0=cx+110, x1=cx+cw-50;", "int cx=10, cw=SCR_W-20; int x0=cx+128, x1=cx+cw-50;")
rep(m, "int x0=cx+72, step=(cw-84)/THEME_COUNT;\n      int t=(x-x0)/step;", "int x0=cx+90, step=(cw-98)/THEME_COUNT;\n      int t=(x-x0)/step;")
rep(m, "  if(settJumpCode) settOld=true;\n", "")
rep(m, "(curScreen()==SCR_SETTINGS && !settOld && !settJumpCode)) && !locked && lvtUse()){",
       "(curScreen()==SCR_SETTINGS && !settOld)) && !locked && lvtUse()){")
rep(m, "  lvtTick();   // LVTOOLS_V2\n",
       "  lvtTick();   // LVTOOLS_V2\n  if(settOld && !clkPickOpen && !clkEditOpen){ settOld=false; settFromLv=false; needRedraw=true; }   // LVSETT_V4: overlay jam ditutup\n")

for n, t in files.items():
    (P / n).write_text(t, encoding="utf-8")
log = pathlib.Path("CHANGELOG-accretion-v3.md")
t = log.read_text(encoding="utf-8")
i = t.find("\n## ")
entry = ("\n## Setting penuh di LVGL (LVSETT_V4)\n\n"
         "- Semua halaman Setting (termasuk Pet, Kinerja, Wi-Fi, Sensor & Layar, Cari) memakai widget dan font halus LVGL dengan susunan tampilan lama.\n"
         "- Pemilih gaya jam dan editor jam tetap memakai layar lama.\n")
log.write_text(t[:i] + entry + t[i:] if i >= 0 else t + entry, encoding="utf-8")
print("LVSETT_V4 terpasang.")

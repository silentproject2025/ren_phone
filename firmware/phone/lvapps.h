// lvapps.h -- LVAPPS_V1: tampilan LVGL Musik, File, Cuaca, Baterai. Hanya bergantung pada LVGL + lvapps_model.h
// (bisa dirender di PC). Tombol hanya mencatat aksi; dijalankan di luar lv_timer_handler.
#pragma once
#include <stdio.h>
#include <string.h>
#include "lvapps_model.h"
namespace lva {
struct Th { lv_color_t bg, surface, surface2, accent, ink, text, sub, good, danger; bool en; };
static Th th;
static int act = LVA_NONE, arg = 0;
static const int PAGE = 40;
static const char* L(const char* id, const char* en) { return th.en ? en : id; }

static void onAct(lv_event_t* e) { const uint32_t v = (uint32_t)(uintptr_t)lv_event_get_user_data(e); act = v & 0xFF; arg = (int)(v >> 8); }
static void bind(lv_obj_t* o, int a, int n = 0) { lv_obj_add_event_cb(o, onAct, LV_EVENT_CLICKED, (void*)(uintptr_t)(a | (n << 8))); }

static lv_obj_t* box(lv_obj_t* p, int w, int h) {
  lv_obj_t* o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, w, h);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  return o;
}
static void fill(lv_obj_t* o, lv_color_t c, int r) {
  lv_obj_set_style_bg_color(o, c, 0); lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0); lv_obj_set_style_radius(o, r, 0);
}
static void grad(lv_obj_t* o, lv_color_t c, lv_part_t part = LV_PART_MAIN) {   // terang di atas, gelap di bawah
  lv_obj_set_style_bg_color(o, lv_color_mix(lv_color_white(), c, 60), part);
  lv_obj_set_style_bg_grad_color(o, lv_color_mix(lv_color_black(), c, 50), part);
  lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_VER, part);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, part);
}
static lv_obj_t* card(lv_obj_t* p, int w, int h) { lv_obj_t* o = box(p, w, h); fill(o, th.surface, 18); return o; }
static lv_obj_t* text(lv_obj_t* p, const char* t, lv_color_t c, const lv_font_t* f = &lv_font_montserrat_14) {
  lv_obj_t* l = lv_label_create(p);
  lv_label_set_text(l, t);
  lv_obj_set_style_text_color(l, c, 0);
  lv_obj_set_style_text_font(l, f, 0);
  return l;
}
static lv_obj_t* roundBtn(lv_obj_t* p, const char* sym, int d, bool primary, int a) {
  lv_obj_t* b = box(p, d, d);
  fill(b, th.surface2, LV_RADIUS_CIRCLE);
  if (primary) grad(b, th.accent);
  lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_transform_width(b, -2, LV_STATE_PRESSED);
  lv_obj_set_style_transform_height(b, -2, LV_STATE_PRESSED);
  lv_obj_center(text(b, sym, primary ? th.ink : th.text, d >= 50 ? &lv_font_montserrat_20 : &lv_font_montserrat_14));
  bind(b, a);
  return b;
}
static lv_obj_t* pill(lv_obj_t* p, const char* t, int w, int a, int n = 0) {
  lv_obj_t* b = box(p, w, 38);
  fill(b, th.surface2, 19);
  lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_color(b, lv_color_mix(th.accent, th.surface2, 90), LV_STATE_PRESSED);
  lv_obj_center(text(b, t, th.text));
  bind(b, a, n);
  return b;
}
static void header(lv_obj_t* scr, const char* title, const char* rightSym, int rightAct) {
  lv_obj_set_pos(roundBtn(scr, LV_SYMBOL_LEFT, 34, false, LVA_BACK), 8, 6);
  lv_obj_t* t = text(scr, title, th.text, &lv_font_montserrat_20);
  lv_obj_set_width(t, lv_obj_get_width(scr) - 100);
  lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
  lv_obj_set_pos(t, 50, 12);
  if (rightSym) lv_obj_align(roundBtn(scr, rightSym, 34, false, rightAct), LV_ALIGN_TOP_RIGHT, -8, 6);
}
static lv_obj_t* column(lv_obj_t* scr, int top) {
  lv_obj_t* c = lv_obj_create(scr);
  lv_obj_remove_style_all(c);
  lv_obj_set_pos(c, 0, top);
  lv_obj_set_size(c, lv_obj_get_width(scr), lv_obj_get_height(scr) - top);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(c, 8, 0);
  lv_obj_set_style_pad_bottom(c, 14, 0);
  lv_obj_set_scroll_dir(c, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(c, LV_SCROLLBAR_MODE_OFF);
  return c;
}

// ---------------- MUSIK ----------------
static lv_obj_t *mCover, *mTitle, *mTime, *mBar, *mPlay, *mVol;
static void onVol(lv_event_t* e) {
  arg = (int)lv_slider_get_value(mVol);
  act = lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED ? LVA_VOL : LVA_VOL_END;
}
static void thick(lv_obj_t* o, int h) {
  lv_obj_set_height(o, h);
  lv_obj_set_style_radius(o, h / 2, LV_PART_MAIN);
  lv_obj_set_style_radius(o, h / 2, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(o, th.surface2, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, LV_PART_MAIN);
  grad(o, th.accent, LV_PART_INDICATOR);
}
static void musicUpdate(const LvaMusic& m) {
  if (strcmp(lv_label_get_text(mTitle), m.title)) lv_label_set_text(mTitle, m.title);
  const char* t = m.loaded ? m.time : "0:00 / 0:00";
  if (strcmp(lv_label_get_text(mTime), t)) lv_label_set_text(mTime, t);
  lv_bar_set_value(mBar, m.progress, LV_ANIM_OFF);
  lv_obj_t* l = lv_obj_get_child(mPlay, 0);
  const char* s = m.playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY;
  if (strcmp(lv_label_get_text(l), s)) lv_label_set_text(l, s);
  if (!lv_slider_is_dragged(mVol) && lv_slider_get_value(mVol) != m.volume) lv_slider_set_value(mVol, m.volume, LV_ANIM_OFF);
}
// cover boleh NULL (tampil ikon not)
static void musicBuild(lv_obj_t* scr, const LvaMusic& m, const lv_image_dsc_t* cover) {
  const int W = lv_obj_get_width(scr), H = lv_obj_get_height(scr);
  const bool land = W > H;
  header(scr, L("Musik", "Music"), LV_SYMBOL_LIST, LVA_LIST);
  const int cs = 170;   // sama dgn ukuran buffer cover
  mCover = card(scr, cs, cs);
  lv_obj_set_style_radius(mCover, 28, 0);
  lv_obj_set_style_clip_corner(mCover, true, 0);
  lv_obj_set_style_shadow_width(mCover, 28, 0);
  lv_obj_set_style_shadow_color(mCover, th.accent, 0);
  lv_obj_set_style_shadow_opa(mCover, 90, 0);
  lv_obj_set_pos(mCover, land ? 20 : (W - cs) / 2, land ? 62 : 50);
  if (cover) { lv_obj_t* i = lv_image_create(mCover); lv_image_set_src(i, cover); lv_obj_center(i); }
  else { grad(mCover, th.accent); lv_obj_center(text(mCover, LV_SYMBOL_AUDIO, th.ink, &lv_font_montserrat_32)); }
  const int x = land ? cs + 40 : 20, w = W - x - 20, y = land ? 58 : 232;
  mTitle = text(scr, m.title, th.text, &lv_font_montserrat_20);
  lv_obj_set_size(mTitle, w, 24);
  lv_label_set_long_mode(mTitle, LV_LABEL_LONG_SCROLL_CIRCULAR);
  lv_obj_set_style_text_align(mTitle, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(mTitle, x, y);
  mBar = lv_bar_create(scr);
  lv_obj_set_width(mBar, w); thick(mBar, 10);
  lv_bar_set_range(mBar, 0, 1000);
  lv_obj_set_pos(mBar, x, y + 34);
  mTime = text(scr, "", th.sub);
  lv_obj_set_width(mTime, w);
  lv_obj_set_style_text_align(mTime, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(mTime, x, y + 50);
  const int cx = x + w / 2, by = y + 74;
  lv_obj_set_pos(roundBtn(scr, LV_SYMBOL_PREV, 50, false, LVA_PREV), cx - 96, by + 9);
  mPlay = roundBtn(scr, LV_SYMBOL_PLAY, 68, true, LVA_PLAY);
  lv_obj_set_pos(mPlay, cx - 34, by);
  lv_obj_set_pos(roundBtn(scr, LV_SYMBOL_NEXT, 50, false, LVA_NEXT), cx + 46, by + 9);
  mVol = lv_slider_create(scr);
  lv_obj_set_width(mVol, w - 40); thick(mVol, 22);
  lv_slider_set_range(mVol, 0, 127);
  lv_obj_set_style_bg_color(mVol, lv_color_white(), LV_PART_KNOB);
  lv_obj_set_style_pad_all(mVol, 2, LV_PART_KNOB);
  lv_obj_set_pos(mVol, x + 30, by + 86);
  lv_obj_set_pos(text(scr, LV_SYMBOL_VOLUME_MID, th.sub), x, by + 89);
  lv_obj_add_event_cb(mVol, onVol, LV_EVENT_VALUE_CHANGED, NULL);
  lv_obj_add_event_cb(mVol, onVol, LV_EVENT_RELEASED, NULL);
  const int bx = 20, bw = land ? (cs - 8) / 2 : (W - 48) / 2;
  lv_obj_set_pos(pill(scr, "Online", bw, LVA_ONLINE), bx, H - 48);
  lv_obj_set_pos(pill(scr, land ? L("Lainnya", "More") : L("Lirik, EQ, BT", "Lyrics, EQ, BT"), bw, LVA_MORE), bx + bw + 8, H - 48);
  musicUpdate(m);
}

// ---------------- CUACA ----------------
static void dot(lv_obj_t* p, int x, int y, int w, int h, lv_color_t c) { lv_obj_t* o = box(p, w, h); fill(o, c, LV_RADIUS_CIRCLE); lv_obj_set_pos(o, x, y); }
static void wxIcon(lv_obj_t* p, int code, int isDay, int s) {   // digambar dari bentuk, dalam kotak s x s
  const lv_color_t sun = lv_color_hex(isDay ? 0xFFC83D : 0xC9D4FF), cl = lv_color_hex(0xDCE3F5), rn = lv_color_hex(0x4DA8FF);
  if (code <= 1) { dot(p, s / 5, s / 5, s * 3 / 5, s * 3 / 5, sun); return; }
  if (code == 2) dot(p, s * 2 / 5, 0, s / 2, s / 2, sun);
  dot(p, s / 8, s * 3 / 8, s * 3 / 8, s * 3 / 8, cl);
  dot(p, s * 5 / 16, s / 5, s / 2, s / 2, cl);
  dot(p, s / 8, s / 2, s * 3 / 4, s / 4 + 1, cl);
  if (code >= 51) for (int i = 0; i < 3; i++) dot(p, s / 4 + i * s / 5, s * 13 / 16, s / 14 + 1, s / 6 + 1, rn);
}
static lv_obj_t* icon(lv_obj_t* p, int code, int isDay, int s) { lv_obj_t* o = box(p, s, s); wxIcon(o, code, isDay, s); return o; }
static void weatherBuild(lv_obj_t* scr, const LvaWeather& w) {
  const int W = lv_obj_get_width(scr), cw = W - 20;
  header(scr, w.city[0] ? w.city : L("Cuaca", "Weather"), LV_SYMBOL_EDIT, LVA_CITY);
  lv_obj_t* col = column(scr, 46);
  char b[64];
  if (!w.valid) {
    lv_obj_t* c = card(col, cw, 150);
    lv_obj_align(text(c, w.status, th.sub), LV_ALIGN_CENTER, 0, -20);
    lv_obj_align(pill(c, L("Muat ulang", "Reload"), 150, LVA_REFRESH), LV_ALIGN_CENTER, 0, 30);
    return;
  }
  lv_obj_t* hero = card(col, cw, 150);
  grad(hero, lv_color_hex(w.isDay ? 0x2F6FE0 : 0x2B3270));
  const lv_color_t white = lv_color_white(), soft = lv_color_hex(0xDCE6FF);
  snprintf(b, sizeof(b), "%d\xC2\xB0", (int)(w.temp + (w.temp < 0 ? -0.5f : 0.5f)));
  lv_obj_set_pos(text(hero, b, white, &lv_font_montserrat_32), 18, 18);
  lv_obj_set_pos(text(hero, w.desc, white, &lv_font_montserrat_20), 18, 62);
  snprintf(b, sizeof(b), L("Terasa %d\xC2\xB0", "Feels %d\xC2\xB0"), (int)w.feels);
  lv_obj_set_pos(text(hero, b, soft), 18, 94);
  snprintf(b, sizeof(b), L("Tertinggi %d\xC2\xB0  Terendah %d\xC2\xB0", "High %d\xC2\xB0  Low %d\xC2\xB0"), (int)w.tmax, (int)w.tmin);
  lv_obj_set_pos(text(hero, b, soft), 18, 116);
  lv_obj_align(icon(hero, w.code, w.isDay, 88), LV_ALIGN_TOP_RIGHT, -18, 16);

  lv_obj_t* row = box(col, cw, 62);
  const char* nm[3] = { L("Lembap", "Humidity"), L("Angin", "Wind"), L("Hujan", "Rain") };
  for (int i = 0; i < 3; i++) {
    const int tw = (cw - 16) / 3;
    lv_obj_t* c = card(row, tw, 62);
    lv_obj_set_pos(c, i * (tw + 8), 0);
    if (i == 1) snprintf(b, sizeof(b), "%d km/h", (int)w.wind); else snprintf(b, sizeof(b), "%d%%", i ? w.rain : w.hum);
    lv_obj_align(text(c, nm[i], th.sub), LV_ALIGN_TOP_MID, 0, 9);
    lv_obj_align(text(c, b, th.text, &lv_font_montserrat_20), LV_ALIGN_BOTTOM_MID, 0, -8);
  }
  if (w.hn > 0) {
    lv_obj_t* h = card(col, cw, 100);
    lv_obj_add_flag(h, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    lv_obj_set_scroll_dir(h, LV_DIR_HOR);
    lv_obj_set_scrollbar_mode(h, LV_SCROLLBAR_MODE_OFF);
    for (int i = 0; i < w.hn && i < 24; i++) {
      const int x = 8 + i * 50;
      snprintf(b, sizeof(b), "%02d", w.hh[i]);
      lv_obj_set_pos(text(h, b, th.sub), x + 12, 10);
      lv_obj_set_pos(icon(h, w.hc[i], w.hh[i] >= 6 && w.hh[i] < 18, 30), x + 6, 34);
      snprintf(b, sizeof(b), "%d\xC2\xB0", w.ht[i]);
      lv_obj_set_pos(text(h, b, th.text), x + 12, 72);
    }
  }
  if (w.dn > 0) {
    lv_obj_t* d = card(col, cw, w.dn * 40 + 12);
    for (int i = 0; i < w.dn && i < 5; i++) {
      const int y = 6 + i * 40;
      lv_obj_set_pos(text(d, w.dname[i], th.text), 14, y + 12);
      lv_obj_set_pos(icon(d, w.dcode[i], 1, 28), 96, y + 6);
      snprintf(b, sizeof(b), "%d%%", w.drain[i]);
      lv_obj_set_pos(text(d, b, lv_color_hex(0x4DA8FF)), 134, y + 12);
      snprintf(b, sizeof(b), "%d\xC2\xB0 / %d\xC2\xB0", (int)w.dmax[i], (int)w.dmin[i]);
      lv_obj_align(text(d, b, th.text), LV_ALIGN_TOP_RIGHT, -14, y + 12);
    }
  }
}

// ---------------- BATERAI ----------------
static lv_obj_t *bArc, *bPct, *bState, *bVal[6];
static void battUpdate(const LvaBatt& v) {
  const lv_color_t c = !v.ok ? th.sub : v.charging ? th.good : v.soc <= 15 ? th.danger : v.soc <= 35 ? lv_color_hex(0xFFA726) : th.good;
  lv_arc_set_value(bArc, v.ok ? v.soc : 0);
  lv_obj_set_style_arc_color(bArc, c, LV_PART_INDICATOR);
  lv_label_set_text_fmt(bPct, "%d%%", v.ok ? v.soc : 0);
  lv_label_set_text_fmt(bState, "%s%s", v.charging ? LV_SYMBOL_CHARGE " " : "", v.state);
  lv_obj_set_style_text_color(bState, c, 0);
  char b[6][20];
  snprintf(b[0], 20, "%.2f V", v.volt);
  snprintf(b[1], 20, "%d mA", (int)(v.ma < 0 ? -v.ma : v.ma));
  snprintf(b[2], 20, "%.2f W", (v.mw < 0 ? -v.mw : v.mw) / 1000.0f);
  snprintf(b[3], 20, "%d mAh", (int)v.capMah);
  snprintf(b[4], 20, "%d / %d", (int)v.mahOut, (int)v.mahIn);
  snprintf(b[5], 20, "%.1f", v.cycles);
  for (int i = 0; i < 6; i++) lv_label_set_text(bVal[i], v.ok ? b[i] : "-");
}
static void battBuild(lv_obj_t* scr, const LvaBatt& v) {
  const int W = lv_obj_get_width(scr), cw = W - 20;
  header(scr, L("Baterai", "Battery"), nullptr, 0);
  lv_obj_t* col = column(scr, 46);
  lv_obj_t* top = card(col, cw, 206);
  bArc = lv_arc_create(top);
  lv_obj_set_size(bArc, 184, 184);
  lv_obj_align(bArc, LV_ALIGN_CENTER, 0, 0);
  lv_arc_set_rotation(bArc, 135); lv_arc_set_bg_angles(bArc, 0, 270); lv_arc_set_range(bArc, 0, 100);
  lv_obj_remove_style(bArc, NULL, LV_PART_KNOB);
  lv_obj_remove_flag(bArc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(bArc, 20, LV_PART_MAIN); lv_obj_set_style_arc_width(bArc, 20, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(bArc, th.surface2, LV_PART_MAIN);
  bPct = text(bArc, "", th.text, &lv_font_montserrat_32);
  lv_obj_align(bPct, LV_ALIGN_CENTER, 0, -8);
  bState = text(bArc, "", th.sub);
  lv_obj_align(bState, LV_ALIGN_CENTER, 0, 24);
  const char* nm[6] = { L("Tegangan", "Voltage"), L("Arus", "Current"), L("Daya", "Power"), L("Kapasitas", "Capacity"), L("Keluar / masuk", "Out / in"), L("Siklus", "Cycles") };
  lv_obj_t* grid = box(col, cw, 3 * 66 - 8);
  const int tw = (cw - 8) / 2;
  for (int i = 0; i < 6; i++) {
    lv_obj_t* c = card(grid, tw, 58);
    lv_obj_set_pos(c, (i % 2) * (tw + 8), (i / 2) * 66);
    lv_obj_set_pos(text(c, nm[i], th.sub), 14, 8);
    bVal[i] = text(c, "-", th.text, &lv_font_montserrat_20);
    lv_obj_set_pos(bVal[i], 14, 28);
  }
  pill(col, L("Grafik dan setelan", "Graphs and settings"), cw, LVA_MORE);
  battUpdate(v);
}

// ---------------- FILE ----------------
static bool extIs(const char* n, const char* list) {   // list: ".jpg.png."
  const char* d = strrchr(n, '.'); if (!d) return false;
  char k[12]; int i = 0;
  for (; d[i] && i < 9; i++) k[i] = (d[i] >= 'A' && d[i] <= 'Z') ? d[i] + 32 : d[i];
  k[i] = '.'; k[i + 1] = 0;
  return strstr(list, k) != nullptr;
}
static void filesBuild(lv_obj_t* scr, const LvaFiles& f) {
  const int W = lv_obj_get_width(scr), cw = W - 20;
  const bool root = !strcmp(f.cwd, "/");
  const char* nm = strrchr(f.cwd, '/');
  header(scr, root ? L("File", "Files") : (nm ? nm + 1 : f.cwd), LV_SYMBOL_SETTINGS, LVA_MORE);
  lv_obj_t* col = column(scr, 46);
  lv_obj_set_style_pad_row(col, 6, 0);
  char b[24];
  if (f.count == 0) text(col, L("Folder ini kosong", "This folder is empty"), th.sub);
  if (f.first > 0) pill(col, L("Sebelumnya", "Previous"), cw, LVA_PAGE, f.first - PAGE);
  for (int i = f.first; i < f.count && i < f.first + PAGE; i++) {
    const LvaFile e = f.get(i);
    lv_obj_t* r = card(col, cw, 52);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(r, th.surface2, LV_STATE_PRESSED);
    bind(r, LVA_OPEN, i);
    uint32_t c = 0x7C869C; const char* sym = LV_SYMBOL_FILE;
    if (e.dir) { c = 0; sym = LV_SYMBOL_DIRECTORY; }
    else if (extIs(e.name, ".jpg.jpeg.png.bmp.gif.")) { c = 0xFF9F1C; sym = LV_SYMBOL_IMAGE; }
    else if (extIs(e.name, ".mp3.wav.flac.m4a.aac.ogg.")) { c = 0xB45CFF; sym = LV_SYMBOL_AUDIO; }
    else if (extIs(e.name, ".avi.mp4.mjpeg.mkv.")) { c = 0xFF4D5E; sym = LV_SYMBOL_VIDEO; }
    lv_obj_t* t = box(r, 36, 36);
    fill(t, th.accent, 12); grad(t, c ? lv_color_hex(c) : th.accent);
    lv_obj_set_pos(t, 8, 8);
    lv_obj_center(text(t, sym, c ? lv_color_white() : th.ink));
    lv_obj_t* n = text(r, e.name, th.text);
    lv_obj_set_size(n, cw - 66, 18);
    lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(n, 54, e.dir ? 17 : 8);
    if (!e.dir) {
      if (e.size >= 1048576UL) snprintf(b, sizeof(b), "%.1f MB", e.size / 1048576.0f);
      else snprintf(b, sizeof(b), "%u KB", (unsigned)((e.size + 1023) / 1024));
      lv_obj_set_pos(text(r, b, th.sub), 54, 29);
    }
  }
  if (f.first + PAGE < f.count) pill(col, L("Berikutnya", "Next"), cw, LVA_PAGE, f.first + PAGE);
}

// ---------------- MUSIK ONLINE ----------------
static lv_obj_t *oTa, *oKb, *oList, *oNow, *oBy, *oPlay, *oBar, *oSrc, *oPlst, *oChip[5];
static char query[48];
static void onQuery(lv_event_t* e) {
  const lv_event_code_t c = lv_event_get_code(e);
  if (c == LV_EVENT_CLICKED || c == LV_EVENT_FOCUSED) { lv_obj_remove_flag(oKb, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(oKb); return; }
  if (c == LV_EVENT_READY) { snprintf(query, sizeof(query), "%s", lv_textarea_get_text(oTa)); act = LVA_SEARCH; }
  lv_obj_add_flag(oKb, LV_OBJ_FLAG_HIDDEN);   // READY / CANCEL
}
static void setTxt(lv_obj_t* l, const char* s) { if (strcmp(lv_label_get_text(l), s)) lv_label_set_text(l, s); }
static void onlineMini(const LvaOnline& o) {
  setTxt(oNow, o.now[0] ? o.now : L("Belum ada lagu", "Nothing playing"));
  setTxt(oBy, o.by);
  setTxt(lv_obj_get_child(oPlay, 0), o.playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
  lv_bar_set_value(oBar, o.progress, LV_ANIM_OFF);
}
// isi ulang daftar + chip; keyboard & kolom cari tidak disentuh
static void onlineList(const LvaOnline& o, bool keepScroll) {
  const int y = keepScroll ? lv_obj_get_scroll_y(oList) : 0;
  const int cw = lv_obj_get_width(oList) - 20;
  lv_obj_clean(oList);
  setTxt(lv_obj_get_child(oSrc, 0), o.source);
  for (int i = 0; i < 5; i++) {
    const bool on = i == o.tag;
    if (on) grad(oChip[i], th.accent); else { fill(oChip[i], th.surface2, 16); lv_obj_set_style_bg_grad_dir(oChip[i], LV_GRAD_DIR_NONE, 0); }
    lv_obj_set_style_text_color(lv_obj_get_child(oChip[i], 0), on ? th.ink : th.text, 0);
  }
  lv_obj_set_style_border_width(oPlst, o.tag == -2 ? 2 : 0, 0);
  if (o.count == 0 || o.busy) {
    lv_obj_t* l = text(oList, o.status, th.sub);
    lv_obj_set_width(l, cw); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_top(l, 30, 0);
    return;
  }
  char b[12];
  for (int i = 0; i < o.count; i++) {
    const LvaTrack t = o.get(i);
    lv_obj_t* r = card(oList, cw, 52);
    if (t.cur) fill(r, lv_color_mix(th.accent, th.surface, 60), 18);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(r, th.surface2, LV_STATE_PRESSED);
    bind(r, LVA_ROW, i);
    if (t.cur) snprintf(b, sizeof(b), LV_SYMBOL_AUDIO); else snprintf(b, sizeof(b), "%d", i + 1);
    lv_obj_set_pos(text(r, b, t.cur ? th.accent : th.sub), 12, 18);
    lv_obj_t* n = text(r, t.title, th.text);
    lv_obj_set_size(n, cw - 90, 18); lv_label_set_long_mode(n, LV_LABEL_LONG_DOT); lv_obj_set_pos(n, 40, 8);
    lv_obj_t* a = text(r, t.artist, th.sub);
    lv_obj_set_size(a, cw - 140, 18); lv_label_set_long_mode(a, LV_LABEL_LONG_DOT); lv_obj_set_pos(a, 40, 29);
    if (t.sec > 0) { snprintf(b, sizeof(b), "%d:%02d", t.sec / 60, t.sec % 60); lv_obj_align(text(r, b, th.sub), LV_ALIGN_BOTTOM_RIGHT, -52, -6); }
    lv_obj_t* add = roundBtn(r, t.saved ? LV_SYMBOL_OK : LV_SYMBOL_PLUS, 36, t.saved, LVA_ADD);
    lv_obj_remove_event_cb(add, onAct); bind(add, LVA_ADD, i);
    lv_obj_align(add, LV_ALIGN_RIGHT_MID, -8, 0);
  }
  lv_obj_update_layout(oList);
  lv_obj_scroll_to_y(oList, y, LV_ANIM_OFF);
}
static void onlineBuild(lv_obj_t* scr, const LvaOnline& o) {
  const int W = lv_obj_get_width(scr), H = lv_obj_get_height(scr);
  lv_obj_set_pos(roundBtn(scr, LV_SYMBOL_LEFT, 34, false, LVA_BACK), 8, 8);
  oTa = lv_textarea_create(scr);
  lv_textarea_set_one_line(oTa, true);
  lv_textarea_set_max_length(oTa, sizeof(query) - 1);
  lv_textarea_set_placeholder_text(oTa, L("Cari lagu / artis", "Search song / artist"));
  lv_textarea_set_text(oTa, o.query);
  lv_obj_set_size(oTa, W - 140, 36); lv_obj_set_pos(oTa, 48, 7);
  lv_obj_set_style_radius(oTa, 18, 0);
  lv_obj_set_style_bg_color(oTa, th.surface2, 0);
  lv_obj_set_style_text_color(oTa, th.text, 0);
  lv_obj_set_style_border_width(oTa, 0, 0);
  lv_obj_set_style_pad_ver(oTa, 9, 0);
  lv_obj_add_event_cb(oTa, onQuery, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(oTa, onQuery, LV_EVENT_READY, NULL);
  lv_obj_add_event_cb(oTa, onQuery, LV_EVENT_CANCEL, NULL);
  oSrc = pill(scr, o.source, 78, LVA_SRC); lv_obj_set_pos(oSrc, W - 86, 6);
  const char* nm[5] = { "Hits", "Pop", "Rock", "Lofi", "Jazz" };
  lv_obj_t* row = box(scr, W, 34); lv_obj_set_pos(row, 0, 50);
  lv_obj_add_flag(row, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_set_scroll_dir(row, LV_DIR_HOR); lv_obj_set_scrollbar_mode(row, LV_SCROLLBAR_MODE_OFF);
  oPlst = pill(row, L(LV_SYMBOL_LIST " Playlist", LV_SYMBOL_LIST " Playlist"), 96, LVA_PLST);
  lv_obj_set_height(oPlst, 32); lv_obj_set_pos(oPlst, 10, 0);
  lv_obj_set_style_border_color(oPlst, th.accent, 0);
  for (int i = 0; i < 5; i++) { oChip[i] = pill(row, nm[i], 62, LVA_GENRE, i); lv_obj_set_height(oChip[i], 32); lv_obj_set_pos(oChip[i], 112 + i * 68, 0); }
  oList = column(scr, 90);
  lv_obj_set_height(oList, H - 90 - 70);
  lv_obj_set_style_pad_row(oList, 6, 0);
  lv_obj_t* m = card(scr, W - 16, 60); lv_obj_set_pos(m, 8, H - 66);
  fill(m, lv_color_mix(th.accent, th.surface, 45), 20);
  lv_obj_add_flag(m, LV_OBJ_FLAG_CLICKABLE); bind(m, LVA_PLAYER);
  oNow = text(m, "", th.text); lv_obj_set_size(oNow, W - 130, 18); lv_label_set_long_mode(oNow, LV_LABEL_LONG_DOT); lv_obj_set_pos(oNow, 16, 9);
  oBy = text(m, "", th.sub); lv_obj_set_size(oBy, W - 130, 18); lv_label_set_long_mode(oBy, LV_LABEL_LONG_DOT); lv_obj_set_pos(oBy, 16, 29);
  oPlay = roundBtn(m, LV_SYMBOL_PLAY, 42, true, LVA_PLAY); lv_obj_set_pos(oPlay, W - 114, 7);
  lv_obj_set_pos(roundBtn(m, LV_SYMBOL_NEXT, 36, false, LVA_NEXT), W - 64, 10);
  oBar = lv_bar_create(m); lv_obj_set_size(oBar, W - 140, 4); thick(oBar, 4); lv_obj_set_pos(oBar, 16, 51); lv_bar_set_range(oBar, 0, 1000);
  oKb = lv_keyboard_create(scr);
  lv_obj_set_size(oKb, W, H * 46 / 100);
  lv_keyboard_set_textarea(oKb, oTa);
  lv_obj_set_style_bg_color(oKb, th.surface, 0);
  lv_obj_set_style_bg_color(oKb, th.surface2, LV_PART_ITEMS);
  lv_obj_set_style_text_color(oKb, th.text, LV_PART_ITEMS);
  lv_obj_add_flag(oKb, LV_OBJ_FLAG_HIDDEN);
  onlineMini(o);
  onlineList(o, false);
}
}  // namespace lva

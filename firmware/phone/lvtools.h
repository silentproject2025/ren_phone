// lvtools.h -- LVTOOLS_V2: layar Stopwatch/Timer (+ Kalender) digambar LVGL, mengganti layar lama di Accretion v3.
// Di-include dari lvtools_renphone.ino supaya variabel di features_renphone.ino terlihat.
#pragma once
#if defined(RP_BOARD_ACCRETION_V3)
#include "lvapps.h"   // LVAPPS_V1
const char* lvaQuery() { return lva::query; }
namespace lvt {
static const char* tr(const char* id, const char* en) { return uiLang == LANG_ID ? id : en; }
static lv_obj_t *scr, *prev, *tv, *rm, *rs, *left, *tmTxt, *swLbl, *swTxt, *laps;
static bool backReq = false;
static uint32_t lastUi = 0, lastFrame = 0;
static int builtW = 0;
static int builtFor = -1;
static lv_obj_t *calcOut, *calcPrev, *calcPad;
static void settFree();
static void drop();
static const char* calcMap[32];

static void onBack(lv_event_t*) { backReq = true; }
static void onTimer(lv_event_t*) {
  if (tmRinging) { swStopRing(); tmRemain = tmTotal; }
  else if (tmRunning) tmRunning = false;
  else {
    const uint32_t t = (lv_roller_get_selected(rm) * 60UL + lv_roller_get_selected(rs)) * 1000UL;
    if (!t) return;
    if (t != tmTotal || tmRemain == 0) { tmTotal = t; tmRemain = t; }   // selain itu: lanjut dari jeda
    tmRunning = true; tmLastMs = millis();
  }
  vibTap(); lastUi = 0;
}
static void onTimerReset(lv_event_t*) { swStopRing(); tmRunning = false; tmRemain = tmTotal; vibTap(); lastUi = 0; }
static void onSw(lv_event_t*) {
  swRunning = !swRunning;
  if (swRunning) swLastMs = millis();
  vibTap(); lastUi = 0;
}
static void showLaps() {
  char out[320] = ""; size_t p = 0;
  for (int k = 0; k < 6 && k < swLapN; k++) {
    const int i = swLapN - 1 - k;
    char a[16]; swFmt(a, sizeof(a), swLaps[i], true);
    p += snprintf(out + p, sizeof(out) - p, "Lap %d     %s\n", i + 1, a);
  }
  lv_label_set_text(laps, out);
}
static void onLap(lv_event_t*) {
  if (swRunning && swLapN < SW_MAX_LAPS) { swLaps[swLapN++] = swElapsed; vibTap(); showLaps(); }
}
static void onSwReset(lv_event_t*) { swRunning = false; swElapsed = 0; swLapN = 0; vibTap(); showLaps(); lastUi = 0; }

static lv_obj_t* button(lv_obj_t* par, const char* txt, int x, int y, int w, lv_event_cb_t cb) {
  lv_obj_t* b = lv_button_create(par);
  lv_obj_set_size(b, w, 40);
  lv_obj_align(b, LV_ALIGN_TOP_MID, x, y);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
  lv_obj_t* l = lv_label_create(b);
  lv_label_set_text(l, txt);
  lv_obj_center(l);
  return l;
}
static lv_obj_t* roller(lv_obj_t* par, int n, int sel, int x) {
  EXT_RAM_BSS_ATTR static char opt[400];
  int p = 0;
  for (int i = 0; i < n; i++) p += snprintf(opt + p, sizeof(opt) - p, "%s%02d", i ? "\n" : "", i);
  lv_obj_t* r = lv_roller_create(par);
  lv_roller_set_options(r, opt, LV_ROLLER_MODE_INFINITE);
  lv_roller_set_visible_row_count(r, 3);
  lv_roller_set_selected(r, sel, LV_ANIM_OFF);
  lv_obj_set_width(r, 90);
  lv_obj_align(r, LV_ALIGN_TOP_MID, x, 0);
  return r;
}
static void calcFillMap() {
  int n = 0;
  for (int r = 0; r < 6; r++) {
    for (int c = 0; c < (r == 5 ? 3 : 4); c++) calcMap[n++] = calcLabelAt(r, c);
    calcMap[n++] = r < 5 ? "\n" : "";
  }
}
EXT_RAM_BSS_ATTR static lv_obj_t* calcKeys[23];
static void onCalcKey(lv_event_t* e) {
  const int id = (int)(intptr_t)lv_event_get_user_data(e);
  calcApplyLabel(calcLabelAt(id / 4, id % 4));
  if (id < 4) for (int c = 0; c < 4; c++) lv_label_set_text(lv_obj_get_child(calcKeys[c], 0), calcLabelAt(0, c));
  vibTap(); lastUi = 0;
}
static void onCalcErase(lv_event_t*) {   // ketuk angka: hapus satu karakter
  if (calcInput == "Error" || calcNew || calcInput.length() <= 1 || (calcInput.length() == 2 && calcInput[0] == '-')) { calcInput = "0"; calcNew = true; }
  else calcInput.remove(calcInput.length() - 1);
  vibTap(); lastUi = 0;
}
static lv_obj_t* calcBtn(int x, int y, int w, int h, const char* t, lv_color_t bg, lv_color_t fg, lv_event_cb_t cb, int id) {
  lv_obj_t* b = lv_button_create(scr);
  lv_obj_set_size(b, w, h); lv_obj_set_pos(b, x, y);
  lv_obj_set_style_radius(b, h / 2, 0);
  lv_obj_set_style_bg_color(b, bg, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void*)(intptr_t)id);
  lv_obj_t* l = lv_label_create(b);
  lv_label_set_text(l, t);
  lv_obj_set_style_text_color(l, fg, 0);
  lv_obj_center(l);
  return b;
}
static void buildCalc() {
  const lv_color_t sf = lvh::C(T().surface), s2 = lvh::C(T().surface2), tx = lvh::C(T().text), ac = lvh::C(T().accent);
  const lv_color_t ink = lvh::C(appIconInk(T().accent));
  const int dh = SCR_H > SCR_W ? 92 : 54;
  lv_obj_t* d = lv_obj_create(scr);
  lv_obj_set_size(d, SCR_W - 12, dh); lv_obj_set_pos(d, 6, 6);
  lv_obj_set_style_radius(d, 18, 0); lv_obj_set_style_bg_color(d, sf, 0);
  lv_obj_set_style_border_width(d, 0, 0); lv_obj_set_style_pad_all(d, 0, 0);
  lv_obj_remove_flag(d, LV_OBJ_FLAG_SCROLLABLE);
  calcPrev = lv_label_create(d);
  lv_obj_set_style_text_color(calcPrev, lvh::C(T().subtext), 0);
  lv_obj_align(calcPrev, LV_ALIGN_TOP_RIGHT, -14, 6);
  calcOut = lv_label_create(d);
  lv_obj_set_style_text_color(calcOut, tx, 0);
#if LV_FONT_MONTSERRAT_32
  lv_obj_set_style_text_font(calcOut, &lv_font_montserrat_32, 0);
#endif
  lv_obj_align(calcOut, LV_ALIGN_BOTTOM_RIGHT, -14, -4);
  lv_obj_t* del = calcBtn(0, 0, 44, 28, LV_SYMBOL_BACKSPACE, s2, tx, onCalcErase, 0);
  lv_obj_set_parent(del, d); lv_obj_set_pos(del, 8, 8);
  const int y0 = dh + 12, kw = (SCR_W - 12 - 12) / 4, kh = (SCR_H - y0 - 10 - 20) / 6;
  for (int i = 0; i < 23; i++) {
    const int r = i / 4, c = i % 4;
    const char* t = calcLabelAt(r, c);
    const bool eq = !strcmp(t, "="), op = r > 0 && (!strcmp(t, "/") || !strcmp(t, "x") || !strcmp(t, "-") || !strcmp(t, "+"));
    calcKeys[i] = calcBtn(6 + c * (kw + 4), y0 + r * (kh + 4), (i == 22) ? kw * 2 + 4 : kw, kh, t,
                          eq ? ac : (op || r < 2 ? s2 : sf), eq ? ink : (op ? ac : tx), onCalcKey, i);
#if LV_FONT_MONTSERRAT_20
    if (r > 0) lv_obj_set_style_text_font(lv_obj_get_child(calcKeys[i], 0), &lv_font_montserrat_20, 0);
#endif
  }
}
static lv_obj_t *noteTa, *noteDlg;
static int noteAct = 0;   // 1 Simpan, 2 Buang, 3 Hapus: dijalankan di luar lv_timer_handler
static void onNoteText(lv_event_t*) { noteText = lv_textarea_get_text(noteTa); }
static void onNoteBtn(lv_event_t* e) { noteAct = (int)(intptr_t)lv_event_get_user_data(e); }
static void noteButton(lv_obj_t* par, const char* txt, lv_align_t al, int x, int y, int act) {
  lv_obj_t* b = lv_button_create(par);
  lv_obj_set_size(b, 100, 32);
  lv_obj_align(b, al, x, y);
  lv_obj_add_event_cb(b, act ? onNoteBtn : onBack, LV_EVENT_CLICKED, (void*)(intptr_t)act);
  lv_obj_t* l = lv_label_create(b);
  lv_label_set_text(l, txt);
  lv_obj_center(l);
}
static void buildNote() {
  noteDlg = nullptr; noteAct = 0;
  noteButton(scr, tr("Hapus", "Delete"), LV_ALIGN_TOP_RIGHT, -4, 4, 3);
  const int kbH = lvh::kbBigH(SCR_H);
  noteTa = lv_textarea_create(scr);
  lv_obj_set_size(noteTa, SCR_W - 8, SCR_H - kbH - 44);
  lv_obj_set_pos(noteTa, 4, 40);
  lv_textarea_set_text(noteTa, noteText.c_str());
  lv_obj_add_state(noteTa, LV_STATE_FOCUSED);
  lv_obj_add_event_cb(noteTa, onNoteText, LV_EVENT_VALUE_CHANGED, NULL);
  lv_obj_t* kb = lv_keyboard_create(scr);
  lv_obj_set_size(kb, SCR_W, kbH);
  lv_keyboard_set_textarea(kb, noteTa);
  lvh::kbBig(kb);
  const int st = kbStyleGet();
  lv_obj_set_style_radius(kb, st == 1 ? 0 : (st == 2 ? LV_RADIUS_CIRCLE : 8), LV_PART_ITEMS);
  if (st == 3) lv_obj_set_style_border_width(kb, 2, LV_PART_ITEMS);
  if (st >= 3) lv_obj_set_style_bg_opa(kb, LV_OPA_TRANSP, LV_PART_ITEMS);
}
static void noteRefresh() {
  if (strcmp(lv_textarea_get_text(noteTa), noteText.c_str())) lv_textarea_set_text(noteTa, noteText.c_str());
  if (notepadConfirmActive && !noteDlg) {
    noteDlg = lv_obj_create(scr);
    lv_obj_set_size(noteDlg, SCR_W, SCR_H);
    lv_obj_set_pos(noteDlg, 0, 0);
    lv_obj_t* l = lv_label_create(noteDlg);
    lv_label_set_text(l, tr("Simpan perubahan catatan ini?", "Save changes to this note?"));
    lv_obj_align(l, LV_ALIGN_CENTER, 0, -30);
    noteButton(noteDlg, tr("Simpan", "Save"), LV_ALIGN_CENTER, -60, 20, 1);
    noteButton(noteDlg, tr("Buang", "Discard"), LV_ALIGN_CENTER, 60, 20, 2);
  }
}
static void noteRun() {
  const int a = noteAct; noteAct = 0;
  if (!a) return;
  vibTap();
  if (a == 3) { noteText = ""; saveNote(); notepadSavedText = ""; showToast(tr("Dihapus", "Deleted")); return; }
  if (a == 1) { saveNote(); notepadSavedText = noteText; }
  else noteText = notepadSavedText;
  const int to = notepadConfirmAction;
  notepadConfirmActive = false; notepadConfirmAction = 0;
  if (noteDlg) { lv_obj_delete(noteDlg); noteDlg = nullptr; }
  if (to == 2) navGoHome(); else navBack();
}
static lv_obj_t *hwChart, *hwCpu, *hwRamT, *hwRam, *hwPsT, *hwPs;
static lv_chart_series_t *hwS0, *hwS1;
static bool hwWantOld = false;
static uint32_t hwDrawn = 1;
static void onHwOld(lv_event_t*) { hwWantOld = true; }
static lv_obj_t* hwLabel(int y) {
  lv_obj_t* l = lv_label_create(scr);
  lv_obj_set_pos(l, 8, y);
  return l;
}
static lv_obj_t* hwRing(lv_obj_t* card, int d, int x, int y, uint32_t col) {
  lv_obj_t* g = lv_arc_create(card);
  lv_obj_set_size(g, d, d); lv_obj_set_pos(g, x, y);
  lv_arc_set_rotation(g, 270); lv_arc_set_bg_angles(g, 0, 360); lv_arc_set_value(g, 0);
  lv_obj_remove_style(g, NULL, LV_PART_KNOB);
  lv_obj_remove_flag(g, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_color(g, lv_color_hex(0x262D45), LV_PART_MAIN);
  lv_obj_set_style_arc_color(g, lv_color_hex(col), LV_PART_INDICATOR);
  return g;
}
static lv_obj_t* hwBar(int y) {
  lv_obj_t* b = lv_bar_create(scr);
  lv_obj_set_size(b, SCR_W - 16, 8);
  lv_obj_set_pos(b, 8, y);
  return b;
}
static lv_obj_t *hwA0, *hwA1, *hwV0, *hwV1;
static lv_obj_t* hwCard(int x, int y, int w, int h) {
  lv_obj_t* c = lv_obj_create(scr);
  lv_obj_set_pos(c, x, y);
  lv_obj_set_size(c, w, h);
  lv_obj_set_style_radius(c, 16, 0);
  lv_obj_set_style_bg_color(c, lv_color_hex(0x161B2B), 0);
  lv_obj_set_style_border_width(c, 0, 0);
  lv_obj_set_style_pad_all(c, 0, 0);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  return c;
}
static lv_obj_t* hwText(lv_obj_t* par, const char* t, uint32_t col, lv_align_t al, int x, int y) {
  lv_obj_t* l = lv_label_create(par);
  lv_label_set_text(l, t);
  lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
  lv_obj_align(l, al, x, y);
  return l;
}
static lv_obj_t* hwGauge(lv_obj_t* card, int d, uint32_t col, lv_obj_t** val) {
  lv_obj_t* g = lv_arc_create(card);
  lv_obj_set_size(g, d, d);
  lv_obj_align(g, LV_ALIGN_TOP_MID, 0, 6);
  lv_arc_set_rotation(g, 135);
  lv_arc_set_bg_angles(g, 0, 270);
  lv_arc_set_range(g, 0, 100);
  lv_arc_set_value(g, 0);
  lv_obj_remove_style(g, NULL, LV_PART_KNOB);
  lv_obj_remove_flag(g, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(g, 11, LV_PART_MAIN);
  lv_obj_set_style_arc_width(g, 11, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(g, lv_color_hex(0x262D45), LV_PART_MAIN);
  lv_obj_set_style_arc_color(g, lv_color_hex(col), LV_PART_INDICATOR);
  *val = hwText(g, "0%", 0xFFFFFF, LV_ALIGN_CENTER, 0, 0);
#if LV_FONT_MONTSERRAT_32
  lv_obj_set_style_text_font(*val, &lv_font_montserrat_32, 0);
#endif
  return g;
}
static lv_obj_t* hwMem(lv_obj_t* card, int y, uint32_t c1, uint32_t c2, lv_obj_t** txt) {
  const int w = lv_obj_get_style_width(card, 0) - 24;
  *txt = hwText(card, "", 0xC7CDE0, LV_ALIGN_TOP_LEFT, 12, y);
  lv_obj_t* m = lv_bar_create(card);
  lv_obj_set_size(m, w, 10);
  lv_obj_set_pos(m, 12, y + 22);
  lv_obj_set_style_bg_color(m, lv_color_hex(0x262D45), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(m, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(m, lv_color_hex(c1), LV_PART_INDICATOR);
  lv_obj_set_style_bg_grad_color(m, lv_color_hex(c2), LV_PART_INDICATOR);
  lv_obj_set_style_bg_grad_dir(m, LV_GRAD_DIR_HOR, LV_PART_INDICATOR);
  return m;
}
static void hwButton(const char* t, lv_align_t al, int x, lv_event_cb_t cb) {
  lv_obj_t* b = lv_button_create(scr);
  lv_obj_set_size(b, (SCR_W - 24) / 2, 34);
  lv_obj_align(b, al, x, -4);
  lv_obj_set_style_radius(b, 17, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(0x262D45), 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
  lv_obj_center(hwText(b, t, 0xFFFFFF, LV_ALIGN_CENTER, 0, 0));
}
// HWMON_KLASIK_V2: susunan sama dengan HWmonitor bawaan, muat satu layar
static lv_obj_t *hwGr[2], *hwMM[2], *hwRamV, *hwPsV, *hwBlk, *hwChipV[4];
static int hwAct = 0;   // 1 tes speaker, 2 reset, 3 ganti tab: dijalankan di luar lv_timer_handler
static void onHwAct(lv_event_t* e) { hwAct = (int)(intptr_t)lv_event_get_user_data(e); }
static bool hwLfx() {
#if RP_LFX_LINK
  return hwmonTab == 1;
#else
  return false;
#endif
}
static void hwSpark(lv_event_t* e) {
  lv_obj_t* o = (lv_obj_t*)lv_event_get_target(e);
  const uint8_t* v = lv_event_get_user_data(e) ? hwmonHist1 : hwmonHist0;
#if RP_LFX_LINK
  if (hwLfx()) v = hwmonLfxHist;
#endif
  lv_area_t a; lv_obj_get_coords(o, &a);
  const int w = lv_area_get_width(&a) - 1, h = lv_area_get_height(&a) - 3;
  lv_draw_line_dsc_t ln; lv_draw_line_dsc_init(&ln);
  ln.color = lv_color_hex(0x34D399); ln.width = 2;
  for (int i = 0; i + 1 < HWMON_HIST_LEN; i++) {
    ln.p1.x = a.x1 + i * w / (HWMON_HIST_LEN - 1); ln.p1.y = a.y2 - 1 - v[i] * h / 100;
    ln.p2.x = a.x1 + (i + 1) * w / (HWMON_HIST_LEN - 1); ln.p2.y = a.y2 - 1 - v[i + 1] * h / 100;
    lv_draw_line(lv_event_get_layer(e), &ln);
  }
}
static lv_obj_t* hwBar(lv_obj_t* c, int y, uint32_t col) {
  lv_obj_t* m = lv_bar_create(c);
  lv_obj_set_size(m, lv_obj_get_style_width(c, 0) - 20, 7);
  lv_obj_set_pos(m, 10, y);
  lv_obj_set_style_bg_color(m, lv_color_hex(0x262D45), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(m, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(m, lv_color_hex(col), LV_PART_INDICATOR);
  return m;
}
static lv_obj_t* hwTop(const char* t, int x, int w, lv_event_cb_t cb, int act = 0, int y = 3, int h = 28) {
  lv_obj_t* b = lv_button_create(scr);
  lv_obj_set_size(b, w, h); lv_obj_set_pos(b, x, y);
  lv_obj_set_style_bg_color(b, lv_color_hex(0x1C2236), 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void*)(intptr_t)act);
  lv_obj_center(hwText(b, t, 0xFFFFFF, LV_ALIGN_CENTER, 0, 0));
  return b;
}
static void buildHw() {
  hwWantOld = false; hwDrawn = 1;
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x0B0E17), 0);
  const bool land = SCR_W > SCR_H;
  const int fw = SCR_W - 12, half = (SCR_W - 18) / 2;
    hwText(scr, "HWmonitor", 0xFFFFFF, LV_ALIGN_TOP_LEFT, 10, 9);
  hwTop("Reset", SCR_W - 62, 56, onHwAct, 2);
  if (!hwLfx()) hwTop(LV_SYMBOL_AUDIO, SCR_W - 104, 38, onHwAct, 1);
  int y0 = 34;
#if RP_LFX_LINK
  for (int i = 0; i < 2; i++) {
    lv_obj_t* t = hwTop(i ? "Luckfox" : "ESP32", 6 + i * (half + 6), half, onHwAct, 3 + i, 34, 24);
    if (hwmonTab == i) lv_obj_set_style_bg_color(t, lv_color_hex(0x2563EB), 0);
  }
  y0 = 61;
#endif
  for (int i = 0; i < 2; i++) {
    const int w = land ? half : fw;
    lv_obj_t* c = hwCard(land ? 6 + i * (half + 6) : 6, land ? y0 : y0 + i * 65, w, 62);
    lv_obj_t* g = hwRing(c, 50, 7, 6, 0x34D399);
    lv_obj_set_style_arc_width(g, 6, LV_PART_MAIN); lv_obj_set_style_arc_width(g, 6, LV_PART_INDICATOR);
    (i ? hwA1 : hwA0) = g;
    (i ? hwV1 : hwV0) = hwText(g, "0", 0xFFFFFF, LV_ALIGN_CENTER, 0, 0);
#if LV_FONT_MONTSERRAT_20
    lv_obj_set_style_text_font(i ? hwV1 : hwV0, &lv_font_montserrat_20, 0);
#endif
    hwText(c, hwLfx() ? "Luckfox CPU" : (i ? "Core 1" : "Core 0"), 0xC7CDE0, LV_ALIGN_TOP_LEFT, 70, 4);
    hwGr[i] = lv_obj_create(c);
    lv_obj_remove_style_all(hwGr[i]);
    lv_obj_set_pos(hwGr[i], 70, 22); lv_obj_set_size(hwGr[i], w - 80, 20);
    lv_obj_add_event_cb(hwGr[i], hwSpark, LV_EVENT_DRAW_MAIN_END, (void*)(intptr_t)i);
    hwMM[i] = hwText(c, "", 0x8B93AD, LV_ALIGN_TOP_LEFT, 70, 43);
    if (hwLfx() && i == 1) lv_obj_add_flag(c, LV_OBJ_FLAG_HIDDEN);
  }
  lv_obj_t* m = hwCard(6, land ? y0 + 65 : y0 + 130, fw, 86);
  const int g = 28;
  hwText(m, hwLfx() ? "RAM Luckfox" : "RAM", 0xC7CDE0, LV_ALIGN_TOP_LEFT, 10, 5);
  hwRamV = hwText(m, "", 0x8B93AD, LV_ALIGN_TOP_RIGHT, -10, 5);
  hwRam = hwBar(m, 24, 0x3B82F6);
  hwText(m, hwLfx() ? tr("Penyimpanan", "Storage") : "PSRAM", 0xC7CDE0, LV_ALIGN_TOP_LEFT, 10, 5 + g);
  hwPsV = hwText(m, "", 0x8B93AD, LV_ALIGN_TOP_RIGHT, -10, 5 + g);
  hwPs = hwBar(m, 24 + g, 0x34D399);
  hwText(m, hwLfx() ? "Update" : tr("Blok terbesar", "Largest block"), 0xC7CDE0, LV_ALIGN_TOP_LEFT, 10, 5 + 2 * g);
  hwBlk = hwText(m, "", 0x34D399, LV_ALIGN_TOP_RIGHT, -10, 5 + 2 * g);
  const char* nm[4] = { hwLfx() ? tr("Suhu", "Temp") : "CPU", hwLfx() ? tr("Nyala", "Uptime") : tr("Suhu", "Temp"), hwLfx() ? "Load" : tr("Nyala", "Uptime"), hwLfx() ? "Link" : tr("Baterai", "Battery") };
  const int cw = (SCR_W - 24) / 4, cy = SCR_H - 40;
  for (int i = 0; i < 4; i++) {
    lv_obj_t* c = hwCard(6 + i * (cw + 4), cy, cw, 38);
    hwText(c, nm[i], 0x8B93AD, LV_ALIGN_TOP_MID, 0, 2);
    hwChipV[i] = hwText(c, "-", 0xFFFFFF, LV_ALIGN_BOTTOM_MID, 0, -2);
  }
}
static void hwArcSet(void* o, int32_t v) { lv_arc_set_value((lv_obj_t*)o, v); }
static void hwMove(lv_obj_t* g, int to) {
  lv_anim_t an;
  lv_anim_init(&an);
  lv_anim_set_var(&an, g);
  lv_anim_set_exec_cb(&an, hwArcSet);
  lv_anim_set_values(&an, lv_arc_get_value(g), to);
  lv_anim_set_duration(&an, 350);
  lv_anim_set_path_cb(&an, lv_anim_path_ease_out);
  lv_anim_start(&an);
}
static void hwRefresh() {
  if (hwAct) {
    const int a = hwAct; hwAct = 0; vibTap();
    if (a == 1) { const bool ok = hwmonPlayTestTone(); showToast(ok ? tr("Nada uji selesai", "Test tone done") : tr("Speaker gagal dibuka", "Speaker failed to open")); }
    else if (a == 2) { hwmonResetStats(); showToast(tr("Min/Max direset", "Min/Max reset")); }
#if RP_LFX_LINK
    else { hwmonTab = a - 3; hwmonLfxOk = false; hwmonLfxMs = 0; lv_obj_clean(scr); buildHw(); }
#endif
    needRedraw = true;
  }
  if (millis() - hwmonLastPoll > 500) { hwmonPoll(); hwmonLastPoll = millis(); }
  if (hwDrawn == hwmonLastPoll) return;
  hwDrawn = hwmonLastPoll;
  lv_obj_invalidate(hwGr[0]); lv_obj_invalidate(hwGr[1]);
#if RP_LFX_LINK
  if (hwLfx()) {
    const bool ok = hwmonLfxOk; const LfxSysInfo& L = hwmonLfx;
    hwMove(hwA0, hwmonLfxUsage);
    lv_label_set_text_fmt(hwV0, "%d", hwmonLfxUsage);
    if (ok) lv_label_set_text_fmt(hwMM[0], "min %d%%  max %d%%", hwmonLfxMin, hwmonLfxMax);
    else lv_label_set_text(hwMM[0], tr("Tidak terhubung", "Not connected"));
    const unsigned mt = L.memTotKB, mu = ok && mt > L.memFreeKB ? mt - L.memFreeKB : 0;
    const unsigned dt = L.diskTotKB, du = ok && dt > L.diskFreeKB ? dt - L.diskFreeKB : 0;
    const int rp = ok && mt ? (int)(mu * 100ULL / mt) : 0, dp = ok && dt ? (int)(du * 100ULL / dt) : 0;
    lv_label_set_text_fmt(hwRamV, "%d%%  %u/%u MB", rp, mu / 1024, ok ? mt / 1024 : 0);
    lv_bar_set_value(hwRam, rp, LV_ANIM_ON);
    lv_label_set_text_fmt(hwPsV, "%d%%  %u/%u MB", dp, du / 1024, ok ? dt / 1024 : 0);
    lv_bar_set_value(hwPs, dp, LV_ANIM_ON);
    lv_label_set_text(hwBlk, !strncmp(hwmonUpdSt, "nospace", 7) ? tr("ruang penuh", "out of space")
                           : !strncmp(hwmonUpdSt, "badhash", 7) ? tr("berkas rusak", "bad file")
                           : !strncmp(hwmonUpdSt, "rollback", 8) ? tr("dibatalkan", "rolled back")
                           : dp >= 85 ? tr("hampir penuh", "almost full") : "OK");
    if (ok && L.tempC10 > -1000) lv_label_set_text_fmt(hwChipV[0], "%d C", L.tempC10 / 10); else lv_label_set_text(hwChipV[0], "-");
    lv_label_set_text_fmt(hwChipV[1], "%u:%02u", ok ? (unsigned)(L.uptimeS / 3600) : 0, ok ? (unsigned)(L.uptimeS / 60 % 60) : 0);
    lv_label_set_text_fmt(hwChipV[2], "%d.%02d", ok ? (int)(L.load100 / 100) : 0, ok ? (int)(L.load100 % 100) : 0);
    if (ok) lv_label_set_text_fmt(hwChipV[3], "OK r%u", (unsigned)lfxSD.linkRetries()); else lv_label_set_text(hwChipV[3], tr("putus", "lost"));
    return;
  }
#endif
  lv_label_set_text_fmt(hwMM[0], "min %d%%  max %d%%", LV_MIN(hwmonMinUsage0, hwmonMaxUsage0), hwmonMaxUsage0);
  lv_label_set_text_fmt(hwMM[1], "min %d%%  max %d%%", LV_MIN(hwmonMinUsage1, hwmonMaxUsage1), hwmonMaxUsage1);
  hwMove(hwA0, hwmonUsage0); hwMove(hwA1, hwmonUsage1);
  lv_label_set_text_fmt(hwV0, "%d", hwmonUsage0);
  lv_label_set_text_fmt(hwV1, "%d", hwmonUsage1);
  size_t used = hwmonHeapTotal > hwmonHeapFree ? hwmonHeapTotal - hwmonHeapFree : 0;
  const size_t hold = smHoldBytes();
  if (hold <= used) used -= hold;
  const int rp = hwmonHeapTotal ? (int)(used * 100ULL / hwmonHeapTotal) : 0;
  lv_label_set_text_fmt(hwRamV, "%d%%  %u/%u KB", rp, (unsigned)(used / 1024), (unsigned)(hwmonHeapTotal / 1024));
  lv_bar_set_value(hwRam, rp, LV_ANIM_ON);
  const size_t ps = hwmonPsramTotal - hwmonPsramFree;
  const int pp = hwmonPsramTotal ? (int)(ps * 100ULL / hwmonPsramTotal) : 0;
  lv_label_set_text_fmt(hwPsV, "%d%%  %u/%u KB", pp, (unsigned)(ps / 1024), (unsigned)(hwmonPsramTotal / 1024));
  lv_bar_set_value(hwPs, pp, LV_ANIM_ON);
  const unsigned big = (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024);
  if (hold) lv_label_set_text_fmt(hwBlk, "%u KB + %uK", big, (unsigned)(hold / 1024));
  else lv_label_set_text_fmt(hwBlk, "%u KB", big);
  const unsigned long sec = millis() / 1000UL;
  lv_label_set_text_fmt(hwChipV[0], "%uM", (unsigned)getCpuFrequencyMhz());
  lv_label_set_text_fmt(hwChipV[1], "%d C", (int)temperatureRead());
  lv_label_set_text_fmt(hwChipV[2], "%u:%02u", (unsigned)(sec / 3600), (unsigned)(sec / 60 % 60));
  lv_label_set_text_fmt(hwChipV[3], "%d%%", battPercent);
}
// LVSETT_V4: SEMUA halaman Setting lewat LVGL. LVGL mengurus scroll + sentuhan; isi baris digambar pelukis lama
// (settBuildLayout + settDrawRows), jadi tampilannya sama dan baris baru otomatis ikut.
#define LVS_STRIP 128
static lv_obj_t *sBg, *sSc, *sList, *sHi;
static lv_image_dsc_t sBgDsc, sListDsc;
static uint8_t *sBgBuf = nullptr, *sListBuf = nullptr;
static size_t sListCap = 0;
static int sH = 0, sDrag = -1, sDragX = 0, sTapX = 0, sTapY = 0;
static bool sTap = false, sDragged = false, sDragEnd = false, sTouchWas = false;
static uint32_t sSig = 0, sBgMs = 0, sAnimMs = 0;

static void settFree() {
  if (sBgBuf) { lv_image_cache_drop(&sBgDsc); heap_caps_free(sBgBuf); sBgBuf = nullptr; }
  if (sListBuf) { lv_image_cache_drop(&sListDsc); heap_caps_free(sListBuf); sListBuf = nullptr; }
  sListCap = 0; sH = 0; sDrag = -1; sTap = sDragged = sDragEnd = false;
}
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
  if (kbVisible) drawKb(s); else drawBack(s);
  const uint16_t* src = (const uint16_t*)s.getBuffer();
  uint16_t* dst = (uint16_t*)sBgBuf;
  for (int i = 0; i < SCR_W * SCR_H; i++) dst[i] = __builtin_bswap16(src[i]);
  s.deleteSprite();
  lv_image_cache_drop(&sBgDsc);
  lv_obj_invalidate(sBg);
  sBgMs = millis();
}
// gambar baris pada rentang [y0,y1) isi daftar ke buffer RGB565 + alpha (kartu tetap tembus pandang)
static void settPaint(int y0, int y1) {
  if (!sListBuf) return;
  y0 = max(y0, 0); y1 = min(y1, sH);
  if (y1 <= y0) return;
  const int W = SCR_W;
  LGFX_Sprite s;
  s.setPsram(true); s.setColorDepth(16);
  if (!s.createSprite(W, LVS_STRIP)) return;
  uint16_t* rgb = (uint16_t*)sListBuf;
  uint8_t* alpha = sListBuf + (size_t)W * sH * 2;
  const uint16_t bg = T().bg, sf = T().surface;
  const int cx = 10, cw = W - 20, R = 14;
  for (int y = y0; y < y1; y += LVS_STRIP) {
    const int h = min(LVS_STRIP, y1 - y);
    s.clearClipRect();
    s.fillScreen(bg);
    settDrawRows(s, -y, 0, h, 1);
    settDrawRows(s, -y, 0, h, 2);
    const uint16_t* src = (const uint16_t*)s.getBuffer();
    for (int j = 0; j < h; j++) {
      const int cy = y + j;
      int top = 0, bot = 0;   // kartu yang memuat baris piksel ini
      const int r = settRowOf(cy);
      if (r >= 0 && settRT[r] != SR_SEARCH && settRT[r] != SR_QUICK) {
        int a = r, b = r;
        while (a > 0 && settRG[a - 1] == settRG[r]) a--;
        while (b + 1 < settRowN && settRG[b + 1] == settRG[r]) b++;
        top = settRY[a]; bot = settRY[b] + settRH[b];
      }
      const int e = bot ? min(cy - top, bot - 1 - cy) : 0;   // jarak ke tepi atas/bawah kartu
      int inset = 0;
      if (bot && e < R) { const float d = R - e - 0.5f; inset = R - (int)sqrtf(R * R - d * d); }
      for (int x = 0; x < W; x++) {
        const uint16_t v = __builtin_bswap16(src[j * W + x]);
        const bool card = bot && x >= cx + inset && x < cx + cw - inset;
        rgb[(size_t)cy * W + x] = v;
        alpha[(size_t)cy * W + x] = card ? (v == sf ? 215 : 255) : (v == bg ? 0 : 255);
      }
    }
  }
  s.deleteSprite();
  lv_image_cache_drop(&sListDsc);
  lv_area_t a; lv_obj_get_coords(sList, &a);
  a.y2 = a.y1 + y1 - 1; a.y1 += y0;
  lv_obj_invalidate_area(sList, &a);
}
static uint32_t settSig() {
  uint32_t h = 2166136261u;
  auto mix = [&h](uint32_t v) { h = (h ^ v) * 16777619u; };
  auto str = [&mix](const String& s) { mix(s.length()); for (unsigned i = 0; i < s.length(); i++) mix((uint8_t)s[i]); };
  mix(settPage); mix(settTotalH); mix(settRowN); mix(themeIdx); mix(T().accent); mix(uiLang); mix(wallpaperReady);
  mix(WiFi.status()); mix(scannedWifiNum); mix(wifiScanning); mix(autoRotateEnabled); mix(settShowPass);
  mix(kbVisible); mix(settFocus); mix(millis() < settFactArmUntil); mix(millis() < settTcalArmUntil);
  str(settQuery); str(settSSID); str(settPass);
  return h;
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
  const bool keyUp = kbPressKey >= 0 && millis() >= kbPressUntil;   // lepas sorotan tuts
  if (!force && sig == sSig) {
    if (keyUp || millis() - sBgMs > 5000) { kbPressKey = -1; settPaintBg(); }
    return;
  }
  sSig = sig;
  const int top = settAreaTop(), vis = settAreaBot() - top;
  const int h = max(settTotalH, vis);
  const size_t need = (size_t)SCR_W * h * 3;
  if (need > sListCap) {
    lv_image_cache_drop(&sListDsc);
    if (sListBuf) heap_caps_free(sListBuf);
    sListBuf = (uint8_t*)heap_caps_malloc(need, MALLOC_CAP_SPIRAM);
    sListCap = sListBuf ? need : 0;
  }
  if (!sListBuf) { lv_obj_add_flag(sList, LV_OBJ_FLAG_HIDDEN); showToast(tr("Memori tidak cukup", "Out of memory")); return; }
  sH = h;
  lvh::setDsc(sListDsc, sListBuf, SCR_W, h, LV_COLOR_FORMAT_RGB565A8);
  sListDsc.header.stride = SCR_W * 2;
  sListDsc.data_size = need;
  lv_obj_remove_flag(sList, LV_OBJ_FLAG_HIDDEN);
  lv_image_set_src(sList, &sListDsc);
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
  lv_obj_update_layout(sSc);
  lv_obj_scroll_to_y(sSc, (int)settScroll, LV_ANIM_OFF);
  settPaint(0, h);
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
  sSig = 0; sDrag = -1; sTap = sDragged = sDragEnd = false; sH = 0;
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
  sList = lv_image_create(sSc);
  lv_obj_add_flag(sList, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(sList, onSettList, LV_EVENT_ALL, NULL);
  sHi = lv_obj_create(sSc);
  lv_obj_remove_style_all(sHi);
  lv_obj_set_style_radius(sHi, 9, 0);
  lv_obj_set_style_bg_color(sHi, lvh::C(T().text), 0);
  lv_obj_set_style_bg_opa(sHi, 34, 0);
  lv_obj_remove_flag(sHi, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(sHi, LV_OBJ_FLAG_HIDDEN);
  settSync(true);
}
// sentuhan di luar daftar: keyboard dan tombol Kembali
static void settTouch(bool touched, int tx, int ty) {
  const bool isNew = touched && !sTouchWas;
  sTouchWas = touched;
  if (!isNew) return;
  if (kbVisible) {
    if (ty < kbY() - 2) { kbVisible = false; kbTarget = nullptr; settFocus = -1; }
    else { kbTouch(tx, ty); settSync(); settPaintBg(); }
    lv_indev_wait_release(lvh::indev);
  } else if (isBack(tx, ty)) { backReq = true; lv_indev_wait_release(lvh::indev); }
}
static void settRun() {
  if (curScreen() != SCR_SETTINGS) return;
  bool force = false;
  if (sDrag >= 0) {
    if (sDrag == SR_BRIGHT) settSetBrightnessFromX(sDragX); else petHueFromX(sDragX);
    static int lastX = -1;
    if (sDragX != lastX || sDragEnd) {
      lastX = sDragX;
      settBuildLayout();
      for (int i = 0; i < settRowN; i++)
        if (settRT[i] == sDrag || (sDrag == SR_PETHUE && (settRT[i] == SR_PETCOL || settRT[i] == SR_PETPREV))) settPaint(settRY[i], settRY[i] + settRH[i]);
    }
    if (sDragEnd) { if (sDrag == SR_PETHUE) petCfgSave(); sDrag = -1; sDragEnd = false; lastX = -1; }
  }
  if (sTap) {
    sTap = false; force = true;
    settBuildLayout();
    settTap(sTapX, sTapY + settAreaTop() - (int)settScroll);
    if (curScreen() != SCR_SETTINGS) return;   // pindah ke sub-layar
    if (clkPickOpen || clkEditOpen) { settOld = true; settFromLv = true; drop(); needRedraw = true; return; }
  }
  settSync(force);
  if (millis() - sAnimMs >= 60) {   // pratinjau Pet bergerak, titik "Memindai..."
    sAnimMs = millis();
    for (int i = 0; i < settRowN; i++)
      if ((settRT[i] == SR_PETPREV || (settRT[i] == SR_SCAN && wifiScanning)) && settRY[i] + settRH[i] > settScroll && settRY[i] < settScroll + settAreaBot() - settAreaTop())
        settPaint(settRY[i], settRY[i] + settRH[i]);
  }
}
// ---------------- LVAPPS_V1: Musik, File, Cuaca, Baterai ----------------
static uint32_t appSig = 0, appMs = 0;
static uint16_t* coverBuf = nullptr;
static lv_image_dsc_t coverDsc;
static bool isApp(int k) { return k == SCR_MUSIC || k == SCR_FILEEXPLORER || k == SCR_WEATHER || k == SCR_BATTERY; }
static void appFree() { if (coverBuf) { lv_image_cache_drop(&coverDsc); heap_caps_free(coverBuf); coverBuf = nullptr; } }
static const lv_image_dsc_t* appCover() {
  const int n = 170;
  LGFX_Sprite s;
  s.setPsram(true); s.setColorDepth(16);
  if (!s.createSprite(n, n)) return nullptr;
  if (!homeMusCoverDraw(s, 0, 0, n)) return nullptr;
  if (!coverBuf) coverBuf = (uint16_t*)heap_caps_malloc(n * n * 2, MALLOC_CAP_SPIRAM);
  if (!coverBuf) return nullptr;
  const uint16_t* src = (const uint16_t*)s.getBuffer();
  for (int i = 0; i < n * n; i++) coverBuf[i] = __builtin_bswap16(src[i]);
  lvh::setDsc(coverDsc, coverBuf, n, n, LV_COLOR_FORMAT_RGB565);
  lv_image_cache_drop(&coverDsc);
  return &coverDsc;
}
static uint32_t appHash(const void* p, size_t n, uint32_t h = 2166136261u) {
  for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t*)p)[i]) * 16777619u;
  return h;
}
// bangun ulang bila perlu, selain itu cukup perbarui isinya
static void appSync(bool first) {
  lva::th = { lvh::C(T().bg), lvh::C(T().surface), lvh::C(T().surface2), lvh::C(T().accent), lvh::C(appIconInk(T().accent)),
              lvh::C(T().text), lvh::C(T().subtext), lvh::C(T().good), lvh::C(T().danger), uiLang != LANG_ID };
  lv_obj_set_style_bg_color(scr, lva::th.bg, 0);
  lv_obj_update_layout(scr);
  auto clean = [] { lv_obj_clean(scr); lv_obj_set_size(scr, SCR_W, SCR_H); lv_obj_update_layout(scr); };
  static int appPage = 0;
  if (builtFor == SCR_MUSIC && musLvPage() != appPage) { appPage = musLvPage(); first = true; }
  if (builtFor == SCR_MUSIC && appPage == 4) {
    static LvaOnline o; musLvOnline(o);
    if (first) { appSig = o.sig; appMs = 0; clean(); lva::onlineBuild(scr, o); }
    else if (o.sig != appSig) { appSig = o.sig; lva::onlineList(o, !o.busy); }
    else if (millis() - appMs > 300) { appMs = millis(); lva::onlineMini(o); }
  } else if (builtFor == SCR_MUSIC) {
    LvaMusic m; musLvGet(m);
    const uint32_t sig = appHash(m.title, strlen(m.title)) ^ (m.loaded ? 1 : 0);
    if (first || sig != appSig) { appSig = sig; clean(); lva::musicBuild(scr, m, appCover()); }
    else lva::musicUpdate(m);
  } else if (builtFor == SCR_BATTERY) {
    LvaBatt v; battLvGet(v);
    if (first) { clean(); lva::battBuild(scr, v); }
    else if (millis() - appMs > 500) { appMs = millis(); lva::battUpdate(v); }
  } else if (builtFor == SCR_WEATHER) {
    wxaLvPoll();
    static LvaWeather w; wxaLvGet(w);
    const uint32_t sig = appHash(&w, sizeof(w));
    if (first || sig != appSig) { appSig = sig; clean(); lva::weatherBuild(scr, w); }
  } else {
    LvaFiles f; fxLvGet(f);
    const uint32_t sig = fxLvSig();
    if (first || sig != appSig) { appSig = sig; clean(); lva::filesBuild(scr, f); }
  }
}
static void appRun() {
  const int a = lva::act, v = lva::arg;
  if (a == LVA_NONE) return;
  lva::act = LVA_NONE;
  if (a != LVA_VOL && a != LVA_VOL_END) vibTap();
  if (a == LVA_BACK) { if (builtFor == SCR_FILEEXPLORER) fxLvAct(LVA_UP, 0); else backReq = true; }
  else if (builtFor == SCR_MUSIC) musLvAct(a, v);
  else if (builtFor == SCR_WEATHER) wxaLvAct(a);
  else if (builtFor == SCR_BATTERY) { if (a == LVA_MORE) battLvMore(); }
  else fxLvAct(a, v);
  needRedraw = true;
}
static void setText(lv_obj_t* l, const char* s) { if (strcmp(lv_label_get_text(l), s)) lv_label_set_text(l, s); }
// ---------------- LVPOMO_V1: Pomodoro ----------------
static lv_obj_t *pArc, *pTime, *pPhase, *pGo, *pFocus, *pShort;
static void onPomoBack(lv_event_t*) { backReq = true; }
static void onPomoGo(lv_event_t*) {
  vibTap(); pomoRunning = !pomoRunning;
  if (pomoRunning) pomoLastTickMs = millis();
}
static void onPomoReset(lv_event_t*) { vibTap(); pomoRunning = false; pomoPhase = POMO_FOCUS; pomoCyclesDone = 0; pomoResetPhase(); }
static void onPomoSkip(lv_event_t*) { vibTap(); pomoAdvancePhase(); }
static void onPomoFocus(lv_event_t*) { if (pomoRunning) return; vibTap(); pomoFocusIdx = (pomoFocusIdx + 1) % 4; pomoResetPhase(); }
static void onPomoShort(lv_event_t*) { if (pomoRunning) return; vibTap(); pomoShortIdx = (pomoShortIdx + 1) % 3; if (pomoPhase == POMO_SHORT) pomoResetPhase(); }
static void buildPomo() {
  const bool land = SCR_W > SCR_H;
  const int d = land ? SCR_H - 100 : SCR_W - 80;
  button(scr, LV_SYMBOL_LEFT, -(SCR_W / 2 - 28), 6, 40, onPomoBack);
  pPhase = lv_label_create(scr);
  lv_obj_set_style_text_color(pPhase, lvh::C(T().text), 0);
  lv_obj_align(pPhase, LV_ALIGN_TOP_MID, 0, 14);
  pArc = lv_arc_create(scr);
  lv_obj_set_size(pArc, d, d);
  lv_obj_align(pArc, LV_ALIGN_TOP_MID, land ? -SCR_W / 5 : 0, 46);
  lv_arc_set_rotation(pArc, 270);
  lv_arc_set_bg_angles(pArc, 0, 360);
  lv_arc_set_range(pArc, 0, 1000);
  lv_obj_remove_style(pArc, NULL, LV_PART_KNOB);
  lv_obj_remove_flag(pArc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_color(pArc, lvh::C(T().surface2), LV_PART_MAIN);
  pTime = lv_label_create(pArc);
#if LV_FONT_MONTSERRAT_32
  lv_obj_set_style_text_font(pTime, &lv_font_montserrat_32, 0);
#endif
  lv_obj_set_style_text_color(pTime, lvh::C(T().text), 0);
  lv_obj_center(pTime);
  const int px = land ? SCR_W / 4 : -(SCR_W / 4);
  const int py = land ? 60 : 56 + d;
  pFocus = button(scr, "", px, py, 120, onPomoFocus);
  pShort = button(scr, "", land ? px : -px, land ? py + 48 : py, 120, onPomoShort);
  const int by = SCR_H - 46, gap = SCR_W / 3;
  button(scr, "Reset", -gap, by, gap - 12, onPomoReset);
  pGo = button(scr, "", 0, by, gap - 12, onPomoGo);
  button(scr, tr("Lewati", "Skip"), gap, by, gap - 12, onPomoSkip);
}
static void pomoRefresh() {
  char b[24];
  const unsigned long s = (pomoRemainMs + 999UL) / 1000UL, tot = pomoPhaseTotalMs();
  snprintf(b, sizeof(b), "%02lu:%02lu", s / 60, s % 60);
  setText(pTime, b);
  setText(pPhase, pomoPhaseLabel(pomoPhase));
  lv_arc_set_value(pArc, tot ? (int)((uint64_t)pomoRemainMs * 1000 / tot) : 0);
  lv_obj_set_style_arc_color(pArc, lvh::C(pomoPhaseColor(pomoPhase)), LV_PART_INDICATOR);
  snprintf(b, sizeof(b), tr("Fokus %d mnt", "Focus %d min"), (int)POMO_FOCUS_OPTS[pomoFocusIdx]);
  setText(pFocus, b);
  snprintf(b, sizeof(b), tr("Rehat %d mnt", "Break %d min"), (int)POMO_SHORT_OPTS[pomoShortIdx]);
  setText(pShort, b);
  setText(pGo, pomoRunning ? tr("Jeda", "Pause") : tr("Mulai", "Start"));
}
// ---------------- LVTN_V1: Trivia + Neopixel ----------------
static uint32_t tnSig = 0;
static uint32_t tnHash() {
  if (builtFor == SCR_TRIVIA) return 1u + triviaPage + (triviaCur + 1) * 8 + triviaAnswered * 512 + triviaSelCat * 1024 + triviaSelDiff * 16384 + triviaSelAmount * 65536;
  return 1u + npxOn + npxMode * 2 + ((uint32_t)npxR << 8) + ((uint32_t)npxG << 16) + ((uint32_t)npxB << 24);
}
static void tnTint(lv_obj_t* o, lv_color_t c) { lv_obj_set_style_bg_color(o, c, 0); }
static lv_obj_t* tnPill(lv_obj_t* col, const char* t, int w, int a, int n, bool on) {
  lv_obj_t* b = lva::pill(col, t, w, a, n);
  if (on) { tnTint(b, lva::th.accent); lv_obj_set_style_text_color(lv_obj_get_child(b, 0), lva::th.ink, 0); }
  return b;
}
static void onNpxBright(lv_event_t* e) { npxSetBrightness((uint8_t)lv_slider_get_value((lv_obj_t*)lv_event_get_target(e))); }
static void tnBuild(int scrollY) {
  lva::th = { lvh::C(T().bg), lvh::C(T().surface), lvh::C(T().surface2), lvh::C(T().accent), lvh::C(appIconInk(T().accent)),
              lvh::C(T().text), lvh::C(T().subtext), lvh::C(T().good), lvh::C(T().danger), uiLang != LANG_ID };
  lv_obj_clean(scr); lv_obj_set_size(scr, SCR_W, SCR_H); lv_obj_update_layout(scr);
  const bool tv_ = builtFor == SCR_TRIVIA;
  lva::header(scr, tv_ ? "Trivia" : "Neopixel", nullptr, 0);
  lv_obj_t* col = lva::column(scr, 46);
  const int cw = SCR_W - 20, half = (cw - 8) / 2;
  char b[48];
  if (!tv_) {
    tnPill(col, npxOn ? "ON" : "OFF", cw, LVA_PLAY, 0, npxOn);
    lv_obj_t* g = lva::box(col, cw, 84);
    lv_obj_set_flex_flow(g, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(g, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_SPACE_EVENLY);
    for (int i = 0; i < 8; i++) {
      lv_obj_t* c = lva::box(g, 38, 38);
      lva::fill(c, lv_color_make(npxPresets[i].r, npxPresets[i].g, npxPresets[i].b), LV_RADIUS_CIRCLE);
      lv_obj_set_width(g, cw);
      lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
      if (npxOn && npxMode == 0 && npxR == npxPresets[i].r && npxG == npxPresets[i].g && npxB == npxPresets[i].b) {
        lv_obj_set_style_border_width(c, 3, 0); lv_obj_set_style_border_color(c, lva::th.text, 0);
      }
      lva::bind(c, LVA_ROW, i);
    }
    tnPill(col, "Rainbow", cw, LVA_SRC, 0, npxOn && npxMode == 1);
    lva::text(col, tr("Kecerahan", "Brightness"), lva::th.sub);
    lv_obj_t* sl = lv_slider_create(col);
    lv_obj_set_size(sl, cw - 24, 10);
    lv_slider_set_range(sl, 0, 255);
    lv_slider_set_value(sl, npxBrightness, LV_ANIM_OFF);
    lv_obj_add_event_cb(sl, onNpxBright, LV_EVENT_VALUE_CHANGED, NULL);
  } else if (triviaPage == TRV_SETUP) {
    for (int i = 0; i < TRIVIA_CAT_COUNT; i++) tnPill(col, triviaCats[i].name, cw, LVA_ROW, i, i == triviaSelCat);
    snprintf(b, sizeof(b), tr("Tingkat: %s", "Level: %s"), triviaDiffNames[triviaSelDiff]);
    tnPill(col, b, cw, LVA_SRC, 0, false);
    snprintf(b, sizeof(b), tr("Jumlah: %d soal", "Count: %d"), triviaAmountOpts[triviaSelAmount]);
    tnPill(col, b, cw, LVA_GENRE, 0, false);
    tnPill(col, tr("Mulai", "Start"), cw, LVA_PLAY, 0, true);
  } else if (triviaPage == TRV_LOADING) {   // TRIVIA_UI_V2
    const lv_color_t cc = lvh::C(triviaCats[triviaSelCat].color);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(col, 10, 0);
    lv_obj_t* sp = lv_spinner_create(col);
    lv_obj_set_size(sp, 84, 84);
    lv_obj_set_style_arc_color(sp, cc, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(sp, lva::th.surface2, LV_PART_MAIN);
    lv_obj_center(lva::text(sp, "?", cc, &lv_font_montserrat_32));
    lva::text(col, triviaCats[triviaSelCat].name, lva::th.text, &lv_font_montserrat_20);
    snprintf(b, sizeof(b), tr("Menyiapkan %d soal...", "Preparing %d questions..."), triviaAmountOpts[triviaSelAmount]);
    lva::text(col, b, lva::th.sub);
    const char* tips[4] = {
      tr("Baca semua pilihan dulu.", "Read every option first."),
      tr("Ragu? Coret yang mustahil.", "Unsure? Rule out the impossible."),
      tr("Tiap jawaban benar +10.", "Each correct answer is +10."),
      tr("Tebakan pertama sering tepat?", "Is your first guess right?") };
    lv_obj_t* tip = lva::text(col, tips[esp_random() % 4], cc);
    lv_obj_set_width(tip, cw); lv_label_set_long_mode(tip, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(tip, LV_TEXT_ALIGN_CENTER, 0);
  } else if (triviaPage == TRV_QUESTION && triviaCur >= 0 && triviaCur < triviaCount) {
    TriviaQuestion& q = triviaQs[triviaCur];
    const lv_color_t cc = lvh::C(triviaCats[triviaSelCat].color);
    lv_obj_set_style_pad_row(col, 8, 0);
    lv_obj_t* bar = lv_bar_create(col);
    lv_obj_set_size(bar, cw, 8);
    lv_bar_set_range(bar, 0, triviaCount);
    lv_bar_set_value(bar, triviaCur + 1, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(bar, lva::th.surface2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, cc, LV_PART_INDICATOR);
    snprintf(b, sizeof(b), tr("Soal %d/%d   " LV_SYMBOL_OK " %d   Skor %d", "Q %d/%d   " LV_SYMBOL_OK " %d   Score %d"),
             triviaCur + 1, triviaCount, triviaCorrectCount, triviaScore);
    lva::text(col, b, lva::th.sub);
    lv_obj_t* card = lva::box(col, cw, LV_SIZE_CONTENT);
    lva::fill(card, lva::th.surface, 16);
    lv_obj_set_style_border_width(card, 2, 0); lv_obj_set_style_border_color(card, cc, 0);
    lv_obj_set_style_pad_all(card, 12, 0);
    lv_obj_t* t = lva::text(card, q.question.c_str(), lva::th.text);
    lv_obj_set_width(t, lv_pct(100)); lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    if (triviaAnswered) {
      const bool ok = triviaSelected == q.correctIdx;
      lva::text(col, ok ? tr(LV_SYMBOL_OK " Benar! +10", LV_SYMBOL_OK " Correct! +10")
                        : tr(LV_SYMBOL_CLOSE " Belum tepat", LV_SYMBOL_CLOSE " Not quite"),
                ok ? lva::th.good : lva::th.danger, &lv_font_montserrat_20);
    }
    for (int i = 0; i < 4; i++) {
      lv_obj_t* p = lva::box(col, cw, LV_SIZE_CONTENT);
      lva::fill(p, lva::th.surface2, 16);
      lv_obj_set_style_pad_all(p, 8, 0);
      lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);
      lva::bind(p, LVA_OPEN, i);
      if (triviaAnswered && i == q.correctIdx) tnTint(p, lva::th.good);
      else if (triviaAnswered && i == triviaSelected) tnTint(p, lva::th.danger);
      lv_obj_t* dot = lva::box(p, 26, 26);
      lva::fill(dot, cc, LV_RADIUS_CIRCLE);
      lv_obj_align(dot, LV_ALIGN_LEFT_MID, 0, 0);
      const char huruf[2] = { (char)('A' + i), 0 };
      lv_obj_center(lva::text(dot, huruf, lvh::C(appIconInk(triviaCats[triviaSelCat].color))));
      lv_obj_t* l = lva::text(p, q.answers[i].c_str(), lva::th.text);
      lv_obj_set_width(l, cw - 54); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
      lv_obj_align(l, LV_ALIGN_LEFT_MID, 34, 0);
    }
  } else if (triviaPage == TRV_RESULT) {
    snprintf(b, sizeof(b), tr("%d/%d benar", "%d/%d correct"), triviaCorrectCount, triviaCount);
    lva::text(col, b, lva::th.text, &lv_font_montserrat_20);
    tnPill(col, tr("Main lagi", "Play again"), cw, LVA_PLAY, 0, true);
    tnPill(col, tr("Ganti tema", "Change topic"), half, LVA_MORE, 0, false);
  } else {
    lv_obj_t* t = lva::text(col, triviaErrorMsg.c_str(), lva::th.danger);
    lv_obj_set_width(t, cw); lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
    tnPill(col, tr("Coba lagi", "Retry"), cw, LVA_MORE, 0, true);
  }
  lv_obj_update_layout(scr);
  if (scrollY > 0) lv_obj_scroll_to_y(col, scrollY, LV_ANIM_OFF);
  tnSig = tnHash();
}
static void tnRefresh() {
  const int a = lva::act, v = lva::arg;
  lva::act = LVA_NONE;
  if (a != LVA_NONE) vibTap();
  if (a == LVA_BACK) backReq = true;
  else if (builtFor == SCR_NEOPIXEL && a != LVA_NONE) {
    if (a == LVA_PLAY) npxToggle();
    else {
      if (a == LVA_ROW) { npxSetMode(0); npxSetSolidColor(npxPresets[v].r, npxPresets[v].g, npxPresets[v].b); }
      if (a == LVA_SRC) npxSetMode(1);
      if (!npxOn) npxTurnOn();
    }
  } else if (builtFor == SCR_TRIVIA && a != LVA_NONE) {
    if (a == LVA_ROW) triviaSelCat = v;
    else if (a == LVA_SRC) triviaSelDiff = (triviaSelDiff + 1) % 4;
    else if (a == LVA_GENRE) triviaSelAmount = (triviaSelAmount + 1) % 3;
    else if (a == LVA_PLAY) triviaStartFetch();
    else if (a == LVA_MORE) triviaPage = TRV_SETUP;
    else if (a == LVA_OPEN && !triviaAnswered) {
      int x, y, w, h; triviaAnsRect(v, x, y, w, h);
      triviaQuestionTouch(x + 1, y + 1);   // pakai logika skor yang lama
    }
  }
  if (tnHash() != tnSig) {
    lv_obj_t* col = lv_obj_get_child(scr, -1);
    tnBuild((triviaPage == TRV_SETUP || (triviaPage == TRV_QUESTION && a == LVA_OPEN)) && col ? lv_obj_get_scroll_y(col) : 0);
  }
}
// ---------------- LVCM_V1: Chat + Voice Memo ----------------
static lv_obj_t *cList, *cTa, *cKb, *cStat, *mList, *mStat, *mRec, *mPlayL;
static uint32_t cSig = 0, mSig = 0;
static void cmTheme() {
  lva::th = { lvh::C(T().bg), lvh::C(T().surface), lvh::C(T().surface2), lvh::C(T().accent), lvh::C(appIconInk(T().accent)),
              lvh::C(T().text), lvh::C(T().subtext), lvh::C(T().good), lvh::C(T().danger), uiLang != LANG_ID };
  lv_obj_set_size(scr, SCR_W, SCR_H); lv_obj_update_layout(scr);
}
static void chatKbShow(bool on) {
  const int kh = on ? lvh::kbBigH(SCR_H) : 0;
  if (on) lv_obj_remove_flag(cKb, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(cKb, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_pos(cTa, 4, SCR_H - kh - 44);
  lv_obj_set_height(cList, SCR_H - kh - 44 - 48);
}
static void onChatTa(lv_event_t*) { chatKbShow(true); }
static void onChatType(lv_event_t*) { chatInput = lv_textarea_get_text(cTa); chatNoteTyping(); }
static void onChatKb(lv_event_t* e) {
  if (lv_event_get_code(e) == LV_EVENT_READY) { chatInput = lv_textarea_get_text(cTa); chatDoSend(); lv_textarea_set_text(cTa, chatInput.c_str()); }
  else chatKbShow(false);
}
static uint32_t chatSig() { return 1u + chatLastSeq * 31 + chatCount * 977 + chatHidN * 7 + chatOutState * 100003u + chatConn * 1000003u; }
static void chatBubble(const char* who, const char* msg, bool mine) {
  lv_obj_t* b = lva::box(cList, SCR_W - 60, LV_SIZE_CONTENT);
  lva::fill(b, mine ? lva::th.accent : lva::th.surface, 12);
  lv_obj_set_style_pad_all(b, 8, 0);
  lv_obj_set_style_margin_left(b, mine ? 44 : 0, 0);
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
  if (!mine) lva::text(b, who, lva::th.accent);
  lv_obj_t* t = lva::text(b, msg, mine ? lva::th.ink : lva::th.text);
  lv_obj_set_width(t, lv_pct(100)); lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
}
static void chatFill() {
  if (!chatMx || xSemaphoreTake(chatMx, pdMS_TO_TICKS(30)) != pdTRUE) return;
  lv_obj_clean(cList);
  for (int i = 0; i < chatCount; i++) {
    if (chatIsHidden(chatMsgs[i].seq)) continue;
    const char* body = chatMsgs[i].text;
    char qn[CHAT_USER_LEN], qt[30];
    if (chatIsDelText(body)) body = tr("Pesan telah dihapus", "Message deleted");
    else chatParseReply(chatMsgs[i].text, qn, sizeof(qn), qt, sizeof(qt), &body);
    chatBubble(chatMsgs[i].user, body, strcmp(chatMsgs[i].user, chatName.c_str()) == 0);
  }
  if (chatOutState) chatBubble("", chatOutText, true);
  if (chatOutState == 2) lva::text(cList, tr("Gagal terkirim (buka mode klasik)", "Send failed (use classic)"), lva::th.danger);
  cSig = chatSig();
  xSemaphoreGive(chatMx);
  lv_obj_update_layout(cList);
  lv_obj_scroll_to_y(cList, LV_COORD_MAX, LV_ANIM_OFF);
}
static void buildChat() {
  cmTheme();
  lva::header(scr, "Chat", LV_SYMBOL_SETTINGS, LVA_MORE);
  cStat = lva::text(scr, "", lva::th.sub);
  lv_obj_set_pos(cStat, 112, 16);
  cList = lva::column(scr, 46);
  lv_obj_set_style_pad_hor(cList, 8, 0);
  lv_obj_set_flex_align(cList, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  cTa = lv_textarea_create(scr);
  lv_textarea_set_one_line(cTa, true);
  lv_textarea_set_max_length(cTa, 190);
  lv_textarea_set_placeholder_text(cTa, tr("Tulis pesan...", "Message..."));
  lv_textarea_set_text(cTa, chatInput.c_str());
  lv_obj_set_width(cTa, SCR_W - 8);
  lv_obj_add_event_cb(cTa, onChatTa, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(cTa, onChatType, LV_EVENT_VALUE_CHANGED, NULL);
  cKb = lv_keyboard_create(scr);
  lv_obj_set_size(cKb, SCR_W, lvh::kbBigH(SCR_H));
  lv_keyboard_set_textarea(cKb, cTa);
  lv_obj_add_event_cb(cKb, onChatKb, LV_EVENT_READY, NULL);
  lv_obj_add_event_cb(cKb, onChatKb, LV_EVENT_CANCEL, NULL);
  chatKbShow(false);
  cSig = 0; chatFill();
}
static void chatRefresh() {
  const int a = lva::act; lva::act = LVA_NONE;
  if (chatToastFlag) { chatToastFlag = false; showToast(chatToastBuf, 2200); needRedraw = true; }
  if (a == LVA_BACK) backReq = true;
  else if (a == LVA_MORE) { vibTap(); chatOld = true; needRedraw = true; return; }
  setText(cStat, chatConn == 1 ? "online" : chatConn == 2 ? "error" : "...");
  if (chatSig() != cSig) chatFill();
}
// Voice Memo: memakai ulang logika sentuh lama lewat koordinat tombolnya
static void memoPress(int x, int y) { memoFromLv = true; memoTouch(x, y, false, true); memoFromLv = false; }
static void onMemoRec(lv_event_t*) { memoLayout(); memoPress(mlRecCx, mlRecCy); }
static void onMemoPlay(lv_event_t*) { memoLayout(); memoPress(mlBtn1X + mlBtnW / 2, mlBtnY + mlBtnH / 2); }
static void onMemoDel(lv_event_t*) { memoLayout(); memoPress(mlBtn2X + mlBtnW / 2, mlBtnY + mlBtnH / 2); }
static uint32_t memoSig() {
  uint32_t h = 2166136261u ^ (memoCount * 31 + (memoSel + 2) * 1009);
  for (int i = 0; i < memoCount; i++) h = appHash(memoNames[i], strlen(memoNames[i]), h);
  return h;
}
static void memoFill() {
  const int y = lv_obj_get_scroll_y(mList);
  lv_obj_clean(mList);
  if (!memoCount) lva::text(mList, tr("Belum ada rekaman", "No recordings"), lva::th.sub);
  char nm[24], du[10], b[40];
  for (int i = 0; i < memoCount; i++) {
    memoPretty(nm, sizeof(nm), memoNames[i]); memoFmtMs(du, sizeof(du), memoDurMsOfSize(memoSizes[i]));
    snprintf(b, sizeof(b), "%s   %s", nm, du);
    lv_obj_t* p = lva::pill(mList, b, SCR_W - 20, LVA_ROW, i);
    if (i == memoSel) { lv_obj_set_style_bg_color(p, lva::th.accent, 0); lv_obj_set_style_text_color(lv_obj_get_child(p, 0), lva::th.ink, 0); }
  }
  lv_obj_update_layout(mList);
  lv_obj_scroll_to_y(mList, y, LV_ANIM_OFF);
  mSig = memoSig();
}
static void buildMemo() {
  cmTheme();
  lva::header(scr, "Voice Memo", nullptr, 0);
  mRec = button(scr, "", 0, 48, 130, onMemoRec);
  mStat = lva::text(scr, "", lva::th.text);
  lv_obj_align(mStat, LV_ALIGN_TOP_MID, 0, 94);
  mList = lva::column(scr, 116);
  lv_obj_set_height(mList, SCR_H - 116 - 52);
  const int w = SCR_W / 2 - 16;
  mPlayL = button(scr, "", -SCR_W / 4, SCR_H - 46, w, onMemoPlay);
  button(scr, tr("Hapus (2x)", "Delete (2x)"), SCR_W / 4, SCR_H - 46, w, onMemoDel);
  memoFill();
}
static void memoRefresh() {
  const int a = lva::act, v = lva::arg; lva::act = LVA_NONE;
  if (a == LVA_BACK) backReq = true;
  else if (a == LVA_ROW && !memoRec && v < memoCount && v != memoSel) { if (memoPlayActive()) memoStopPlay(); memoSel = v; vibTap(); }
  char s[24];
  if (memoRec) memoFmtMs(s, sizeof(s), (uint32_t)((uint64_t)memoRecBytes * 1000ULL / (MEMO_RATE * 2)));
  else if (memoPlayActive()) memoFmtMs(s, sizeof(s), memoPlayPosMs());
  else strlcpy(s, tr("Siap merekam", "Ready"), sizeof(s));
  setText(mStat, s);
  setText(mRec, memoRec ? tr("Berhenti", "Stop") : tr("Rekam", "Record"));
  setText(mPlayL, memoPlayActive() ? tr("Henti", "Stop") : tr("Putar", "Play"));
  if (memoSig() != mSig) memoFill();
}
// ---------------- LVTA_V1: Telepon (layar dial) + AI Chat ----------------
static uint32_t pSig = 0, aSig = 0;
static String* phoneTarget() { return callTab == 0 ? &callTargetS : &callLanIpS; }
static uint32_t phoneSig() { return 1u + callTab + callRegState * 4 + callRecentCount * 32 + callScanCount * 2048; }
static void onPhoneType(lv_event_t*) { *phoneTarget() = lv_textarea_get_text(cTa); }
static void onPhoneKb(lv_event_t*) { chatKbShow(false); }
static bool phoneInCall = false;
static lv_obj_t *icStat, *icTime, *icMute;
static uint32_t icSig = 0;
static void icBtn(const char* t, int x, int y, int w, int a, lv_color_t c) {
  lv_obj_t* b = lva::pill(scr, t, w, a);
  lv_obj_set_style_bg_color(b, c, 0);
  lv_obj_set_height(b, 44);
  lv_obj_align(b, LV_ALIGN_TOP_MID, x, y);
}
static void buildInCall() {
  cmTheme();
  const uint8_t ph = callPhase;
  lva::header(scr, tr("Panggilan", "Call"), nullptr, 0);
  lv_obj_t* n = lva::text(scr, callPeer[0] ? callPeer : "-", lva::th.text, &lv_font_montserrat_20);
  lv_obj_set_width(n, SCR_W - 20); lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(n, LV_ALIGN_TOP_MID, 0, 54);
  icStat = lva::text(scr, callStatus, lva::th.sub);
  lv_obj_align(icStat, LV_ALIGN_TOP_MID, 0, 84);
  icTime = lva::text(scr, "", lva::th.accent, &lv_font_montserrat_20);
  lv_obj_align(icTime, LV_ALIGN_TOP_MID, 0, 108);
  const int y = SCR_H - 56, half = SCR_W / 2 - 14, third = SCR_W / 3 - 10;
  icMute = nullptr;
  if (ph == CPH_INCOMING) {
    icBtn(tr("Tolak", "Reject"), -SCR_W / 4, y, half, LVA_PREV, lva::th.danger);
    icBtn(tr("Angkat", "Answer"), SCR_W / 4, y, half, LVA_NEXT, lva::th.good);
  } else {
    icBtn(callMuted ? tr("Bunyikan", "Unmute") : tr("Bisukan", "Mute"), -SCR_W / 3, y - 52, third, LVA_LIST, callMuted ? lva::th.danger : lva::th.surface2);
    icBtn("Vol -", 0, y - 52, third, LVA_UP, lva::th.surface2);
    icBtn("Vol +", SCR_W / 3, y - 52, third, LVA_PAGE, lva::th.surface2);
    icBtn(tr("Tutup", "Hang up"), 0, y, SCR_W - 40, LVA_PREV, lva::th.danger);
  }
  icSig = 1u + ph + callMuted * 16;
}
static void inCallRefresh(int a) {
  if (a == LVA_PREV) callPost(callPhase == CPH_INCOMING ? CRQ_REJECT : CRQ_HANGUP, "");
  else if (a == LVA_NEXT) callPost(CRQ_ANSWER, "");
  else if (a == LVA_LIST) callMuted = !callMuted;
  else if (a == LVA_UP || a == LVA_PAGE) {
    int v = musExtGetVol() + (a == LVA_UP ? -8 : 8);
    v = v < 0 ? 0 : v > 127 ? 127 : v;
    musExtSetVol(v);
    char b[24]; snprintf(b, sizeof(b), "Volume %d%%", v * 100 / 127); showToast(b, 700);
  }
  if (icSig != 1u + callPhase + callMuted * 16) { lv_obj_clean(scr); buildInCall(); }
  setText(icStat, callStatus);
  char t[16] = "";
  if (callPhase == CPH_ACTIVE) { const uint32_t s = (millis() - callStartMs) / 1000UL; snprintf(t, sizeof(t), "%02u:%02u", (unsigned)(s / 60), (unsigned)(s % 60)); }
  setText(icTime, t);
}
static void phoneFill() {
  lv_obj_clean(cList);
  const int w = SCR_W - 20;
  lva::text(cList, callRegState == 2 ? tr("SIP terdaftar", "SIP registered") : callRegState == 1 ? tr("Mendaftar...", "Registering...") : callRegState == 3 ? tr("SIP gagal", "SIP failed") : tr("SIP mati", "SIP off"), lva::th.sub);
  lva::pill(cList, callTab == 0 ? "SIP  >  LAN" : "LAN  >  SIP", w, LVA_SRC);
  if (callTab == 0) {
    for (int i = 0; i < callRecentCount; i++) lva::pill(cList, callRecent[i], w, LVA_ROW, i);
  } else {
    lva::pill(cList, tr("Pindai jaringan", "Scan network"), w, LVA_REFRESH);
    for (int i = 0; i < callScanCount; i++) lva::pill(cList, callScanIp[i], w, LVA_ROW, i);
  }
  pSig = phoneSig();
}
static void buildPhone() {
  phoneInCall = callPhase != CPH_IDLE;
  if (phoneInCall) { buildInCall(); return; }
  cmTheme();
  lva::header(scr, tr("Telepon", "Phone"), LV_SYMBOL_SETTINGS, LVA_MORE);
  lv_obj_align(lva::roundBtn(scr, LV_SYMBOL_CALL, 34, true, LVA_PLAY), LV_ALIGN_TOP_RIGHT, -50, 6);
  cList = lva::column(scr, 46);
  cTa = lv_textarea_create(scr);
  lv_textarea_set_one_line(cTa, true);
  lv_textarea_set_max_length(cTa, 40);
  lv_textarea_set_placeholder_text(cTa, tr("Nomor / IP tujuan", "Number / IP"));
  lv_textarea_set_text(cTa, phoneTarget()->c_str());
  lv_obj_set_width(cTa, SCR_W - 8);
  lv_obj_add_event_cb(cTa, onChatTa, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(cTa, onPhoneType, LV_EVENT_VALUE_CHANGED, NULL);
  cKb = lv_keyboard_create(scr);
  lv_obj_set_size(cKb, SCR_W, lvh::kbBigH(SCR_H));
  lv_keyboard_set_textarea(cKb, cTa);
  lv_obj_add_event_cb(cKb, onPhoneKb, LV_EVENT_READY, NULL);
  lv_obj_add_event_cb(cKb, onPhoneKb, LV_EVENT_CANCEL, NULL);
  chatKbShow(false);
  phoneFill();
}
static void phoneRefresh() {
  const int a = lva::act, v = lva::arg; lva::act = LVA_NONE;
  if (a != LVA_NONE) vibTap();
  if (phoneInCall != (callPhase != CPH_IDLE)) { lv_obj_clean(scr); buildPhone(); return; }
  if (phoneInCall) { if (a == LVA_BACK) backReq = true; inCallRefresh(a); return; }
  if (a == LVA_BACK) backReq = true;
  else if (a == LVA_MORE) { callPage = 1; needRedraw = true; return; }   // pengaturan: tampilan lama
  else if (a == LVA_SRC) { callTab ^= 1; lv_textarea_set_text(cTa, phoneTarget()->c_str()); }
  else if (a == LVA_REFRESH) callPost(CRQ_SCAN, "");
  else if (a == LVA_PLAY) { callDoDial(*phoneTarget(), callTab == 0); if (callTab == 1) callCfgSave(); needRedraw = true; }
  else if (a == LVA_ROW) {
    if (callTab == 0 && v < callRecentCount) { callTargetS = callRecent[v]; callDoDial(callTargetS, true); needRedraw = true; }
    else if (callTab == 1 && v < callScanCount) { callLanIpS = callScanIp[v]; callDoDial(callLanIpS, false); needRedraw = true; }
  }
  if (phoneSig() != pSig) phoneFill();
}
static uint32_t aiSig() {
  uint32_t h = appHash(aiResponse.c_str(), aiResponse.length());
  return appHash(aiLastPrompt.c_str(), aiLastPrompt.length(), h) ^ (aiLoading ? 1 : 0);
}
static void aiFill() {
  lv_obj_clean(cList);
  if (aiLastPrompt.length()) chatBubble("", aiLastPrompt.c_str(), true);
  if (aiResponse.length()) chatBubble("AI", aiResponse.c_str(), false);
  else if (!aiLastPrompt.length()) lva::text(cList, tr("Tanya apa saja", "Ask anything"), lva::th.sub);
  aSig = aiSig();
  lv_obj_update_layout(cList);
  lv_obj_scroll_to_y(cList, 0, LV_ANIM_OFF);
}
static void aiSendLv() {
  if (aiLoading) return;
  aiPrompt = lv_textarea_get_text(cTa);
  if (!aiPrompt.length()) return;
  saveGeminiKey(); triggerGeminiAI();
  lv_textarea_set_text(cTa, "");
  chatKbShow(false);
}
static void onAiKb(lv_event_t* e) { if (lv_event_get_code(e) == LV_EVENT_READY) aiSendLv(); else chatKbShow(false); }
static void buildAi() {
  cmTheme();
  lva::header(scr, "AI Chat", LV_SYMBOL_SETTINGS, LVA_MORE);
  cList = lva::column(scr, 46);
  lv_obj_set_style_pad_hor(cList, 8, 0);
  lv_obj_set_flex_align(cList, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  cTa = lv_textarea_create(scr);
  lv_textarea_set_one_line(cTa, true);
  lv_textarea_set_placeholder_text(cTa, tr("Tulis pertanyaan...", "Ask..."));
  lv_obj_set_width(cTa, SCR_W - 8);
  lv_obj_add_event_cb(cTa, onChatTa, LV_EVENT_CLICKED, NULL);
  cKb = lv_keyboard_create(scr);
  lv_obj_set_size(cKb, SCR_W, lvh::kbBigH(SCR_H));
  lv_keyboard_set_textarea(cKb, cTa);
  lv_obj_add_event_cb(cKb, onAiKb, LV_EVENT_READY, NULL);
  lv_obj_add_event_cb(cKb, onAiKb, LV_EVENT_CANCEL, NULL);
  chatKbShow(false);
  aiFill();
}
static void aiRefresh() {
  const int a = lva::act; lva::act = LVA_NONE;
  if (a == LVA_BACK) backReq = true;
  else if (a == LVA_MORE) { vibTap(); aiOld = true; needRedraw = true; return; }
  if (aiSig() != aSig) aiFill();
}
// ---------------- LVABT_V1: About ringkas ----------------
static void abRow(lv_obj_t* col, const char* k, const char* v) {
  lv_obj_t* r = lva::card(col, SCR_W - 20, 48);
  lv_obj_set_pos(lva::text(r, k, lva::th.sub), 12, 6);
  lv_obj_set_pos(lva::text(r, v, lva::th.text), 12, 25);
}
static void buildAbout() {
  cmTheme();
  lva::header(scr, tr("Tentang", "About"), nullptr, 0);
  lv_obj_t* col = lva::column(scr, 46);
  char b[48];
  abRow(col, "Chip", ESP.getChipModel());
  snprintf(b, sizeof(b), "%u MHz", (unsigned)getCpuFrequencyMhz()); abRow(col, "CPU", b);
  snprintf(b, sizeof(b), "%u / %u KB", (unsigned)(ESP.getFreeHeap() / 1024), (unsigned)(ESP.getHeapSize() / 1024)); abRow(col, tr("RAM bebas", "Free RAM"), b);
  snprintf(b, sizeof(b), "%u / %u KB", (unsigned)(ESP.getFreePsram() / 1024), (unsigned)(ESP.getPsramSize() / 1024)); abRow(col, tr("PSRAM bebas", "Free PSRAM"), b);
  snprintf(b, sizeof(b), "%u MB", (unsigned)(ESP.getFlashChipSize() / 1048576)); abRow(col, "Flash", b);
  const uint32_t m = millis() / 60000UL;
  snprintf(b, sizeof(b), "%u j %u m", (unsigned)(m / 60), (unsigned)(m % 60)); abRow(col, tr("Menyala", "Uptime"), b);
  lva::pill(col, tr("Detail lengkap", "Full details"), SCR_W - 20, LVA_MORE);
}
static void aboutRefresh() {
  const int a = lva::act; lva::act = LVA_NONE;
  if (a == LVA_BACK) backReq = true;
  else if (a == LVA_MORE) { vibTap(); aboutOld = true; needRedraw = true; }
}
// ---------------- LVBK_V1: Backup (tab SD). Sandi & Cloud tetap tampilan lama ----------------
static lv_obj_t *bkCol;
static uint32_t bkLvSig = 0;
static uint32_t bkSigNow() {
  uint32_t h = appHash(bkMsg, strlen(bkMsg));
  for (int i = 0; i < bkListN; i++) h = (h ^ (uint32_t)(bkNum[i] + bkEpoch[i])) * 16777619u;
  return h ^ (bkSecrets + bkEnc * 2 + bkArmKind * 4 + (bkSel + 2) * 16 + bkListN * 4096);
}
static void bkLvTap(int r) { bkLayout(); bkTap(bkR[r][0] + bkR[r][2] / 2, bkR[r][1] + bkR[r][3] / 2); }
static void bkFill() {
  const int y = lv_obj_get_scroll_y(bkCol), w = SCR_W - 20;
  lv_obj_clean(bkCol);
  char b[64], when[24];
  lva::pill(bkCol, tr("Buat backup sekarang", "Back up now"), w, LVA_PLAY);
  snprintf(b, sizeof(b), "%s: %s", tr("Sandi & API key", "Passwords & keys"), bkSecrets ? "ON" : "OFF"); lva::pill(bkCol, b, w, LVA_PREV);
  snprintf(b, sizeof(b), "%s: %s", tr("Enkripsi", "Encryption"), bkEnc ? "ON" : "OFF"); lva::pill(bkCol, b, w, LVA_NEXT);
  lva::pill(bkCol, "Cloud", w, LVA_SRC);
  if (bkMsg[0]) { lv_obj_t* m = lva::text(bkCol, bkMsg, lva::th.accent); lv_obj_set_width(m, w); lv_label_set_long_mode(m, LV_LABEL_LONG_WRAP); }
  if (!bkListN) lva::text(bkCol, tr("Belum ada backup", "No backups"), lva::th.sub);
  for (int i = 0; i < bkListN; i++) {
    bkStamp(when, sizeof(when), bkEpoch[i]);
    snprintf(b, sizeof(b), "#%03d  %s%s", bkNum[i], when, bkValid[i] ? "" : " (rusak)");
    lv_obj_t* p = lva::pill(bkCol, b, w, LVA_ROW, i);
    if (i != bkSel) continue;
    lv_obj_set_style_bg_color(p, lva::th.accent, 0); lv_obj_set_style_text_color(lv_obj_get_child(p, 0), lva::th.ink, 0);
    lva::pill(bkCol, bkArmKind == 1 ? tr("Yakin pulihkan?", "Confirm restore?") : tr("Pulihkan", "Restore"), w, LVA_MORE);
    lv_obj_t* d = lva::pill(bkCol, bkArmKind == 2 ? tr("Yakin hapus?", "Confirm delete?") : tr("Hapus", "Delete"), w, LVA_LIST);
    lv_obj_set_style_bg_color(d, lva::th.danger, 0);
  }
  lv_obj_update_layout(bkCol);
  lv_obj_scroll_to_y(bkCol, y, LV_ANIM_OFF);
  bkLvSig = bkSigNow();
}
static void buildBk() {
  cmTheme();
  lva::header(scr, "Backup", nullptr, 0);
  bkCol = lva::column(scr, 46);
  bkFill();
}
static void bkRefresh() {
  const int a = lva::act, v = lva::arg; lva::act = LVA_NONE;
  bkTickRestart();
  if (bkArmKind && (long)(millis() - bkArmUntil) >= 0) bkArmKind = 0;
  if (a == LVA_BACK) backReq = true;
  else if (a != LVA_NONE && !bkRestartAt) {
    vibTap();
    if (a == LVA_PLAY) bkLvTap(BKR_CREATE);
    else if (a == LVA_PREV) bkLvTap(BKR_TOGGLE);
    else if (a == LVA_NEXT) bkLvTap(BKR_ENC);
    else if (a == LVA_MORE) bkLvTap(BKR_RESTORE);
    else if (a == LVA_LIST) bkLvTap(BKR_DELETE);
    else if (a == LVA_SRC) { bkLvTap(BKR_TAB_CLOUD); needRedraw = true; return; }
    else if (a == LVA_ROW && v < bkListN) { bkSel = v == bkSel ? -1 : v; bkArmKind = 0; }
  }
  if (bkPrompt) { needRedraw = true; return; }
  if (bkSigNow() != bkLvSig) bkFill();
}
static void build() {
  builtW = SCR_W;
  const bool land = SCR_W > SCR_H;
  scr = lv_obj_create(NULL);
  lv_obj_set_style_bg_color(scr, lvh::C(T().bg), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  if (builtFor == SCR_CALC) { buildCalc(); return; }
  if (builtFor == SCR_POMODORO) { buildPomo(); return; }
  if (builtFor == SCR_BACKUP) { lva::act = LVA_NONE; buildBk(); return; }
  if (builtFor == SCR_ABOUT) { lva::act = LVA_NONE; buildAbout(); return; }
  if (builtFor == SCR_CALL) { lva::act = LVA_NONE; buildPhone(); return; }
  if (builtFor == SCR_AICHAT) { lva::act = LVA_NONE; buildAi(); return; }
  if (builtFor == SCR_CHAT) { lva::act = LVA_NONE; buildChat(); return; }
  if (builtFor == SCR_MEMO) { lva::act = LVA_NONE; buildMemo(); return; }
  if (builtFor == SCR_TRIVIA || builtFor == SCR_NEOPIXEL) { lva::act = LVA_NONE; tnBuild(0); return; }
  if (builtFor == SCR_NOTEPAD) { buildNote(); return; }
  if (builtFor == SCR_HWMON) { buildHw(); return; }
  if (builtFor == SCR_SETTINGS) { buildSett(); return; }
  if (isApp(builtFor)) { lv_obj_set_size(scr, SCR_W, SCR_H); appSync(true); return; }
  tv = lv_tabview_create(scr);
  lv_obj_set_size(tv, SCR_W, SCR_H - 10);
  lv_obj_set_pos(tv, 0, 0);
  lv_tabview_set_tab_bar_size(tv, 34);
  lv_obj_t* a = lv_tabview_add_tab(tv, "Stopwatch");
  lv_obj_t* b = lv_tabview_add_tab(tv, "Timer");
  lv_obj_t* c = lv_tabview_add_tab(tv, tr("Kalender", "Calendar"));

  swLbl = lv_label_create(a);
#if LV_FONT_MONTSERRAT_32
  lv_obj_set_style_text_font(swLbl, &lv_font_montserrat_32, 0);
#endif
  lv_obj_align(swLbl, LV_ALIGN_TOP_MID, 0, 0);
  swTxt = button(a, tr("Mulai", "Start"), 0, 46, 100, onSw);
  button(a, "Reset", -100, 46, 80, onSwReset);
  button(a, "Lap", 100, 46, 80, onLap);
  laps = lv_label_create(a);
  lv_obj_align(laps, LV_ALIGN_TOP_MID, 0, 96);
  showLaps();

  const uint32_t sec = tmTotal / 1000UL;
  rm = roller(b, 100, (int)min((uint32_t)99, (uint32_t)(sec / 60)), -52);
  rs = roller(b, 60, (int)(sec % 60), 52);
  left = lv_label_create(b);
  lv_obj_align(left, LV_ALIGN_TOP_MID, 0, land ? 100 : 130);
  tmTxt = button(b, tr("Mulai", "Start"), 58, land ? 122 : 170, 110, onTimer);
  button(b, "Reset", -58, land ? 122 : 170, 110, onTimerReset);

  struct tm t;
  if (ntpSynced && getLocalTime(&t, 0)) {
    lv_obj_t* cal = lv_calendar_create(c);
    lv_obj_set_size(cal, lv_pct(100), lv_pct(100));
    lv_calendar_set_today_date(cal, t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
    lv_calendar_set_showed_date(cal, t.tm_year + 1900, t.tm_mon + 1);
    lv_calendar_header_arrow_create(cal);
  } else {
    lv_obj_t* l = lv_label_create(c);
    lv_label_set_text(l, "Jam belum tersinkron");
    lv_obj_center(l);
  }
  lv_tabview_set_active(tv, swTab, LV_ANIM_OFF);

}
static void refresh() {
  if (millis() - lastUi < 50) return;
  lastUi = millis();
  if (builtFor == SCR_NOTEPAD) { noteRefresh(); return; }
  if (builtFor == SCR_POMODORO) { pomoRefresh(); return; }
  if (builtFor == SCR_BACKUP) { bkRefresh(); return; }
  if (builtFor == SCR_ABOUT) { aboutRefresh(); return; }
  if (builtFor == SCR_CALL) { phoneRefresh(); return; }
  if (builtFor == SCR_AICHAT) { aiRefresh(); return; }
  if (builtFor == SCR_CHAT) { chatRefresh(); return; }
  if (builtFor == SCR_MEMO) { memoRefresh(); return; }
  if (builtFor == SCR_TRIVIA || builtFor == SCR_NEOPIXEL) { tnRefresh(); return; }
  if (builtFor == SCR_HWMON) { hwRefresh(); return; }
  if (builtFor == SCR_SETTINGS) { settSync(); return; }
  if (isApp(builtFor)) { appSync(false); return; }
  if (builtFor == SCR_CALC) {
    String p;
    if (calcOp) { p = calcFormatFloat(calcA); p += ' '; p += calcOp; }
    setText(calcPrev, p.c_str());
    setText(calcOut, calcInput.c_str());
    for (int r = 1; r <= 4; r++) {   // operator aktif disorot
      const bool on = calcOp && calcNew && calcLabelAt(r, 3)[0] == calcOp;
      lv_obj_set_style_bg_color(calcKeys[r * 4 + 3], lvh::C(on ? T().accent : T().surface2), 0);
      lv_obj_set_style_text_color(lv_obj_get_child(calcKeys[r * 4 + 3], 0), lvh::C(on ? appIconInk(T().accent) : T().accent), 0);
    }
    return;
  }
  swTab = (int)lv_tabview_get_tab_active(tv);
  char b[24];
  swFmt(b, sizeof(b), swElapsed, true);
  setText(swLbl, b);
  setText(swTxt, swRunning ? tr("Henti", "Stop") : tr("Mulai", "Start"));
  const uint32_t s = (tmRemain + (tmRunning ? 999UL : 0UL)) / 1000UL;
  if (tmRinging) strlcpy(b, tr("SELESAI!", "DONE!"), sizeof(b));
  else snprintf(b, sizeof(b), tr("Sisa %02u:%02u", "Left %02u:%02u"), (unsigned)(s / 60), (unsigned)(s % 60));
  setText(left, b);
  setText(tmTxt, tmRinging ? "Stop" : (tmRunning ? tr("Jeda", "Pause") : tr("Mulai", "Start")));
}
static void drop() {
  if (!scr) return;
  if (lv_screen_active() == scr) lv_screen_load(prev);
  lv_obj_delete(scr);
  scr = nullptr; lvtOpen = false;
  sList = sSc = sBg = sHi = nullptr; settFree(); appFree();
  lv_obj_invalidate(lv_screen_active());
  lvhPanelDirty = true;
}
static bool show(int kind) {
  lvh::ccEnd();                       // Control Center sudah ditutup -> lepas layarnya dulu
  if (!lvh::ensure()) return false;
  if (scr && (builtW != SCR_W || builtFor != kind)) drop();
  if (!scr) { builtFor = kind; prev = lv_screen_active(); build(); lastUi = 0; }
  lvtOpen = true;
  if (lv_screen_active() != scr) lv_screen_load(scr);
  return true;
}
}  // namespace lvt

bool lvtUse() { return lvhOn() && lvh::inited && !lvh::failed; }
void lvtDrop() { lvt::drop(); }
void lvtTick() {
  if (curScreen() != SCR_MUSIC) musLvLeave();
  if (curScreen() != SCR_BATTERY) battLvLeave();
  if (curScreen() != SCR_FILEEXPLORER) fxLvLeave();
  if (!lvt::scr || lvh::ccOn) return;
  if (curScreen() != lvt::builtFor) lvt::drop();
  else if ((lvt::builtFor == SCR_CALL && !callLvOn()) || (lvt::builtFor == SCR_AICHAT && !aiLvOn()) || (lvt::builtFor == SCR_ABOUT && !aboutLvOn()) || (lvt::builtFor == SCR_BACKUP && !bkLvOn())) { lvt::drop(); needRedraw = true; }   // LVTA_V1
  else if (lvt::builtFor == SCR_CHAT && !chatLvOn()) { lvt::drop(); needRedraw = true; }   // LVCM_V1
  else if (lvt::isApp(lvt::builtFor) && !lvaOn(lvt::builtFor)) { lvt::drop(); needRedraw = true; }   // LVAPPS_V1: pindah ke tampilan klasik
}
bool lvaOn(int k) {
  if (!lvtUse()) return false;
  if (k == SCR_MUSIC) return musLvWant();
  if (k == SCR_WEATHER) return wxaLvWant();
  if (k == SCR_BATTERY) return battLvWant();
  if (k == SCR_FILEEXPLORER) return fxLvWant();
  return false;
}
bool lvtCompose(LGFX_Sprite& s, int kind) {     // gambar ke canvas (animasi buka/tutup, App Switcher, toast)
  if (!lvtUse() || s.width() != SCR_W) return false;
  if (lvh::ccOn && controlCenterOpen) { s.fillSprite(T().bg); return true; }
  if (!lvt::show(kind)) return false;
  lvt::lastUi = 0; lvt::refresh();
  lvh::direct = false;
  lv_obj_invalidate(lvt::scr);
  lv_refr_now(lvh::disp);
  lvh::hasMiss = false;
  s.pushImage(0, 0, lvh::W, lvh::H, (lgfx::swap565_t*)lvh::shadow);
  drawToast(s);
  return true;
}
void lvtFrame(bool touched, int tx, int ty, bool plain) {
  if (!lvt::show(curScreen())) return;
  const bool resumed = millis() - lvt::lastFrame > 120;
  if (resumed) { lv_indev_reset(lvh::indev, NULL); if (touched) lv_indev_wait_release(lvh::indev); lvhPanelDirty = true; }
  lvh::tDown = touched;
  if (touched) { lvh::tX = tx; lvh::tY = ty; }
  if (lvt::builtFor == SCR_SETTINGS) { if (resumed) lvt::sTouchWas = touched; lvt::settTouch(touched, tx, ty); }
  { static bool wasPlain = true; if (plain && !wasPlain) lvhPanelDirty = true; wasPlain = plain; }
  {   // EDGE_BACK_LVGL_V1: geser dari tepi kiri/kanan = kembali
    static int ex = -1, ey = 0; static bool was = false, go = false;
    if (resumed) { was = touched; ex = -1; }
    if (touched && !was) {
      const int limit = lvt::builtFor == SCR_NOTEPAD ? SCR_H - lvh::kbBigH(SCR_H) : (lvt::builtFor == SCR_SETTINGS && kbVisible) ? kbY() : SCR_H - 16;
      ex = ((tx <= 12 || tx >= SCR_W - 12) && ty < limit) ? tx : -1; ey = ty; go = false;
    }
    if (touched && ex >= 0) {
      const int dx = abs(tx - ex), dy = abs(ty - ey);
      if (dx > 12 && dx * 10 > dy * 15) lv_indev_wait_release(lvh::indev);
      go = dx >= 60 && dx > dy;
    }
    if (!touched && was && ex >= 0 && go) lvt::backReq = true;
    was = touched;
  }
  lvt::refresh();
  if (lvt::scr && lvt::isApp(lvt::builtFor) && lva::act) lvt::appRun();   // LVAPPS_V1 (ketukan dari frame lalu)
  if (plain && lvhPanelDirty) { lvhPanelDirty = false; lv_obj_invalidate(lvt::scr); }
  rpAsyncFinish();
  lvh::direct = plain; lvh::changed = false;
  if (plain) display.startWrite();
  lv_timer_handler();
  if (plain) display.endWrite();
  lvh::direct = false;
  if (!plain && (lvh::changed || needRedraw)) { renderCurrentFrame(); push(); }
  needRedraw = false;
  lvt::lastFrame = millis();
  if (lvt::scr && lvt::builtFor == SCR_NOTEPAD) lvt::noteRun();
  if (lvt::scr && lvt::builtFor == SCR_SETTINGS) lvt::settRun();
  if (lvt::hwWantOld) { lvt::hwWantOld = false; hwmOld = true; vibTap(); lvt::drop(); needRedraw = true; }
  if (lvt::backReq) { lvt::backReq = false; vibTap(); if (!(curScreen() == SCR_MUSIC && lvt::scr && musLvBack())) navBack(); }
}
#else
bool lvaOn(int) { return false; }
bool lvtUse() { return false; }
void lvtDrop() {}
void lvtTick() {}
bool lvtCompose(LGFX_Sprite&, int) { return false; }
void lvtFrame(bool, int, int, bool) {}
#endif

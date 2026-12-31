// lvtools.h -- LVTOOLS_V2: layar Stopwatch/Timer (+ Kalender) digambar LVGL, mengganti layar lama di Accretion v3.
// Di-include dari lvtools_renphone.ino supaya variabel di features_renphone.ino terlihat.
#pragma once
#if defined(RP_BOARD_ACCRETION_V3)
namespace lvt {
static const char* tr(const char* id, const char* en) { return uiLang == LANG_ID ? id : en; }
static lv_obj_t *scr, *prev, *tv, *rm, *rs, *left, *tmTxt, *swLbl, *swTxt, *laps;
static bool backReq = false;
static uint32_t lastUi = 0, lastFrame = 0;
static int builtW = 0;
static int builtFor = -1;
static lv_obj_t *calcOut, *calcPrev, *calcPad;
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
  static char opt[400];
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
static lv_obj_t* calcKeys[23];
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
static int settTab = 0;
static bool settRebuild = false, settWantOld = false;
static lv_obj_t* settRow(lv_obj_t* par, const char* txt) {
  lv_obj_t* l = lv_label_create(par);
  lv_label_set_text(l, txt);
  return l;
}
static void onBright(lv_event_t* e) { brightness = lv_slider_get_value((lv_obj_t*)lv_event_get_target(e)); display.setBrightness(brightness); }
static void onTheme(lv_event_t* e) { themeIdx = lv_dropdown_get_selected((lv_obj_t*)lv_event_get_target(e)); saveTheme(); settRebuild = true; }
static void onRot(lv_event_t* e) { autoRotateEnabled = lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED); saveAutoRotatePref(); }
static void onKbStyle(lv_event_t* e) { kbStyleSet(lv_dropdown_get_selected((lv_obj_t*)lv_event_get_target(e))); }
static void onKbSize(lv_event_t* e) { kbSizePct = lv_slider_get_value((lv_obj_t*)lv_event_get_target(e)) * KB_SIZE_STEP; saveKbSize(); }
static int settGo = -1;
static void onSettGo(lv_event_t* e) { settGo = (int)(intptr_t)lv_event_get_user_data(e); }
static void onBlur(lv_event_t* e) {
  rpBlurScroll = lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED); saveBlurScroll();
  ccCacheValid = false; ccBgValid = false; homeCacheValid = false;
}
static void onFxLite(lv_event_t* e) {
  rpFxLite = lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED); saveFxLite();
  if (rpFxLite) wpBlurFree(); else if (wallpaperReady) wpBlurBake();
  homeCacheValid = false; homeBandReady = false; ccCacheValid = false; ccBgValid = false;
}
static void onLang(lv_event_t* e) {
  uiLang = lv_dropdown_get_selected((lv_obj_t*)lv_event_get_target(e)) ? LANG_ID : LANG_EN; saveLangPref();
  ccCacheValid = false; ccBgValid = false; homeCacheValid = false;
}
static void settLink(lv_obj_t* par, const char* txt, int screen) {
  lv_obj_t* b = lv_button_create(par);
  lv_obj_set_width(b, lv_pct(100));
  lv_label_set_text(lv_label_create(b), txt);
  lv_obj_add_event_cb(b, onSettGo, LV_EVENT_CLICKED, (void*)(intptr_t)screen);
}
static void settToggle(lv_obj_t* par, const char* txt, bool on, lv_event_cb_t cb) {
  settRow(par, txt);
  lv_obj_t* w = lv_switch_create(par);
  if (on) lv_obj_add_state(w, LV_STATE_CHECKED);
  lv_obj_add_event_cb(w, cb, LV_EVENT_VALUE_CHANGED, NULL);
}
static void onSettOld(lv_event_t*) { settWantOld = true; }
static lv_obj_t* slider(lv_obj_t* par, int lo, int hi, int val, lv_event_cb_t cb, lv_event_code_t ev) {
  lv_obj_t* s = lv_slider_create(par);
  lv_obj_set_width(s, lv_pct(90));
  lv_slider_set_range(s, lo, hi);
  lv_slider_set_value(s, val, LV_ANIM_OFF);
  lv_obj_add_event_cb(s, cb, ev, NULL);
  return s;
}
static lv_obj_t* settPane(const char* name) {
  lv_obj_t* p = lv_tabview_add_tab(tv, name);
  lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(p, 12, 0);
  return p;
}
static int settBuilt = -1;
static const char* settCatName(int p) {
  const char* n[5] = { tr("Tampilan", "Display"), "Keyboard", tr("Performa", "Performance"), tr("Sistem", "System"), tr("Lainnya", "More") };
  return n[p];
}
static void onSettPage(lv_event_t* e) { settLvPage = (int)(intptr_t)lv_event_get_user_data(e); }
static void onKbPick(lv_event_t* e) { kbStyleSet((int)(intptr_t)lv_event_get_user_data(e)); settRebuild = true; }
static lv_color_t tc(uint32_t c) {   // warna ikut tema, seperti gaya lama
  if (c == 0x161B2B) return lvh::C(T().surface);
  if (c == 0x262D45) return lvh::C(T().surface2);
  if (c == 0xFFFFFF) return lvh::C(T().text);
  if (c == 0x8B93AD) return lvh::C(T().subtext);
  return lv_color_hex(c);
}
static lv_obj_t* settCardBase(lv_obj_t* o, uint32_t col) {
  lv_obj_set_style_radius(o, 18, 0);
  lv_obj_set_style_bg_color(o, tc(col), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(o, 0, 0);
  lv_obj_set_style_shadow_width(o, 0, 0);
  return o;
}
static lv_obj_t* settText(lv_obj_t* par, const char* t, uint32_t col) {
  lv_obj_t* l = lv_label_create(par);
  lv_label_set_text(l, t);
  lv_obj_set_style_text_color(l, tc(col), 0);
  return l;
}
static lv_obj_t* settBox(lv_obj_t* par, const char* title) {
  lv_obj_t* c = settCardBase(lv_obj_create(par), 0x161B2B);
  lv_obj_set_width(c, lv_pct(100));
  lv_obj_set_height(c, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_all(c, 14, 0);
  lv_obj_set_style_pad_row(c, 14, 0);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  if (title) settText(c, title, 0x8B93AD);
  return c;
}
static void settNav(lv_obj_t* par, const char* t, lv_event_cb_t cb, int arg) {
  lv_obj_t* r = settCardBase(lv_button_create(par), 0x161B2B);
  lv_obj_set_size(r, lv_pct(100), 48);
  lv_obj_add_event_cb(r, cb, LV_EVENT_CLICKED, (void*)(intptr_t)arg);
  lv_obj_align(settText(r, t, 0xFFFFFF), LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_align(settText(r, LV_SYMBOL_RIGHT, 0x8B93AD), LV_ALIGN_RIGHT_MID, 0, 0);
}
static void settSwitch(lv_obj_t* par, const char* t, bool on, lv_event_cb_t cb) {
  lv_obj_t* c = settCardBase(lv_obj_create(par), 0x161B2B);
  lv_obj_set_size(c, lv_pct(100), 60);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_align(settText(c, t, 0xFFFFFF), LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_t* w = lv_switch_create(c);
  lv_obj_align(w, LV_ALIGN_RIGHT_MID, 0, 0);
  if (on) lv_obj_add_state(w, LV_STATE_CHECKED);
  lv_obj_add_event_cb(w, cb, LV_EVENT_VALUE_CHANGED, NULL);
}
static void settOldOpen(int page) { settPage = page; settScroll = 0; settWantOld = true; }
static void onSettOldPage(lv_event_t* e) { settOldOpen((int)(intptr_t)lv_event_get_user_data(e)); }
static void onSettSearch(lv_event_t*) { settOldOpen(0); settFocus = 2; kbTarget = &settQuery; kbVisible = true; kbMode = KB_LOWER; }
static void onSettRot(lv_event_t*) { autoRotateEnabled = !autoRotateEnabled; saveAutoRotatePref(); settRebuild = true; }
static void onSettTheme(lv_event_t*) { themeIdx = (themeIdx + 1) % THEME_COUNT; saveTheme(); initAppColors(); settRebuild = true; }
static lv_obj_t* settTile(lv_obj_t* par, int w, int h, lv_event_cb_t cb, int arg) {
  lv_obj_t* r = settCardBase(lv_button_create(par), 0x161B2B);
  lv_obj_set_size(r, w, h);
  lv_obj_add_event_cb(r, cb, LV_EVENT_CLICKED, (void*)(intptr_t)arg);
  return r;
}
static void settHome() {
  lv_obj_t* body = lv_obj_create(scr);
  lv_obj_remove_style_all(body);
  lv_obj_set_size(body, SCR_W, SCR_H - 52);
  lv_obj_set_pos(body, 0, 52);
  lv_obj_set_style_pad_all(body, 8, 0);
  lv_obj_set_style_pad_row(body, 8, 0);
  lv_obj_set_style_pad_column(body, 8, 0);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_scroll_dir(body, LV_DIR_VER);
  const int fw = SCR_W - 16, tw = (fw - 16) / 3;
  lv_obj_t* s = settTile(body, fw, 40, onSettSearch, 0);
  lv_obj_set_style_radius(s, 20, 0);
  lv_obj_align(settText(s, tr("Cari pengaturan", "Search settings"), 0x8B93AD), LV_ALIGN_LEFT_MID, 4, 0);
  lv_obj_t* me = settTile(body, fw, 60, onSettGo, SCR_OWNER);
  lv_obj_align(settText(me, ownerName(), 0xFFFFFF), LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_align(settText(me, tr("Profil", "Profile"), 0x8B93AD), LV_ALIGN_BOTTOM_LEFT, 0, 0);
  const bool wf = WiFi.status() == WL_CONNECTED;
  const char* nm[3] = { "Wi-Fi", tr("Rotasi", "Rotation"), tr("Tema", "Theme") };
  String st[3] = { wf ? WiFi.SSID() : String(tr("Mati", "Off")), String(autoRotateEnabled ? tr("Aktif", "On") : tr("Mati", "Off")), String(themes[themeIdx].name) };
  lv_event_cb_t cb[3] = { onSettOldPage, onSettRot, onSettTheme };
  for (int i = 0; i < 3; i++) {
    lv_obj_t* q = settTile(body, tw, 66, cb[i], 3);
    lv_obj_set_style_pad_all(q, 8, 0);
    lv_obj_align(settText(q, nm[i], 0xFFFFFF), LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_t* v = settText(q, st[i].c_str(), 0x8B93AD);
    lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
    lv_obj_set_size(v, tw - 16, 18);
    lv_obj_align(v, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  }
  slider(settBox(body, tr("Kecerahan", "Brightness")), 10, 255, brightness, onBright, LV_EVENT_VALUE_CHANGED);
  struct Cat { const char* t; bool old; int page; };
  const Cat cat[7] = { { tr("Tampilan", "Display"), false, 0 }, { "Keyboard", false, 1 }, { "Pet", true, 6 }, { tr("Kinerja", "Performance"), true, 2 },
                       { "Wi-Fi", true, 3 }, { tr("Sensor & Layar", "Sensors & Screen"), true, 4 }, { tr("Sistem", "System"), false, 3 } };
  for (int i = 0; i < 7; i++) {
    lv_obj_t* r = settTile(body, fw, 48, cat[i].old ? onSettOldPage : onSettPage, cat[i].page);
    lv_obj_align(settText(r, cat[i].t, 0xFFFFFF), LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_align(settText(r, LV_SYMBOL_RIGHT, 0x8B93AD), LV_ALIGN_RIGHT_MID, 0, 0);
  }
}
static void settDetail(int page) {
  lv_obj_t* body = lv_obj_create(scr);
  lv_obj_set_size(body, SCR_W, SCR_H - 52);
  lv_obj_set_pos(body, 0, 52);
  lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(body, 0, 0);
  lv_obj_set_style_pad_all(body, 8, 0);
  lv_obj_set_style_pad_row(body, 8, 0);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
  if (page == 0) {
    slider(settBox(body, tr("Kecerahan", "Brightness")), 10, 255, brightness, onBright, LV_EVENT_VALUE_CHANGED);
    lv_obj_t* th = lv_dropdown_create(settBox(body, tr("Tema", "Theme")));
    lv_obj_set_width(th, lv_pct(100));
    lv_dropdown_clear_options(th);
    for (int i = 0; i < THEME_COUNT; i++) lv_dropdown_add_option(th, themes[i].name, LV_DROPDOWN_POS_LAST);
    lv_dropdown_set_selected(th, themeIdx);
    lv_obj_add_event_cb(th, onTheme, LV_EVENT_VALUE_CHANGED, NULL);
    settSwitch(body, tr("Rotasi otomatis", "Auto-rotate"), autoRotateEnabled, onRot);
    settNav(body, "Wallpaper", onSettGo, SCR_THEME);
    settNav(body, tr("Atur Home", "Edit Home"), onSettGo, SCR_HOMEEDIT);
  } else if (page == 1) {
    const char* KB[5] = { tr("Kaca", "Glass"), tr("Kotak", "Square"), tr("Bulat", "Round"), tr("Garis", "Outline"), tr("Polos", "Plain") };
    lv_obj_t* box = settBox(body, tr("Model tombol", "Key style"));
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(box, 8, 0);
    lv_obj_set_width(lv_obj_get_child(box, 0), lv_pct(100));
    for (int i = 0; i < 5; i++) {
      lv_obj_t* k = settCardBase(lv_button_create(box), i == kbStyleGet() ? 0x0EA5B7 : 0x262D45);
      lv_obj_set_size(k, 76, 44);
      lv_obj_set_style_radius(k, i == 1 ? 2 : (i == 2 ? 22 : 8), 0);
      if (i == 3) { lv_obj_set_style_border_width(k, 2, 0); lv_obj_set_style_border_color(k, lv_color_hex(0x8B93AD), 0); }
      lv_obj_add_event_cb(k, onKbPick, LV_EVENT_CLICKED, (void*)(intptr_t)i);
      lv_obj_center(settText(k, KB[i], 0xFFFFFF));
    }
    slider(settBox(body, tr("Ukuran", "Size")), KB_SIZE_MIN / KB_SIZE_STEP, KB_SIZE_MAX / KB_SIZE_STEP, kbSizePct / KB_SIZE_STEP, onKbSize, LV_EVENT_RELEASED);
  } else if (page == 2) {
    settSwitch(body, tr("Blur saat scroll", "Blur while scrolling"), rpBlurScroll, onBlur);
    settSwitch(body, tr("Efek visual ringan", "Light visual effects"), rpFxLite, onFxLite);
  } else if (page == 3) {
    lv_obj_t* lg = lv_dropdown_create(settBox(body, tr("Bahasa", "Language")));
    lv_obj_set_width(lg, lv_pct(100));
    lv_dropdown_set_options(lg, "English\nIndonesia");
    lv_dropdown_set_selected(lg, uiLang == LANG_ID ? 1 : 0);
    lv_obj_add_event_cb(lg, onLang, LV_EVENT_VALUE_CHANGED, NULL);
    settNav(body, tr("Profil", "Profile"), onSettGo, SCR_OWNER);
    settNav(body, "Backup & Restore", onSettGo, SCR_BACKUP);
    settNav(body, tr("Opsi Developer", "Developer options"), onSettGo, SCR_DEVOPT);
    settNav(body, "About Phone", onSettGo, SCR_ABOUT);
  } else {
    settText(settBox(body, NULL), tr("Wi-Fi, PIN, jam, Pet, daya, reset", "Wi-Fi, PIN, clock, Pet, power, reset"), 0x8B93AD);
    settNav(body, tr("Buka Setting lama", "Open classic Settings"), onSettOld, 0);
  }
}
static void onSettBack(lv_event_t* e) { if (settLvPage >= 0) settLvPage = -1; else onBack(e); }
static void buildSett() {
  settRebuild = settWantOld = false; settGo = -1; settBuilt = settLvPage;
  lv_obj_set_style_bg_color(scr, lvh::C(T().bg), 0);
  lv_obj_t* t = settText(scr, settLvPage < 0 ? tr("Pengaturan", "Settings") : settCatName(settLvPage), 0xFFFFFF);
#if LV_FONT_MONTSERRAT_20
  lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
#endif
  lv_obj_set_pos(t, 14, 17);
  if (settLvPage < 0) settHome(); else settDetail(settLvPage);
}
static void drop();
static void settRun() {
  if (settGo >= 0) {
    const int to = settGo; settGo = -1;
    settKeepPage = true; settKeepScroll = settScroll; vibTap();
    navPush((Screen)to);
    return;
  }
  if (settWantOld) { settWantOld = false; settOld = true; settFromLv = true; vibTap(); drop(); needRedraw = true; return; }
  if (settRebuild || settBuilt != settLvPage) { lv_obj_clean(scr); buildSett(); }
}
static void build() {
  builtW = SCR_W;
  const bool land = SCR_W > SCR_H;
  scr = lv_obj_create(NULL);
  lv_obj_set_style_bg_color(scr, lvh::C(T().bg), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  if (builtFor == SCR_CALC) { buildCalc(); return; }
  if (builtFor == SCR_NOTEPAD) { buildNote(); return; }
  if (builtFor == SCR_HWMON) { buildHw(); return; }
  if (builtFor == SCR_SETTINGS) { buildSett(); return; }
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
static void setText(lv_obj_t* l, const char* s) { if (strcmp(lv_label_get_text(l), s)) lv_label_set_text(l, s); }
static void refresh() {
  if (millis() - lastUi < 50) return;
  lastUi = millis();
  if (builtFor == SCR_NOTEPAD) { noteRefresh(); return; }
  if (builtFor == SCR_HWMON) { hwRefresh(); return; }
  if (builtFor == SCR_SETTINGS) return;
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
void lvtTick() { if (lvt::scr && curScreen() != lvt::builtFor && !lvh::ccOn) lvt::drop(); }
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
  {   // EDGE_BACK_LVGL_V1: geser dari tepi kiri/kanan = kembali
    static int ex = -1, ey = 0; static bool was = false, go = false;
    if (resumed) { was = touched; ex = -1; }
    if (touched && !was) {
      const int limit = lvt::builtFor == SCR_NOTEPAD ? SCR_H - lvh::kbBigH(SCR_H) : SCR_H - 16;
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
  if (lvt::backReq) { lvt::backReq = false; vibTap(); navBack(); }
}
#else
bool lvtUse() { return false; }
void lvtDrop() {}
void lvtTick() {}
bool lvtCompose(LGFX_Sprite&, int) { return false; }
void lvtFrame(bool, int, int, bool) {}
#endif

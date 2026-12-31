#!/usr/bin/env python3
# LVSETT_V3: Setting gaya kartu. Jalankan SESUDAH apply_lvsett2.py, dari akar repo.
import pathlib, sys
D = pathlib.Path("firmware/phone")
files = {n: (D / n).read_bytes().decode() for n in ("lvtools.h", "phone.ino")}
crlf = {n: "\r\n" in s for n, s in files.items()}
files = {n: s.replace("\r\n", "\n") for n, s in files.items()}
if "settCardBase" in files["lvtools.h"]: sys.exit("LVSETT_V3 sudah terpasang.")
def sub(n, old, new):
    if files[n].count(old) != 1: sys.exit(f"Gagal di {n}: {old!r}. Tidak ada yang diubah.")
    files[n] = files[n].replace(old, new)

s = files["lvtools.h"]
a, b = s.find("static void buildSett() {"), s.find("static void build() {\n")
if a < 0 or b < a or "onSettGo" not in s: sys.exit("Gagal: jalankan apply_lvsett2.py dulu. Tidak ada yang diubah.")
new = r'''static int settBuilt = -1;
static const char* const SETT_CAT[5] = { "Tampilan", "Keyboard", "Performa", "Sistem", "Lainnya" };
static void onSettPage(lv_event_t* e) { settLvPage = (int)(intptr_t)lv_event_get_user_data(e); }
static void onKbPick(lv_event_t* e) { kbStyleSet((int)(intptr_t)lv_event_get_user_data(e)); settRebuild = true; }
static lv_obj_t* settCardBase(lv_obj_t* o, uint32_t col) {
  lv_obj_set_style_radius(o, 18, 0);
  lv_obj_set_style_bg_color(o, lv_color_hex(col), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(o, 0, 0);
  lv_obj_set_style_shadow_width(o, 0, 0);
  return o;
}
static lv_obj_t* settText(lv_obj_t* par, const char* t, uint32_t col) {
  lv_obj_t* l = lv_label_create(par);
  lv_label_set_text(l, t);
  lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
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
static void settHome() {
  const bool land = SCR_W > SCR_H;
  static const char* const IC[5] = { LV_SYMBOL_IMAGE, LV_SYMBOL_KEYBOARD, LV_SYMBOL_CHARGE, LV_SYMBOL_SETTINGS, LV_SYMBOL_LIST };
  static const uint32_t COL[5] = { 0x6366F1, 0x0EA5B7, 0xD97706, 0xDB2777, 0x475569 };
  const int cols = land ? 3 : 2, w = (SCR_W - 8 * (cols + 1)) / cols, h = land ? 100 : 108;
  for (int i = 0; i < 5; i++) {
    lv_obj_t* c = settCardBase(lv_button_create(scr), 0x161B2B);
    lv_obj_set_size(c, (!land && i == 4) ? SCR_W - 16 : w, h);
    lv_obj_set_pos(c, 8 + (i % cols) * (w + 8), 56 + (i / cols) * (h + 8));
    lv_obj_add_event_cb(c, onSettPage, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    lv_obj_t* dot = settCardBase(lv_obj_create(c), COL[i]);
    lv_obj_set_size(dot, 44, 44);
    lv_obj_set_style_pad_all(dot, 0, 0);
    lv_obj_remove_flag(dot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(dot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(dot, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_center(settText(dot, IC[i], 0xFFFFFF));
    lv_obj_align(settText(c, SETT_CAT[i], 0xFFFFFF), LV_ALIGN_BOTTOM_LEFT, 0, 0);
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
    slider(settBox(body, "Kecerahan"), 10, 255, brightness, onBright, LV_EVENT_VALUE_CHANGED);
    lv_obj_t* th = lv_dropdown_create(settBox(body, "Tema"));
    lv_obj_set_width(th, lv_pct(100));
    lv_dropdown_clear_options(th);
    for (int i = 0; i < THEME_COUNT; i++) lv_dropdown_add_option(th, themes[i].name, LV_DROPDOWN_POS_LAST);
    lv_dropdown_set_selected(th, themeIdx);
    lv_obj_add_event_cb(th, onTheme, LV_EVENT_VALUE_CHANGED, NULL);
    settSwitch(body, "Rotasi otomatis", autoRotateEnabled, onRot);
    settNav(body, "Wallpaper", onSettGo, SCR_THEME);
    settNav(body, "Atur Home", onSettGo, SCR_HOMEEDIT);
  } else if (page == 1) {
    static const char* const KB[5] = { "Kaca", "Kotak", "Bulat", "Garis", "Polos" };
    lv_obj_t* box = settBox(body, "Model tombol");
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
    slider(settBox(body, "Ukuran"), KB_SIZE_MIN / KB_SIZE_STEP, KB_SIZE_MAX / KB_SIZE_STEP, kbSizePct / KB_SIZE_STEP, onKbSize, LV_EVENT_RELEASED);
  } else if (page == 2) {
    settSwitch(body, "Blur saat scroll", rpBlurScroll, onBlur);
    settSwitch(body, "Efek visual ringan", rpFxLite, onFxLite);
  } else if (page == 3) {
    lv_obj_t* lg = lv_dropdown_create(settBox(body, "Bahasa"));
    lv_obj_set_width(lg, lv_pct(100));
    lv_dropdown_set_options(lg, "English\nIndonesia");
    lv_dropdown_set_selected(lg, uiLang == LANG_ID ? 1 : 0);
    lv_obj_add_event_cb(lg, onLang, LV_EVENT_VALUE_CHANGED, NULL);
    settNav(body, "Profil", onSettGo, SCR_OWNER);
    settNav(body, "Backup & Restore", onSettGo, SCR_BACKUP);
    settNav(body, "Opsi Developer", onSettGo, SCR_DEVOPT);
    settNav(body, "About Phone", onSettGo, SCR_ABOUT);
  } else {
    settText(settBox(body, NULL), "Wi-Fi, PIN, jam, Pet, daya, reset", 0x8B93AD);
    settNav(body, "Buka Setting lama", onSettOld, 0);
  }
}
static void onSettBack(lv_event_t* e) { if (settLvPage >= 0) settLvPage = -1; else onBack(e); }
static void buildSett() {
  settRebuild = settWantOld = false; settGo = -1; settBuilt = settLvPage;
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x0B0E17), 0);
  lv_obj_t* x = settCardBase(lv_button_create(scr), 0x161B2B);
  lv_obj_set_size(x, 40, 40);
  lv_obj_set_pos(x, 8, 8);
  lv_obj_add_event_cb(x, onSettBack, LV_EVENT_CLICKED, NULL);
  lv_obj_center(settText(x, LV_SYMBOL_LEFT, 0xFFFFFF));
  lv_obj_t* t = settText(scr, settLvPage < 0 ? "Pengaturan" : SETT_CAT[settLvPage], 0xFFFFFF);
#if LV_FONT_MONTSERRAT_32
  lv_obj_set_style_text_font(t, &lv_font_montserrat_32, 0);
#endif
  lv_obj_set_pos(t, 60, 12);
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
  if (settWantOld) { settWantOld = false; settOld = true; vibTap(); drop(); needRedraw = true; return; }
  if (settRebuild || settBuilt != settLvPage) { lv_obj_clean(scr); buildSett(); }
}
'''
files["lvtools.h"] = s[:a] + new + s[b:]
sub("phone.ino", "bool hwmOld=false, settOld=false;", "bool hwmOld=false, settOld=false; int settLvPage=-1;")
sub("phone.ino", "} else { settOld=false; settPage=0;", "} else { settOld=false; settLvPage=-1; settPage=0;")
sub("phone.ino", "bool settSubBack(){\n", "bool settSubBack(){\n  if(!settOld && settLvPage>=0){ settLvPage=-1; needRedraw=true; return true; }   // LVSETT_V3\n")
for n, t in files.items(): (D / n).write_bytes((t.replace("\n", "\r\n") if crlf[n] else t).encode())
print("LVSETT_V3 terpasang")

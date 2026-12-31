#!/usr/bin/env python3
# KBMODEL_V1 + LVSETT_V1: model keyboard + Setting LVGL. Jalankan SESUDAH apply_lvhwmon.py.
import pathlib, sys
D = pathlib.Path("firmware/phone")
files = {}
def sub(f, old, new):
    if f not in files: files[f] = (D / f).read_bytes().decode()
    s = files[f]
    if "\r\n" in s: old, new = old.replace("\n", "\r\n"), new.replace("\n", "\r\n")
    if s.count(old) != 1: sys.exit(f"Gagal di {f}: {old!r} ketemu {s.count(old)}x. Tidak ada yang diubah.")
    files[f] = s.replace(old, new)
P, H = "phone.ino", "lvtools.h"
if "buildSett" in (D / H).read_text(): sys.exit("Sudah terpasang.")

# ---- model keyboard ----
sub(P, "void drawKb(LGFX_Sprite& s){\n", r'''int kbStyle=-1;   // KBMODEL_V1: 0 Kaca, 1 Kotak, 2 Bulat, 3 Garis, 4 Polos
int kbStyleGet(){
  if(kbStyle<0){ Preferences p; p.begin("ui",true); kbStyle=constrain((int)p.getInt("kbst",0),0,4); p.end(); }
  return kbStyle;
}
void kbStyleSet(int v){ kbStyle=v; Preferences p; p.begin("ui",false); p.putInt("kbst",v); p.end(); }
void drawKb(LGFX_Sprite& s){
''')
sub(P, "    if(solid) nyxAaRR(s,q.x,q.y,q.w,q.h,kr,T().accent);\n    else kbGlassKey(", r'''    const int st=kbStyleGet();
    const int rr = st==1 ? 2 : (st==2 ? min(q.w,q.h)/2 : kr);
    if(solid) nyxAaRR(s,q.x,q.y,q.w,q.h,rr,T().accent);
    else if(st==1) nyxAaRR(s,q.x,q.y,q.w,q.h,rr,pr?T().accent2:T().surface2);
    else if(st==3) nyxAaRRRing(s,q.x,q.y,q.w,q.h,rr,pr?T().accent:T().subtext);
    else if(st==4){ if(pr) nyxAaRR(s,q.x,q.y,q.w,q.h,rr,T().surface2); }
    else kbGlassKey(''')
sub(P, "s,q.x,q.y,q.w,q.h,kr, fn?", "s,q.x,q.y,q.w,q.h,rr, fn?")
sub(H, "  lv_keyboard_set_textarea(kb, noteTa);\n", r'''  lv_keyboard_set_textarea(kb, noteTa);
  const int st = kbStyleGet();
  lv_obj_set_style_radius(kb, st == 1 ? 0 : (st == 2 ? LV_RADIUS_CIRCLE : 8), LV_PART_ITEMS);
  if (st == 3) lv_obj_set_style_border_width(kb, 2, LV_PART_ITEMS);
  if (st >= 3) lv_obj_set_style_bg_opa(kb, LV_OPA_TRANSP, LV_PART_ITEMS);
''')

# ---- Setting LVGL dua panel ----
sub(H, "static void build() {\n", r'''static int settTab = 0;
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
static void buildSett() {
  const bool land = SCR_W > SCR_H;
  settRebuild = settWantOld = false;
  tv = lv_tabview_create(scr);
  lv_obj_set_size(tv, SCR_W, SCR_H - 40);
  lv_tabview_set_tab_bar_position(tv, land ? LV_DIR_LEFT : LV_DIR_TOP);
  lv_tabview_set_tab_bar_size(tv, land ? 110 : 36);
  lv_obj_t* a = settPane("Tampilan");
  lv_obj_t* k = settPane("Keyboard");
  lv_obj_t* m = settPane("Lainnya");

  settRow(a, "Kecerahan");
  slider(a, 10, 255, brightness, onBright, LV_EVENT_VALUE_CHANGED);
  settRow(a, "Tema");
  lv_obj_t* th = lv_dropdown_create(a);
  lv_dropdown_clear_options(th);
  for (int i = 0; i < THEME_COUNT; i++) lv_dropdown_add_option(th, themes[i].name, LV_DROPDOWN_POS_LAST);
  lv_dropdown_set_selected(th, themeIdx);
  lv_obj_add_event_cb(th, onTheme, LV_EVENT_VALUE_CHANGED, NULL);
  settRow(a, "Rotasi otomatis");
  lv_obj_t* sw = lv_switch_create(a);
  if (autoRotateEnabled) lv_obj_add_state(sw, LV_STATE_CHECKED);
  lv_obj_add_event_cb(sw, onRot, LV_EVENT_VALUE_CHANGED, NULL);

  settRow(k, "Model tombol");
  lv_obj_t* md = lv_dropdown_create(k);
  lv_dropdown_set_options(md, "1. Kaca\n2. Kotak\n3. Bulat\n4. Garis\n5. Polos");
  lv_dropdown_set_selected(md, kbStyleGet());
  lv_obj_add_event_cb(md, onKbStyle, LV_EVENT_VALUE_CHANGED, NULL);
  settRow(k, "Ukuran");
  slider(k, KB_SIZE_MIN / KB_SIZE_STEP, KB_SIZE_MAX / KB_SIZE_STEP, kbSizePct / KB_SIZE_STEP, onKbSize, LV_EVENT_RELEASED);

  settRow(m, "Wi-Fi, wallpaper, sistem, dll.");
  lv_obj_t* b = lv_button_create(m);
  lv_label_set_text(lv_label_create(b), "Buka Setting lama");
  lv_obj_add_event_cb(b, onSettOld, LV_EVENT_CLICKED, NULL);
  lv_tabview_set_active(tv, settTab, LV_ANIM_OFF);
  backButton();
}
static void settRun() {
  if (!settRebuild && !settWantOld) return;
  settTab = lv_tabview_get_tab_active(tv);
  if (settWantOld) settOld = true;
  settRebuild = settWantOld = false;
  drop(); needRedraw = true;
}
static void build() {
''')
sub(H, "if (builtFor == SCR_HWMON) { buildHw(); return; }\n",
       "if (builtFor == SCR_HWMON) { buildHw(); return; }\n  if (builtFor == SCR_SETTINGS) { buildSett(); return; }\n")
sub(H, "if (builtFor == SCR_HWMON) { hwRefresh(); return; }\n",
       "if (builtFor == SCR_HWMON) { hwRefresh(); return; }\n  if (builtFor == SCR_SETTINGS) return;\n")
sub(H, "lvt::noteRun();\n", "lvt::noteRun();\n  if (lvt::scr && lvt::builtFor == SCR_SETTINGS) lvt::settRun();\n")
sub(P, "bool hwmOld=false;", "bool hwmOld=false, settOld=false;")
sub(P, "(curScreen()==SCR_HWMON && !hwmOld)) && !locked", "(curScreen()==SCR_HWMON && !hwmOld) || (curScreen()==SCR_SETTINGS && !settOld && !settJumpCode)) && !locked")
sub(P, "} else { settPage=0; settQuery=\"\";", "} else { settOld=false; settPage=0; settQuery=\"\";")
sub(P, "void drawSettings(LGFX_Sprite& s){\n", "void drawSettings(LGFX_Sprite& s){\n  if(settJumpCode) settOld=true;\n  if(!settOld && lvtCompose(s, SCR_SETTINGS)) return;   // LVSETT_V1\n")
sub(P, "void settingsTouch(int x,int y,bool held,bool isNew){\n", "void settingsTouch(int x,int y,bool held,bool isNew){\n  if(!settOld && lvtUse()) return;   // LVSETT_V1\n")
# scroll hardware tidak boleh aktif saat layar LVGL tampil
W = "hwscroll_renphone.ino"
for fn in ("bool rpScrollScreen(){\n", "static bool hwsGenScreenOk(){\n"):
    sub(W, fn, fn + "  if(lvtOpen) return false;   // LVSETT_V1\n")
for f, s in files.items(): (D / f).write_bytes(s.encode())
print("Terpasang:", ", ".join(files))

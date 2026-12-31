#!/usr/bin/env python3
# LVSETT_V2: tab Performa + Sistem. Jalankan SESUDAH apply_kbmodel.py.
import pathlib, sys
p = pathlib.Path("firmware/phone/lvtools.h")
s = p.read_bytes().decode()
crlf = "\r\n" in s
s = s.replace("\r\n", "\n")
if "onSettGo" in s: sys.exit("LVSETT_V2 sudah terpasang.")
def sub(old, new):
    global s
    if s.count(old) != 1: sys.exit(f"Gagal: {old!r} ketemu {s.count(old)}x. Tidak ada yang diubah.")
    s = s.replace(old, new)

sub("static void onSettOld(", r'''static int settGo = -1;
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
static void onSettOld(''')

sub("  settRebuild = settWantOld = false;\n  tv =", "  settRebuild = settWantOld = false; settGo = -1;\n  tv =")
sub('  lv_obj_t* m = settPane("Lainnya");\n', '''  lv_obj_t* f = settPane("Performa");
  lv_obj_t* y = settPane("Sistem");
  lv_obj_t* m = settPane("Lainnya");

  settToggle(f, "Blur saat scroll", rpBlurScroll, onBlur);
  settToggle(f, "Efek visual ringan", rpFxLite, onFxLite);

  settRow(y, "Bahasa");
  lv_obj_t* lg = lv_dropdown_create(y);
  lv_dropdown_set_options(lg, "English\\nIndonesia");
  lv_dropdown_set_selected(lg, uiLang == LANG_ID ? 1 : 0);
  lv_obj_add_event_cb(lg, onLang, LV_EVENT_VALUE_CHANGED, NULL);
  settLink(y, "Profil", SCR_OWNER);
  settLink(y, "Backup & Restore", SCR_BACKUP);
  settLink(y, "Opsi Developer", SCR_DEVOPT);
  settLink(y, "About Phone", SCR_ABOUT);
''')
sub("  lv_obj_add_event_cb(sw, onRot, LV_EVENT_VALUE_CHANGED, NULL);\n", '''  lv_obj_add_event_cb(sw, onRot, LV_EVENT_VALUE_CHANGED, NULL);
  settLink(a, "Wallpaper", SCR_THEME);
  settLink(a, "Atur Home", SCR_HOMEEDIT);
''')
sub("  if (!settRebuild && !settWantOld) return;\n", '''  if (settGo >= 0) {
    const int to = settGo; settGo = -1;
    settTab = lv_tabview_get_tab_active(tv);
    settKeepPage = true; settKeepScroll = settScroll; vibTap();
    navPush((Screen)to);
    return;
  }
  if (!settRebuild && !settWantOld) return;
''')
p.write_bytes((s.replace("\n", "\r\n") if crlf else s).encode())
print("LVSETT_V2 terpasang")

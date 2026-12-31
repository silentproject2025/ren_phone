#!/usr/bin/env python3
# LVCALC_V1: Kalkulator digambar LVGL (Accretion v3). Jalankan dari akar repo.
import pathlib, sys
D = pathlib.Path("firmware/phone")
files = {}
def sub(f, old, new):
    if f not in files: files[f] = (D / f).read_bytes().decode()
    s = files[f]
    if "\r\n" in s: old, new = old.replace("\n", "\r\n"), new.replace("\n", "\r\n")
    if s.count(old) != 1: sys.exit(f"Gagal di {f}: {old!r} ketemu {s.count(old)}x. Tidak ada yang diubah.")
    files[f] = s.replace(old, new)

H = "lvtools.h"
sub(H, "static int builtW = 0;\n", r'''static int builtW = 0;
static int builtFor = -1;
static lv_obj_t *calcOut, *calcPrev, *calcPad;
static const char* calcMap[32];
''')

sub(H, "static void build() {\n", r'''static void calcFillMap() {
  int n = 0;
  for (int r = 0; r < 6; r++) {
    for (int c = 0; c < (r == 5 ? 3 : 4); c++) calcMap[n++] = calcLabelAt(r, c);
    calcMap[n++] = r < 5 ? "\n" : "";
  }
}
static void onCalcKey(lv_event_t*) {
  const uint32_t id = lv_buttonmatrix_get_selected_button(calcPad);
  const char* l = lv_buttonmatrix_get_button_text(calcPad, id);
  if (!l) return;
  calcApplyLabel(l);
  if (id < 4) { calcFillMap(); lv_buttonmatrix_set_map(calcPad, calcMap); lv_buttonmatrix_set_button_width(calcPad, 22, 2); }
  vibTap(); lastUi = 0;
}
static void onCalcErase(lv_event_t*) {   // ketuk angka: hapus satu karakter
  if (calcInput == "Error" || calcNew || calcInput.length() <= 1 || (calcInput.length() == 2 && calcInput[0] == '-')) { calcInput = "0"; calcNew = true; }
  else calcInput.remove(calcInput.length() - 1);
  vibTap(); lastUi = 0;
}
static void backButton() {
  lv_obj_t* x = lv_button_create(scr);
  lv_obj_set_size(x, 120, 32);
  lv_obj_align(x, LV_ALIGN_BOTTOM_MID, 0, -4);
  lv_obj_add_event_cb(x, onBack, LV_EVENT_CLICKED, NULL);
  lv_obj_t* l = lv_label_create(x);
  lv_label_set_text(l, LV_SYMBOL_LEFT " Kembali");
  lv_obj_center(l);
}
static void buildCalc() {
  calcPrev = lv_label_create(scr);
  lv_obj_set_pos(calcPrev, 10, 4);
  calcOut = lv_label_create(scr);
#if LV_FONT_MONTSERRAT_32
  lv_obj_set_style_text_font(calcOut, &lv_font_montserrat_32, 0);
#endif
  lv_obj_align(calcOut, LV_ALIGN_TOP_RIGHT, -10, 16);
  lv_obj_add_flag(calcOut, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_ext_click_area(calcOut, 14);
  lv_obj_add_event_cb(calcOut, onCalcErase, LV_EVENT_CLICKED, NULL);
  calcPad = lv_buttonmatrix_create(scr);
  calcFillMap();
  lv_buttonmatrix_set_map(calcPad, calcMap);
  lv_buttonmatrix_set_button_width(calcPad, 22, 2);   // tombol "=" dua kolom
  lv_obj_set_size(calcPad, SCR_W, SCR_H - 96);
  lv_obj_set_pos(calcPad, 0, 56);
  lv_obj_set_style_pad_all(calcPad, 4, 0);
  lv_obj_set_style_pad_gap(calcPad, 4, 0);
  lv_obj_set_style_bg_opa(calcPad, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(calcPad, 0, 0);
  lv_obj_add_event_cb(calcPad, onCalcKey, LV_EVENT_VALUE_CHANGED, NULL);
}
static void build() {
''')

sub(H, "  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);\n  tv = lv_tabview_create(scr);",
       "  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);\n  if (builtFor == SCR_CALC) { buildCalc(); backButton(); return; }\n  tv = lv_tabview_create(scr);")
sub(H, "  lastUi = millis();\n  swTab =", r'''  lastUi = millis();
  if (builtFor == SCR_CALC) {
    String p;
    if (calcOp) { p = calcFormatFloat(calcA); p += ' '; p += calcOp; }
    setText(calcPrev, p.c_str());
    setText(calcOut, calcInput.c_str());
    return;
  }
  swTab =''')
sub(H, "static bool show() {", "static bool show(int kind) {")
sub(H, "if (scr && builtW != SCR_W) drop();", "if (scr && (builtW != SCR_W || builtFor != kind)) drop();")
sub(H, "if (!scr) { prev", "if (!scr) { builtFor = kind; prev")
sub(H, "if (lvt::scr && curScreen() != SCR_STOPWATCH &&", "if (lvt::scr && curScreen() != lvt::builtFor &&")
sub(H, "bool lvtCompose(LGFX_Sprite& s) {", "bool lvtCompose(LGFX_Sprite& s, int kind) {")
sub(H, "if (!lvt::show()) return false;", "if (!lvt::show(kind)) return false;")
sub(H, "if (!lvt::show()) return;", "if (!lvt::show(curScreen())) return;")
sub(H, "bool lvtCompose(LGFX_Sprite&) {", "bool lvtCompose(LGFX_Sprite&, int) {")

sub("phone.ino", "bool lvtCompose(LGFX_Sprite& s); void", "bool lvtCompose(LGFX_Sprite& s, int kind); void")
sub("phone.ino", "if(curScreen()==SCR_STOPWATCH && !locked && lvtUse()){",
                 "if((curScreen()==SCR_STOPWATCH || curScreen()==SCR_CALC) && !locked && lvtUse()){")
sub("phone.ino", "void drawCalc(LGFX_Sprite& s){\n", "void drawCalc(LGFX_Sprite& s){\n  if(lvtCompose(s, SCR_CALC)) return;   // LVCALC_V1\n")
sub("phone.ino", "void calcTouch(int x,int y,bool held,bool isNew){\n", "void calcTouch(int x,int y,bool held,bool isNew){\n  if(lvtUse()) return;   // LVCALC_V1\n")
sub("features_renphone.ino", "if (lvtCompose(s)) return;", "if (lvtCompose(s, SCR_STOPWATCH)) return;")

for f, s in files.items(): (D / f).write_bytes(s.encode())
print("LVCALC_V1 terpasang:", ", ".join(files))

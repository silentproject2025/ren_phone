#!/usr/bin/env python3
# LVHWMON_V1: grafik HWmonitor pakai LVGL. Jalankan SESUDAH apply_lvnote.py, dari akar repo.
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
if "buildHw" in (D / H).read_text(): sys.exit("LVHWMON_V1 sudah terpasang.")
sub(H, "static void build() {\n", r'''static lv_obj_t *hwChart, *hwCpu, *hwRamT, *hwRam, *hwPsT, *hwPs;
static lv_chart_series_t *hwS0, *hwS1;
static bool hwWantOld = false;
static uint32_t hwDrawn = 1;
static void onHwOld(lv_event_t*) { hwWantOld = true; }
static lv_obj_t* hwLabel(int y) {
  lv_obj_t* l = lv_label_create(scr);
  lv_obj_set_pos(l, 8, y);
  return l;
}
static lv_obj_t* hwBar(int y) {
  lv_obj_t* b = lv_bar_create(scr);
  lv_obj_set_size(b, SCR_W - 16, 8);
  lv_obj_set_pos(b, 8, y);
  return b;
}
static void buildHw() {
  hwWantOld = false; hwDrawn = 1;
  hwCpu = hwLabel(4);
  const int ch = SCR_H - 140;   // sisa tinggi untuk memori + tombol
  hwChart = lv_chart_create(scr);
  lv_obj_set_size(hwChart, SCR_W - 16, ch);
  lv_obj_set_pos(hwChart, 8, 24);
  lv_chart_set_type(hwChart, LV_CHART_TYPE_LINE);
  lv_chart_set_range(hwChart, LV_CHART_AXIS_PRIMARY_Y, 0, 100);
  lv_chart_set_point_count(hwChart, HWMON_HIST_LEN);
  lv_obj_set_style_size(hwChart, 0, 0, LV_PART_INDICATOR);
  hwS0 = lv_chart_add_series(hwChart, lv_palette_main(LV_PALETTE_BLUE), LV_CHART_AXIS_PRIMARY_Y);
  hwS1 = lv_chart_add_series(hwChart, lv_palette_main(LV_PALETTE_ORANGE), LV_CHART_AXIS_PRIMARY_Y);
  hwRamT = hwLabel(ch + 30); hwRam = hwBar(ch + 48);
  hwPsT = hwLabel(ch + 62);  hwPs = hwBar(ch + 80);
  backButton();
  lv_obj_align(lv_obj_get_child(scr, -1), LV_ALIGN_BOTTOM_LEFT, 8, -4);
  lv_obj_t* d = lv_button_create(scr);
  lv_obj_set_size(d, 120, 32);
  lv_obj_align(d, LV_ALIGN_BOTTOM_RIGHT, -8, -4);
  lv_obj_add_event_cb(d, onHwOld, LV_EVENT_CLICKED, NULL);
  lv_obj_t* l = lv_label_create(d);
  lv_label_set_text(l, "Detail");
  lv_obj_center(l);
}
static void hwRefresh() {
  if (millis() - hwmonLastPoll > 500) { hwmonPoll(); hwmonLastPoll = millis(); }
  if (hwDrawn == hwmonLastPoll) return;
  hwDrawn = hwmonLastPoll;
  for (int i = 0; i < HWMON_HIST_LEN; i++) {
    lv_chart_set_value_by_id(hwChart, hwS0, i, hwmonHist0[i]);
    lv_chart_set_value_by_id(hwChart, hwS1, i, hwmonHist1[i]);
  }
  lv_chart_refresh(hwChart);
  lv_label_set_text_fmt(hwCpu, "Core 0 (biru): %d%%   Core 1 (oranye): %d%%", hwmonUsage0, hwmonUsage1);
  size_t used = hwmonHeapTotal > hwmonHeapFree ? hwmonHeapTotal - hwmonHeapFree : 0;
  const size_t hold = smHoldBytes();
  if (hold <= used) used -= hold;
  lv_label_set_text_fmt(hwRamT, "RAM %u / %u KB", (unsigned)(used / 1024), (unsigned)(hwmonHeapTotal / 1024));
  lv_bar_set_value(hwRam, hwmonHeapTotal ? (int)(used * 100UL / hwmonHeapTotal) : 0, LV_ANIM_OFF);
  const size_t ps = hwmonPsramTotal - hwmonPsramFree;
  lv_label_set_text_fmt(hwPsT, "PSRAM %u / %u KB", (unsigned)(ps / 1024), (unsigned)(hwmonPsramTotal / 1024));
  lv_bar_set_value(hwPs, hwmonPsramTotal ? (int)(ps * 100ULL / hwmonPsramTotal) : 0, LV_ANIM_OFF);
}
static void build() {
''')
sub(H, "if (builtFor == SCR_NOTEPAD) { buildNote(); return; }\n",
       "if (builtFor == SCR_NOTEPAD) { buildNote(); return; }\n  if (builtFor == SCR_HWMON) { buildHw(); return; }\n")
sub(H, "if (builtFor == SCR_NOTEPAD) { noteRefresh(); return; }\n",
       "if (builtFor == SCR_NOTEPAD) { noteRefresh(); return; }\n  if (builtFor == SCR_HWMON) { hwRefresh(); return; }\n")
sub(H, "lvt::noteRun();\n", "lvt::noteRun();\n  if (lvt::hwWantOld) { lvt::hwWantOld = false; hwmOld = true; vibTap(); lvt::drop(); needRedraw = true; }\n")

P = "phone.ino"
sub(P, "bool lvtOpen=false;", "bool hwmOld=false; bool lvtOpen=false;")
sub(P, "curScreen()==SCR_NOTEPAD) && !locked", "curScreen()==SCR_NOTEPAD || (curScreen()==SCR_HWMON && !hwmOld)) && !locked")
sub(P, "void hwmonEnter(){\n", "void hwmonEnter(){\n  hwmOld=false;   // LVHWMON_V1\n")
sub(P, "void drawHwmon(LGFX_Sprite& s) {\n", "void drawHwmon(LGFX_Sprite& s) {\n  if(!hwmOld && lvtCompose(s, SCR_HWMON)) return;   // LVHWMON_V1\n")
sub(P, "void hwmonTouch(int x,int y,bool held,bool isNew){\n", "void hwmonTouch(int x,int y,bool held,bool isNew){\n  if(!hwmOld && lvtUse()) return;   // LVHWMON_V1\n")
for f, s in files.items(): (D / f).write_bytes(s.encode())
print("LVHWMON_V1 terpasang:", ", ".join(files))

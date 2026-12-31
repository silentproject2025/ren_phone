#!/usr/bin/env python3
# LVHWMON_V2: tampilan baru HWmonitor. Jalankan SESUDAH apply_lvhwmon.py, dari akar repo.
import pathlib, sys
p = pathlib.Path("firmware/phone/lvtools.h")
s = p.read_bytes().decode()
crlf = "\r\n" in s
s = s.replace("\r\n", "\n")
if "hwGauge" in s: sys.exit("LVHWMON_V2 sudah terpasang.")
a = s.find("static void buildHw() {")
end = "lv_bar_set_value(hwPs, hwmonPsramTotal ? (int)(ps * 100ULL / hwmonPsramTotal) : 0, LV_ANIM_OFF);\n}\n"
b = s.find(end)
if a < 0 or b < a: sys.exit("Gagal: kode HWmonitor tidak ketemu. Tidak ada yang diubah.")

new = r'''static lv_obj_t *hwA0, *hwA1, *hwV0, *hwV1;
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
  lv_obj_set_size(b, 130, 34);
  lv_obj_align(b, al, x, -4);
  lv_obj_set_style_radius(b, 17, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(0x262D45), 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
  lv_obj_center(hwText(b, t, 0xFFFFFF, LV_ALIGN_CENTER, 0, 0));
}
static void buildHw() {
  hwWantOld = false; hwDrawn = 1;
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x0B0E17), 0);
  const bool land = SCR_W > SCR_H;
  const int gw = land ? 114 : (SCR_W - 18) / 2;
  const int gh = land ? 130 : 148;
  lv_obj_t* c0 = hwCard(6, 6, gw, gh);
  lv_obj_t* c1 = hwCard(12 + gw, 6, gw, gh);
  hwA0 = hwGauge(c0, gh - 34, 0x22D3EE, &hwV0);
  hwA1 = hwGauge(c1, gh - 34, 0xF472B6, &hwV1);
  hwText(c0, "CORE 0", 0x22D3EE, LV_ALIGN_BOTTOM_MID, 0, -6);
  hwText(c1, "CORE 1", 0xF472B6, LV_ALIGN_BOTTOM_MID, 0, -6);
  const int cx = land ? 18 + 2 * gw : 6, cy = land ? 6 : gh + 12;
  const int cw = SCR_W - cx - 6;
  const int my = land ? gh + 12 : SCR_H - 40 - 108;
  lv_obj_t* cc = hwCard(cx, cy, cw, land ? gh : my - cy - 6);
  hwChart = lv_chart_create(cc);
  lv_obj_set_size(hwChart, lv_pct(100), lv_pct(100));
  lv_obj_set_style_bg_opa(hwChart, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(hwChart, 0, 0);
  lv_obj_set_style_line_color(hwChart, lv_color_hex(0x262D45), LV_PART_MAIN);
  lv_obj_set_style_line_width(hwChart, 3, LV_PART_ITEMS);
  lv_obj_set_style_size(hwChart, 0, 0, LV_PART_INDICATOR);
  lv_chart_set_div_line_count(hwChart, 4, 0);
  lv_chart_set_type(hwChart, LV_CHART_TYPE_LINE);
  lv_chart_set_range(hwChart, LV_CHART_AXIS_PRIMARY_Y, 0, 100);
  lv_chart_set_point_count(hwChart, HWMON_HIST_LEN);
  hwS0 = lv_chart_add_series(hwChart, lv_color_hex(0x22D3EE), LV_CHART_AXIS_PRIMARY_Y);
  hwS1 = lv_chart_add_series(hwChart, lv_color_hex(0xF472B6), LV_CHART_AXIS_PRIMARY_Y);
  lv_obj_t* mc = hwCard(6, my, SCR_W - 12, land ? SCR_H - 42 - my : 102);
  const int step = land ? 46 : 48;
  hwRam = hwMem(mc, land ? 8 : 10, 0x6366F1, 0x22D3EE, &hwRamT);
  hwPs = hwMem(mc, (land ? 8 : 10) + step, 0xA855F7, 0xF472B6, &hwPsT);
  hwButton(LV_SYMBOL_LEFT " Kembali", LV_ALIGN_BOTTOM_LEFT, 8, onBack);
  hwButton("Detail " LV_SYMBOL_RIGHT, LV_ALIGN_BOTTOM_RIGHT, -8, onHwOld);
}
static void hwArcSet(void* o, int32_t v) { lv_arc_set_value((lv_obj_t*)o, v); }
static void hwMove(lv_obj_t* g, int to) {   // jarum gauge meluncur halus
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
  if (millis() - hwmonLastPoll > 500) { hwmonPoll(); hwmonLastPoll = millis(); }
  if (hwDrawn == hwmonLastPoll) return;
  hwDrawn = hwmonLastPoll;
  for (int i = 0; i < HWMON_HIST_LEN; i++) {   // rata-rata 3 titik supaya tidak bergerigi
    const int l = i ? i - 1 : i, r = i < HWMON_HIST_LEN - 1 ? i + 1 : i;
    lv_chart_set_value_by_id(hwChart, hwS0, i, (hwmonHist0[l] + hwmonHist0[i] + hwmonHist0[r]) / 3);
    lv_chart_set_value_by_id(hwChart, hwS1, i, (hwmonHist1[l] + hwmonHist1[i] + hwmonHist1[r]) / 3);
  }
  lv_chart_refresh(hwChart);
  hwMove(hwA0, hwmonUsage0); hwMove(hwA1, hwmonUsage1);
  lv_label_set_text_fmt(hwV0, "%d%%", hwmonUsage0);
  lv_label_set_text_fmt(hwV1, "%d%%", hwmonUsage1);
  size_t used = hwmonHeapTotal > hwmonHeapFree ? hwmonHeapTotal - hwmonHeapFree : 0;
  const size_t hold = smHoldBytes();
  if (hold <= used) used -= hold;
  lv_label_set_text_fmt(hwRamT, "RAM  %u / %u KB", (unsigned)(used / 1024), (unsigned)(hwmonHeapTotal / 1024));
  lv_bar_set_value(hwRam, hwmonHeapTotal ? (int)(used * 100UL / hwmonHeapTotal) : 0, LV_ANIM_ON);
  const size_t ps = hwmonPsramTotal - hwmonPsramFree;
  lv_label_set_text_fmt(hwPsT, "PSRAM  %u / %u KB", (unsigned)(ps / 1024), (unsigned)(hwmonPsramTotal / 1024));
  lv_bar_set_value(hwPs, hwmonPsramTotal ? (int)(ps * 100ULL / hwmonPsramTotal) : 0, LV_ANIM_ON);
}
'''
s = s[:a] + new + s[b + len(end):]
p.write_bytes((s.replace("\n", "\r\n") if crlf else s).encode())
print("LVHWMON_V2 terpasang")

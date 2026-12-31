#!/usr/bin/env python3
# LVHWMON_V3. Jalankan SESUDAH apply_hwmon_keren.py, dari akar repo.
import pathlib, sys
p = pathlib.Path("firmware/phone/lvtools.h")
s = p.read_bytes().decode(); crlf = "\r\n" in s; s = s.replace("\r\n", "\n")
if "hwWave" in s: sys.exit("LVHWMON_V3 sudah terpasang.")
a, b, c = s.find("static void buildHw() {"), s.find("static void hwArcSet("), s.find("static void hwRefresh() {")
tail = "lv_bar_set_value(hwPs, hwmonPsramTotal ? (int)(ps * 100ULL / hwmonPsramTotal) : 0, LV_ANIM_ON);\n}\n"
d = s.find(tail)
if not (0 <= a < b < c < d): sys.exit("Gagal: jalankan apply_hwmon_keren.py dulu. Tidak ada yang diubah.")

build = r'''static lv_obj_t *hwWave, *hwMood, *hwTmp, *hwClk, *hwUp;
static void hwDrawWave(lv_event_t* e) {   // grafik berisi warna + glow
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t o;
  lv_obj_get_coords((lv_obj_t*)lv_event_get_target(e), &o);
  const int w = lv_area_get_width(&o) - 16, h = lv_area_get_height(&o) - 16, x0 = o.x1 + 8, y1 = o.y2 - 8;
  for (int c = 0; c < 2; c++) {
    const uint8_t* v = c ? hwmonHist1 : hwmonHist0;
    const lv_color_t col = lv_color_hex(c ? 0xF472B6 : 0x22D3EE);
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.bg_color = col; r.bg_opa = 45;
    lv_draw_line_dsc_t ln;
    lv_draw_line_dsc_init(&ln);
    ln.color = col; ln.round_start = 1; ln.round_end = 1;
    for (int i = 0; i + 1 < HWMON_HIST_LEN; i++) {
      const int xa = x0 + i * w / (HWMON_HIST_LEN - 1), xb = x0 + (i + 1) * w / (HWMON_HIST_LEN - 1);
      const int ya = y1 - v[i] * h / 100, yb = y1 - v[i + 1] * h / 100;
      lv_area_t fill = { xa, (ya + yb) / 2, xb - 1, y1 };
      if (xb > xa) lv_draw_rect(layer, &r, &fill);
      ln.p1.x = xa; ln.p1.y = ya; ln.p2.x = xb; ln.p2.y = yb;
      ln.width = 7; ln.opa = 60; lv_draw_line(layer, &ln);
      ln.width = 2; ln.opa = LV_OPA_COVER; lv_draw_line(layer, &ln);
    }
  }
}
static lv_obj_t* hwRing(lv_obj_t* card, int d, int x, int y, uint32_t col) {
  lv_obj_t* g = lv_arc_create(card);
  lv_obj_set_size(g, d, d);
  lv_obj_set_pos(g, x, y);
  lv_arc_set_rotation(g, 270);
  lv_arc_set_bg_angles(g, 0, 360);
  lv_arc_set_value(g, 0);
  lv_obj_remove_style(g, NULL, LV_PART_KNOB);
  lv_obj_remove_flag(g, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(g, 12, LV_PART_MAIN);
  lv_obj_set_style_arc_width(g, 12, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(g, lv_color_hex(0x262D45), LV_PART_MAIN);
  lv_obj_set_style_arc_color(g, lv_color_hex(col), LV_PART_INDICATOR);
  return g;
}
static lv_obj_t* hwChip(int x, int y, int w, const char* name, uint32_t col) {
  lv_obj_t* c = hwCard(x, y, w, 52);
  hwText(c, name, col, LV_ALIGN_TOP_MID, 0, 6);
  return hwText(c, "-", 0xFFFFFF, LV_ALIGN_BOTTOM_MID, 0, -6);
}
static void buildHw() {
  hwWantOld = false; hwDrawn = 1;
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x0B0E17), 0);
  const bool land = SCR_W > SCR_H;
  const int tw = land ? 232 : SCR_W - 12, th = land ? 130 : 170, d = th - 24;
  lv_obj_t* top = hwCard(6, 6, tw, th);
  hwA0 = hwRing(top, d, 12, 12, 0x22D3EE);
  hwA1 = hwRing(top, d - 34, 29, 29, 0xF472B6);
  const int tx = d + 24;
  hwMood = hwText(top, "", 0xFFFFFF, LV_ALIGN_TOP_LEFT, tx, 12);
  hwV0 = hwText(top, "0%", 0x22D3EE, LV_ALIGN_TOP_LEFT, tx, th / 2 - 30);
  hwV1 = hwText(top, "0%", 0xF472B6, LV_ALIGN_TOP_LEFT, tx, th / 2 + 14);
#if LV_FONT_MONTSERRAT_32
  lv_obj_set_style_text_font(hwV0, &lv_font_montserrat_32, 0);
  lv_obj_set_style_text_font(hwV1, &lv_font_montserrat_32, 0);
#endif
  const int cy = th + 12, cw = (SCR_W - 24) / 3;
  hwTmp = hwChip(6, cy, cw, "SUHU", 0xFB923C);
  hwClk = hwChip(12 + cw, cy, cw, "CLOCK", 0xA78BFA);
  hwUp = hwChip(18 + 2 * cw, cy, cw, "UPTIME", 0x4ADE80);
  const int my = land ? cy + 58 : SCR_H - 40 - 100;
  lv_obj_t* cc = hwCard(land ? 244 : 6, land ? 6 : cy + 58, land ? SCR_W - 250 : SCR_W - 12, land ? th : my - cy - 64);
  hwWave = cc;
  lv_obj_add_event_cb(cc, hwDrawWave, LV_EVENT_DRAW_MAIN_END, NULL);
  lv_obj_t* mc = hwCard(6, my, SCR_W - 12, land ? SCR_H - 42 - my : 94);
  hwRam = hwMem(mc, land ? 4 : 8, 0x6366F1, 0x22D3EE, &hwRamT);
  hwPs = hwMem(mc, land ? 38 : 50, 0xA855F7, 0xF472B6, &hwPsT);
  hwButton(LV_SYMBOL_LEFT " Kembali", LV_ALIGN_BOTTOM_LEFT, 8, onBack);
  hwButton("Detail " LV_SYMBOL_RIGHT, LV_ALIGN_BOTTOM_RIGHT, -8, onHwOld);
}
'''
ref = s[c:d + len(tail)]
x, y = ref.find("  for (int i = 0; i < HWMON_HIST_LEN; i++) {"), ref.find("  hwMove(hwA0")
if not 0 < x < y: sys.exit("Gagal: bagian grafik tidak ketemu. Tidak ada yang diubah.")
ref = ref[:x] + r'''  lv_obj_invalidate(hwWave);
  const int avg = (hwmonUsage0 + hwmonUsage1) / 2;
  lv_label_set_text(hwMood, avg < 35 ? "Santai" : (avg < 75 ? "Sibuk" : "Ngebut!"));
  lv_label_set_text_fmt(hwTmp, "%d C", (int)temperatureRead());
  lv_label_set_text_fmt(hwClk, "%u MHz", (unsigned)getCpuFrequencyMhz());
  const unsigned mn = millis() / 60000UL;
  lv_label_set_text_fmt(hwUp, "%uj %um", mn / 60, mn % 60);
''' + ref[y:]
s = s[:a] + build + s[b:c] + ref + s[d + len(tail):]
p.write_bytes((s.replace("\n", "\r\n") if crlf else s).encode())
print("LVHWMON_V3 terpasang")

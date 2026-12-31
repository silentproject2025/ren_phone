#!/usr/bin/env python3
# apply_lvsett3.py -- LVSETT_V4: seluruh Setting lewat LVGL dengan tampilan lama. Tanpa berkas sumber baru.
# Jalankan dari akar repo ren_phone. Aman diulang; kalau ada yang tidak cocok, tidak ada file yang diubah.
import sys, pathlib
BLOCK = r'''// LVSETT_V4: SEMUA halaman Setting lewat LVGL. LVGL mengurus scroll + sentuhan; isi baris digambar pelukis lama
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
'''
P = pathlib.Path("firmware/phone")
files = {n: (P / n).read_text(encoding="utf-8") for n in ("lvtools.h", "phone.ino")}
if "LVSETT_V4" in files["lvtools.h"]:
    sys.exit("LVSETT_V4 sudah terpasang.")

def rep(name, old, new):
    n = files[name].count(old)
    if n != 1: sys.exit("GAGAL: %s: ditemukan %d kali: %r" % (name, n, old[:70]))
    files[name] = files[name].replace(old, new)

def cut(name, start, end, new):
    t = files[name]
    a, b = t.find(start), t.find(end)
    if a < 0 or b <= a: sys.exit("GAGAL: %s: blok tidak ditemukan: %r" % (name, start))
    files[name] = t[:a] + new + t[b:]

h = "lvtools.h"
cut(h, "static int settTab = 0;", "static void build() {\n  builtW", BLOCK)
rep(h, "static lv_obj_t *calcOut, *calcPrev, *calcPad;", "static lv_obj_t *calcOut, *calcPrev, *calcPad;\nstatic void settFree();")
rep(h, "  if (builtFor == SCR_SETTINGS) return;\n", "  if (builtFor == SCR_SETTINGS) { settSync(); return; }\n")
rep(h, "  lv_obj_delete(scr);\n  scr = nullptr; lvtOpen = false;\n",
       "  lv_obj_delete(scr);\n  scr = nullptr; lvtOpen = false;\n  sList = sSc = sBg = sHi = nullptr; settFree();\n")
# sentuhan Setting + gambar ulang panel setelah overlay/toast hilang
rep(h, "  lvh::tDown = touched;\n  if (touched) { lvh::tX = tx; lvh::tY = ty; }\n",
       "  lvh::tDown = touched;\n  if (touched) { lvh::tX = tx; lvh::tY = ty; }\n"
       "  if (lvt::builtFor == SCR_SETTINGS) { if (resumed) lvt::sTouchWas = touched; lvt::settTouch(touched, tx, ty); }\n"
       "  { static bool wasPlain = true; if (plain && !wasPlain) lvhPanelDirty = true; wasPlain = plain; }\n")
rep(h, "const int limit = lvt::builtFor == SCR_NOTEPAD ? SCR_H - lvh::kbBigH(SCR_H) : SCR_H - 16;",
       "const int limit = lvt::builtFor == SCR_NOTEPAD ? SCR_H - lvh::kbBigH(SCR_H) : (lvt::builtFor == SCR_SETTINGS && kbVisible) ? kbY() : SCR_H - 16;")

m = "phone.ino"
rep(m, "  if(settJumpCode) settOld=true;\n", "")
rep(m, "(curScreen()==SCR_SETTINGS && !settOld && !settJumpCode)) && !locked && lvtUse()){",
       "(curScreen()==SCR_SETTINGS && !settOld)) && !locked && lvtUse()){")
rep(m, "  lvtTick();   // LVTOOLS_V2\n",
       "  lvtTick();   // LVTOOLS_V2\n  if(settOld && !clkPickOpen && !clkEditOpen){ settOld=false; settFromLv=false; needRedraw=true; }   // LVSETT_V4: overlay jam ditutup\n")

for n, t in files.items():
    (P / n).write_text(t, encoding="utf-8")
log = pathlib.Path("CHANGELOG-accretion-v3.md")
t = log.read_text(encoding="utf-8")
i = t.find("\n## ")
entry = ("\n## Setting penuh di LVGL (LVSETT_V4)\n\n"
         "- Semua halaman Setting (termasuk Pet, Kinerja, Wi-Fi, Sensor & Layar, Cari) memakai scroll LVGL dengan tampilan lama.\n"
         "- Pemilih gaya jam dan editor jam tetap memakai layar lama.\n")
log.write_text(t[:i] + entry + t[i:] if i >= 0 else t + entry, encoding="utf-8")
print("LVSETT_V4 terpasang.")

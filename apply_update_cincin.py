#!/usr/bin/env python3
"""UPD_RING_V1: layar OTA + update Luckfox pakai cincin akresi / komet, pengganti progress bar.
Jalankan dari root repo:  python apply_update_cincin.py"""
import pathlib, re, sys
A = pathlib.Path("firmware/phone/phone.ino"); B = pathlib.Path("firmware/phone/ota_check_renphone.ino")
rd = lambda p: p.read_text(encoding="utf-8", errors="surrogateescape")
a, b = rd(A), rd(B)
if "UPD_RING_V1" in a + b: sys.exit("Patch sudah terpasang.")

def die(m): sys.exit("GAGAL: " + m + "\nTidak ada file yang diubah.")
def cut(s, head):   # ganti/hapus satu fungsi: dari kepala sampai "}" di kolom 0
    if s.count(head) != 1: die("fungsi tidak unik: " + head)
    i = s.index(head); j = s.index("\n}\n", i) + 3
    return i, j
def repl(s, head, new):
    i, j = cut(s, head); return s[:i] + new + s[j:]
def sub(s, old, new):
    if s.count(old) != 1: die("anchor: " + old[:60])
    return s.replace(old, new)

HELP = r'''// UPD_RING_V1: cincin akresi (progres) + 3 komet (menunggu).
#include "boot_loader_core.h"
uint16_t bootRGB(uint8_t r,uint8_t g,uint8_t b);
uint16_t lerpColor565(uint16_t c1, uint16_t c2, float t);
#define UPR_E 64
static LGFX_Sprite updRing(&display);
static uint32_t updRingAt = 0;
static bool updRingReady(){
  if(updRing.getBuffer()) return true;
  updRing.setPsram(true); updRing.setColorDepth(16);
  return updRing.createSprite(2*UPR_E+1, 2*UPR_E+1) != nullptr;
}
// pct < 0 = belum diketahui (hanya komet). Dibatasi ~20 fps supaya unduhan/tulis flash tidak melambat.
void updRingDraw(int pct){
  const uint32_t now = millis();
  if(now - updRingAt < 50 && pct < 100) return;
  updRingAt = now;
  if(!updRingReady()) return;
  const float t = (float)now / 1000.0f;
  const uint16_t c0 = bootRGB(250,62,4), c1 = bootRGB(255,205,185), trk = bootRGB(38,38,44);
  updRing.fillSprite(0x0000);
  if(pct < 0){
    BlParams p; blParams(t, p);
    for(int y=-BL_EXT; y<=BL_EXT; y++) for(int x=-BL_EXT; x<=BL_EXT; x++){
      float m; const float al = blPixel((float)x, (float)y, p, &m);
      if(al > 0.01f) updRing.drawPixel(UPR_E+x, UPR_E+y, lerpColor565(0x0000, lerpColor565(c0,c1,m), al));
    }
  } else {
    const float R = 54.0f, TAU = 6.2831853f, end = TAU * (pct > 100 ? 100 : pct) / 100.0f;
    for(int y=-UPR_E; y<=UPR_E; y++) for(int x=-UPR_E; x<=UPR_E; x++){
      const int q = x*x + y*y;
      if(q < 48*48 || q > 60*60) continue;
      float al = 4.0f - fabsf(sqrtf((float)q) - R);          // tebal 7 px, tepi halus 1 px
      if(al <= 0.0f) continue;
      if(al > 1.0f) al = 1.0f;
      float ang = atan2f((float)x, (float)-y); if(ang < 0) ang += TAU;   // 0 = jam 12, searah jarum jam
      const uint16_t col = ang <= end ? lerpColor565(c1, c0, end > 0 ? ang/end : 1.0f) : trk;
      updRing.drawPixel(UPR_E+x, UPR_E+y, lerpColor565(0x0000, col, al));
    }
    const int hx = UPR_E + (int)lroundf(R*sinf(end)), hy = UPR_E - (int)lroundf(R*cosf(end));
    updRing.fillCircle(hx, hy, 5 + (int)((now/400) & 1), c0);   // kepala komet di ujung
    char s[8]; snprintf(s, sizeof s, "%d%%", pct);
    updRing.setTextSize(3); updRing.setTextColor(TFT_WHITE);
    updRing.setCursor(UPR_E - (int)strlen(s)*9, UPR_E - 11); updRing.print(s);
  }
  updRing.pushSprite(SCR_W/2 - UPR_E, SCR_H/2 - UPR_E);
}
static void updCenter(const char* s, int y, uint16_t col){
  display.fillRect(0, y, SCR_W, 9, TFT_BLACK);
  display.setTextSize(1); display.setTextColor(col);
  display.setCursor((SCR_W - display.textWidth(s))/2, y); display.print(s);
}

'''
PHASE = r'''static void updDrawPhase(const char* label){
  updPhaseLabel = label;
  updCenter(label, SCR_H/2 - 80, 0xBDF7);
}
'''
FAST = r'''void updDrawProgressFast(size_t written, size_t total){
  updDoneBytes = written; updTotalBytes = total;
  const int pct = (total>0) ? (int)(((uint64_t)written*100)/total) : 0;
  updRingDraw(pct > 100 ? 100 : pct);   // animasi jalan terus walau angkanya belum berubah
  if(pct == updLastPct) return;
  updLastPct = pct;
  char x[16], y[16], s[48];
  updFmtSize(x, sizeof(x), written); updFmtSize(y, sizeof(y), total);
  snprintf(s, sizeof s, "%s / %s", x, y);
  updCenter(s, SCR_H/2 + 72, 0x8410);
}
'''
FULL = r'''void updDrawProgress(const char* title, size_t written, size_t total){
  updT0 = millis(); updDoneBytes = written; updTotalBytes = total;
  display.fillScreen(TFT_BLACK);
  updCenter(title, SCR_H/2 - 96, TFT_WHITE);
  updDrawPhase(updPhaseLabel);
  updCenter("JANGAN MATIKAN PERANGKAT!", SCR_H/2 + 92, 0xFD20);
  updLastPct = -2; updRingAt = 0;
  updDrawProgressFast(written, total);
}
'''
BUSY = r'''void updDrawBusy(const char* title){
  display.fillScreen(TFT_BLACK);
  updCenter(title, SCR_H/2 - 96, TFT_WHITE);
  updCenter("mohon tunggu", SCR_H/2 + 72, 0x8410);
  updRingAt = 0; updRingDraw(-1);
}
'''
a = repl(a, "static void updDrawPhase(const char* label){", PHASE)
a = repl(a, "void updDrawProgressFast(size_t written, size_t total){", FAST)
a = repl(a, "void updDrawProgress(const char* title, size_t written, size_t total){", FULL)
a = repl(a, "void updDrawBusy(const char* title){", BUSY)
a = sub(a, "static void updDrawPhase(const char* label){", HELP + "static void updDrawPhase(const char* label){")

b = repl(b, "static void lfxuShow(const char* what, int v, const char* unit) {", r'''static void lfxuShow(const char* what, int v, const char* unit) {   // UPD_RING_V1
  static char last[48];
  char t[48];
  const bool persen = unit[0] == '%';
  if (persen) snprintf(t, sizeof t, "%s", what); else snprintf(t, sizeof t, "%s %d%s", what, v, unit);
  if (strcmp(t, last) != 0) {   // hanya baris keterangan yang diganti, tanpa hapus layar (tidak kedip)
    strcpy(last, t);
    display.fillRect(0, SCR_H/2 + 86, SCR_W, 9, TFT_BLACK);
    display.setTextSize(1); display.setTextColor(0xBDF7);
    display.setCursor((SCR_W - display.textWidth(t))/2, SCR_H/2 + 86); display.print(t);
  }
  updRingDraw(persen ? v : -1);
}
''')
b = sub(b, "    delay(1000);\n  }\n  return false;", "    for (int i = 0; i < 20; i++) { updRingDraw(-1); delay(50); }   // UPD_RING_V1\n  }\n  return false;")
b = sub(b, "if (a <= 0) { delay(5); continue; }", "if (a <= 0) { updRingDraw((int)((int64_t)got * 100 / size)); delay(5); continue; }")
A.write_text(a, encoding="utf-8", errors="surrogateescape"); B.write_text(b, encoding="utf-8", errors="surrogateescape")
print("OK: UPD_RING_V1 terpasang.")

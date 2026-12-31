#!/usr/bin/env python3
# USBSHEET_V1: popup USB melayang di layar mana pun. Jalankan di root repo: python3 apply_usb_sheet.py
import re, sys

T = 'firmware/phone/term_renphone.ino'
P = 'firmware/phone/phone.ino'
files = {f: open(f, encoding='utf-8').read() for f in (T, P)}
if 'USBSHEET_V1' in files[T]:
    sys.exit('Sudah pernah dipasang.')

def rep(f, old, new):
    n = files[f].count(old)
    if n != 1:
        sys.exit('GAGAL, tidak ada file yang diubah. Anchor %dx di %s: %s' % (n, f, old[:70]))
    files[f] = files[f].replace(old, new)

SHEET = r'''// ===== USBSHEET_V1: lembar USB melayang di atas layar mana pun =====
enum { US_DRIVE, US_PAD, US_SLIDE, US_MACRO, US_AUTO, US_CLOSE };
static bool usOpen = false, usDisk = false, usPending = false, usWait = false, usPrev = false, usFromSheet = false;
static uint32_t usAnimMs = 0, usCloseMs = 0;      // usCloseMs != 0 = sedang turun
static int usPress = -1, usTop = 0, usDownY = 0, usLastY = 0;
static void usbHit(int id);

bool usbSheetActive() { return usOpen && !locked && !callOverlayActive(); }
static void usbSheetShow() {
  hwsLeave("usbsheet", 1);
  homeAodWake();
  usOpen = true; usDisk = false; usPress = -1; usCloseMs = 0; usAnimMs = millis();
  usWait = true; usPrev = false;                   // sentuhan yang sedang berjalan diabaikan
  needRedraw = true;
}
static void usbSheetClose() { if (usOpen && !usCloseMs) { usCloseMs = millis() | 1; needRedraw = true; } }
static bool usbScreenBusy() {                     // game/video/kamera: tunggu sampai keluar
  const Screen c = curScreen();
  return c == SCR_NES || c == SCR_DOOM || c == SCR_MC || c == SCR_AGPU || c == SCR_MJPEG || c == SCR_CAMERA
      || c == SCR_SNAKE || c == SCR_FLAPPY || c == SCR_BREAKOUT || c == SCR_MAZE || c == SCR_INF;
}
static bool usbSheetCanShow() {
  return !usOpen && !locked && !kbVisible && !controlCenterOpen && !notifShadeOpen && !appSwitcherOpen
      && !powerMenuOpen && !lcOpen && !diMenuOpen && !callOverlayActive() && !usbScreenBusy();
}
static void usbSend(const char* arg) {             // langsung, tanpa antrean layar Terminal
  usbCur = !strncmp(arg, "hid", 3) ? 1 : !strcmp(arg, "msc") ? 2 : 0; usbGraceMs = millis();
  char c[64]; snprintf(c, sizeof c, "sh /userdata/usbmode.sh %s", arg);
  if (lfxSD.termStart(c) != FS_OK) showToast(usbT("Luckfox tidak menjawab", "Luckfox not responding"));
}

static int usW() { return min((int)SCR_W, 360); }
static int usX() { return (SCR_W - usW()) / 2; }
#define US_H 234
static void usTile(int i, int& x, int& y, int& w, int& h) {
  w = (usW() - 32) / 2; h = 66;
  x = usX() + 12 + (i % 2) * (w + 8); y = usTop + 62 + (i / 2) * (h + 8);
}
static int usHit(int px, int py) {
  for (int i = 0; i < 4; i++) { int x, y, w, h; usTile(i, x, y, w, h); if (!usDisk && px >= x && px < x + w && py >= y && py < y + h) return i; }
  if (usDisk) return (py >= usTop + 164 && py < usTop + 208) ? US_CLOSE : -1;
  if (py >= usTop + 204) return px < usX() + usW() - 80 ? US_AUTO : US_CLOSE;
  return -1;
}
static void usIcon(LGFX_Sprite& s, int i, int x, int y, uint16_t c, uint16_t bg) {
  if (i == US_DRIVE) {                             // flashdisk
    nyxAaRR(s, x + 6, y, 12, 7, 2, c); s.fillRect(x + 9, y + 2, 2, 2, bg); s.fillRect(x + 13, y + 2, 2, 2, bg);
    nyxAaRR(s, x + 3, y + 7, 18, 13, 4, c);
  } else if (i == US_PAD) {                        // touchpad
    nyxAaRR(s, x, y, 26, 20, 4, c); nyxAaRR(s, x + 2, y + 2, 22, 16, 3, bg);
    s.drawFastHLine(x + 2, y + 13, 22, c); s.drawFastVLine(x + 13, y + 13, 5, c);
  } else if (i == US_SLIDE) {                      // layar presentasi
    nyxAaRR(s, x, y, 26, 17, 3, c); s.fillTriangle(x + 10, y + 4, x + 10, y + 12, x + 18, y + 8, bg);
    s.fillRect(x + 12, y + 17, 2, 3, c); s.fillRect(x + 7, y + 19, 12, 2, c);
  } else {                                         // makro: 4 tombol
    for (int k = 0; k < 4; k++) nyxAaRR(s, x + (k % 2) * 12, y + (k / 2) * 11, 10, 9, 3, c);
  }
}
static void usDim(LGFX_Sprite& s, int level) {     // 0..8, gelapkan latar langsung di buffer
  uint16_t* p = (uint16_t*)s.getBuffer();
  if (!p || s.getColorDepth() != 16 || level <= 0) return;
  const size_t n = (size_t)s.width() * s.height();
  const uint32_t k = 32 - level * 2;               // 8 = setengah terang
  for (size_t i = 0; i < n; i++) {
    const uint32_t v = __builtin_bswap16(p[i]);
    const uint32_t rb = (((v & 0xF81F) * k) >> 5) & 0xF81F, g = (((v & 0x07E0) * k) >> 5) & 0x07E0;
    p[i] = __builtin_bswap16((uint16_t)(rb | g));
  }
}
static void usText(LGFX_Sprite& s, int x, int y, const char* t, uint16_t c) { s.setTextColor(c); s.setCursor(x, y); s.print(t); }

void drawUsbSheet(LGFX_Sprite& s) {
  if (!usbSheetActive()) return;
  float t = min(1.0f, (millis() - usAnimMs) / 300.0f);
  if (usCloseMs) {
    const float o = min(1.0f, (millis() - usCloseMs) / 180.0f);
    if (o >= 1.0f) { usOpen = false; usCloseMs = 0; rpPushForceFull(); needRedraw = true; return; }
    t = 1.0f - o * o;
  }
  const float e = usCloseMs ? t : easeOutBackSoft(t);
  usTop = SCR_H - (int)(US_H * e);
  if (t < 1.0f || usCloseMs || millis() - usAnimMs < 1500) needRedraw = true;

  const uint16_t bg = T().surface, card = T().surface2, tx = T().text, sub = T().subtext, ac = T().accent;
  const int X = usX(), W = usW();
  usDim(s, (int)(8 * min(1.0f, t)));
  s.unloadFont(); s.setTextSize(1);
  nyxAaRR(s, X, usTop, W, US_H + 40, 22, bg);
  nyxAaRR(s, X + W / 2 - 18, usTop + 7, 36, 4, 2, blend565(bg, sub, 120));

  // HP -> kabel -> laptop; satu denyut berjalan sekali saat muncul
  const int iy = usTop + 20;
  nyxAaRR(s, X + 14, iy + 3, 13, 24, 4, tx); nyxAaRR(s, X + 16, iy + 6, 9, 17, 2, bg);
  s.fillRect(X + 27, iy + 15, 16, 2, blend565(bg, ac, 170));
  nyxAaRR(s, X + 43, iy + 6, 22, 16, 3, tx); nyxAaRR(s, X + 45, iy + 8, 18, 12, 1, bg);
  nyxAaRR(s, X + 39, iy + 22, 30, 3, 1, tx);
  const float pulse = min(1.0f, (millis() - usAnimMs) / 1400.0f);
  nyxAaCircle(s, X + 29 + (int)(12 * pulse), iy + 16, 3, ac);
  s.setFont(&lgfx::fonts::FreeSansBold9pt7b);
  usText(s, X + 76, iy, usDisk ? usbT("Mode flashdisk", "Drive mode") : usbT("Tersambung ke PC", "PC connected"), tx);
  s.setFont(&lgfx::fonts::Font0);
  usText(s, X + 76, iy + 21, usDisk ? usbT("Aktif lewat USB", "Active over USB") : usbT("Mau dipakai apa?", "Use it as what?"), sub);

  if (usDisk) {
    usText(s, X + 16, usTop + 86, usbT("Kartu SD muncul sebagai drive di PC.", "The card shows up as a drive."), tx);
    usText(s, X + 16, usTop + 104, usbT("Eject di PC dulu, baru tekan Selesai.", "Eject on the PC, then tap Done."), sub);
    nyxAaRR(s, X + 12, usTop + 164, W - 24, 44, 22, usPress == US_CLOSE ? blend565(bg, ac, 180) : ac);
    s.setFont(&lgfx::fonts::FreeSansBold9pt7b);
    const char* d = usbT("Selesai", "Done");
    usText(s, X + (W - s.textWidth(d)) / 2, usTop + 178, d, bg);
    s.setFont(&lgfx::fonts::Font0);
    return;
  }
  const char* name[4] = { "Flashdisk", "Touchpad", usbT("Presentasi", "Slides"), usbT("Makro", "Macros") };
  const char* hint[4] = { usbT("Salin file", "Copy files"), usbT("Geser & ketik", "Move & type"), usbT("Ganti slide", "Change slide"), usbT("Tombol pintas", "Shortcuts") };
  for (int i = 0; i < 4; i++) {
    int x, y, w, h; usTile(i, x, y, w, h);
    const bool on = usPress == i;
    const uint16_t fill = on ? blend565(card, ac, 90) : card;
    nyxAaRR(s, x, y, w, h, 16, fill);
    usIcon(s, i, x + 10, y + 8, ac, fill);
    s.setFont(&lgfx::fonts::Font2); usText(s, x + 10, y + 32, name[i], tx);
    s.setFont(&lgfx::fonts::Font0); usText(s, x + 10, y + 52, hint[i], sub);
  }
  const bool a = usbAutoOn();
  nyxAaRR(s, X + 14, usTop + 209, 32, 18, 9, a ? ac : blend565(bg, sub, 110));
  nyxAaCircle(s, X + (a ? 37 : 23), usTop + 218, 7, a ? bg : tx);
  usText(s, X + 54, usTop + 214, usbT("Muncul otomatis", "Show automatically"), sub);
  nyxAaRR(s, X + W - 72, usTop + 206, 60, 24, 12, usPress == US_CLOSE ? blend565(card, ac, 90) : card);
  const char* c = usbT("Nanti", "Later");
  usText(s, X + W - 42 - s.textWidth(c) / 2, usTop + 214, c, tx);
}

static void usbOpen();
static void usbSheetPick(int id) {
  if (id == US_CLOSE) {
    if (usDisk) { usDisk = false; usbSend(usbAutoOn() ? "hid keep" : "off"); }
    usbSheetClose(); return;
  }
  if (id == US_AUTO) {
    usbAuto = usbAutoOn() ? 0 : 1; usbSeen = -1; usPending = false;
    Preferences p; if (p.begin("ui", false)) { p.putBool("usbauto", usbAuto == 1); p.end(); }
    usbSend(usbAuto ? "hid keep" : "off"); return;
  }
  if (termRun) { showToast(RPTR("Tunggu atau tekan Stop dulu")); return; }
  if (id == US_DRIVE) { usDisk = true; usbSend("msc"); return; }
  usOpen = false; rpPushForceFull();               // pindah ke halaman kontrol
  if (curScreen() != SCR_TERM) navPush(SCR_TERM);
  usbOpen(); usFromSheet = true;
  usbHit(id == US_PAD ? UB_PAD : id == US_SLIDE ? UB_SLIDE : UB_MACRO);
  needRedraw = true;
}

void usbAutoPoll();
void usbSheetTouch(bool touched, bool newT, int tx, int ty) {
  usbAutoPoll();                                   // cabut kabel = lembar turun sendiri
  if (usCloseMs || millis() - usAnimMs < 1500) needRedraw = true;   // animasi
  if (touched) lastHomeActivityMs = millis();
  if (usWait) { if (!touched) usWait = false; return; }
  if (usCloseMs) return;
  if (touched) {
    if (!usPrev) { usPress = usHit(tx, ty); usDownY = ty; needRedraw = true; }
    else if (usPress >= 0 && usHit(tx, ty) != usPress) { usPress = -1; needRedraw = true; }
    usLastY = ty;
  } else if (usPrev) {
    const int hit = usPress; usPress = -1; needRedraw = true;
    if (!usDisk && (usLastY - usDownY > 45 || (usDownY < usTop && usLastY < usTop))) usbSheetClose();
    else if (hit >= 0) usbSheetPick(hit);
  }
  usPrev = touched;
}

'''

rep(T, 'static void usbOpen() { termView = TV_USB; usbPage = UP_SHEET;',
       'static void usbOpen() { usFromSheet = false; termView = TV_USB; usbPage = UP_SHEET;')
# variabel usFromSheet dipakai usbOpen -> kode lembar ditaruh sebelum usbOpen
rep(T, 'static void usbOpen() {', SHEET + 'static void usbOpen() {')

# Deteksi: semua layar, bukan cuma Home
a = files[T].index('void usbAutoPoll() {\n  static uint32_t last')
b = files[T].index('static void usbPoll() {')
files[T] = files[T][:a] + '''void usbAutoPoll() {
  static uint32_t last = 0, asked = 0;
  static uint8_t miss = 0;
  if (usPending && usbSheetCanShow()) { usPending = false; usbSheetShow(); return; }
  if (millis() - last < 1500) return;
  last = millis();
  if (!usbAutoOn() || locked || !lfxAlive() || termRun || usDisk) return;
  const Screen sc = curScreen();
  if (usbScreenBusy() || (sc == SCR_TERM && termView == TV_USB)) return;
  if (usbGraceMs && millis() - usbGraceMs < 8000) return;
  static const uint8_t zero[4] = { 0, 0, 0, 0 };
  const int st = lfxSD.hid(1, zero, 4);
  if (st == FS_ENOENT) {                           // belum mode hid (mis. baru boot)
    if (!asked || millis() - asked > 60000) { asked = millis(); usbCur = 1; usbGraceMs = millis(); lfxSD.termStart("sh /userdata/usbmode.sh hid keep"); }
    return;
  }
  if (st == FS_OK) {
    miss = 0; usbCur = 1;
    if (usbSeen == 0) usPending = true;
    usbSeen = 1;
  } else if (st == FS_EIO && ++miss >= 2) { miss = 2; usbSeen = 0; usPending = false; usbSheetClose(); }
}
''' + files[T][b:]

# Lembar lama di Terminal diganti
a = files[T].index('  const int h = usbPage == UP_SHEET ? 148')
b = files[T].index('  s.print(usbInfo);\n  const int by = bot - 32')
files[T] = files[T][:a] + '''  const int h = bot - STATUS_H - 4;
  const int top = bot - h + (int)(h * (1 - t) * (1 - t));
  nyxAaRR(s, 0, top, W, SCR_H - top + 14, 14, 0x10A2);
  s.setTextColor(0xFFFF); s.setCursor(10, top + 8);
''' + files[T][b:]
rep(T, 'if (termRun) { showToast(RPTR("Tunggu atau tekan Stop dulu")); return; } usbOpen(); return; }',
       'usbSheetShow(); return; }')
rep(T, 'else if (id == UB_BACK) { usbPage = UP_SHEET; usbDx = usbDy = usbClick = 0; usbText = ""; usbBase(); }',
       '''else if (id == UB_BACK) {   // USBSHEET_V1: kembali ke layar asal + lembar
    usbDx = usbDy = usbClick = 0; usbText = ""; usbCmd = ""; if (usbBusy) lfxSD.termStop(); usbBusy = false;
    if (!usbAutoOn()) usbSend("off"); else if (usbCur != 1) usbSend("hid keep");
    termView = TV_MAIN; if (usFromSheet) navBack(); usbSheetShow();
  }''')
rep(T, '    } else { if (usbPage == UP_SHEET) termText(s, bot); usbDraw(s); }', '    } else usbDraw(s);')

# phone.ino
rep(P, 'void usbAutoPoll(); void termEnter();',
       '#if RP_LFX_LINK\nbool usbSheetActive(); void usbSheetTouch(bool,bool,int,int); void drawUsbSheet(LGFX_Sprite&);   // USBSHEET_V1\n#endif\nvoid usbAutoPoll(); void termEnter();')
rep(P, '  if(petIslandTick(touched,newT,tx,ty)){',
'''#if RP_LFX_LINK
  if(usbSheetActive()){   // USBSHEET_V1: modal
    usbSheetTouch(touched,newT,tx,ty);
    if(needRedraw){ needRedraw=false; renderCurrentFrame(); push(); }
    wasTouched=touched; delay(1); return;
  }
#endif
  if(petIslandTick(touched,newT,tx,ty)){''')
rep(P, '  if(!locked && vaOvActive()) drawVaOverlay(canvas);   // WW_LIVE_OVERLAY_V1: panel Gemini Live di atas layar mana pun\n',
'''  if(!locked && vaOvActive()) drawVaOverlay(canvas);   // WW_LIVE_OVERLAY_V1: panel Gemini Live di atas layar mana pun
#if RP_LFX_LINK
  drawUsbSheet(canvas);   // USBSHEET_V1
#endif
''')

rep(P, 'notifShadeOpen && !homeAodActive && !diMenuOpen && curScreen()!=SCR_HOME;',
       'notifShadeOpen && !homeAodActive && !diMenuOpen && curScreen()!=SCR_HOME;\n#if RP_LFX_LINK\n  if(usbSheetActive()) swLastFrameApp=false;   // USBSHEET_V1\n#endif')
for f, s in files.items():
    open(f, 'w', encoding='utf-8').write(s)
print('OK: USBSHEET_V1 terpasang.')

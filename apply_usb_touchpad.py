#!/usr/bin/env python3
# USBTOUCH_V1: touchpad lebih halus (akselerasi + sisa pecahan), ketuk-2x-tahan = seret,
# 2 jari geser = scroll, 2 jari ketuk = klik kanan. Jalankan SETELAH apply_usb_halaman.py.
import sys, pathlib

P = pathlib.Path("firmware/phone/term_renphone.ino")
s = P.read_text()
if "USBTOUCH_V1" in s:
    sys.exit("GAGAL: patch sudah pernah dipasang")
if "USBPAGE_V1" not in s:
    sys.exit("GAGAL: jalankan apply_usb_halaman.py dulu")

def ganti(lama, baru):
    global s
    if s.count(lama) != 1:
        sys.exit("GAGAL: pola ketemu %d: %s" % (s.count(lama), lama.strip()[:60]))
    s = s.replace(lama, baru)

ganti("static void usbMouseDirect() {\n",
      "static uint8_t usbHeld = 0, usbHeldSent = 0; static int usbWheel = 0;   // USBTOUCH_V1\n"
      "static void usbMouseDirect() {\n")
ganti("if (!(usbClick || usbDx || usbDy) || millis() - last < 8) return;",
      "if (!(usbClick || usbDx || usbDy || usbWheel || usbHeld != usbHeldSent) || millis() - last < 8) return;")
ganti("uint8_t d[8] = { (uint8_t)usbClick, (uint8_t)dx, (uint8_t)dy, 0, 0, 0, 0, 0 };",
      "const int wh = constrain(usbWheel, -127, 127);\n"
      "  uint8_t d[8] = { (uint8_t)(usbClick ? usbClick : usbHeld), (uint8_t)dx, (uint8_t)dy, (uint8_t)wh, usbHeld, 0, 0, 0 };")
ganti("usbDx -= dx; usbDy -= dy; usbClick = 0;     // gagal",
      "usbDx -= dx; usbDy -= dy; usbWheel -= wh; usbClick = 0; usbHeldSent = usbHeld;     // gagal")
ganti("  else if (id == UB_BACK) {   // USBSHEET_V1: kembali ke layar asal + lembar\n",
      "  else if (id == UB_BACK) {   // USBSHEET_V1: kembali ke layar asal + lembar\n"
      "    if (usbHeld || usbHeldSent) { static const uint8_t lepas[4] = { 0, 0, 0, 0 }; lfxSD.hid(1, lepas, 4); usbHeld = usbHeldSent = 0; }\n"
      "    usbWheel = 0;\n")

a, b = "static void usbTouch(int x, int y, bool held, bool isNew) {\n", "usbClick = 1; }\n}\n"
if s.count(a) != 1 or s.count(b) != 1:
    sys.exit("GAGAL: fungsi usbTouch tidak cocok")
baru = r'''static void usbTouch(int x, int y, bool held, bool isNew) {
  static bool dua = false;                 // USBTOUCH_V1
  static float sisaX = 0, sisaY = 0, sisaW = 0;
  static uint32_t tapMs = 0;
  static int x0 = 0, y0 = 0;
  if (isNew) {
    usbPadDown = false; usbHeld = 0;
    if (usbFind(x, y)) return;
    const int bot = backHidden() ? SCR_H - 6 : backY() - 4;
    if (usbPage == UP_PAD && y > STATUS_H + 46 && y < bot - 68) {
      usbPadDown = true; usbPadMoved = false; dua = false; sisaX = sisaY = sisaW = 0;
      usbLx = x0 = x; usbLy = y0 = y; usbDownMs = millis();
      if (tapMs && millis() - tapMs < 280) usbHeld = 1;    // ketuk lalu sentuh lagi = tombol kiri ditahan
      tapMs = 0;
    }
    return;
  }
  if (!usbPadDown) return;
  if (held) {
#if RP_TOUCH_CAPACITIVE
    lgfx::touch_point_t p2;
    if (!dua && display.touchSlot(1, &p2)) { dua = true; usbHeld = 0; }
#endif
    if (!usbPadMoved) {
      if (abs(x - x0) + abs(y - y0) <= 4) return;          // getaran jari saat mengetuk
      usbPadMoved = true; usbLx = x; usbLy = y; return;
    }
    const int dx = x - usbLx, dy = y - usbLy;
    usbLx = x; usbLy = y;
    if (dua) {                                             // 2 jari = scroll
      sisaW += dy / 14.0f;
      const int w = (int)sisaW; sisaW -= w; usbWheel += w;
    } else {
      const float g = 1.2f + min((abs(dx) + abs(dy)) * 0.12f, 1.8f);   // pelan = presisi, cepat = jauh
      sisaX += dx * g; sisaY += dy * g;
      const int mx = (int)sisaX, my = (int)sisaY;
      sisaX -= mx; sisaY -= my; usbDx += mx; usbDy += my;
    }
  } else {
    usbPadDown = false;
    const bool ketuk = !usbPadMoved && millis() - usbDownMs < 300;
    if (dua) { if (ketuk) usbClick = 2; }
    else if (usbHeld) { if (ketuk) usbClick = 1; }         // ketuk kedua = klik ganda di PC
    else if (ketuk) { usbClick = 1; tapMs = millis(); }
    usbHeld = 0;
  }
}
'''
s = s[:s.index(a)] + baru + s[s.index(b) + len(b):]
ganti('usbT("Geser atau ketuk", "Drag or tap")', 'usbT("2 jari: scroll / klik kanan", "2 fingers: scroll / right click")')
P.write_text(s)
print("ok", P)

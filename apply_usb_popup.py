#!/usr/bin/env python3
# USBPOPUP_V1: lembar "PC terhubung" lebih ringkas: 4 tombol bulat sebaris, tombol X, saklar di bawah.
# Pakai (dari root repo): python3 apply_usb_popup.py
import sys, re, pathlib

P = pathlib.Path("firmware/phone/term_renphone.ino")
s = P.read_text()
if "USBPOPUP_V1" in s:
    sys.exit("GAGAL: patch sudah pernah dipasang")

def ganti_blok(awal, akhir, baru):     # ganti dari `awal` sampai sebelum `akhir`
    global s
    if s.count(awal) != 1 or s.count(akhir) != 1 or s.index(awal) > s.index(akhir):
        sys.exit("GAGAL: pola tidak cocok: " + awal.strip())
    s = s[:s.index(awal)] + baru + s[s.index(akhir):]

ganti_blok("#define US_H 234\n", "static void usIcon(",
r'''#define US_H 196                                   // USBPOPUP_V1
static void usTile(int i, int& x, int& y, int& w, int& h) {
  w = (usW() - 24) / 4; h = 82;
  x = usX() + 12 + i * w; y = usTop + 62;
}
static int usHit(int px, int py) {
  if (usDisk) return (py >= usTop + 136 && py < usTop + 180) ? US_CLOSE : -1;
  if (py >= usTop && py < usTop + 56 && px >= usX() + usW() - 52) return US_CLOSE;
  for (int i = 0; i < 4; i++) { int x, y, w, h; usTile(i, x, y, w, h); if (px >= x && px < x + w && py >= y && py < y + h) return i; }
  if (py >= usTop + 150 && py < usTop + US_H) return US_AUTO;
  return -1;
}
''')

ganti_blok("  // HP -> kabel -> laptop;", "static void usbOpen();\nstatic void usbSheetPick(",
r'''  // kepala: titik status + judul, X di kanan (USBPOPUP_V1)
  nyxAaCircle(s, X + 24, usTop + 31, 5, ac);
  s.setFont(&lgfx::fonts::FreeSansBold9pt7b);
  usText(s, X + 38, usTop + 19, usDisk ? usbT("Mode flashdisk", "Drive mode") : usbT("PC terhubung", "PC connected"), tx);
  s.setFont(&lgfx::fonts::Font0);
  usText(s, X + 38, usTop + 40, usDisk ? usbT("Aktif lewat USB", "Active over USB") : usbT("Pilih mode USB", "Choose a USB mode"), sub);

  if (usDisk) {
    usText(s, X + 20, usTop + 76, usbT("Kartu SD tampil sebagai drive di PC.", "The card shows up as a drive."), tx);
    usText(s, X + 20, usTop + 96, usbT("Eject di PC dulu, baru tekan Selesai.", "Eject on the PC, then tap Done."), sub);
    nyxAaRR(s, X + 16, usTop + 136, W - 32, 44, 22, usPress == US_CLOSE ? blend565(bg, ac, 180) : ac);
    s.setFont(&lgfx::fonts::FreeSansBold9pt7b);
    const char* d = usbT("Selesai", "Done");
    usText(s, X + (W - s.textWidth(d)) / 2, usTop + 150, d, bg);
    s.setFont(&lgfx::fonts::Font0);
    return;
  }
  const int cx = X + W - 28, cy = usTop + 31;
  nyxAaCircle(s, cx, cy, 13, usPress == US_CLOSE ? blend565(card, ac, 90) : card);
  for (int k = 0; k < 2; k++) {
    s.drawLine(cx - 4 + k, cy - 4, cx + 3 + k, cy + 3, sub);
    s.drawLine(cx + 3 + k, cy - 4, cx - 4 + k, cy + 3, sub);
  }
  const char* name[4] = { "Flashdisk", "Touchpad", usbT("Slide", "Slides"), usbT("Makro", "Macros") };
  for (int i = 0; i < 4; i++) {
    int x, y, w, h; usTile(i, x, y, w, h);
    const uint16_t fill = usPress == i ? blend565(card, ac, 110) : card;
    nyxAaCircle(s, x + w / 2, y + 28, 26, fill);
    usIcon(s, i, x + w / 2 - (i == US_DRIVE ? 12 : i == US_MACRO ? 11 : 13), y + 18, tx, fill);
    s.setFont(&lgfx::fonts::Font2);
    usText(s, x + (w - s.textWidth(name[i])) / 2, y + 62, name[i], tx);
  }
  s.setFont(&lgfx::fonts::Font0);
  s.drawFastHLine(X + 20, usTop + 152, W - 40, card);
  const bool a = usbAutoOn();
  usText(s, X + 20, usTop + 170, usbT("Muncul otomatis", "Show automatically"), sub);
  nyxAaRR(s, X + W - 54, usTop + 164, 34, 20, 10, a ? ac : blend565(bg, sub, 110));
  nyxAaCircle(s, X + W - (a ? 30 : 44), usTop + 174, 7, a ? bg : tx);
}

''')
P.write_text(s)
print("ok", P)

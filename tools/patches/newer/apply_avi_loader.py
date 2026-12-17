#!/usr/bin/env python3
"""AVI_LOADER_V1: halaman loading app Video (pemutar AVI) memakai animasi komet yang sama dengan loading boot.
Cincin 3 komet (anti-alias) berputar dengan ikon play di tengahnya, ikut berputar selama indeks dibaca, audio TWS menyambung,
dan antrean frame diisi. Mengubah firmware/phone/avi_renphone.ino dan musicbt_renphone.ino (+ CHANGELOG.md).
Syarat: apply_boot_loader.py sudah dijalankan (butuh firmware/phone/boot_loader_core.h).
Jalankan dari root repo:  python apply_avi_loader.py"""
import sys, pathlib

P = pathlib.Path("firmware/phone")
AVI, MUS, CORE, CL = P / "avi_renphone.ino", P / "musicbt_renphone.ino", P / "boot_loader_core.h", pathlib.Path("CHANGELOG.md")
if not CORE.exists():
    sys.exit("GAGAL: boot_loader_core.h belum ada. Jalankan python apply_boot_loader.py dulu.")
avi = AVI.read_text(encoding="utf-8", errors="surrogateescape")
mus = MUS.read_text(encoding="utf-8", errors="surrogateescape")
if "AVI_LOADER_V1" in avi or "AVI_LOADER_V1" in mus:
    sys.exit("Patch sudah terpasang.")

def sub(text, old, new):
    n = text.count(old)
    if n != 1:
        sys.exit(f"GAGAL: anchor ketemu {n}x: {old[:70]!r}\nTidak ada file yang diubah.")
    return text.replace(old, new)

LOADER = r'''// AVI_LOADER_V1: loading app Video = cincin 3 komet (sama dgn loading boot, boot_loader_core.h) + ikon play di tengah.
// Digambar ke sprite 49x49 lalu di-push 1x per frame. Ikut berputar selama proses blocking lewat aviLoaderTick()
// (dipanggil dari loop pengisian antrean, pembuatan indeks, dan tunggu BT di musExtBegin lewat musExtWaitHook).
static LGFX_Sprite EXT_RAM_BSS_ATTR aviLdSpr(&display);
static bool          aviLdOn = false, aviLdSprOk = false;
static int           aviLdCx = 0, aviLdCy = 0;
static unsigned long aviLdT0 = 0, aviLdLast = 0;
static uint8_t       aviLdPlay[22 * 22] EXT_RAM_BSS_ATTR;   // cakupan AA segitiga play (0..255)

static void aviLoaderRender(float fade) {
  if (!aviLdSprOk) return;
  const int E = BL_EXT;
  const float t = (float)(millis() - aviLdT0) / 1000.0f;
  BlParams p; blParams(t, p);
  const uint16_t c0 = bootRGB(250, 62, 4), c1 = bootRGB(255, 205, 185);
  aviLdSpr.fillSprite(0x0000);
  for (int y = -E; y <= E; y++) for (int x = -E; x <= E; x++) {
    float m; float a = blPixel((float)x, (float)y, p, &m) * fade;
    if (a <= 0.01f) continue;
    aviLdSpr.drawPixel(E + x, E + y, lerpColor565(0x0000, lerpColor565(c0, c1, m), a));
  }
  for (int y = 0; y < 22; y++) for (int x = 0; x < 22; x++) {
    uint8_t q = aviLdPlay[y * 22 + x];
    if (q) aviLdSpr.drawPixel(E - 11 + x, E - 11 + y, lerpColor565(0x0000, 0xFFFF, (float)q / 255.0f * fade * 0.9f));
  }
  aviLdSpr.pushSprite(aviLdCx - E, aviLdCy - E);
}
static void aviLoaderTick() {
  if (!aviLdOn) return;
  unsigned long now = millis();
  if (now - aviLdLast < 16) return;
  aviLdLast = now;
  float fade = (float)(now - aviLdT0) / 250.0f; if (fade > 1.0f) fade = 1.0f;
  aviLoaderRender(fade);
}
static void aviLoaderEnd(bool fade) {
  if (!aviLdOn) return;
  if (fade) {
    unsigned long f0 = millis();
    for (;;) { float k = 1.0f - (float)(millis() - f0) / 180.0f; if (k <= 0.0f) break; aviLoaderRender(k); delay(1); }
  }
  aviLdOn = false;
  musExtWaitHook = nullptr;
  if (aviLdSprOk) { aviLdSpr.deleteSprite(); aviLdSprOk = false; }
}
static void aviLoaderBegin(int cx, int cy) {
  if (aviLdOn) aviLoaderEnd(false);
  const int S = 2 * BL_EXT + 1;
  aviLdSpr.setColorDepth(16); aviLdSpr.setPsram(false);
  aviLdSprOk = aviLdSpr.createSprite(S, S);
  if (!aviLdSprOk) { aviLdSpr.setPsram(true); aviLdSprOk = aviLdSpr.createSprite(S, S); }
  if (!aviLdSprOk) return;
  // segitiga play (sedikit digeser ke kanan supaya pusat visualnya di tengah cincin), 4x4 supersampel
  const float ax = -3.5f, ay = -6.0f, bx = -3.5f, by = 6.0f, qx = 6.5f, qy = 0.0f;
  for (int y = 0; y < 22; y++) for (int x = 0; x < 22; x++) {
    int hit = 0;
    for (int sy = 0; sy < 4; sy++) for (int sx = 0; sx < 4; sx++) {
      float px = (float)(x - 11) + ((float)sx + 0.5f) / 4.0f, py = (float)(y - 11) + ((float)sy + 0.5f) / 4.0f;
      float d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
      float d2 = (px - qx) * (by - qy) - (bx - qx) * (py - qy);
      float d3 = (px - ax) * (qy - ay) - (qx - ax) * (py - ay);
      bool neg = (d1 < 0) || (d2 < 0) || (d3 < 0), pos = (d1 > 0) || (d2 > 0) || (d3 > 0);
      if (!(neg && pos)) hit++;
    }
    aviLdPlay[y * 22 + x] = (uint8_t)(hit * 255 / 16);
  }
  aviLdCx = cx; aviLdCy = cy; aviLdT0 = millis(); aviLdLast = 0; aviLdOn = true;
  musExtWaitHook = aviLoaderTick;
  aviLoaderTick();
}
'''

avi = sub(avi, "#include <Preferences.h>\n",
          '#include <Preferences.h>\n#include "boot_loader_core.h"   // AVI_LOADER_V1: komet loading yg sama dgn boot\n', ) if False else avi
# include + deklarasi hook setelah blok API audio eksternal
avi = sub(avi, "void     musExtFastLink(bool on);",
          "extern void (*musExtWaitHook)();   // AVI_LOADER_V1: dipanggil musExtBegin() tiap putaran tunggu (definisi: musicbt_renphone.ino)\nvoid     musExtFastLink(bool on);")
avi = sub(avi, "#include <Preferences.h>\n", '#include <Preferences.h>\n#include "boot_loader_core.h"   // AVI_LOADER_V1\n')
avi = sub(avi, "static void aviSplashStatus(const char* msg) {", LOADER + "static void aviSplashStatus(const char* msg) {")
avi = sub(avi, """  display.drawCircle(cx, cy, 28, TFT_WHITE);
  display.drawCircle(cx, cy, 27, TFT_WHITE);
  display.fillTriangle(cx - 8, cy - 13, cx - 8, cy + 13, cx + 15, cy, TFT_WHITE);
""", """  aviLoaderBegin(cx, cy);                         // AVI_LOADER_V1; gagal alokasi sprite -> ikon lama di bawah
  if (!aviLdOn) {
    display.drawCircle(cx, cy, 28, TFT_WHITE);
    display.drawCircle(cx, cy, 27, TFT_WHITE);
    display.fillTriangle(cx - 8, cy - 13, cx - 8, cy + 13, cx + 15, cy, TFT_WHITE);
  }
""")
avi = sub(avi, "    done += cnt;\n  }\n  aviIdxFrames = vf;", "    done += cnt;\n    aviLoaderTick();   // AVI_LOADER_V1\n  }\n  aviIdxFrames = vf;")
avi = sub(avi, "  while (!aviEof && aviVqCount < want && millis() - tp0 < 4000) {\n    if (aviPump() == 0) break;\n  }",
          "  while (!aviEof && aviVqCount < want && millis() - tp0 < 4000) {\n    if (aviPump() == 0) break;\n    aviLoaderTick();   // AVI_LOADER_V1\n  }")
avi = sub(avi, "      aviPump();\n      delay(5);\n    }\n    if (musExtClockMs() > 0) aviAudioClk = true;",
          "      aviPump();\n      aviLoaderTick();   // AVI_LOADER_V1\n      delay(5);\n    }\n    if (musExtClockMs() > 0) aviAudioClk = true;")
avi = sub(avi, "static bool aviAskResume(uint32_t ms) {\n", "static bool aviAskResume(uint32_t ms) {\n  aviLoaderEnd(false);   // AVI_LOADER_V1: dialog ini menggambar layar sendiri\n")
avi = sub(avi, '  if (aviCkN <= 0) showToast(RPTR("Tanpa indeks: seek/resume mati"));\n  display.fillScreen(TFT_BLACK);',
          '  if (aviCkN <= 0) showToast(RPTR("Tanpa indeks: seek/resume mati"));\n  aviLoaderEnd(true);   // AVI_LOADER_V1: cincin memudar, sprite dibebaskan\n  display.fillScreen(TFT_BLACK);')

mus = sub(mus, "int musExtBegin() {\n", "void (*musExtWaitHook)() = nullptr;   // AVI_LOADER_V1: app Video memutar animasi loading selama tunggu BT\nint musExtBegin() {\n")
mus = sub(mus, "while (millis() - t0 < 2500 && !(musCamAlive && musBtConn)) delay(10);",
          "while (millis() - t0 < 2500 && !(musCamAlive && musBtConn)) { if (musExtWaitHook) musExtWaitHook(); delay(10); }")
mus = sub(mus, "while (!musExtReady && millis() - t0 < 1500) delay(5);",
          "while (!musExtReady && millis() - t0 < 1500) { if (musExtWaitHook) musExtWaitHook(); delay(5); }")

if CL.exists():
    c = CL.read_text(encoding="utf-8")
    key = "## Unreleased\n\n"
    if key in c:
        CL.write_text(c.replace(key, key + "- Changed: the Video (AVI) player loading screen now uses the same anti-aliased three-comet ring as the boot loader, with a play icon in the middle (AVI_LOADER_V1). It keeps turning while the index is read, the TWS audio connects and the frame queue fills. Not yet tested on a device. Script: `apply_avi_loader.py`\n\n", 1), encoding="utf-8")

AVI.write_text(avi, encoding="utf-8", errors="surrogateescape")
MUS.write_text(mus, encoding="utf-8", errors="surrogateescape")
print("OK: AVI_LOADER_V1 terpasang (avi_renphone.ino, musicbt_renphone.ino, CHANGELOG.md).")

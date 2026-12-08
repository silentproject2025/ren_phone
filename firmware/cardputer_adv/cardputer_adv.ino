// Tes awal Cardputer ADV: layar, keyboard, microSD. BELUM diuji di perangkat.
#include <M5Cardputer.h>
#include <SPI.h>
#include <SD.h>
#include "pins_cardputer_adv.h"

String line;

void draw(const String &status) {
  auto &d = M5Cardputer.Display;
  d.fillScreen(TFT_BLACK);
  d.setCursor(0, 0);
  d.println("Ren Phone - Cardputer ADV");
  d.println(status);
  d.printf("Heap: %u KB\n", (unsigned)(ESP.getFreeHeap() / 1024));
  d.printf("> %s\n", line.c_str());
}

String sdStatus;

void setup() {
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);   // true = aktifkan keyboard
  M5Cardputer.Display.setRotation((M5Cardputer.Display.getRotation() + 3) & 3);
  SPI.begin(CPA_SD_SCK, CPA_SD_MISO, CPA_SD_MOSI, CPA_SD_CS);
  sdStatus = SD.begin(CPA_SD_CS, SPI, 25000000) ? "SD: OK" : "SD: tidak terbaca";
  draw(sdStatus);
}

void loop() {
  M5Cardputer.update();
  if (M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed()) {
    auto k = M5Cardputer.Keyboard.keysState();
    for (char c : k.word) line += c;
    if (k.del && line.length()) line.remove(line.length() - 1);
    if (k.enter) line = "";
    draw(sdStatus);
  }
  delay(10);
}

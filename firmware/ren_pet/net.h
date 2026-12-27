// Sambungan ke Accretion Phone: baca /rc/st tiap 2 detik. Hotspot diatur lewat portal web (atau Serial).
#pragma once
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <atomic>
// bit: 1 hotspot, 2 Remote HP menjawab, 8 mengecas, 16 HP terkunci; baterai+1 di byte atas
static std::atomic<unsigned> renStatus{0};
static Preferences prefs;
static WebServer portal(80);
static String ssid, pass;

static void join(const String& s, const String& p) {
  ssid = s; pass = p; prefs.putString("ssid", s); prefs.putString("pass", p);
  renStatus.store(0); WiFi.disconnect(); WiFi.begin(s.c_str(), p.c_str());
}
static void pollSerial(Stream& in, String& line) {     // JOIN <SSID>|<sandi>
  while (in.available()) {
    char c = in.read();
    if (c == '\n') {
      line.trim(); int sep = line.indexOf('|');
      if (line.startsWith("JOIN ") && sep > 5) join(line.substring(5, sep), line.substring(sep + 1));
      line = "";
    } else if (c != '\r' && line.length() < 110) line += c;
  }
}
static long jsonInt(const String& b, const char* key, long def) {
  int i = b.indexOf(String("\"") + key + "\":");
  return i < 0 ? def : strtol(b.c_str() + i + strlen(key) + 3, nullptr, 10);
}
static void pollPhone() {
  unsigned state = 1;
  HTTPClient http;
  http.setConnectTimeout(800); http.setTimeout(800);
  if (http.begin("http://" + WiFi.gatewayIP().toString() + "/rc/st")) {
    if (http.GET() == 200 && http.getSize() > 0 && http.getSize() <= 1024) {
      String b = http.getString();
      if (b.indexOf("\"sip\":") >= 0) {
        state |= 2;
        long pct = jsonInt(b, "batteryPct", -1);
        if (pct >= 0 && pct <= 100) state |= unsigned(pct + 1) << 8;
        if (jsonInt(b, "charging", 0) == 1) state |= 8;
        if (jsonInt(b, "lk", 0) == 1) state |= 16;
      }
    }
    http.end();
  }
  renStatus.store(state);
}
static void netTask(void*) {
  prefs.begin("renlink", false);
  ssid = prefs.getString("ssid"); pass = prefs.getString("pass");
  WiFi.mode(WIFI_STA); WiFi.setAutoReconnect(true);
  if (ssid.length()) WiFi.begin(ssid.c_str(), pass.c_str());
  portal.on("/", []() {
    portal.send(200, "text/html", "<meta name=viewport content='width=device-width'><body style='font:18px sans-serif;padding:20px'><h2>Ren Pet</h2>"
      "<form method=post action=/save><p>Nama WiFi HP<br><input name=s maxlength=32 required><p>Sandi<br><input name=p type=password minlength=8 maxlength=63 required>"
      "<p><button>Simpan</button></form>");
  });
  portal.on("/save", HTTP_POST, []() {
    String s = portal.arg("s"), p = portal.arg("p");
    if (!s.length() || s.length() > 32 || p.length() < 8 || p.length() > 63) { portal.send(400, "text/plain", "Nama atau sandi tidak valid"); return; }
    portal.send(200, "text/plain", "Tersimpan. Menyambung...");
    delay(500); join(s, p);
  });
  bool ap = false; uint32_t lastOk = millis(), lastPoll = 0;
  String l1, l2;
  for (;;) {
    pollSerial(Serial, l1);
#if ARDUINO_USB_CDC_ON_BOOT
    pollSerial(Serial0, l2);
#endif
    const bool up = WiFi.status() == WL_CONNECTED;
    if (up) lastOk = millis();
    // belum pernah diatur, atau 40 dtk tak tersambung: buka WiFi "RenPet-Setup"
    if (!up && !ap && (!ssid.length() || millis() - lastOk > 40000)) {
      WiFi.mode(WIFI_AP_STA); WiFi.softAP("RenPet-Setup", "renpet123"); portal.begin(); ap = true;
    } else if (up && ap) { portal.stop(); WiFi.softAPdisconnect(true); WiFi.mode(WIFI_STA); ap = false; }
    if (ap) portal.handleClient();
    if (!up) renStatus.store(0);
    else if (millis() - lastPoll >= 2000) { lastPoll = millis(); pollPhone(); }
    delay(10);
  }
}

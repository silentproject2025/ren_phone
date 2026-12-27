// Sambungan ke Accretion Phone: baca /rc/st tiap 2 detik. Hotspot diatur lewat portal web (atau Serial).
#pragma once
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <Update.h>
#include <atomic>
#include <WiFiUdp.h>
#include <NetworkClientSecure.h>
#include <HTTPUpdate.h>
#include "version.h"
extern const uint8_t caStart[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t caEnd[] asm("_binary_x509_crt_bundle_end");
#if CONFIG_IDF_TARGET_ESP32S3
#define PET_CHIP "s3"
#else
#define PET_CHIP "c3"
#endif
#define PET_REPO "silentproject2025/ren_phone"
static std::atomic<int> renProg{-1};              // -1 = tidak sedang update, 0..100 = persen
// bit: 1 hotspot, 2 Remote HP menjawab, 8 mengecas, 16 HP terkunci, 32 ada update; baterai+1 di byte atas
static std::atomic<unsigned> renStatus{0};
static std::atomic<uint32_t> renIp{0};            // IP di WiFi Remote (ditampilkan di layar)
#define PET_PASS "renpet123"                       // sandi WiFi setup dan halaman update (user: ren)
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
static unsigned stateFrom(const String& b) {
  unsigned state = 1 | 2;
  long pct = jsonInt(b, "batteryPct", -1);
  if (pct >= 0 && pct <= 100) state |= unsigned(pct + 1) << 8;
  if (jsonInt(b, "charging", 0) == 1) state |= 8;
  if (jsonInt(b, "lk", 0) == 1) state |= 16;
  if (jsonInt(b, "upd", 0) == 1) state |= 32;
  return state;
}
static WiFiUDP beacon;
static uint32_t beaconAt = 0;
static void pollBeacon() {                          // kabar siaran dari Accretion (satu hotspot / router)
  for (int i = 0; i < 4 && beacon.parsePacket() > 0; i++) {
    char b[96]; int n = beacon.read(b, sizeof(b) - 1); if (n <= 0) continue; b[n] = 0;
    if (strncmp(b, "RENPET1 ", 8)) continue;
    beaconAt = millis(); renStatus.store(stateFrom(String(b + 8)));
  }
}
// update sendiri: cari tag pet-N terbesar di GitHub; kalau lebih baru dari build ini, unduh & pasang
static void autoUpdate() {
  int latest = 0;
  {
    NetworkClientSecure tls; tls.setCACertBundle(caStart, caEnd - caStart);
    HTTPClient http; http.useHTTP10(true); http.setTimeout(8000);
    if (!http.begin(tls, "https://api.github.com/repos/" PET_REPO "/git/matching-refs/tags/pet-")) return;
    http.setUserAgent("ren-pet");
    if (http.GET() == 200) {
      Stream& in = http.getStream(); in.setTimeout(3000);
      while (in.find("refs/tags/pet-")) { int n = in.parseInt(); if (n > latest) latest = n; }
    }
    http.end();
  }
  if (latest <= PET_BUILD) return;
  NetworkClientSecure tls; tls.setCACertBundle(caStart, caEnd - caStart);
  httpUpdate.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  httpUpdate.onProgress([](int now, int total) { if (total > 0) renProg.store(int(int64_t(now) * 100 / total)); });
  renProg.store(0);
  const String url = String("https://github.com/" PET_REPO "/releases/download/pet-") + latest + "/ren_pet_" PET_CHIP "_ota.bin";
  if (httpUpdate.update(tls, url) != HTTP_UPDATE_OK) Serial.println(httpUpdate.getLastErrorString());   // berhasil = restart otomatis
  renProg.store(-1);
}
static void pollPhone() {
  unsigned state = 1;
  HTTPClient http;
  http.setConnectTimeout(800); http.setTimeout(800);
  if (http.begin("http://" + WiFi.gatewayIP().toString() + "/rc/st")) {
    if (http.GET() == 200 && http.getSize() > 0 && http.getSize() <= 1024) {
      String b = http.getString();
      if (b.indexOf("\"sip\":") >= 0) state = stateFrom(b);       // lewat WiFi Remote HP
    }
    http.end();
  }
  renStatus.store(state);
}
static bool otaOk = false;
static bool authed() { if (portal.authenticate("ren", PET_PASS)) return true; portal.requestAuthentication(); return false; }
static void otaRoutes() {                              // OTA: unggah ren_pet_xx_ota.bin lewat browser
  portal.on("/update", HTTP_GET, []() {
    if (!authed()) return;
    portal.send(200, "text/html", "<meta name=viewport content='width=device-width'><body style='font:18px sans-serif;padding:20px'><h2>Update Ren Pet</h2>"
      "<p>Pilih berkas <b>_ota.bin</b> (bukan merged)<form method=post action=/update enctype=multipart/form-data><p><input type=file name=f accept=.bin required><p><button>Update</button></form>");
  });
  portal.on("/update", HTTP_POST, []() {
    if (!authed()) return;
    portal.send(200, "text/plain", otaOk ? "Berhasil. Ren Pet restart..." : "Gagal. Cek berkasnya (harus _ota.bin sesuai chip), lalu coba lagi.");
    if (otaOk) { delay(800); ESP.restart(); }
  }, []() {
    HTTPUpload& u = portal.upload();
    if (u.status == UPLOAD_FILE_START) otaOk = portal.authenticate("ren", PET_PASS) && Update.begin(UPDATE_SIZE_UNKNOWN);
    else if (u.status == UPLOAD_FILE_WRITE) { if (otaOk && Update.write(u.buf, u.currentSize) != u.currentSize) otaOk = false; }
    else if (u.status == UPLOAD_FILE_END) { if (otaOk) otaOk = Update.end(true); else Update.abort(); }
    else if (u.status == UPLOAD_FILE_ABORTED) { Update.abort(); otaOk = false; }
  });
}
static void netTask(void*) {
  prefs.begin("renlink", false);
  ssid = prefs.getString("ssid"); pass = prefs.getString("pass");
  WiFi.mode(WIFI_STA); WiFi.setAutoReconnect(true);
  if (ssid.length()) WiFi.begin(ssid.c_str(), pass.c_str());
  portal.on("/", []() {
    portal.send(200, "text/html", "<meta name=viewport content='width=device-width'><body style='font:18px sans-serif;padding:20px'><h2>Ren Pet</h2>"
      "<form method=post action=/save><p>Nama WiFi HP<br><input name=s maxlength=32 required><p>Sandi<br><input name=p type=password minlength=8 maxlength=63 required>"
      "<p><button>Simpan</button></form><p><a href=/update>Update firmware</a>");
  });
  portal.on("/save", HTTP_POST, []() {
    String s = portal.arg("s"), p = portal.arg("p");
    if (!s.length() || s.length() > 32 || p.length() < 8 || p.length() > 63) { portal.send(400, "text/plain", "Nama atau sandi tidak valid"); return; }
    portal.send(200, "text/plain", "Tersimpan. Menyambung...");
    delay(500); join(s, p);
  });
  otaRoutes(); portal.begin();                        // aktif di WiFi Remote maupun WiFi setup
  bool ap = false, listening = false; uint32_t lastOk = millis(), lastPoll = 0, checkAt = 0;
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
      WiFi.mode(WIFI_AP_STA);                           // 192.168.7.1: tidak bentrok dengan Remote HP (192.168.4.x)
      WiFi.softAPConfig(IPAddress(192, 168, 7, 1), IPAddress(192, 168, 7, 1), IPAddress(255, 255, 255, 0));
      WiFi.softAP("RenPet-Setup", PET_PASS); ap = true;
    } else if (up && ap) { WiFi.softAPdisconnect(true); WiFi.mode(WIFI_STA); ap = false; }
    portal.handleClient();
    renIp.store(up ? uint32_t(WiFi.localIP()) : 0);
    if (!up) { renStatus.store(0); if (listening) { beacon.stop(); listening = false; } checkAt = 0; beaconAt = 0; }
    else {
      if (!listening) listening = beacon.begin(4210);
      pollBeacon();
      if ((!beaconAt || millis() - beaconAt > 7000) && millis() - lastPoll >= 2000) { lastPoll = millis(); pollPhone(); }
      if (!checkAt) checkAt = millis() + 15000;          // 15 dtk sesudah tersambung, lalu tiap 6 jam
      else if (PET_BUILD > 0 && int32_t(millis() - checkAt) >= 0) { autoUpdate(); checkAt = millis() + 6UL * 3600 * 1000; }
    }
    delay(10);
  }
}

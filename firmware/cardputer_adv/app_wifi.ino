#include "common.h"
void appWifi() {
  header("WiFi");
  LCD.println("Mencari jaringan...");
  WiFi.disconnect();
  int n = WiFi.scanNetworks();
  if (n <= 0) { message("Jaringan tidak ditemukan"); return; }
  std::vector<String> names;
  for (int i = 0; i < n; i++) names.push_back(WiFi.SSID(i));
  WiFi.scanDelete();
  int i = menu("Pilih WiFi", names);
  String pass;
  if (i < 0 || !input("Password " + names[i], pass)) return;
  WiFi.begin(names[i].c_str(), pass.c_str());
  header("Menyambung...");
  for (int t = 0; t < 150 && WiFi.status() != WL_CONNECTED; t++) delay(100);
  if (WiFi.status() != WL_CONNECTED) { message("Gagal tersambung"); return; }
  Preferences p;
  p.begin("wifi", false);
  p.putString("ssid", names[i]);
  p.putString("pass", pass);
  p.end();
  message("Tersambung\n" + WiFi.localIP().toString());
}

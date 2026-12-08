#include "common.h"
#include <HTTPClient.h>

static String httpGet(const String &url) {
  HTTPClient h;
  h.setTimeout(8000);
  String body;
  if (h.begin(url) && h.GET() == 200) body = h.getString();
  h.end();
  return body;
}
static String field(const String &js, const char *key, int from) {
  String k = String("\"") + key + "\":";
  int a = js.indexOf(k, from);
  if (a < 0) return "?";
  a += k.length();
  int b = a;
  while (b < (int)js.length() && js[b] != ',' && js[b] != '}') b++;
  return js.substring(a, b);
}

void appWeather() {
  if (WiFi.status() != WL_CONNECTED) { message("Sambungkan WiFi dulu"); return; }
  String city;
  if (!input("Nama kota", city) || !city.length()) return;
  city.replace(" ", "+");
  header("Memuat...");
  String g = httpGet("http://geocoding-api.open-meteo.com/v1/search?count=1&name=" + city);
  if (g.indexOf("\"latitude\":") < 0) { message("Kota tidak ditemukan / gagal"); return; }
  String w = httpGet("http://api.open-meteo.com/v1/forecast?latitude=" + field(g, "latitude", 0) +
                     "&longitude=" + field(g, "longitude", 0) +
                     "&current=temperature_2m,relative_humidity_2m,wind_speed_10m");
  int c = w.indexOf("\"current\":{");
  if (c < 0) { message("Gagal ambil cuaca"); return; }
  city.replace("+", " ");
  message(city + "\nSuhu   : " + field(w, "temperature_2m", c) + " C\nLembap : " +
          field(w, "relative_humidity_2m", c) + " %\nAngin  : " +
          field(w, "wind_speed_10m", c) + " km/jam\n\nData: Open-Meteo.com");
}

// Pemutar WAV PCM 16-bit dari folder /musik
static void playWav(const String &path) {
  File f = SD.open(path);
  uint8_t h[12];
  if (!f || f.read(h, 12) != 12 || memcmp(h + 8, "WAVE", 4)) { f.close(); message("Bukan file WAV"); return; }
  uint16_t format = 0, ch = 0, bits = 0;
  uint32_t rate = 0, left = 0;
  uint8_t id[8];
  while (f.read(id, 8) == 8) {
    uint32_t len;
    memcpy(&len, id + 4, 4);
    uint32_t next = f.position() + len + (len & 1);
    if (!memcmp(id, "data", 4)) { left = len; break; }
    if (!memcmp(id, "fmt ", 4)) {
      uint8_t m[16];
      if (f.read(m, 16) != 16) break;
      memcpy(&format, m, 2); memcpy(&ch, m + 2, 2);
      memcpy(&rate, m + 4, 4); memcpy(&bits, m + 14, 2);
    }
    f.seek(next);
  }
  if (format != 1 || bits != 16 || ch < 1 || ch > 2 || !left) { f.close(); message("Hanya WAV PCM 16-bit"); return; }
  static int16_t buf[3][1024];
  header("Memutar (esc stop)");
  LCD.println(path);
  int b = 0;
  bool stop = false;
  while (left && !stop) {
    int n = f.read((uint8_t *)buf[b], min(left, (uint32_t)sizeof(buf[0])));
    if (n <= 0) break;
    left -= n;
    while (M5Cardputer.Speaker.isPlaying(0) == 2 && !stop) stop = readKey() == K_ESC;
    if (!stop) M5Cardputer.Speaker.playRaw(buf[b], n / 2, rate, ch == 2, 1, 0);
    b = (b + 1) % 3;
  }
  while (!stop && M5Cardputer.Speaker.isPlaying(0)) stop = readKey() == K_ESC;
  M5Cardputer.Speaker.stop();
  f.close();
}

void appMusic() {
  if (!sdOk) { message("SD tidak terbaca"); return; }
  File d = SD.open("/musik");
  std::vector<String> names;
  for (File f = d ? d.openNextFile() : File(); f && names.size() < 100; f = d.openNextFile()) {
    String n = f.name(), low = n;
    low.toLowerCase();
    if (low.endsWith(".wav")) names.push_back(n);
  }
  if (names.empty()) { message("Taruh file .wav di folder /musik"); return; }
  int i;
  while ((i = menu("Musik", names)) >= 0) playWav("/musik/" + names[i]);
}

void appBrightness() {
  int level = LCD.getBrightness();
  while (true) {
    header("Kecerahan: , / ubah");
    LCD.printf("%d%%", level * 100 / 255);
    char c;
    while (!(c = readKey())) {}
    if (c == K_ESC || c == '\n') return;
    if (c == ',') level = max(25, level - 25);
    if (c == '/') level = min(255, level + 25);
    LCD.setBrightness(level);
  }
}

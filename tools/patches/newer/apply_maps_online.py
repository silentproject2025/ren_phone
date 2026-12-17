#!/usr/bin/env python3
# MAPS_ONLINE_V1: peta online (tile OpenStreetMap, disimpan ke /maps) + cari tempat (Nominatim).
# Jalankan dari root repo ren_phone:  python3 apply_maps_online.py
import sys

F = 'firmware/phone/maps_renphone.ino'

NET = r'''// ---------------------------------------------------------------------------------------------------------------------
// MAPS_ONLINE_V1: tile yang belum ada diunduh dari OpenStreetMap, cari tempat lewat Nominatim.
// Task hanya mengurus jaringan + decode PNG. Tulis SD dan isi slot tetap di loop utama.
// Aturan server OSM: satu koneksi, User-Agent jelas, hanya tile yang sedang dilihat (jangan unduh massal).
// ---------------------------------------------------------------------------------------------------------------------
#define MAP_ZMIN 3
#define MAP_ZMAX 18
#define MAP_PNG_MAX (192 * 1024)
#define MAP_KNOWN 48
#define MAP_NRES 5
#define MAP_UA "ren_phone-NyxOS/1.0 (ESP32 map viewer)"
enum { MJ_IDLE = 0, MJ_TILE, MJ_TILE_OK, MJ_TILE_FAIL, MJ_FIND, MJ_FIND_OK };
static volatile int mapJob = MJ_IDLE;
static volatile bool mapQuit = false;
static TaskHandle_t mapTaskH = NULL;
static StackType_t* mapStack = nullptr;
static StaticTask_t* mapTCB = nullptr;
static int mjZ, mjX, mjY;
static uint8_t* mjPx = nullptr;                 // hasil decode, 256x256 byte tertukar (format .565)
static uint64_t mapKnown[MAP_KNOWN], mapBad[8];
static uint32_t mapBadAt[8];
static int mapKnownN = 0, mapBadN = 0;
static bool mapStale = false;                   // Luckfox perlu merender ulang

static String mapQuery;
static bool mapFindMode = false, mapFound = false, mapPin = false;
static char mapQ[64], mapRName[MAP_NRES][40], mapRReg[MAP_NRES][64], mapErr[32];
static double mapRLat[MAP_NRES], mapRLon[MAP_NRES], mapPinLat, mapPinLon;
static int mapRN = 0;

class MapSink : public Stream {
 public:
  uint8_t* b = nullptr; size_t n = 0; bool over = false;
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* d, size_t len) override {
    if (n + len > MAP_PNG_MAX) { over = true; return 0; }
    memcpy(b + n, d, len); n += len; return len;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
};

static bool mapJsonStr(const String& seg, const char* key, char* out, size_t cap) {
  out[0] = 0;
  String k = String("\"") + key + "\":\"";
  int p = seg.indexOf(k);
  if (p < 0) return false;
  size_t w = 0;
  for (p += k.length(); p < (int)seg.length() && w + 1 < cap; p++) {
    char c = seg.charAt(p);
    if (c == '"') break;
    if (c == '\\' && p + 1 < (int)seg.length()) c = seg.charAt(++p);
    out[w++] = c;
  }
  out[w] = 0;
  return w > 0;
}

static void mapDoFind(WiFiClientSecure& client) {
  mapRN = 0; mapErr[0] = 0;
  static const char* HX = "0123456789ABCDEF";
  String url = "https://nominatim.openstreetmap.org/search?format=jsonv2&limit=5&accept-language=id&q=";
  for (const char* q = mapQ; *q; q++) {
    const unsigned char c = (unsigned char)*q;
    if (isalnum(c)) url += (char)c;
    else { url += '%'; url += HX[c >> 4]; url += HX[c & 15]; }
  }
  client.stop();                                  // pindah host
  HTTPClient http; http.setTimeout(12000); http.setConnectTimeout(12000); http.setUserAgent(MAP_UA);
  if (!http.begin(client, url)) { strlcpy(mapErr, "Gagal terhubung", sizeof mapErr); return; }
  const int code = http.GET();
  if (code == HTTP_CODE_OK) {
    String js = rpHttpBody(http);
    int p = js.indexOf("{\"place_id\"");
    while (p >= 0 && mapRN < MAP_NRES) {
      const int nx = js.indexOf("{\"place_id\"", p + 5);
      String seg = nx < 0 ? js.substring(p) : js.substring(p, nx);
      p = nx;
      char la[20], lo[20];
      if (!mapJsonStr(seg, "lat", la, sizeof la) || !mapJsonStr(seg, "lon", lo, sizeof lo)) continue;
      if (!mapJsonStr(seg, "display_name", mapRReg[mapRN], sizeof mapRReg[0])) continue;
      if (!mapJsonStr(seg, "name", mapRName[mapRN], sizeof mapRName[0])) strlcpy(mapRName[mapRN], mapRReg[mapRN], sizeof mapRName[0]);
      mapRLat[mapRN] = atof(la); mapRLon[mapRN] = atof(lo); mapRN++;
    }
  } else snprintf(mapErr, sizeof mapErr, "HTTP %d", code);
  http.end();
  client.stop();
}

static void mapDoTile(WiFiClientSecure& client, HTTPClient& http) {
  bool ok = false;
  MapSink sink;
  sink.b = (uint8_t*)ps_malloc(MAP_PNG_MAX);
  char url[80];
  snprintf(url, sizeof url, "https://tile.openstreetmap.org/%d/%d/%d.png", mjZ, mjX, mjY);
  if (sink.b && http.begin(client, url)) {
    const int code = http.GET();
    if (code == HTTP_CODE_OK && http.writeToStream(&sink) > 0 && !sink.over) {
      LGFX_Sprite sp;
      sp.setPsram(true); sp.setColorDepth(16);
      if (sp.createSprite(256, 256)) {
        if (!mjPx) mjPx = (uint8_t*)ps_malloc(MAP_TBYTES);
        if (mjPx && sp.drawPng(sink.b, sink.n, 0, 0)) { memcpy(mjPx, sp.getBuffer(), MAP_TBYTES); ok = true; }
        sp.deleteSprite();
      }
    }
    http.end();
    if (!ok) client.stop();
  }
  free(sink.b);
  mapJob = ok ? MJ_TILE_OK : MJ_TILE_FAIL;
}

static void mapTaskFunc(void*) {
  {
    nasaWaitForHeap();
    WiFiClientSecure client; client.setInsecure(); client.setTimeout(12000);
    HTTPClient http; http.setTimeout(12000); http.setConnectTimeout(12000); http.setUserAgent(MAP_UA); http.setReuse(true);
    uint32_t idle = millis();
    while (!mapQuit && millis() - idle < 4000) {
      if (mapJob == MJ_TILE) { mapDoTile(client, http); idle = millis(); }
      else if (mapJob == MJ_FIND) { mapDoFind(client); mapJob = MJ_FIND_OK; idle = millis(); }
      else vTaskDelay(pdMS_TO_TICKS(20));
    }
    client.stop();
  }
  mapTaskH = NULL;
  vTaskDelete(NULL);
}

static bool mapKick() {
  if (mapTaskH != NULL) return true;
  if (!nasaHeapReadyForTask()) return false;
  return createTaskPsramStack(mapTaskFunc, "mapTask", 16384, NULL, &mapStack, &mapTCB, &mapTaskH, 0) == pdPASS;
}

static uint64_t mapKey(int z, int x, int y) { return ((uint64_t)z << 48) | ((uint64_t)x << 24) | (uint32_t)y; }

static void mapClamp() {
  const double n = 256.0 * (1 << mapZ);
  mapCx = constrain(mapCx, SCR_W / 2.0, n - SCR_W / 2.0);
  mapCy = constrain(mapCy, SCR_H / 2.0, n - SCR_H / 2.0);
}

static void mapWorld(double lat, double lon, double* x, double* y) {
  const double n = 256.0 * (1 << mapZ);
  *x = (lon + 180.0) / 360.0 * n;
  *y = (1.0 - asinh(tan(lat * M_PI / 180.0)) / M_PI) / 2.0 * n;
}

static void mapStore() {   // loop utama: simpan hasil unduhan ke SD dan slot
  char p[48], tmp[52];
  SD_MMC.mkdir("/maps");
  snprintf(p, sizeof p, "/maps/%d", mjZ); SD_MMC.mkdir(p);
  snprintf(p, sizeof p, "/maps/%d/%d", mjZ, mjX); SD_MMC.mkdir(p);
  snprintf(p, sizeof p, "/maps/%d/%d/%d.565", mjZ, mjX, mjY);
  snprintf(tmp, sizeof tmp, "%s.tmp", p);
  File f = SD_MMC.open(tmp, FILE_WRITE);
  if (f) {
    const bool full = f.write(mjPx, MAP_TBYTES) == MAP_TBYTES;
    f.close();
    if (full) { SD_MMC.remove(p); SD_MMC.rename(tmp, p); } else SD_MMC.remove(tmp);
  }
  int s = 0;
  for (int i = 0; i < MAP_SLOTS; i++) {
    if (mapSlot[i].z == mjZ && mapSlot[i].x == mjX && mapSlot[i].y == mjY) { s = i; break; }
    if (mapSlot[i].used < mapSlot[s].used) s = i;
  }
  if (mapSlot[s].px) {
    memcpy(mapSlot[s].px, mjPx, MAP_TBYTES);
    mapSlot[s].z = mjZ; mapSlot[s].x = mjX; mapSlot[s].y = mjY; mapSlot[s].ok = true; mapSlot[s].used = ++mapTick;
  }
  mapKnown[mapKnownN++ % MAP_KNOWN] = mapKey(mjZ, mjX, mjY);
  mapStale = true; needRedraw = true;
}

static void mapNetStep(int left, int top) {
  if (mapJob == MJ_TILE_OK) { mapStore(); mapJob = MJ_IDLE; }
  else if (mapJob == MJ_TILE_FAIL) {
    mapBad[mapBadN % 8] = mapKey(mjZ, mjX, mjY); mapBadAt[mapBadN % 8] = millis(); mapBadN++; mapJob = MJ_IDLE;
  } else if (mapJob == MJ_FIND_OK) { mapFound = true; mapJob = MJ_IDLE; needRedraw = true; }
  if (mapJob != MJ_IDLE) {
    if (!mapKick()) mapJob = MJ_IDLE;
    mapsPending = true; return;
  }
  if (mapDrag || mapFindMode || !wifiConnected) return;
  for (int ty = top >> 8; ty <= (top + SCR_H - 1) >> 8; ty++)
    for (int tx = left >> 8; tx <= (left + SCR_W - 1) >> 8; tx++) {
      const uint64_t k = mapKey(mapZ, tx, ty);
      bool skip = false;
      for (int i = 0; i < MAP_KNOWN; i++) if (mapKnown[i] == k) skip = true;
      for (int i = 0; i < 8; i++) if (mapBad[i] == k && millis() - mapBadAt[i] < 15000) skip = true;
      if (skip) continue;
      char p[48]; snprintf(p, sizeof p, "/maps/%d/%d/%d.565", mapZ, tx, ty);
      mapsPending = true;
      if (SD_MMC.exists(p)) mapKnown[mapKnownN++ % MAP_KNOWN] = k;
      else { mjZ = mapZ; mjX = tx; mjY = ty; mapJob = MJ_TILE; if (!mapKick()) mapJob = MJ_IDLE; }
      return;                                     // satu pekerjaan per frame
    }
}

static void mapCloseKb() { if (kbVisible && kbTarget == &mapQuery) { kbVisible = false; kbTarget = nullptr; } }

static void mapSearch() {
  if (mapJob == MJ_FIND) return;
  if (!wifiConnected) { showToast("WiFi belum terhubung"); return; }
  String q = mapQuery; q.trim();
  if (q.length() < 3) { showToast("Ketik minimal 3 huruf"); return; }
  if (mapJob != MJ_IDLE) { showToast("Peta masih memuat, coba lagi"); return; }
  strlcpy(mapQ, q.c_str(), sizeof mapQ);
  mapRN = 0; mapFound = false; mapErr[0] = 0; mapJob = MJ_FIND;
  if (!mapKick()) { mapJob = MJ_IDLE; showToast("Memori belum cukup"); return; }
  mapCloseKb(); mapsPending = true;
}

static void mapDrawFind(LGFX_Sprite& s) {
  s.fillSprite(T().surface2);
  drawStatusBar(s);
  s.setTextSize(1);
  nyxAaRR(s, 8, 26, SCR_W - 68, 28, 12, T().surface);
  nyxAaRR(s, SCR_W - 54, 26, 46, 28, 12, T().accent);
  char q[40]; const int L = mapQuery.length();
  strlcpy(q, mapQuery.c_str() + (L > 30 ? L - 30 : 0), sizeof q);
  s.setTextColor(L ? T().text : T().subtext); s.setCursor(18, 36); s.print(L ? q : "Cari tempat");
  s.setTextColor(T().bg); s.setCursor(SCR_W - 43, 36); s.print("Cari");
  if (mapJob == MJ_FIND) { s.setTextColor(T().accent); s.setCursor(16, 70); s.print("Mencari..."); }
  else if (mapFound && mapRN == 0) { s.setTextColor(T().text); s.setCursor(16, 70); s.print(mapErr[0] ? mapErr : "Tidak ada hasil"); }
  for (int i = 0; i < mapRN; i++) {
    const int y = 62 + i * 36;
    nyxAaRR(s, 8, y, SCR_W - 16, 32, 10, T().surface);
    char b[40]; strlcpy(b, mapRReg[i], min((int)sizeof b, (SCR_W - 36) / 6 + 1));
    s.setTextColor(T().text); s.setCursor(16, y + 6); s.print(mapRName[i]);
    s.setTextColor(T().subtext); s.setCursor(16, y + 19); s.print(b);
  }
  if (kbVisible && kbTarget == &mapQuery) drawKb(s);
  drawBack(s); drawToast(s);
}

static void mapFindTouch(int x, int y) {
  const bool kbOn = kbVisible && kbTarget == &mapQuery;
  needRedraw = true;
  if (kbOn && y >= kbY() - 2) { kbTouch(x, y); return; }
  if (isBack(x, y)) { mapCloseKb(); mapFindMode = false; return; }
  if (y >= 24 && y < 56) {
    if (x >= SCR_W - 56) { mapSearch(); return; }
    kbTarget = &mapQuery; kbVisible = true; kbMode = KB_LOWER; return;
  }
  const int i = (y - 62) / 36;
  if (y >= 62 && i < mapRN) {
    mapPinLat = mapRLat[i]; mapPinLon = mapRLon[i]; mapPin = true;
    mapZ = 16; mapWorld(mapPinLat, mapPinLon, &mapCx, &mapCy); mapClamp();
    mapCloseKb(); mapFindMode = false; vibTap(); return;
  }
  mapCloseKb();
}

'''

E = [
  # blok jaringan diletakkan sebelum mapsEnter
  ('void mapsEnter() {\n', NET + 'void mapsEnter() {\n'),
  ('  mapZ = 15; mapDrag = false;\n',
   '  mapZ = 15; mapDrag = false;\n'
   '  mapQuit = false; mapFindMode = false; mapPin = false; mapKnownN = 0; mapStale = false;\n'
   '  memset(mapKnown, 0, sizeof mapKnown); memset(mapBad, 0, sizeof mapBad);\n'
   '  if (mapTaskH == NULL) mapJob = MJ_IDLE;\n'),
  ('void mapsExit() {\n', 'void mapsExit() {\n  mapQuit = true; mapCloseKb();\n'),
  ('void drawMaps(LGFX_Sprite& s) {\n  s.fillSprite',
   'void drawMaps(LGFX_Sprite& s) {\n'
   '  if (mapFindMode) {\n'
   '    mapsPending = false; mapNetStep(0, 0); mapDrawFind(s); return;\n'
   '  }\n'
   '  s.fillSprite'),
  ('  drawStatusBar(s);\n  s.setTextSize(1);\n  if (!found && !mapsPending)',
   '  mapNetStep(left, top);\n'
   '#if RP_LFX_LINK\n'
   '  if (mapStale && lvState == LV_IDLE) { lvDone = false; mapStale = false; mapsPending = true; }\n'
   '#endif\n'
   '  if (mapPin) {\n'
   '    double px, py; mapWorld(mapPinLat, mapPinLon, &px, &py);\n'
   '    const int sx = (int)px - left, sy = (int)py - top;\n'
   '    if (sx > -10 && sx < SCR_W + 10 && sy > -10 && sy < SCR_H + 20) {\n'
   '      s.fillTriangle(sx - 6, sy - 11, sx + 6, sy - 11, sx, sy, TFT_RED);\n'
   '      s.fillCircle(sx, sy - 14, 7, TFT_RED); s.fillCircle(sx, sy - 14, 3, TFT_WHITE);\n'
   '    }\n'
   '  }\n'
   '  drawStatusBar(s);\n  s.setTextSize(1);\n  if (!found && !mapsPending)'),
  ('s.print("Tile tidak ada di /maps");', 's.print(wifiConnected ? "Tile gagal dimuat" : "Offline: tile belum tersimpan");'),
  ('  s.setTextSize(1);\n  s.fillRect(0, SCR_H - 40',
   '  nyxAaRR(s, SCR_W - 44, 124, 36, 36, 18, T().surface);      // tombol cari\n'
   '  s.drawCircle(SCR_W - 28, 140, 7, T().text); s.drawLine(SCR_W - 23, 145, SCR_W - 18, 150, T().text);\n'
   '  s.setTextSize(1);\n  s.fillRect(0, SCR_H - 40'),
  ('constrain(mapZ + dz, 13, 16)', 'constrain(mapZ + dz, MAP_ZMIN, MAP_ZMAX)'),
  ('mapCx *= k; mapCy *= k; mapZ = z;', 'mapCx *= k; mapCy *= k; mapZ = z; mapClamp();'),
  ('void mapsTouch(int x, int y, bool held, bool isNew) {\n',
   'void mapsTouch(int x, int y, bool held, bool isNew) {\n'
   '  if (mapFindMode) { if (isNew) mapFindTouch(x, y); return; }\n'),
  ('    mapDrag = true; mapLastX = x;',
   '    if (x >= SCR_W - 48 && y >= 122 && y < 164) {\n'
   '      mapFindMode = true; mapQuery = ""; mapRN = 0; mapFound = false;\n'
   '      kbTarget = &mapQuery; kbVisible = true; kbMode = KB_LOWER; vibTap(); needRedraw = true; return;\n'
   '    }\n'
   '    mapDrag = true; mapLastX = x;'),
  ('mapCy -= y - mapLastY; mapLastX', 'mapCy -= y - mapLastY; mapClamp(); mapLastX'),
]

src = open(F, encoding='utf-8').read()
if 'MAPS_ONLINE_V1' in src:
    sys.exit('Patch sudah terpasang.')
for old, new in E:
    if src.count(old) != 1:
        sys.exit('GAGAL, tidak ada yang diubah. Jangkar tidak cocok: ' + old[:60])
    src = src.replace(old, new)
open(F, 'w', encoding='utf-8').write(src)
print('OK: peta online terpasang di ' + F)

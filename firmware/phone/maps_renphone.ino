#include "hw_conf.h"   // RP_LFX_LINK
// MAPS_V1: peta offline. Tile /maps/<z>/<x>/<y>.565 (256x256 RGB565 big-endian) dibuat tools/make_tiles.py
#include <math.h>
#include <Preferences.h>
#define MAP_SLOTS 12   // layar bisa menampilkan sampai 3x3 = 9 tile; <9 slot = tile saling usir tiap frame (kedip)
#define MAP_TBYTES (256 * 256 * 2)
struct MapSlot { int z, x, y; bool ok; uint32_t used; uint8_t* px; };
static MapSlot mapSlot[MAP_SLOTS] EXT_RAM_BSS_ATTR;
static int mapZ = 15, mapLastX, mapLastY;
static double mapCx, mapCy;                // pusat layar, dalam piksel dunia pada zoom mapZ
static bool mapDrag = false;
static uint32_t mapTick = 0;
bool mapsPending = false;                  // masih ada tile yg belum dimuat

#if RP_LFX_LINK
// ---------------------------------------------------------------------------------------------------------------------
// MAPS_STREAM_V1: di Accretion v3 peta dialirkan dari Luckfox per kotak kecil (FS_MAPRECT). Kotak disimpan di PSRAM dengan
// koordinat dunia, jadi saat digeser hanya kotak yang BARU masuk layar yang diminta; yang lain tinggal digambar ulang.
// ---------------------------------------------------------------------------------------------------------------------
#define LV_CW 64
#define LV_CH 58                 // 64x58x2 = 7424 byte = 2 permintaan @29 baris
#define LV_SLOTS 112             // 480x320: 63 kotak terlihat + 36 cadangan
#define LV_BUDGET_US 12000       // waktu maksimum menarik kotak per putaran loop
static uint8_t* lvPix = nullptr;
static struct { int32_t z, x, y; uint32_t used; bool ok, stale; } lvCell[LV_SLOTS] EXT_RAM_BSS_ATTR;
static uint32_t lvTick = 0, lvRetryAt = 0;
static int lvErr = FS_OK;
static int lvDiv(int v, int d) { return v >= 0 ? v / d : -((-v + d - 1) / d); }
static int lvFind(int z, int x, int y) {
  for (int i = 0; i < LV_SLOTS; i++) if (lvCell[i].ok && lvCell[i].z == z && lvCell[i].x == x && lvCell[i].y == y) return i;
  return -1;
}
static void lvEnter() {
  if (!lvPix) lvPix = (uint8_t*)ps_malloc((size_t)LV_SLOTS * LV_CW * LV_CH * 2);
  memset(lvCell, 0, sizeof lvCell); lvErr = FS_OK; lvRetryAt = 0;
}
static void lvExit() { free(lvPix); lvPix = nullptr; }
static void lvInvalidate(int z, int tx, int ty) {   // tile baru tersimpan: minta ulang kotak yang menyentuhnya
  for (int i = 0; i < LV_SLOTS; i++) {
    if (!lvCell[i].ok || lvCell[i].z != z) continue;
    const long x = (long)lvCell[i].x * LV_CW, y = (long)lvCell[i].y * LV_CH;
    if (x < (long)(tx + 1) * 256 && x + LV_CW > (long)tx * 256 && y < (long)(ty + 1) * 256 && y + LV_CH > (long)ty * 256) lvCell[i].stale = true;
  }
}
static bool lvFetch(int cx, int cy) {
  int k = lvFind(mapZ, cx, cy);
  if (k < 0) {
    k = 0;
    for (int i = 0; i < LV_SLOTS; i++) { if (!lvCell[i].ok) { k = i; break; } if (lvCell[i].used < lvCell[k].used) k = i; }
  }
  static uint8_t tmp[LV_CW * LV_CH * 2] EXT_RAM_BSS_ATTR;
  for (int half = 0; half < 2; half++) {
    lvErr = lfxSD.mapRect(mapZ, (int32_t)cx * LV_CW, (int32_t)cy * LV_CH + half * (LV_CH / 2), LV_CW, LV_CH / 2,
                          (uint16_t)T().surface2, tmp + half * (LV_CW * LV_CH));
    if (lvErr != FS_OK) { lvRetryAt = millis() + 1500; return false; }
  }
  memcpy(lvPix + (size_t)k * sizeof tmp, tmp, sizeof tmp);
  lvCell[k] = { mapZ, cx, cy, ++lvTick, true, false };
  return true;
}
// Kotak yang terlihat didahulukan, lalu satu baris/kolom cadangan di sekeliling layar.
static void lvStep() {
  if (!lvPix || (lvRetryAt && (int32_t)(millis() - lvRetryAt) < 0)) return;
  const int left = (int)mapCx - SCR_W / 2, top = (int)mapCy - SCR_H / 2;
  const int x0 = lvDiv(left, LV_CW), x1 = lvDiv(left + SCR_W - 1, LV_CW), y0 = lvDiv(top, LV_CH), y1 = lvDiv(top + SCR_H - 1, LV_CH);
  const uint32_t t0 = micros();
  for (int ring = 0; ring < 2; ring++)
    for (int cy = y0 - ring; cy <= y1 + ring; cy++)
      for (int cx = x0 - ring; cx <= x1 + ring; cx++) {
        if (ring && cx >= x0 && cx <= x1 && cy >= y0 && cy <= y1) continue;
        const int k = lvFind(mapZ, cx, cy);
        if (k >= 0) lvCell[k].used = ++lvTick;
        if (k >= 0 && !lvCell[k].stale) continue;
        const bool ok = lvFetch(cx, cy);
        if (!ok || !ring) needRedraw = true;
        if (!ok || micros() - t0 >= LV_BUDGET_US) return;
      }
}
static bool lvDraw(LGFX_Sprite& s, int left, int top, int* found) {
  if (lvPix) {
    for (int i = 0; i < LV_SLOTS; i++) {
      if (!lvCell[i].ok || lvCell[i].z != mapZ) continue;
      const int sx = lvCell[i].x * LV_CW - left, sy = lvCell[i].y * LV_CH - top;
      if (sx >= SCR_W || sy >= SCR_H || sx + LV_CW <= 0 || sy + LV_CH <= 0) continue;
      s.pushImage(sx, sy, LV_CW, LV_CH, (const lgfx::swap565_t*)(lvPix + (size_t)i * LV_CW * LV_CH * 2));
      *found = 1;
    }
  }
  if (!lvPix || lvErr != FS_OK) {
    s.setTextSize(1); s.setTextColor(T().text); s.setCursor(20, SCR_H / 2);
    s.print(!lvPix ? RPTR("PSRAM tidak cukup untuk peta") : lvErr == FS_EBADOP ? RPTR("Jalankan Update Luckfox dulu") : RPTR("Luckfox belum siap, mencoba lagi..."));
    *found = 1;
  } else if (!*found) *found = 1;   // kotak masih dalam perjalanan
  return true;
}
#endif

// ---------------------------------------------------------------------------------------------------------------------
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
static uint64_t mapKnown[MAP_KNOWN] EXT_RAM_BSS_ATTR, mapBad[8] EXT_RAM_BSS_ATTR;
static EXT_RAM_BSS_ATTR uint32_t mapBadAt[8];
static int mapKnownN = 0, mapBadN = 0;
static bool mapStale = false;                   // Luckfox perlu merender ulang

static String mapQuery;
static bool mapFindMode = false, mapFound = false, mapPin = false;
static char mapQ[64] EXT_RAM_BSS_ATTR, mapRName[MAP_NRES][40] EXT_RAM_BSS_ATTR, mapRReg[MAP_NRES][64] EXT_RAM_BSS_ATTR, mapErr[32] EXT_RAM_BSS_ATTR;
static EXT_RAM_BSS_ATTR double mapRLat[MAP_NRES], mapRLon[MAP_NRES], mapPinLat, mapPinLon;
static int mapRN = 0;

#if RP_LFX_LINK
static bool mapNetBusy() { return mapJob != MJ_IDLE; }   // MAPS_SMOOTH_V1
#endif

// MAPS_STREAM_V1: dipanggil dari loop utama selama layar Peta aktif; layar digambar ulang hanya kalau ada kotak baru.
void mapsLoopPoll() {
#if RP_LFX_LINK
  if (!mapFindMode) lvStep();
#endif
}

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
  if (!http.begin(client, url)) { strlcpy(mapErr, RPTR("Gagal terhubung"), sizeof mapErr); return; }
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
#if RP_LFX_LINK
  lvInvalidate(mjZ, mjX, mjY);   // MAPS_STREAM_V1
#endif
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
  if (mapFindMode || !wifiConnected) return;   // MAPS_DRAGLOAD_V1: unduh juga selagi digeser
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
  if (!wifiConnected) { showToast(RPTR("WiFi belum terhubung")); return; }
  String q = mapQuery; q.trim();
  if (q.length() < 3) { showToast(RPTR("Ketik minimal 3 huruf")); return; }
  if (mapJob != MJ_IDLE) { showToast(RPTR("Peta masih memuat, coba lagi")); return; }
  strlcpy(mapQ, q.c_str(), sizeof mapQ);
  mapRN = 0; mapFound = false; mapErr[0] = 0; mapJob = MJ_FIND;
  if (!mapKick()) { mapJob = MJ_IDLE; showToast(RPTR("Memori belum cukup")); return; }
  shRecord(SH_MAP, mapQ);   // SEARCH_HIST_V1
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
  s.setTextColor(L ? T().text : T().subtext); s.setCursor(18, 36); s.print(L ? q : RPTR("Cari tempat"));
  s.setTextColor(T().bg); s.setCursor(SCR_W - 43, 36); s.print(RPTR("Cari"));
  if (mapJob == MJ_FIND) { s.setTextColor(T().accent); s.setCursor(16, 70); s.print(RPTR("Mencari...")); }
  else if (mapFound && mapRN == 0) { s.setTextColor(T().text); s.setCursor(16, 70); s.print(mapErr[0] ? mapErr : RPTR("Tidak ada hasil")); }
  for (int i = 0; i < mapRN; i++) {
    const int y = 62 + i * 36;
    nyxAaRR(s, 8, y, SCR_W - 16, 32, 10, T().surface);
    char b[40]; strlcpy(b, mapRReg[i], min((int)sizeof b, (SCR_W - 36) / 6 + 1));
    s.setTextColor(T().text); s.setCursor(16, y + 6); s.print(mapRName[i]);
    s.setTextColor(T().subtext); s.setCursor(16, y + 19); s.print(b);
  }
  if (kbVisible && kbTarget == &mapQuery) { shDraw(s, SH_MAP, mapQuery.c_str(), 58); drawKb(s); }
  drawBack(s); drawToast(s);
}

static void mapFindTouch(int x, int y) {
  const bool kbOn = kbVisible && kbTarget == &mapQuery;
  needRedraw = true;
  if (kbOn && y >= kbY() - 2) { kbTouch(x, y); return; }
  if (kbOn) {                                                 // SEARCH_HIST_V1
    int r = shTouch(SH_MAP, mapQuery.c_str(), mapQuery, x, y, 58);
    if (r == 2) mapSearch();
    if (r) return;
  }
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

#if RP_LFX_LINK
#endif

void mapsEnter() {
  for (int i = 0; i < MAP_SLOTS; i++) { mapSlot[i] = { -1, 0, 0, false, 0, RP_LFX_LINK ? (uint8_t*)nullptr : (uint8_t*)ps_malloc(MAP_TBYTES) }; }   // MAPS_OVERSCAN_V1: di v3 slot (1,5 MB) baru dialokasi bila jalur tile lokal dipakai
  double lat = -0.2250, lon = 100.6310;    // Payakumbuh
  File f = SD_MMC.open("/maps/center.txt", FILE_READ);
  if (f) { double a = f.parseFloat(), o = f.parseFloat(); if (a != 0 || o != 0) { lat = a; lon = o; } f.close(); }
  mapZ = 15; mapDrag = false;
  mapQuit = false; mapFindMode = false; mapPin = false; mapKnownN = 0; mapStale = false;
  memset(mapKnown, 0, sizeof mapKnown); memset(mapBad, 0, sizeof mapBad);
  if (mapTaskH == NULL) mapJob = MJ_IDLE;
  const double n = 256.0 * (1 << mapZ);
  mapCx = (lon + 180.0) / 360.0 * n;
  mapCy = (1.0 - asinh(tan(lat * M_PI / 180.0)) / M_PI) / 2.0 * n;
#if RP_LFX_LINK
  lvEnter();   // MAPS_LFX_V1 + MAPS_LFX_ONLY_V1
#endif
}
void mapsExit() {
  mapQuit = true; mapCloseKb();
  for (int i = 0; i < MAP_SLOTS; i++) { free(mapSlot[i].px); mapSlot[i].px = nullptr; mapSlot[i].z = -1; }
#if RP_LFX_LINK
  lvExit();    // MAPS_LFX_V1
#endif
  mapsPending = false;
}

// tile dari cache; kalau belum ada, muat paling banyak satu per frame supaya sentuhan tetap responsif
static int mapTile(int x, int y, bool* budget) {   // indeks slot, -1 = tidak ada (hindari tipe MapSlot di signature: prototipe otomatis Arduino jatuh sebelum struct)
  int lru = 0;
  for (int i = 0; i < MAP_SLOTS; i++) {
    MapSlot& t = mapSlot[i];
    if (t.z == mapZ && t.x == x && t.y == y) { t.used = ++mapTick; return i; }
    if (t.used < mapSlot[lru].used) lru = i;
  }
  MapSlot& t = mapSlot[lru];
  if (!*budget || !t.px) { mapsPending = t.px != nullptr; return -1; }
  *budget = false;
  char p[48]; snprintf(p, sizeof(p), "/maps/%d/%d/%d.565", mapZ, x, y);
  t.z = mapZ; t.x = x; t.y = y; t.used = ++mapTick; t.ok = false;
  File f = SD_MMC.open(p, FILE_READ);
  if (f) { t.ok = f.read(t.px, MAP_TBYTES) == MAP_TBYTES; f.close(); }
  return lru;
}

void drawMaps(LGFX_Sprite& s) {
  if (mapFindMode) {
    mapsPending = false; mapNetStep(0, 0); mapDrawFind(s); return;
  }
  s.fillSprite(T().surface2);
  mapsPending = false;
  bool budget = true;                      // MAPS_DRAGLOAD_V1: tile SD juga dimuat selagi digeser (satu per frame)
  const int left = (int)mapCx - SCR_W / 2, top = (int)mapCy - SCR_H / 2;
  int found = 0;
  bool viaLfx = false;
#if RP_LFX_LINK
  viaLfx = lvDraw(s, left, top, &found);   // MAPS_LFX_V1: Luckfox merender; false -> jalur tile lokal di bawah
#endif
  if (!viaLfx)
  for (int ty = top >> 8; ty <= (top + SCR_H - 1) >> 8; ty++)
    for (int tx = left >> 8; tx <= (left + SCR_W - 1) >> 8; tx++) {
      int ti = mapTile(tx, ty, &budget);
      if (ti >= 0 && mapSlot[ti].ok) { s.pushImage(tx * 256 - left, ty * 256 - top, 256, 256, (const lgfx::swap565_t*)mapSlot[ti].px); found++; }
    }
  mapNetStep(left, top);
  mapStale = false;   // MAPS_SMOOTH_V1: gambar tidak lagi dibuang tiap tile baru; kotak peta diperbarui lewat lvInvalidate
  if (mapPin) {
    double px, py; mapWorld(mapPinLat, mapPinLon, &px, &py);
    const int sx = (int)px - left, sy = (int)py - top;
    if (sx > -10 && sx < SCR_W + 10 && sy > -10 && sy < SCR_H + 20) {
      s.fillTriangle(sx - 6, sy - 11, sx + 6, sy - 11, sx, sy, TFT_RED);
      s.fillCircle(sx, sy - 14, 7, TFT_RED); s.fillCircle(sx, sy - 14, 3, TFT_WHITE);
    }
  }
  drawStatusBar(s);
  s.setTextSize(1);
  if (!found && !mapsPending) { s.setTextColor(T().text); s.setCursor(20, SCR_H / 2); s.print(wifiConnected ? RPTR("Tile gagal dimuat") : RPTR("Offline: tile belum tersimpan")); }
  const char* lbl[2] = { "+", "-" };
  for (int i = 0; i < 2; i++) {
    const int y = 40 + i * 42;
    nyxAaRR(s, SCR_W - 44, y, 36, 36, 18, T().surface);
    s.setTextSize(2); s.setTextColor(T().text); s.setCursor(SCR_W - 31, y + 11); s.print(lbl[i]);
  }
  nyxAaRR(s, SCR_W - 44, 124, 36, 36, 18, T().surface);      // tombol cari
  s.drawCircle(SCR_W - 28, 140, 7, T().text); s.drawLine(SCR_W - 23, 145, SCR_W - 18, 150, T().text);
  s.setTextSize(1);
  s.fillRect(0, SCR_H - 40, 132, 10, TFT_WHITE);
  s.setTextColor(TFT_BLACK); s.setCursor(3, SCR_H - 39); s.print("(c) OpenStreetMap");   // wajib (ODbL)
  drawBack(s);
}

static void mapZoom(int dz) {
  const int z = constrain(mapZ + dz, MAP_ZMIN, MAP_ZMAX);
  if (z == mapZ) return;
  const double k = dz > 0 ? 2.0 : 0.5;
  mapCx *= k; mapCy *= k; mapZ = z; mapClamp(); needRedraw = true;
}

void mapsTouch(int x, int y, bool held, bool isNew) {
  if (mapFindMode) { if (isNew) mapFindTouch(x, y); return; }
  if (!isNew && !held) { mapDrag = false; needRedraw = true; return; }
  if (isNew) {
    mapDrag = false;
    if (isBack(x, y)) { navBack(); return; }
    if (x >= SCR_W - 48 && y >= 38 && y < 122) { mapZoom(y < 80 ? 1 : -1); vibTap(); return; }
    if (x >= SCR_W - 48 && y >= 122 && y < 164) {
      mapFindMode = true; mapQuery = ""; mapRN = 0; mapFound = false;
      kbTarget = &mapQuery; kbVisible = true; kbMode = KB_LOWER; vibTap(); needRedraw = true; return;
    }
    mapDrag = true; mapLastX = x; mapLastY = y; return;
  }
  if (mapDrag && (x != mapLastX || y != mapLastY)) {
    mapCx -= x - mapLastX; mapCy -= y - mapLastY; mapClamp(); mapLastX = x; mapLastY = y; needRedraw = true;
  }
}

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
// MAPS_LFX_V1: di Accretion v3 satu layar peta DIRENDER LUCKFOX. HP menjalankan program mapsrender lewat FS_EXEC (perintah
// terminal Luckfox), program menyusun tile jadi satu gambar layar penuh (/maps/view.565), HP membacanya lewat file RPC dan
// pushImage SEKALI. Dipasang lewat Update Luckfox. Kalau program belum terpasang / link bermasalah / gagal tiga kali berturut-turut,
// app Peta otomatis memakai jalur lama (HP membaca tile satu per satu). Varian lain (RP_LFX_LINK=0) tidak memakai bagian ini sama sekali.
// Catatan: jangan taruh tipe buatan sendiri di signature fungsi di file ini -- prototipe otomatis Arduino jatuh sebelum definisi tipe.
// ---------------------------------------------------------------------------------------------------------------------
static bool mapNetBusy();                      // MAPS_SMOOTH_V1: didefinisikan di bawah (setelah mapJob)
enum { LV_PROBE = 0, LV_IDLE, LV_RUN, LV_READ, LV_OFF };
#define LV_CHUNK 7600                         // MAPS_SMOOTH_V1: byte per baca = 2 RPC (FS_CHUNK 3800); diulang sampai LV_BUDGET_US habis
#define LV_BUDGET_US 6000                     // MAPS_SMOOTH_V1: waktu maksimum menarik hasil per putaran loop (UI tetap responsif)
static uint8_t  lvState = LV_OFF;
static uint8_t* lvBuf[2] = { nullptr, nullptr };   // dua buffer: yang tampil tidak tertimpa saat hasil baru ditarik
static int      lvShow = -1;                  // buffer yang tampil, -1 = belum ada
static size_t   lvCap = 0, lvGot = 0, lvNeed = 0;
static int      lvZ = -1, lvReqZ = 0, lvFails = 0;
static long     lvLeft = 0, lvTop = 0, lvReqCx = 0, lvReqCy = 0;   // lvLeft/lvTop = pojok kiri-atas GAMBAR (piksel dunia)
static int      lvM = 0, lvDW = 0, lvDH = 0, lvReqW = 0, lvReqH = 0;   // MAPS_OVERSCAN_V1: margin tiap sisi, ukuran gambar yang tampil / diminta
static bool     lvDone = false, lvFound = false, lvStarted = false;
static uint32_t lvT0 = 0, lvOff = 0;
static uint32_t lvGen = 0, lvGenReq = 0, lvGenDone = 0;   // MAPS_SMOOTH_V1: lvGen naik tiap tile baru; gambar dianggap terkini bila lvGenDone == lvGen
static File     lvFile;

#define LV_PSRAM_KEEP (768UL * 1024UL)       // MAPS_OVERSCAN_V1: PSRAM yang harus tersisa bagi yang lain (unduhan tile, dll.)
static void lvEnter() {
  static const int tryM[6] = { 192, 144, 96, 64, 32, 0 };   // MAPS_WIDE_V1:   // margin (px) tiap sisi; dipakai yang terbesar yang muat di PSRAM
  lvBuf[0] = lvBuf[1] = nullptr; lvCap = 0; lvM = 0;
  for (int k = 0; k < 6 && !lvBuf[0]; k++) {
    const size_t cap = (size_t)(SCR_W + 2 * tryM[k]) * (size_t)(SCR_H + 2 * tryM[k]) * 2;
    uint8_t* a = (uint8_t*)ps_malloc(cap);
    uint8_t* b = a ? (uint8_t*)ps_malloc(cap) : nullptr;
    if (a && b && heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >= LV_PSRAM_KEEP) { lvBuf[0] = a; lvBuf[1] = b; lvCap = cap; lvM = tryM[k]; }
    else { free(a); free(b); }
  }
  lvShow = -1; lvDone = false; lvFound = false; lvZ = -1; lvFails = 0; lvStarted = false; lvT0 = millis();
  lvGen = lvGenReq = lvGenDone = 0;
  lvDW = SCR_W + 2 * lvM; lvDH = SCR_H + 2 * lvM; lvReqW = lvDW; lvReqH = lvDH;
  lvState = lvBuf[0] ? LV_PROBE : LV_OFF;
}
static void lvExit() {
  if (lvState == LV_RUN || (lvState == LV_PROBE && lvStarted)) lfxSD.termStop();
  if (lvFile) lvFile.close();
  for (int i = 0; i < 2; i++) { free(lvBuf[i]); lvBuf[i] = nullptr; }
  lvState = LV_OFF; lvStarted = false;
}
// 0 = masih jalan / link sibuk, 1 = selesai (code terisi), -1 = error
static int lvPoll(uint32_t* code) {
  static uint8_t o[FS_CHUNK] EXT_RAM_BSS_ATTR;
  uint16_t n = 0; uint32_t running = 0, c = 0;
  const int st = lfxSD.termRead(lvOff, o, sizeof o, &n, &running, &c);
  if (st != FS_OK) return st == FS_ELINK ? 0 : -1;
  if (n) { lvOff += n; return 0; }
  if (running) return 0;
  *code = c; return 1;
}
static void lvFail() { lvFails++; lvState = lvFails >= 3 ? LV_OFF : LV_IDLE; }
// MAPS_OVERSCAN_V1: seluruh layar (kiri-atas vl,vt dalam piksel dunia) masih tercakup gambar yang tampil, pada zoom yang sama?
static bool lvCovers(long vl, long vt) {
  return lvDone && lvZ == mapZ && vl >= lvLeft && vt >= lvTop && vl + SCR_W <= lvLeft + lvDW && vt + SCR_H <= lvTop + lvDH;
}
static bool lvCurrent() {
  return lvGenDone == lvGen && lvCovers((long)mapCx - SCR_W / 2, (long)mapCy - SCR_H / 2);
}
static void lvStep() {
  switch (lvState) {
    case LV_PROBE: {
      if (!lvStarted) {
        lvOff = 0;
        if (lfxSD.termStart("test -f \"$(cat /userdata/accretion.root)/.bin/mapsrender\" || test -x /userdata/mapsrender") == FS_OK) { lvStarted = true; lvT0 = millis(); }
        else if (millis() - lvT0 > 3000) lvState = LV_OFF;          // terminal/link sibuk terus -> jalur tile lokal
        return;
      }
      uint32_t code = 1; const int r = lvPoll(&code);
      if (r == 1) { lvStarted = false; lvState = code == 0 ? LV_IDLE : LV_OFF; }
      else if (r < 0 || millis() - lvT0 > 5000) { lfxSD.termStop(); lvStarted = false; lvState = LV_OFF; }
      return;
    }
    case LV_IDLE: {
      const long vl = (long)mapCx - SCR_W / 2, vt = (long)mapCy - SCR_H / 2;   // MAPS_OVERSCAN_V1: pojok kiri-atas layar (piksel dunia)
      const int bw = SCR_W + 2 * lvM, bh = SCR_H + 2 * lvM;                    // gambar yang diminta = layar + margin tiap sisi
      {
        bool want = true;
        if (lvCovers(vl, vt)) {
          const long ox = vl - lvLeft, oy = vt - lvTop;                          // posisi layar di dalam gambar
          long e = ox;                                                           // sisa margin terkecil dari keempat sisi
          if (oy < e) e = oy;
          if (lvDW - SCR_W - ox < e) e = lvDW - SCR_W - ox;
          if (lvDH - SCR_H - oy < e) e = lvDH - SCR_H - oy;
          if (lvGenDone != lvGen) want = !mapNetBusy();                          // tile baru: tunggu unduhan habis, render sekali saja
          else if (mapDrag) want = e < lvM / 2;                                  // digeser: render ulang hanya kalau margin mulai habis
          else want = labs(ox - lvM) > 24 || labs(oy - lvM) > 24;                // jari lepas: pusatkan lagi supaya geseran berikutnya dapat margin penuh
        }
        if (!want) return;
      }
      if ((size_t)bw * (size_t)bh * 2 > lvCap) { lvState = LV_OFF; return; }
      const long cx = (long)mapCx, cy = (long)mapCy;
      char cmd[250];
      const int n = snprintf(cmd, sizeof cmd,
        "R=$(cat /userdata/accretion.root);S=$R/.bin/mapsrender;P=/opt/ren/mr;cmp -s $S $P||{ mkdir -p /opt/ren;cp $S $P;};chmod +x $P;[ -x $P ]||P=/userdata/mapsrender;$P -r \"$R\" -z %d -x %ld -y %ld -w %d -h %d -f %x -o maps/view.565",
        mapZ, cx, cy, bw, bh, (unsigned)(uint16_t)T().surface2);
      if (n <= 0 || n >= (int)sizeof cmd) { lvState = LV_OFF; return; }   // daemon menolak perintah >= 256 byte
      lvOff = 0;
      if (lfxSD.termStart(cmd) != FS_OK) { if (++lvFails > 40) lvState = LV_OFF; return; }   // terminal sibuk: coba lagi frame berikutnya
      lvReqZ = mapZ; lvReqCx = cx; lvReqCy = cy; lvReqW = bw; lvReqH = bh; lvGenReq = lvGen; lvT0 = millis(); lvState = LV_RUN;
      return;
    }
    case LV_RUN: {
      uint32_t code = 1; const int r = lvPoll(&code);
      if (r == 0) { if (millis() - lvT0 > 8000) { lfxSD.termStop(); lvFail(); } return; }
      if (r < 0) { lvFail(); return; }
      if (code == 3) {                                               // tidak ada tile sama sekali di area ini (bukan kerusakan)
        lvDone = true; lvFound = false; lvZ = lvReqZ; lvDW = lvReqW; lvDH = lvReqH; lvLeft = lvReqCx - lvReqW / 2; lvTop = lvReqCy - lvReqH / 2; lvFails = 0; lvGenDone = lvGenReq; lvState = LV_IDLE;
        needRedraw = true;
        return;
      }
      if (code != 0) { lvFail(); return; }
      lvNeed = (size_t)lvReqW * (size_t)lvReqH * 2;
      lvFile = SD_MMC.open("/maps/view.565", FILE_READ);
      if (lvFile && (size_t)lvFile.size() == lvNeed) { lvGot = 0; lvState = LV_READ; }
      else { if (lvFile) lvFile.close(); lvFail(); }
      return;
    }
    case LV_READ: {   // MAPS_SMOOTH_V1: baca berulang selama anggaran waktu belum habis (dulu 24 KB per frame -> ~13 frame)
      const int dst = lvShow == 0 ? 1 : 0;
      const uint32_t t0 = micros();
      do {
        size_t n = lvNeed - lvGot; if (n > LV_CHUNK) n = LV_CHUNK;
        const int got = (int)lvFile.read(lvBuf[dst] + lvGot, n);
        if (got <= 0) { lvFile.close(); lvFail(); return; }
        lvGot += (size_t)got;
      } while (lvGot < lvNeed && micros() - t0 < LV_BUDGET_US);
      if (lvGot >= lvNeed) {
        lvFile.close();
        lvShow = dst; lvZ = lvReqZ; lvDW = lvReqW; lvDH = lvReqH; lvLeft = lvReqCx - lvReqW / 2; lvTop = lvReqCy - lvReqH / 2;
        lvDone = true; lvFound = true; lvFails = 0; lvGenDone = lvGenReq; lvState = LV_IDLE; needRedraw = true;
      }
      return;
    }
    default: return;
  }
}
// true = frame ini ditangani jalur Luckfox; false = pakai jalur tile lokal (program belum ada / gagal)
static bool lvDraw(LGFX_Sprite& s, int left, int top, int* found) {
  if (lvState == LV_OFF) return false;
  // MAPS_SMOOTH_V1: lvStep() tidak lagi dipanggil dari sini (lihat mapsLoopPoll), jadi menunggu Luckfox tidak memaksa
  // gambar ulang layar penuh tiap frame. Gambar lama tetap tampil selagi yang baru dirender; beda zoom: tampil apa
  // adanya di posisi semula sampai gambar baru jadi (tidak ada layar kosong / tulisan yang berkedip).
  if (lvShow >= 0 && lvFound) {
    const bool sameZ = lvZ == mapZ;   // MAPS_OVERSCAN_V1: gambar lebih besar dari layar (clip otomatis); beda zoom: tampil di tengah layar
    s.pushImage(sameZ ? (int)(lvLeft - left) : (SCR_W - lvDW) / 2, sameZ ? (int)(lvTop - top) : (SCR_H - lvDH) / 2, lvDW, lvDH, (const lgfx::swap565_t*)lvBuf[lvShow]);
    *found = 1;
  } else if (!lvCurrent()) {
    s.setTextSize(1); s.setTextColor(T().text); s.setCursor(20, SCR_H / 2); s.print(RPTR("Luckfox merender peta..."));
    *found = 1;   // supaya "Tile gagal dimuat" tidak tercetak menimpa tulisan ini (jalur ini tidak lagi menyalakan mapsPending)
  }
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
static uint64_t mapKnown[MAP_KNOWN] EXT_RAM_BSS_ATTR, mapBad[8];
static uint32_t mapBadAt[8];
static int mapKnownN = 0, mapBadN = 0;
static bool mapStale = false;                   // Luckfox perlu merender ulang

static String mapQuery;
static bool mapFindMode = false, mapFound = false, mapPin = false;
static char mapQ[64], mapRName[MAP_NRES][40] EXT_RAM_BSS_ATTR, mapRReg[MAP_NRES][64] EXT_RAM_BSS_ATTR, mapErr[32];
static double mapRLat[MAP_NRES], mapRLon[MAP_NRES], mapPinLat, mapPinLon;
static int mapRN = 0;

#if RP_LFX_LINK
static bool mapNetBusy() { return mapJob != MJ_IDLE; }   // MAPS_SMOOTH_V1
#endif

// MAPS_SMOOTH_V1: dipanggil dari loop utama selama layar Peta aktif. Menjalankan mesin status Luckfox (render + tarik
// hasil) TANPA menggambar ulang layar; layar hanya digambar ulang kalau gambar baru siap atau jalur Luckfox mati.
void mapsLoopPoll() {
#if RP_LFX_LINK
  if (mapFindMode || lvState == LV_OFF) return;
  static uint32_t last = 0;
  const uint32_t now = millis();
  if (lvState != LV_READ && now - last < 6) return;        // tanya Luckfox tiap ~6 ms saja, link dipakai bersama wake word dll
  last = now;
  const uint8_t was = lvState;
  lvStep();
  if (lvState == LV_OFF && was != LV_OFF) needRedraw = true;   // pindah ke jalur tile lokal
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
  lvGen++;   // MAPS_SMOOTH_V1: gambar Luckfox perlu dirender ulang, tapi yang lama tetap tampil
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
// MAPS_MODE_V1: pilihan render Luckfox / ESP, disimpan di NVS
static bool mapLoadMode() { Preferences p; p.begin("maps", true); const bool v = p.getBool("lfx", true); p.end(); return v; }
static void mapToggleMode() {
  const bool lfx = lvState == LV_OFF;          // sedang ESP (dipilih atau karena Luckfox gagal) -> coba Luckfox
  Preferences p; p.begin("maps", false); p.putBool("lfx", lfx); p.end();
  if (lfx) {
    for (int i = 0; i < MAP_SLOTS; i++) { free(mapSlot[i].px); mapSlot[i].px = nullptr; mapSlot[i].z = -1; }   // beri ruang PSRAM
    lvEnter();
  } else lvExit();
  needRedraw = true;
}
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
  if (mapLoadMode()) lvEnter();   // MAPS_LFX_V1 + MAPS_MODE_V1
  else lvState = LV_OFF;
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

#if RP_LFX_LINK
static void mapSlotsEnsure() { for (int i = 0; i < MAP_SLOTS; i++) if (!mapSlot[i].px) mapSlot[i].px = (uint8_t*)ps_malloc(MAP_TBYTES); }   // MAPS_OVERSCAN_V1
#endif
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
#if RP_LFX_LINK
  if (!viaLfx) mapSlotsEnsure();   // MAPS_OVERSCAN_V1
#endif
  if (!viaLfx)
  for (int ty = top >> 8; ty <= (top + SCR_H - 1) >> 8; ty++)
    for (int tx = left >> 8; tx <= (left + SCR_W - 1) >> 8; tx++) {
      int ti = mapTile(tx, ty, &budget);
      if (ti >= 0 && mapSlot[ti].ok) { s.pushImage(tx * 256 - left, ty * 256 - top, 256, 256, (const lgfx::swap565_t*)mapSlot[ti].px); found++; }
    }
  mapNetStep(left, top);
  mapStale = false;   // MAPS_SMOOTH_V1: gambar tidak lagi dibuang tiap tile baru; render ulang diatur lewat lvGen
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
#if RP_LFX_LINK
  nyxAaRR(s, SCR_W - 44, 166, 36, 36, 18, T().surface);      // MAPS_MODE_V1: mode render
  s.setTextSize(1); s.setTextColor(T().text); s.setCursor(SCR_W - 35, 180); s.print(lvState == LV_OFF ? "ESP" : "LFX");
#endif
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
#if RP_LFX_LINK
    if (x >= SCR_W - 48 && y >= 164 && y < 206) { mapToggleMode(); vibTap(); return; }   // MAPS_MODE_V1
#endif
    mapDrag = true; mapLastX = x; mapLastY = y; return;
  }
  if (mapDrag && (x != mapLastX || y != mapLastY)) {
    mapCx -= x - mapLastX; mapCy -= y - mapLastY; mapClamp(); mapLastX = x; mapLastY = y; needRedraw = true;
  }
}

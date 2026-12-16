#include "hw_conf.h"   // RP_LFX_LINK
// MAPS_V1: peta offline. Tile /maps/<z>/<x>/<y>.565 (256x256 RGB565 big-endian) dibuat tools/make_tiles.py
#include <math.h>
#define MAP_SLOTS 12   // layar bisa menampilkan sampai 3x3 = 9 tile; <9 slot = tile saling usir tiap frame (kedip)
#define MAP_TBYTES (256 * 256 * 2)
struct MapSlot { int z, x, y; bool ok; uint32_t used; uint8_t* px; };
static MapSlot mapSlot[MAP_SLOTS];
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
enum { LV_PROBE = 0, LV_IDLE, LV_RUN, LV_READ, LV_OFF };
#define LV_CHUNK 24000                        // byte dibaca per frame saat menarik hasil (UI tetap responsif)
static uint8_t  lvState = LV_OFF;
static uint8_t* lvBuf[2] = { nullptr, nullptr };   // dua buffer: yang tampil tidak tertimpa saat hasil baru ditarik
static int      lvShow = -1;                  // buffer yang tampil, -1 = belum ada
static size_t   lvCap = 0, lvGot = 0, lvNeed = 0;
static int      lvZ = -1, lvReqZ = 0, lvFails = 0;
static long     lvLeft = 0, lvTop = 0, lvReqCx = 0, lvReqCy = 0;
static bool     lvDone = false, lvFound = false, lvStarted = false;
static uint32_t lvT0 = 0, lvOff = 0;
static File     lvFile;

static void lvEnter() {
  lvCap = (size_t)SCR_W * SCR_H * 2;
  for (int i = 0; i < 2; i++) lvBuf[i] = (uint8_t*)ps_malloc(lvCap);
  lvShow = -1; lvDone = false; lvFound = false; lvZ = -1; lvFails = 0; lvStarted = false; lvT0 = millis();
  lvState = (lvBuf[0] && lvBuf[1]) ? LV_PROBE : LV_OFF;
}
static void lvExit() {
  if (lvState == LV_RUN || (lvState == LV_PROBE && lvStarted)) lfxSD.termStop();
  if (lvFile) lvFile.close();
  for (int i = 0; i < 2; i++) { free(lvBuf[i]); lvBuf[i] = nullptr; }
  lvState = LV_OFF; lvStarted = false;
}
// 0 = masih jalan / link sibuk, 1 = selesai (code terisi), -1 = error
static int lvPoll(uint32_t* code) {
  static uint8_t o[FS_CHUNK];
  uint16_t n = 0; uint32_t running = 0, c = 0;
  const int st = lfxSD.termRead(lvOff, o, sizeof o, &n, &running, &c);
  if (st != FS_OK) return st == FS_ELINK ? 0 : -1;
  if (n) { lvOff += n; return 0; }
  if (running) return 0;
  *code = c; return 1;
}
static void lvFail() { lvFails++; lvState = lvFails >= 3 ? LV_OFF : LV_IDLE; }
static bool lvCurrent() {
  return lvDone && lvZ == mapZ && lvLeft == (long)mapCx - SCR_W / 2 && lvTop == (long)mapCy - SCR_H / 2;
}
static void lvStep() {
  switch (lvState) {
    case LV_PROBE: {
      if (!lvStarted) {
        lvOff = 0;
        if (lfxSD.termStart("test -x /userdata/mapsrender") == FS_OK) { lvStarted = true; lvT0 = millis(); }
        else if (millis() - lvT0 > 3000) lvState = LV_OFF;          // terminal/link sibuk terus -> jalur tile lokal
        return;
      }
      uint32_t code = 1; const int r = lvPoll(&code);
      if (r == 1) { lvStarted = false; lvState = code == 0 ? LV_IDLE : LV_OFF; }
      else if (r < 0 || millis() - lvT0 > 5000) { lfxSD.termStop(); lvStarted = false; lvState = LV_OFF; }
      return;
    }
    case LV_IDLE: {
      if (mapDrag || lvCurrent()) return;                            // selagi digeser pakai gambar lama yang digeser
      if ((size_t)SCR_W * SCR_H * 2 > lvCap) { lvState = LV_OFF; return; }
      const long cx = (long)mapCx, cy = (long)mapCy;
      char cmd[250];
      const int n = snprintf(cmd, sizeof cmd,
        "/userdata/mapsrender -r \"$(cat /userdata/accretion.root 2>/dev/null || echo /userdata/accretion)\" -z %d -x %ld -y %ld -w %d -h %d -f %x -o maps/view.565",
        mapZ, cx, cy, SCR_W, SCR_H, (unsigned)(uint16_t)T().surface2);
      if (n <= 0 || n >= (int)sizeof cmd) { lvState = LV_OFF; return; }   // daemon menolak perintah >= 256 byte
      lvOff = 0;
      if (lfxSD.termStart(cmd) != FS_OK) { if (++lvFails > 40) lvState = LV_OFF; return; }   // terminal sibuk: coba lagi frame berikutnya
      lvReqZ = mapZ; lvReqCx = cx; lvReqCy = cy; lvT0 = millis(); lvState = LV_RUN;
      return;
    }
    case LV_RUN: {
      uint32_t code = 1; const int r = lvPoll(&code);
      if (r == 0) { if (millis() - lvT0 > 8000) { lfxSD.termStop(); lvFail(); } return; }
      if (r < 0) { lvFail(); return; }
      if (code == 3) {                                               // tidak ada tile sama sekali di area ini (bukan kerusakan)
        lvDone = true; lvFound = false; lvZ = lvReqZ; lvLeft = lvReqCx - SCR_W / 2; lvTop = lvReqCy - SCR_H / 2; lvFails = 0; lvState = LV_IDLE;
        return;
      }
      if (code != 0) { lvFail(); return; }
      lvNeed = (size_t)SCR_W * SCR_H * 2;
      lvFile = SD_MMC.open("/maps/view.565", FILE_READ);
      if (lvFile && (size_t)lvFile.size() == lvNeed) { lvGot = 0; lvState = LV_READ; }
      else { if (lvFile) lvFile.close(); lvFail(); }
      return;
    }
    case LV_READ: {
      const int dst = lvShow == 0 ? 1 : 0;
      size_t n = lvNeed - lvGot; if (n > LV_CHUNK) n = LV_CHUNK;
      const int got = (int)lvFile.read(lvBuf[dst] + lvGot, n);
      if (got <= 0) { lvFile.close(); lvFail(); return; }
      lvGot += (size_t)got;
      if (lvGot >= lvNeed) {
        lvFile.close();
        lvShow = dst; lvZ = lvReqZ; lvLeft = lvReqCx - SCR_W / 2; lvTop = lvReqCy - SCR_H / 2;
        lvDone = true; lvFound = true; lvFails = 0; lvState = LV_IDLE; needRedraw = true;
      }
      return;
    }
    default: return;
  }
}
// true = frame ini ditangani jalur Luckfox; false = pakai jalur tile lokal (program belum ada / gagal)
static bool lvDraw(LGFX_Sprite& s, int left, int top, int* found) {
  if (lvState == LV_OFF) return false;
  lvStep();
  if (lvState == LV_OFF) return false;
  mapsPending = lvState != LV_IDLE || (!mapDrag && !lvCurrent());
  if (lvDone && lvFound && lvShow >= 0 && lvZ == mapZ) {
    s.pushImage((int)(lvLeft - left), (int)(lvTop - top), SCR_W, SCR_H, (const lgfx::swap565_t*)lvBuf[lvShow]);
    *found = 1;
  } else if (mapsPending) {
    s.setTextSize(1); s.setTextColor(T().text); s.setCursor(20, SCR_H / 2); s.print("Luckfox merender peta...");
  }
  return true;
}
#endif

void mapsEnter() {
  for (int i = 0; i < MAP_SLOTS; i++) { mapSlot[i] = { -1, 0, 0, false, 0, (uint8_t*)ps_malloc(MAP_TBYTES) }; }
  double lat = -0.2250, lon = 100.6310;    // Payakumbuh
  File f = SD_MMC.open("/maps/center.txt", FILE_READ);
  if (f) { double a = f.parseFloat(), o = f.parseFloat(); if (a != 0 || o != 0) { lat = a; lon = o; } f.close(); }
  mapZ = 15; mapDrag = false;
  const double n = 256.0 * (1 << mapZ);
  mapCx = (lon + 180.0) / 360.0 * n;
  mapCy = (1.0 - asinh(tan(lat * M_PI / 180.0)) / M_PI) / 2.0 * n;
#if RP_LFX_LINK
  lvEnter();   // MAPS_LFX_V1
#endif
}
void mapsExit() {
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
  s.fillSprite(T().surface2);
  mapsPending = false;
  bool budget = !mapDrag;                  // selagi digeser cukup pakai cache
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
  drawStatusBar(s);
  s.setTextSize(1);
  if (!found && !mapsPending) { s.setTextColor(T().text); s.setCursor(20, SCR_H / 2); s.print("Tile tidak ada di /maps"); }
  const char* lbl[2] = { "+", "-" };
  for (int i = 0; i < 2; i++) {
    const int y = 40 + i * 42;
    nyxAaRR(s, SCR_W - 44, y, 36, 36, 18, T().surface);
    s.setTextSize(2); s.setTextColor(T().text); s.setCursor(SCR_W - 31, y + 11); s.print(lbl[i]);
  }
  s.setTextSize(1);
  s.fillRect(0, SCR_H - 40, 132, 10, TFT_WHITE);
  s.setTextColor(TFT_BLACK); s.setCursor(3, SCR_H - 39); s.print("(c) OpenStreetMap");   // wajib (ODbL)
  drawBack(s);
}

static void mapZoom(int dz) {
  const int z = constrain(mapZ + dz, 13, 16);
  if (z == mapZ) return;
  const double k = dz > 0 ? 2.0 : 0.5;
  mapCx *= k; mapCy *= k; mapZ = z; needRedraw = true;
}

void mapsTouch(int x, int y, bool held, bool isNew) {
  if (!isNew && !held) { mapDrag = false; needRedraw = true; return; }
  if (isNew) {
    mapDrag = false;
    if (isBack(x, y)) { navBack(); return; }
    if (x >= SCR_W - 48 && y >= 38 && y < 122) { mapZoom(y < 80 ? 1 : -1); vibTap(); return; }
    mapDrag = true; mapLastX = x; mapLastY = y; return;
  }
  if (mapDrag && (x != mapLastX || y != mapLastY)) {
    mapCx -= x - mapLastX; mapCy -= y - mapLastY; mapLastX = x; mapLastY = y; needRedraw = true;
  }
}

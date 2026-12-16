// MAPS_V1: peta offline. Tile /maps/<z>/<x>/<y>.565 (256x256 RGB565 big-endian) dibuat tools/make_tiles.py
#include <math.h>
#define MAP_SLOTS 8
#define MAP_TBYTES (256 * 256 * 2)
struct MapSlot { int z, x, y; bool ok; uint32_t used; uint8_t* px; };
static MapSlot mapSlot[MAP_SLOTS];
static int mapZ = 15, mapLastX, mapLastY;
static double mapCx, mapCy;                // pusat layar, dalam piksel dunia pada zoom mapZ
static bool mapDrag = false;
static uint32_t mapTick = 0;
bool mapsPending = false;                  // masih ada tile yg belum dimuat

void mapsEnter() {
  for (int i = 0; i < MAP_SLOTS; i++) { mapSlot[i] = { -1, 0, 0, false, 0, (uint8_t*)ps_malloc(MAP_TBYTES) }; }
  double lat = -0.2250, lon = 100.6310;    // Payakumbuh
  File f = SD_MMC.open("/maps/center.txt", FILE_READ);
  if (f) { double a = f.parseFloat(), o = f.parseFloat(); if (a != 0 || o != 0) { lat = a; lon = o; } f.close(); }
  mapZ = 15; mapDrag = false;
  const double n = 256.0 * (1 << mapZ);
  mapCx = (lon + 180.0) / 360.0 * n;
  mapCy = (1.0 - asinh(tan(lat * M_PI / 180.0)) / M_PI) / 2.0 * n;
}
void mapsExit() {
  for (int i = 0; i < MAP_SLOTS; i++) { free(mapSlot[i].px); mapSlot[i].px = nullptr; mapSlot[i].z = -1; }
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

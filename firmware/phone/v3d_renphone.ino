// =====================================================================
// v3d_renphone.ino -- 3D Viewer lokal ESP32-S3 (varian tanpa Luckfox)   // V3D_S3_V1
// STL / OBJ dari folder akar dan /3D. Mode Penuh (bawaan) atau 2x. Render per pita ke RAM, dikirim
// langsung ke layar lewat DMA (hanya kotak yang berubah), tanpa lewat canvas layar penuh.
// Geser = putar. Tombol: Warna, Halus/Rata/Rangka, Putar otomatis, Penuh/2x, zoom - / +.
// =====================================================================
#include "hw_conf.h"
#if !RP_LFX_LINK
#include "v3d_core.h"
#define V3D_FILES 32
#define V3D_ROW   40
#define V3D_PITA  48                       // tinggi pita render
#define V3D_BAND  16                       // baris layar per kiriman DMA
#define V3D_FILE_MAX (3UL * 1024 * 1024)

static char v3dName[V3D_FILES][64] EXT_RAM_BSS_ATTR;
static int v3dN = 0, v3dScroll = 0, v3dDownScroll = 0, v3dDX, v3dDY, v3dLX, v3dLY;
static bool v3dDown = false, v3dMoved = false, v3dView = false, v3dSpin = true, v3dDirty = true, v3dFull = true;
static float v3dYaw, v3dPitch, v3dZoom = 1;
static uint8_t v3dCol = 0, v3dMode = V3D_HALUS;
static uint16_t* v3dZb = nullptr;
static V3dModel* v3dM = nullptr; static V3dWork* v3dW = nullptr;
static uint8_t* v3dFb = nullptr; static uint16_t* v3dDma[2] = { nullptr, nullptr };
static bool v3dHalus = true;              // true = resolusi penuh
static int v3dFw = 0, v3dFh = 0; static V3dBox v3dPrev;
static uint32_t v3dLast = 0, v3dFpsT = 0; static int v3dFrames = 0, v3dFps = 0;

static int v3dTop(){ return STATUS_H + 44; }
static int v3dBottom(){ return SCR_H - 48; }
static void v3dSize(){
  const int s = v3dHalus ? 1 : 2;
  v3dFw = SCR_W / s; v3dFh = (v3dBottom() - v3dTop()) / s; v3dPrev = { 0, 0, v3dFw, v3dFh };
}

static void v3dFreeAll(){
  free(v3dM); free(v3dW); free(v3dFb); free(v3dZb); free(v3dDma[0]); free(v3dDma[1]);
  v3dM = nullptr; v3dW = nullptr; v3dFb = nullptr; v3dZb = nullptr; v3dDma[0] = v3dDma[1] = nullptr; v3dView = false;
}
// RAM internal jauh lebih cepat; kalau sisa sempit, pakai PSRAM
static void* v3dFast(size_t n){
  void* p = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) > n + 60000 ? heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) : nullptr;
  return p ? p : ps_malloc(n);
}

static void v3dScan(const char* dir){
  if(!sdReady) return;
  File d = SD_MMC.open(dir); if(!d) return;
  for(File f = d.openNextFile(); f && v3dN < V3D_FILES; f = d.openNextFile()){
    const char* nm = f.name(); const char* sl = strrchr(nm, '/'); if(sl) nm = sl + 1;
    const size_t l = strlen(nm);
    if(!f.isDirectory() && l > 4 && nm[0] != '.' && (!strcasecmp(nm + l - 4, ".stl") || !strcasecmp(nm + l - 4, ".obj")) && strlen(dir) + l + 2 < sizeof v3dName[0])
      snprintf(v3dName[v3dN++], sizeof v3dName[0], "%s%s%s", dir, dir[1] ? "/" : "", nm);
    f.close();
  }
  d.close();
}

static void v3dOpen(const char* path){
  File f = SD_MMC.open(path);
  if(!f){ showToast(RPTR("Gagal memuat")); return; }
  const size_t len = f.size();
  if(len == 0 || len > V3D_FILE_MAX){ f.close(); showToast(RPTR("File kosong / di atas 3 MB")); return; }
  v3dFreeAll();
  const int mapCap = 60000;
  uint8_t* raw = (uint8_t*)ps_malloc(len);
  uint16_t* map = (uint16_t*)ps_malloc(mapCap * sizeof(uint16_t));
  v3dM = (V3dModel*)ps_malloc(sizeof(V3dModel));
  v3dSize();
  v3dFb = (uint8_t*)v3dFast((size_t)SCR_W * V3D_PITA);
  v3dZb = (uint16_t*)v3dFast((size_t)SCR_W * V3D_PITA * sizeof(uint16_t));
  v3dW = (V3dWork*)v3dFast(sizeof(V3dWork));
  for(int i = 0; i < 2; i++) v3dDma[i] = (uint16_t*)heap_caps_malloc((size_t)SCR_W * V3D_BAND * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  bool ok = raw && map && v3dM && v3dW && v3dFb && v3dZb && v3dDma[0] && v3dDma[1], simp = false;
  if(!ok) showToast(RPTR("Memori belum cukup"));
  else if(f.read(raw, len) != len || !v3dLoadMem(raw, len, !strcasecmp(path + strlen(path) - 4, ".obj"), v3dM, v3dW, map, mapCap, &simp)){
    ok = false; showToast(RPTR("Model tidak terbaca"));
  }
  f.close(); free(raw); free(map);
  if(!ok){ v3dFreeAll(); return; }
  if(simp) showToast(RPTR("Model disederhanakan"));
  v3dYaw = 0.6f; v3dPitch = 0.4f; v3dZoom = 1; v3dView = true; v3dDirty = v3dFull = true; v3dLast = millis();
}

// Render per pita lalu kirim kotak (x0,y0)-(x1,y1) lewat DMA bergantian dua buffer
static void v3dBlit(int x0, int y0, int x1, int y1){
  static const uint8_t C[6][3] = { {255,160,50}, {235,235,235}, {255,70,70}, {60,220,90}, {70,140,255}, {180,100,255} };
  uint32_t lut[33];
  for(int i = 0; i <= 32; i++){
    const int t = i ? 40 + i * 215 / 32 : 0;
    uint16_t c = i ? (uint16_t)((((C[v3dCol][0]*t/255) >> 3) << 11) | (((C[v3dCol][1]*t/255) >> 2) << 5) | ((C[v3dCol][2]*t/255) >> 3)) : (uint16_t)0x0000;
    lut[i] = __builtin_bswap16(c);
  }
  const int sc = v3dHalus ? 1 : 2, bw = x1 - x0, ow = bw * sc, step = V3D_BAND / sc;
  if(bw <= 0 || y1 <= y0) return;
  int k = 0;
  display.startWrite();
  for(int py = y0; py < y1; py += V3D_PITA){
    const int ph = min(V3D_PITA, y1 - py);
    v3dDraw(v3dM, v3dW, v3dFb, v3dZb, v3dFw, py, ph, v3dMode);
    for(int y = 0; y < ph; y += step){
      const int rows = min(step, ph - y);
      display.waitDMA();
      uint16_t* out = v3dDma[k];
      for(int r = 0; r < rows; r++){
        const uint8_t* src = v3dFb + (y + r) * v3dFw + x0;
        uint16_t* o = out + (size_t)r * sc * ow;
        if(sc == 1) for(int x = 0; x < bw; x++) o[x] = lut[src[x]];
        else {
          for(int x = 0; x < bw; x++) o[2*x] = o[2*x+1] = lut[src[x]];
          memcpy(o + ow, o, ow * 2);
        }
      }
      display.pushImageDMA(x0 * sc, v3dTop() + (py + y) * sc, ow, rows * sc, (const lgfx::swap565_t*)out);
      k ^= 1;
    }
  }
  display.waitDMA();
  display.endWrite();
}

// V3D_KEDIP_V1: canvas tidak berisi model, jadi hanya bagian atas dan bawah yang dikirim selagi model tampil.
bool v3dPushHook(){
  if(!v3dView || curScreen() != SCR_AGPU || toastVisibleNow() || locked || controlCenterOpen || notifShadeOpen || appSwitcherOpen || diMenuOpen) return false;
  display.startWrite();
  display.setClipRect(0, 0, SCR_W, v3dTop()); canvas.pushSprite(0, 0);
  display.setClipRect(0, v3dBottom(), SCR_W, SCR_H - v3dBottom()); canvas.pushSprite(0, 0);
  display.clearClipRect();
  display.endWrite();
  rpPushForceFull();   // salinan diff-push tidak cocok lagi: push normal berikutnya kirim penuh
  return true;
}

// Dipanggil tiap putaran loop() SETELAH canvas dikirim. false = tidak ada yang digambar.
bool v3dTick(){
  if(!v3dView || toastVisibleNow()) { v3dFull = true; return false; }
  const uint32_t now = millis();
  float dt = (now - v3dLast) / 1000.0f; v3dLast = now; if(dt > 0.1f) dt = 0.1f;
  if(v3dSpin && !v3dDown){ v3dYaw += 0.8f * dt; v3dDirty = true; }
  if(!v3dDirty && !v3dFull) return false;
  uiBoostKick();
  const V3dBox b = v3dPrepare(v3dM, v3dW, v3dFw, v3dFh, v3dYaw, v3dPitch, v3dZoom, v3dMode);
  V3dBox u = { min(b.x0, v3dPrev.x0), min(b.y0, v3dPrev.y0), max(b.x1, v3dPrev.x1), max(b.y1, v3dPrev.y1) };
  if(v3dFull) u = { 0, 0, v3dFw, v3dFh };
  v3dBlit(u.x0, u.y0, u.x1, u.y1);
  v3dPrev = b; v3dDirty = v3dFull = false;
  v3dFrames++;
  if(now - v3dFpsT >= 1000){
    v3dFps = v3dFrames; v3dFrames = 0; v3dFpsT = now;
    display.setTextSize(1); display.setTextColor(0xFFFF, 0x0000); display.setCursor(4, v3dTop() + 4); display.printf("%d fps ", v3dFps);
  }
  return true;
}

void v3dEnter(){
  v3dFreeAll(); v3dN = 0; v3dScroll = 0; v3dDown = false;
  v3dScan("/"); v3dScan("/3D");
  needRedraw = true;
}
void v3dExit(){ v3dDown = false; v3dFreeAll(); }

void drawV3d(LGFX_Sprite& s){
  s.fillScreen(T().bg);
  s.setTextSize(1);
  if(v3dView){
    static const char* const M[3] = { "Halus", "Rata", "Rangka" };
    const char* const L[6] = { "Warna", M[v3dMode], "Putar", "Penuh", "-", "+" };
    const int w = SCR_W / 6;
    s.fillRect(0, v3dTop(), SCR_W, v3dBottom() - v3dTop(), TFT_BLACK);
    for(int i = 0; i < 6; i++){
      const bool on = (i == 1 && v3dMode == V3D_HALUS) || (i == 2 && v3dSpin) || (i == 3 && v3dHalus);
      s.fillRoundRect(i * w + 3, STATUS_H + 8, w - 6, 30, 10, on ? T().accent : T().surface);
      s.setTextColor(on ? T().bg : T().text); s.setCursor(i * w + (w - s.textWidth(RPTR(L[i]))) / 2, STATUS_H + 19); s.print(RPTR(L[i]));
    }
    v3dFull = true;
  } else {
    for(int i = 0; i < v3dN; i++){
      const int y = v3dTop() + i * V3D_ROW - v3dScroll;
      if(y + V3D_ROW <= v3dTop() || y >= v3dBottom()) continue;
      s.fillRoundRect(12, y + 2, SCR_W - 24, V3D_ROW - 6, 10, T().surface);
      s.setClipRect(20, y, SCR_W - 40, V3D_ROW);
      s.setTextColor(T().text); s.setCursor(22, y + 14); s.print(v3dName[i] + 1);
      s.clearClipRect();
    }
    s.fillRect(0, 0, SCR_W, v3dTop(), T().bg);
    s.fillRect(0, v3dBottom(), SCR_W, SCR_H - v3dBottom(), T().bg);
    s.setTextColor(T().text); s.setTextSize(2); s.setCursor(14, STATUS_H + 12); s.print("3D Viewer"); s.setTextSize(1);
    if(!v3dN){ s.setTextColor(T().subtext); s.setCursor(14, v3dTop() + 10); s.print(RPTR("Belum ada .stl / .obj di SD (akar atau /3D)")); }
  }
  drawStatusBar(s); drawBack(s); drawToast(s);
}

void v3dTouch(int x, int y, bool held, bool isNew){
  if(isNew){
    if(isBack(x, y)){ v3dDown = false; if(v3dView){ v3dFreeAll(); needRedraw = true; } else navBack(); return; }
    v3dDown = true; v3dMoved = false; v3dDX = v3dLX = x; v3dDY = v3dLY = y; v3dDownScroll = v3dScroll; return;
  }
  if(!v3dDown) return;
  if(held){
    if(abs(x - v3dDX) > 8 || abs(y - v3dDY) > 8) v3dMoved = true;
    if(v3dView){
      if(v3dDY >= v3dTop()){
        v3dYaw += (x - v3dLX) * 0.012f; v3dPitch = constrain(v3dPitch + (y - v3dLY) * 0.012f, -1.55f, 1.55f);
        if(x != v3dLX || y != v3dLY) v3dDirty = true;
      }
    } else if(v3dMoved){
      v3dScroll = constrain(v3dDownScroll + v3dDY - y, 0, max(0, v3dN * V3D_ROW - (v3dBottom() - v3dTop()))); needRedraw = true;
    }
    v3dLX = x; v3dLY = y; return;
  }
  v3dDown = false;
  if(v3dMoved) return;
  if(v3dView){
    if(v3dDY < STATUS_H || v3dDY >= v3dTop()) return;
    const int i = min(5, v3dDX / (SCR_W / 6));
    if(i == 0) v3dCol = (v3dCol + 1) % 6;
    else if(i == 1) v3dMode = (v3dMode + 1) % 3;
    else if(i == 2) v3dSpin = !v3dSpin;
    else if(i == 3){ v3dHalus = !v3dHalus; v3dSize(); }
    else v3dZoom = constrain(v3dZoom * (i == 4 ? 0.8f : 1.25f), 0.4f, 3.0f);
    vibTap(); needRedraw = true;
  } else if(v3dDY >= v3dTop() && v3dDY < v3dBottom()){
    const int i = (v3dDY - v3dTop() + v3dScroll) / V3D_ROW;
    if(i < v3dN){ vibTap(); v3dOpen(v3dName[i]); needRedraw = true; }
  }
}
#endif  // !RP_LFX_LINK

// MC_LOCAL_V1 -- app "Minecraft" untuk varian TANPA Luckfox (Accretion v1/v2, Aether Board, ES3C35P).
// Inti game sama dengan Accretion v3 (mc_core.h, MC_CORE_V2), tetapi dunia dan renderer jalan di ESP32-S3 sendiri:
//   - dunia 64x32x64 (128 KB) + 2 buffer frame 320x200 + tekstur ada di PSRAM,
//   - render DDA di task terpisah (core 0), bawaan 80x50 diperbesar (Ringan) atau 160x100 (Tajam),
//   - frame berpalet dikonversi ke RGB565 dan diperbesar ke layar penuh oleh drawMc().
// Kontrol sama dengan Accretion v3: joystick kiri, geser kanan = lihat, ketuk = taruh, tahan = hancurkan, tombol lompat,
// ketuk hotbar = pilih blok. Satu jari: geser dulu atau gerak dulu; dua jari (RP_MULTITOUCH) = gerak + lihat bersamaan.
// Varian Accretion v3 memakai app Minecraft versi Luckfox (doom_renphone.ino, MC_APP_V1); file ini kosong di sana.
#include "hw_conf.h"

#if RP_LFX_LINK
bool mcLocalPlaying(){ return false; }
#else

#define MC_EXT_BSS EXT_RAM_BSS_ATTR      // buffer statis renderer (~6 KB) ke PSRAM, bukan RAM internal
#include "mc_core.h"                     // salinan identik dari firmware/spi_link/accretion_mc/mc_core.h

#define MCL_JX 76
#define MCL_JY (SCR_H - 76)
#define MCL_JR 52
#define MCL_AX (SCR_W - 56)
#define MCL_AY (SCR_H - 76)
#define MCL_AR 32
#define MCL_LOOK 0.006f                  // radian per piksel geser (sama dengan -look bawaan di Luckfox)
#define MCL_BTN_H 44

static mc_world_t* mclW = nullptr;
static mc_gfx_t*   mclG = nullptr;
static uint8_t*    mclFb[2] = { nullptr, nullptr };
static uint16_t    mclPalB[2][256];
static mc_player_t mclP;
static volatile int  mclFront = -1;      // indeks frame yang siap tampil, -1 = belum ada
static volatile bool mclRun = false, mclPlaying = false, mclTaskDone = true;
static int  mclScale = 4;                // 4 = Ringan (80x50), 2 = Tajam (160x100)
static bool mclDetail = false, mclDown = false;
static int  mclDX = 0, mclDY = 0;
static char mclMsg[40] = "";
static uint32_t mclFpsT = 0, mclFpsN = 0, mclFps = 0;

// input (ditulis thread UI, dibaca task render)
static volatile float mclFwd = 0, mclSide = 0;
static volatile bool  mclJump = false, mclBrk = false, mclSprint = false;
static volatile uint32_t mclPlaceUntil = 0;
static volatile int   mclSelReq = -1;
static int32_t mclLookX = 0, mclLookY = 0;
static struct { uint8_t role; int sx, sy, x, y, lx, ly; uint32_t t0; bool moved, breaking; } mclF[2];   // role: 1 joystick, 2 lihat, 3 lompat

bool mcLocalPlaying(){ return mclPlaying; }

static const char* mclSavePath(){
  if(sdReady)   return "/sdcard/mcworld.dat";     // mount point SD_MMC (Arduino-ESP32)
  if(ffatReady) return "/ffat/mcworld.dat";       // mount point FFat
  return nullptr;
}

static void mclFree(){
  if(mclW){ heap_caps_free(mclW); mclW = nullptr; }
  if(mclG){ heap_caps_free(mclG); mclG = nullptr; }
  for(int i = 0; i < 2; i++) if(mclFb[i]){ heap_caps_free(mclFb[i]); mclFb[i] = nullptr; }
}

static void mclTask(void*){
  uint32_t tPrev = millis(), tSave = tPrev;
  while(mclRun){
    const uint32_t t0 = millis();
    float dt = (t0 - tPrev) * 0.001f; tPrev = t0;
    mc_input_t in; memset(&in, 0, sizeof in);
    in.fwd = mclFwd; in.side = mclSide; in.jump = mclJump; in.brk = mclBrk; in.sprint = mclSprint;
    in.place = (int32_t)(mclPlaceUntil - t0) > 0;
    int dx = __atomic_exchange_n(&mclLookX, 0, __ATOMIC_RELAXED);
    int dy = __atomic_exchange_n(&mclLookY, 0, __ATOMIC_RELAXED);
    dx = constrain(dx, -2000, 2000); dy = constrain(dy, -2000, 2000);
    in.look_dx = dx * MCL_LOOK;
    in.look_dy = -dy * MCL_LOOK;                 // geser ke bawah = menunduk (sama dengan luckfox/mc.c)
    const int sel = mclSelReq; if(sel >= 0){ mclP.sel = sel % MC_HOT; mclSelReq = -1; }

    mc_update(mclW, &mclP, &in, dt);
    mc_gfx_light(mclG, mclP.tod);
    int hit[3], prv[3];
    const int has = mc_pick(mclW, &mclP, hit, prv);
    const int back = mclFront == 0 ? 1 : 0;
    mc_render(mclW, mclG, &mclP, mclFb[back], mclScale, has ? hit[0] : 0, has ? hit[1] : -1, has ? hit[2] : 0);
    memcpy(mclPalB[back], mclG->pal565, sizeof mclG->pal565);
    mclFront = back;
    mclFpsN++;

    if(sdReady && t0 - tSave > 120000){ tSave = t0; const char* p = mclSavePath(); if(p) mc_save(p, mclW, &mclP); }   // simpan berkala (SD saja: FFat dihemat)
    delay(1);                                    // beri waktu IDLE / watchdog
  }
  mclTaskDone = true;
  vTaskDelete(NULL);
}

static void mclStart(){
  if(mclPlaying) return;
  if(!psramFound()){ showToast("Butuh PSRAM"); return; }
  mclW = (mc_world_t*)heap_caps_calloc(1, sizeof(mc_world_t), MALLOC_CAP_SPIRAM);
  mclG = (mc_gfx_t*)heap_caps_calloc(1, sizeof(mc_gfx_t), MALLOC_CAP_SPIRAM);
  for(int i = 0; i < 2; i++) mclFb[i] = (uint8_t*)heap_caps_calloc(1, MC_OUT_W * MC_OUT_H, MALLOC_CAP_SPIRAM);
  if(!mclW || !mclG || !mclFb[0] || !mclFb[1]){ mclFree(); showToast("PSRAM kurang"); return; }
  mc_gfx_init(mclG);
  const char* sp = mclSavePath();
  if(!(sp && mc_load(sp, mclW, &mclP) == 0)){
    memset(&mclP, 0, sizeof mclP);
    mc_world_gen(mclW, 1); mc_spawn(mclW, &mclP);
  }
  mclScale = mclDetail ? 2 : 4;
  mclFront = -1; mclFwd = mclSide = 0; mclJump = mclBrk = mclSprint = false; mclPlaceUntil = 0; mclSelReq = -1;
  mclLookX = mclLookY = 0; memset(mclF, 0, sizeof mclF);
  mclFps = 0; mclFpsN = 0; mclFpsT = millis();
  mclRun = true; mclTaskDone = false;
  if(xTaskCreatePinnedToCore(mclTask, "mcl", 8192, NULL, 1, NULL, 0) != pdPASS){
    mclRun = false; mclTaskDone = true; mclFree(); showToast("Task gagal dibuat"); return;
  }
  mclPlaying = true;
  vibTap();
  needRedraw = true;
}

static void mclStop(){
  if(!mclPlaying) return;
  mclRun = false;
  for(int i = 0; i < 300 && !mclTaskDone; i++) delay(5);   // tunggu task selesai sebelum memori dilepas
  mclPlaying = false;
  const char* sp = mclSavePath();
  if(sp && mclW && mclTaskDone) mc_save(sp, mclW, &mclP);
  if(mclTaskDone) mclFree();
  mclFront = -1; mclFwd = mclSide = 0; mclJump = mclBrk = mclSprint = false;
}

void mcEnter(){
  mclStop(); mclDown = false;
  { Preferences pr; if(pr.begin("ui", false)){ mclDetail = pr.getInt("mcdet", 0) != 0; pr.end(); } }
  needRedraw = true;
}
void mcExit(){ mclDown = false; mclStop(); }

// ---------- gambar ----------
static void mclDrawGame(LGFX_Sprite& s){
  const int f = mclFront;
  if(f < 0){
    s.fillSprite(TFT_BLACK);
    s.setTextColor(TFT_WHITE); s.setTextSize(2);
    const char* t = "Memuat dunia..."; s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, SCR_H / 2 - 8); s.print(t);
    return;
  }
  const uint8_t* fb = mclFb[f];
  uint16_t* dst = (uint16_t*)s.getBuffer();
  const int W = s.width(), H = s.height();
  static int8_t swp = -1;                                  // buffer sprite: byte tertukar atau tidak -- dicek sekali
  if(swp < 0){ s.drawPixel(0, 0, 0xF800); swp = (dst[0] == 0xF800) ? 0 : 1; }
  uint16_t lut[256];
  for(int i = 0; i < 256; i++){ const uint16_t v = mclPalB[f][i]; lut[i] = swp ? (uint16_t)((v >> 8) | (v << 8)) : v; }
  uint16_t xs[480]; const int WW = W > 480 ? 480 : W;
  for(int x = 0; x < WW; x++) xs[x] = (uint16_t)(x * MC_OUT_W / WW);
  for(int y = 0; y < H; y++){
    const uint8_t* row = fb + (y * MC_OUT_H / H) * MC_OUT_W;
    uint16_t* d = dst + (size_t)y * W;
    for(int x = 0; x < WW; x++) d[x] = lut[row[xs[x]]];
  }
  // kontrol di atas gambar (garis tipis supaya murah)
  int kx = 0, ky = 0;
  for(auto &fi : mclF) if(fi.role == 1){ kx = constrain(fi.x - MCL_JX, -30, 30); ky = constrain(fi.y - MCL_JY, -30, 30); }
  s.drawCircle(MCL_JX, MCL_JY, MCL_JR, TFT_WHITE);
  s.fillCircle(MCL_JX + kx, MCL_JY + ky, 14, TFT_WHITE);
  s.drawCircle(MCL_AX, MCL_AY, MCL_AR, TFT_WHITE);
  s.setTextColor(TFT_WHITE); s.setTextSize(1);
  { const char* t = "LOM"; s.setCursor(MCL_AX - s.textWidth(t) / 2, MCL_AY - 3); s.print(t); }
  s.drawRect(6, 6, 44, 28, TFT_WHITE);
  { const char* t = "Back"; s.setCursor(28 - s.textWidth(t) / 2, 16); s.print(t); }
  const uint32_t now = millis();
  if(now - mclFpsT >= 1000){ mclFps = mclFpsN * 1000 / (now - mclFpsT); mclFpsN = 0; mclFpsT = now; }
  char b[16]; snprintf(b, sizeof b, "%u fps", (unsigned)mclFps);
  s.setCursor(SCR_W - s.textWidth(b) - 6, 6); s.print(b);
}

void drawMc(LGFX_Sprite& s){
  if(mclPlaying){ mclDrawGame(s); return; }
  s.fillSprite(T().bg);
  drawStatusBar(s);
  const int L = min(56, (SCR_H - STATUS_H) / 5), p = max(3, L / 7);
  const int lx = SCR_W / 2 - (7 * p) / 2, ly = STATUS_H + 14;
  static const uint16_t GR[2] = { 0x5D46, 0x4465 }, DT[2] = { 0x8318, 0x6A66 };
  for(int j = 0; j < 7; j++) for(int i = 0; i < 7; i++){
    const int h = (i * 7 + j * 13 + i * j) % 5;
    const bool grass = j < 2 || (j == 2 && h % 3 == 0);
    s.fillRect(lx + i * p, ly + j * p, p, p, grass ? GR[h & 1] : DT[h & 1]);
  }
  s.drawRect(lx - 1, ly - 1, 7 * p + 2, 7 * p + 2, 0x2104);
  int y = ly + 7 * p + 10;
  s.setTextSize(2); s.setTextColor(T().text);
  { const char* t = "Minecraft"; s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, y); s.print(t); }
  y += 24;
  s.setTextSize(1); s.setTextColor(T().subtext);
  { const char* t = "Dunia blok - dirender ESP32-S3"; s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, y); s.print(t); }
  y += 18;
  if(SCR_H >= 300){
    static const char* const HINT[4] = {
      "Stik kiri gerak (dorong penuh = lari)",
      "Geser layar untuk melihat sekeliling",
      "Ketuk = taruh   Tahan = hancurkan",
      "Ketuk hotbar = pilih blok (keluar = tersimpan)" };
    for(int i = 0; i < 4; i++){ s.setCursor(SCR_W / 2 - s.textWidth(HINT[i]) / 2, y); s.print(HINT[i]); y += 14; }
  }
  const int py = SCR_H - 88, dy = SCR_H - 38;
  s.fillRoundRect(16, py, SCR_W - 32, MCL_BTN_H, 10, T().accent);
  s.setTextSize(2); s.setTextColor(T().bg);
  { const char* t = "Main"; s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, py + 15); s.print(t); }
  s.fillRoundRect(16, dy, SCR_W - 32, 30, 8, T().surface);
  s.setTextSize(1); s.setTextColor(T().text);
  { const char* t = mclDetail ? "Detail: Tajam (160x100, berat)" : "Detail: Ringan (80x50, cepat)"; s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, dy + 11); s.print(t); }
  drawBack(s); drawToast(s);
}

// ---------- sentuhan ----------
static void mclRecalc(){
  float fwd = 0, side = 0; bool jump = false, brk = false, run = false;
  const uint32_t now = millis();
  for(auto &f : mclF){
    if(f.role == 1){
      const float ox = (float)(f.x - MCL_JX), oy = (float)(f.y - MCL_JY);
      fwd  += constrain(-oy / (MCL_JR - 10), -1.0f, 1.0f);
      side += constrain( ox / (MCL_JR - 10), -1.0f, 1.0f);
      if(oy < -(MCL_JR - 6)) run = true;
    } else if(f.role == 2){
      if(!f.moved && now - f.t0 >= 300) f.breaking = true;
      if(f.breaking) brk = true;
    } else if(f.role == 3) jump = true;
  }
  mclFwd = constrain(fwd, -1.0f, 1.0f); mclSide = constrain(side, -1.0f, 1.0f);
  mclJump = jump; mclBrk = brk; mclSprint = run;
}

static void mclSlotTouch(int s, int x, int y, bool held, bool isNew){
  auto &f = mclF[s];
  if(!held && !isNew){
    if(f.role == 2 && !f.moved && !f.breaking && millis() - f.t0 < 300) mclPlaceUntil = millis() + 120;
    f.role = 0; mclRecalc(); return;
  }
  if(isNew){
    f = {};
    f.sx = f.x = f.lx = x; f.sy = f.y = f.ly = y; f.t0 = millis();
    if(x < 56 && y < 44){ navBack(); return; }                                   // keluar (disimpan di mcExit)
    const int fx = x * MC_OUT_W / SCR_W, fy = y * MC_OUT_H / SCR_H;               // hotbar ada di frame 320x200: x 70..250, y >= 176
    if(fy >= MC_OUT_H - 24 && fx >= (MC_OUT_W - MC_HOT * 20) / 2 && fx < (MC_OUT_W + MC_HOT * 20) / 2){
      mclSelReq = (fx - (MC_OUT_W - MC_HOT * 20) / 2) / 20; return;
    }
    const int jdx = x - MCL_JX, jdy = y - MCL_JY, adx = x - MCL_AX, ady = y - MCL_AY;
    if(jdx * jdx + jdy * jdy <= (MCL_JR + 24) * (MCL_JR + 24)) f.role = 1;
    else if(adx * adx + ady * ady <= (MCL_AR + 10) * (MCL_AR + 10)) f.role = 3;
    else f.role = 2;
    mclRecalc(); return;
  }
  f.x = x; f.y = y;
  if(f.role == 2){
    if(abs(x - f.sx) > 8 || abs(y - f.sy) > 8) f.moved = true;
    if(f.moved){
      __atomic_fetch_add(&mclLookX, (int32_t)(x - f.lx), __ATOMIC_RELAXED);
      __atomic_fetch_add(&mclLookY, (int32_t)(y - f.ly), __ATOMIC_RELAXED);
    }
    f.lx = x; f.ly = y;
  }
  mclRecalc();
}

void mcTouch(int x, int y, bool held, bool isNew){
  if(mclPlaying){ mclSlotTouch(0, x, y, held, isNew); return; }
  if(isNew){
    if(isBack(x, y)){ mclDown = false; navBack(); return; }
    mclDown = true; mclDX = x; mclDY = y;
    return;
  }
  if(held || !mclDown) return;                          // aksi dijalankan saat jari dilepas
  mclDown = false;
  if(mclDY >= SCR_H - 88 && mclDY < SCR_H - 88 + MCL_BTN_H){ mclStart(); return; }
  if(mclDY >= SCR_H - 42 && mclDY < SCR_H - 4){
    mclDetail = !mclDetail;
    { Preferences pr; if(pr.begin("ui", false)){ pr.putInt("mcdet", mclDetail ? 1 : 0); pr.end(); } }
    vibTap(); needRedraw = true;
  }
}

void mcTouch2(int x, int y, bool held, bool isNew){      // jari kedua (RP_MULTITOUCH); dipanggil terus supaya bisa melepas
  if(mclPlaying) mclSlotTouch(1, x, y, held, isNew);
}

#endif  // RP_LFX_LINK

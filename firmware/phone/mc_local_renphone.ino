// =====================================================================
// MC_LOCAL_V1 -- Minecraft yang jalan di ESP32-S3 sendiri (varian TANPA Luckfox: Aether, ES3C35P, v1, v2).
// Accretion v3 memakai versi Luckfox (doom_renphone.ino + mc_touch.h); file ini tidak ikut dibuild di sana.
//
// Inti game = mc_core.h (sama persis dengan yang dipakai Luckfox): dunia 64x32x64, fisika, air, siang-malam, hotbar 9 slot.
// Di sini hanya: alokasi PSRAM, loop game di task Arduino utama (TANPA task tambahan, jadi tidak ada risiko tabrakan
// stack/display), kontrol sentuh dan simpan/muat dunia (/mcworld.dat di SD, atau FFat bila tanpa SD).
//
// Detail render: Ringan = 80x50 diperbesar 4x (cepat), Tajam = 160x100 diperbesar 2x. Dipilih di layar peluncur.
// Kontrol sama dengan versi Luckfox: stik kiri (dorong penuh ke depan = lari), geser kanan = lihat,
// ketuk = taruh blok, tahan = hancurkan, tombol bulat = lompat, ketuk hotbar = pilih blok, "<" = keluar (tersimpan).
// Catatan: nama di file ini berawalan mcl* supaya tidak bentrok dengan mcDetail/emuSys di doom_renphone.ino
// (semua .ino digabung jadi satu unit kompilasi).
// =====================================================================
#define MC_BSS_ATTR EXT_RAM_BSS_ATTR      // larik kerja renderer (6 KB) di PSRAM, bukan RAM internal
#include "mc_core.h"

#define MCL_SAVE   "/mcworld.dat"
#define MCL_JX     76
#define MCL_JY     (SCR_H - 76)
#define MCL_JR     52
#define MCL_AX     (SCR_W - 56)           // tombol lompat
#define MCL_AY     (SCR_H - 76)
#define MCL_AR     32
#define MCL_BTN_H  44
#define MCL_AUTOSAVE_MS 180000UL

static mc_world_t* mclW  = nullptr;
static mc_gfx_t*   mclG  = nullptr;
static uint8_t*    mclFb = nullptr;       // 320x200 indeks palet
static uint16_t*   mclRow = nullptr;      // satu baris layar (byte tertukar), SCR_W entri
static uint16_t*   mclXmap = nullptr;     // kolom layar -> kolom frame
static int         mclMapN = 0;           // ukuran mclRow / mclXmap
static int         mclMapDw = -1;         // lebar tujuan yang dipakai mclXmap
static uint16_t    mclPalBE[256];
static mc_player_t mclP;

static bool     mclPlaying = false, mclReady = false, mclDown = false, mclSharp = false;
static int      mclDX = 0, mclDY = 0;
static uint32_t mclLast = 0, mclSaveAt = 0;
static int      mclSlot = 1;            // dunia 1..10
static const char* mclPath(){
  static char p[24];
  if(mclSlot <= 1) return MCL_SAVE;
  snprintf(p, sizeof p, "/mcworld_%d.dat", mclSlot);
  return p;
}
static int      mclDx0 = 0, mclDy0 = 0, mclDw = 320, mclDh = 200;   // lokasi frame di layar (diisi mclBlit)

static struct { uint8_t role; int sx, sy, x, y, lx, ly; uint32_t t0; bool moved, breaking; } mclF[2];   // role: 1 stik, 2 lihat, 3 lompat
static uint32_t mclPlaceUntil = 0;
static float    mclLookX = 0, mclLookY = 0;      // geseran jari yang belum diterapkan (piksel)

bool mclActive(){ return mclPlaying; }
static bool mclMp = false;            // MC_MP_V1
void mpPanelShow(); bool mpPanel(); void mpPanelHide(); void mpPanelDraw(LGFX_Sprite&); bool mpPanelTap(int,int);
bool mpBegin(); void mpStart(); void mpStop(); void mpSave(); uint32_t mpSeed(); void mpFrame(bool); void mpDraw(LGFX_Sprite&,int,int,int,int);
static int mclMpY(){ return SCR_H - 124; }

// ---------------------------------------------------------------- memori
static void mclFree(){
  if(mclW){ heap_caps_free(mclW); mclW = nullptr; }
  if(mclG){ heap_caps_free(mclG); mclG = nullptr; }
  if(mclFb){ heap_caps_free(mclFb); mclFb = nullptr; }
  if(mclRow){ free(mclRow); mclRow = nullptr; }
  if(mclXmap){ free(mclXmap); mclXmap = nullptr; }
  mclMapN = 0; mclMapDw = -1;
}

static bool mclAlloc(){
  if(mclW) return true;
  mclW  = (mc_world_t*)heap_caps_malloc(sizeof(mc_world_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  mclG  = (mc_gfx_t*)  heap_caps_malloc(sizeof(mc_gfx_t),   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  mclFb = (uint8_t*)   heap_caps_malloc((size_t)MC_OUT_W * MC_OUT_H, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  mclMapN = max(SCR_W, SCR_H) + 8;                                   // orientasi bisa berputar: cukup untuk sisi terpanjang
  mclRow  = (uint16_t*)malloc((size_t)mclMapN * 2);
  mclXmap = (uint16_t*)malloc((size_t)mclMapN * 2);
  if(!mclW || !mclG || !mclFb || !mclRow || !mclXmap){ mclFree(); return false; }
  memset(mclFb, 0, (size_t)MC_OUT_W * MC_OUT_H);
  return true;
}

// ---------------------------------------------------------------- simpan / muat (format sama dengan mc_save di Luckfox)
static fs::FS* mclFs(){
  if(sdReady) return &SD_MMC;
  if(ffatReady) return &FFat;
  return nullptr;
}

static bool mclSaveInner(){
  fs::FS* f = mclFs(); if(!f || !mclW) return false;
  const String tmpS = String(mclPath()) + ".tmp"; const char* tmp = tmpS.c_str();
  f->remove(tmp);
  File o = f->open(tmp, FILE_WRITE);
  if(!o) return false;
  const uint32_t hdr[5] = { MC_MAGIC2, MC_W, MC_D, MC_H, mclW->seed };
  bool ok = o.write((const uint8_t*)hdr, sizeof hdr) == sizeof hdr
         && o.write((const uint8_t*)&mclP, sizeof mclP) == sizeof mclP;
  for(size_t off = 0; ok && off < sizeof mclW->b; off += 4096){      // MC_SAVE_CHUNK_V1: potongan 4 KB, task lain sempat jalan
    const size_t c = min((size_t)4096, sizeof mclW->b - off);
    ok = o.write(mclW->b + off, c) == c;
    delay(1);
  }
  o.close();
  if(!ok){ f->remove(tmp); return false; }
  f->remove(mclPath());
  return f->rename(tmp, mclPath());
}

// MC_SAVE_WAKE_V1: tulis flash memakai SATU task saja yang jalan. Task wake word (stack di PSRAM) sedang membaca I2S saat flash
// menulis -> spinlock antrian I2S tertahan > 300 ms -> "Watchdog interupsi" (task=wakeTask, layar=Minecraft). Maka mic dilepas dulu.
static bool mclSave(){
  if(mclMp){ mpSave(); return true; }   // MC_MP_V1: dunia bareng disimpan terpisah (mpSave melepas mic sendiri)
  wakeYieldMic(4000);
  const bool r = mclSaveInner();
  wakeResumeMic();
  return r;
}

static bool mclLoad(){
  fs::FS* f = mclFs(); if(!f || !mclW || !f->exists(mclPath())) return false;
  File in = f->open(mclPath(), FILE_READ);
  if(!in) return false;
  uint32_t hdr[5]; mc_player_t pp; memset(&pp, 0, sizeof pp);
  bool ok = in.read((uint8_t*)hdr, sizeof hdr) == (int)sizeof hdr
         && (hdr[0] == MC_MAGIC1 || hdr[0] == MC_MAGIC2) && hdr[1] == MC_W && hdr[2] == MC_D && hdr[3] == MC_H;
  if(ok && hdr[0] == MC_MAGIC2) ok = in.read((uint8_t*)&pp, sizeof pp) == (int)sizeof pp;
  else if(ok){ mc_player_v1_t o; ok = in.read((uint8_t*)&o, sizeof o) == (int)sizeof o; if(ok){ memcpy(&pp, &o, sizeof o); pp.tod = 0.2f; } }
  ok = ok && in.read(mclW->b, sizeof mclW->b) == (int)sizeof mclW->b;
  in.close();
  if(!ok) return false;
  if(!(pp.tod >= 0.0f && pp.tod < 1.0f)) pp.tod = 0.2f;              // tahan terhadap file rusak
  mclW->seed = hdr[4]; mclP = pp;
  return true;
}

// ---------------------------------------------------------------- siklus hidup
void mclEnter(){
  mclMp = false; mpPanelHide();
  mclPlaying = false; mclDown = false; mclSharp = false;
  memset(mclF, 0, sizeof mclF); mclPlaceUntil = 0; mclLookX = mclLookY = 0;
  { Preferences pr; if(pr.begin("ui", false)){ mclSharp = pr.getInt("mcdet", 0) != 0; mclSlot = constrain(pr.getInt("mcslot", 1), 1, 10); pr.end(); } }
  mclReady = psramFound();
  needRedraw = true;
}

void mclExit(){
  mclDown = false;
  if(mclPlaying){ mclPlaying = false; mclSave(); }
  if(mclMp){ mpStop(); mclMp = false; }
  mpPanelHide();
  memset(mclF, 0, sizeof mclF);
  mclFree();
}

static void mclGeom();
static void mclGeomInit(){ mclGeom(); }

static void mclStart(){
  if(!mclReady){ showToast(RPTR("Butuh PSRAM")); return; }
  if(!mclAlloc()){ showToast(RPTR("Memori tidak cukup")); return; }
  mc_gfx_init(mclG);
  if(mclMp || !mclLoad()){
    mc_world_gen(mclW, mclMp ? mpSeed() : ((esp_random() & 0xFFFFu) | 1u));
    mc_spawn(mclW, &mclP);
  }
  if(mclMp) mpStart();
  memset(mclF, 0, sizeof mclF); mclPlaceUntil = 0; mclLookX = mclLookY = 0; mclMapDw = -1;
  mclGeomInit();
  mclPlaying = true; mclLast = millis(); mclSaveAt = mclLast + MCL_AUTOSAVE_MS;
  vibTap();
  needRedraw = true;
}

// ---------------------------------------------------------------- layar peluncur
static int mclPlayY(){ return SCR_H - 88; }
static int mclDetY(){ return SCR_H - 38; }

static void mclDrawLauncher(LGFX_Sprite& s){
  s.fillSprite(T().bg);
  drawStatusBar(s);
  const int L = min(56, (SCR_H - STATUS_H) / 5), p = max(3, L / 7);          // logo blok rumput 7x7 kotak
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
  s.setTextSize(1);
  s.setTextColor(mclReady ? T().subtext : T().danger);
  { const char* t = mclReady ? RPTR("Dunia blok - jalan di ESP32-S3") : RPTR("Butuh PSRAM"); s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, y); s.print(t); }
  y += 18;
  if(SCR_H >= 380){
    static const char* const HINT[4] = {
      "Stik kiri gerak (dorong penuh = lari)",
      "Geser layar untuk melihat sekeliling",
      "Ketuk = taruh   Tahan = hancurkan",
      "Ketuk hotbar = pilih blok (keluar = tersimpan)" };
    s.setTextColor(T().subtext);
    for(int i = 0; i < 4; i++){ s.setCursor(SCR_W / 2 - s.textWidth(HINT[i]) / 2, y); s.print(HINT[i]); y += 14; }
  }
  const int py = mclPlayY(), dy = mclDetY();
  s.fillRoundRect(16, py, SCR_W - 32, MCL_BTN_H, 10, mclReady ? T().accent : T().surface);
  s.setTextSize(2); s.setTextColor(mclReady ? T().bg : T().subtext);
  { const char* t = RPTR("Main"); s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, py + 15); s.print(t); }
  s.fillRoundRect(16, dy, SCR_W / 2 - 20, 30, 8, T().surface);
  s.fillRoundRect(SCR_W / 2 + 4, dy, SCR_W / 2 - 20, 30, 8, T().surface);
  s.setTextSize(1); s.setTextColor(T().text);
  { const char* t = mclSharp ? "Detail: Tajam" : "Detail: Ringan"; s.setCursor(SCR_W / 4 + 6 - s.textWidth(t) / 2, dy + 11); s.print(t); }
  { char t[20]; snprintf(t, sizeof t, "Dunia %d/10", mclSlot); s.setCursor(SCR_W * 3 / 4 - 6 - s.textWidth(t) / 2, dy + 11); s.print(t); }
  drawBack(s); drawToast(s);
}

// ---------------------------------------------------------------- sentuh
static inline bool mclInCirc(int x, int y, int cx, int cy, int r){ const int a = x - cx, b = y - cy; return a * a + b * b <= r * r; }

static void mclSlotTouch(int sl, int x, int y, bool held, bool isNew){
  auto &f = mclF[sl];
  if(!held && !isNew){                                                   // jari lepas
    if(f.role == 2 && !f.moved && !f.breaking && millis() - f.t0 < 300) mclPlaceUntil = millis() + 120;   // ketukan singkat = taruh blok
    f.role = 0;
    return;
  }
  if(isNew){
    f = {};
    f.sx = f.x = f.lx = x; f.sy = f.y = f.ly = y; f.t0 = millis();
    if(x < 56 && y < 44){ f.role = 0; navBack(); return; }               // "<" keluar (dunia disimpan di mcExit)
    const int hx = mclDx0 + 70 * mclDw / 320, hw = 20 * mclDw / 320;     // hotbar: 9 slot, sama dengan yang digambar core
    if(y >= mclDy0 + mclDh - 40 && x >= hx && x < hx + hw * MC_HOT){ mclP.sel = (x - hx) / hw; f.role = 0; return; }
    if(mclInCirc(x, y, MCL_JX, MCL_JY, MCL_JR + 24)) f.role = 1;
    else if(mclInCirc(x, y, MCL_AX, MCL_AY, MCL_AR + 10)) f.role = 3;
    else f.role = 2;
    return;
  }
  f.x = x; f.y = y;
  if(f.role == 2){
    if(abs(x - f.sx) > 8 || abs(y - f.sy) > 8) f.moved = true;
    if(f.moved){ mclLookX += (float)(x - f.lx); mclLookY += (float)(y - f.ly); }
    f.lx = x; f.ly = y;
  }
}

void mclTouch2(int x, int y, bool held, bool isNew){ if(mclPlaying) mclSlotTouch(1, x, y, held, isNew); }

void mclTouch1(int x, int y, bool held, bool isNew){
  if(mclPlaying){ mclSlotTouch(0, x, y, held, isNew); return; }
  // peluncur: aksi dijalankan saat jari dilepas (geser tidak memicu tombol)
  if(isNew){
    if(isBack(x, y)){ mclDown = false; navBack(); return; }
    mclDown = true; mclDX = x; mclDY = y;
    return;
  }
  if(held || !mclDown) return;
  mclDown = false;
  if(mpPanel()){
    if(mpPanelTap(mclDX, mclDY)){
      if(!mclAlloc()){ showToast(RPTR("Memori tidak cukup")); return; }
      if(mpBegin()){ mclMp = true; mpPanelHide(); mclStart(); }
    }
    return;
  }
  if(mclDY >= mclMpY() && mclDY < mclMpY() + 30){ mclReady = psramFound(); if(mclReady) mpPanelShow(); return; }
  if(mclDY >= mclPlayY() && mclDY < mclPlayY() + MCL_BTN_H){ mclStart(); return; }
  if(mclDY >= mclDetY() - 4 && mclDY < mclDetY() + 34){
    if(mclDX < SCR_W / 2) mclSharp = !mclSharp; else mclSlot = mclSlot % 10 + 1;
    { Preferences pr; if(pr.begin("ui", false)){ pr.putInt("mcdet", mclSharp ? 1 : 0); pr.putInt("mcslot", mclSlot); pr.end(); } }
    vibTap(); needRedraw = true;
  }
}

// ---------------------------------------------------------------- gambar frame
// Frame 320x200 (indeks palet) -> layar. Layar lebar (>= 1,3:1) diregangkan penuh seperti versi Luckfox; layar tegak diberi pita hitam.
static void mclGeom(){                    // lokasi frame di layar (juga dipakai sentuhan hotbar, jadi sudah benar sebelum frame pertama)
  const int W = SCR_W, H = SCR_H;
  int dw = W, dh = H;
  if(W * 10 < H * 13){ dh = W * MC_OUT_H / MC_OUT_W; if(dh > H) dh = H; }          // tegak / hampir persegi: jaga rasio
  if(mclMapN > 8 && dw > mclMapN - 8) dw = mclMapN - 8;
  mclDw = dw; mclDh = dh; mclDx0 = (W - dw) / 2; mclDy0 = (H - dh) / 2;
}

static void mclBlit(LGFX_Sprite& s){
  mclGeom();
  const int W = SCR_W, H = SCR_H, dw = mclDw, dh = mclDh;
  if(dw < W || dh < H) s.fillSprite(TFT_BLACK);
  if(mclMapDw != dw){ for(int x = 0; x < dw; x++) mclXmap[x] = (uint16_t)(x * MC_OUT_W / dw); mclMapDw = dw; }
  for(int i = 0; i < 256; i++){ const uint16_t c = mclG->pal565[i]; mclPalBE[i] = (uint16_t)((c >> 8) | (c << 8)); }
  int lastSy = -1;
  for(int y = 0; y < dh; y++){
    const int sy = y * MC_OUT_H / dh;
    if(sy != lastSy){
      const uint8_t* src = mclFb + (size_t)sy * MC_OUT_W;
      for(int x = 0; x < dw; x++) mclRow[x] = mclPalBE[src[mclXmap[x]]];
      lastSy = sy;
    }
    s.pushImage(mclDx0, mclDy0 + y, dw, 1, (const lgfx::swap565_t*)mclRow);
  }
}

static void mclOverlay(LGFX_Sprite& s){
  int kx = 0, ky = 0;
  for(auto &f : mclF) if(f.role == 1){ kx = constrain(f.x - MCL_JX, -30, 30); ky = constrain(f.y - MCL_JY, -30, 30); }
  s.drawCircle(MCL_JX, MCL_JY, MCL_JR, 0xFFFF); s.drawCircle(MCL_JX, MCL_JY, MCL_JR - 1, 0x0000);
  s.fillCircle(MCL_JX + kx, MCL_JY + ky, 20, 0xFFFF); s.drawCircle(MCL_JX + kx, MCL_JY + ky, 20, 0x0000);
  s.drawCircle(MCL_AX, MCL_AY, MCL_AR, 0xFFFF); s.drawCircle(MCL_AX, MCL_AY, MCL_AR - 1, 0x0000);   // lompat: lingkaran + panah atas
  s.fillTriangle(MCL_AX, MCL_AY - 12, MCL_AX - 10, MCL_AY + 6, MCL_AX + 10, MCL_AY + 6, 0xFFFF);
  s.drawLine(20, 11, 12, 21, 0xFFFF); s.drawLine(12, 21, 20, 31, 0xFFFF);                          // "<" keluar
  s.drawLine(21, 11, 13, 21, 0x0000); s.drawLine(13, 21, 21, 31, 0x0000);
}

void mclDraw(LGFX_Sprite& s){
  if(!mclPlaying || !mclW){
    if(mpPanel()){ mpPanelDraw(s); needRedraw = true; return; }
    mclDrawLauncher(s);
    s.fillRoundRect(16, mclMpY(), SCR_W - 32, 30, 8, T().surface);
    s.setTextSize(1); s.setTextColor(T().text); s.setCursor(SCR_W / 2 - s.textWidth(RPTR("Main Bareng")) / 2, mclMpY() + 11); s.print(RPTR("Main Bareng"));
    return;
  }

  const uint32_t now = millis();
  float dt = (now - mclLast) / 1000.0f; mclLast = now;
  if(dt > 0.1f) dt = 0.1f;

  mc_input_t in; memset(&in, 0, sizeof in);
  for(auto &f : mclF){
    if(f.role == 1){
      const float R = (float)(MCL_JR - 6), ox = (float)(f.x - MCL_JX), oy = (float)(f.y - MCL_JY);
      in.side = fabsf(ox) < 8 ? 0.0f : mc_clampf(ox / R, -1.0f, 1.0f);
      in.fwd  = fabsf(oy) < 8 ? 0.0f : mc_clampf(-oy / R, -1.0f, 1.0f);
      if(oy < -R) in.sprint = 1;                                         // dorong penuh ke depan = lari
    } else if(f.role == 2){
      if(!f.moved && now - f.t0 >= 300) f.breaking = true;              // tahan = hancurkan
      if(f.breaking) in.brk = 1;
    } else if(f.role == 3) in.jump = 1;
  }
  if((int32_t)(mclPlaceUntil - now) > 0) in.place = 1;
  in.look_dx = mclLookX * 0.006f; in.look_dy = -mclLookY * 0.006f;       // geser ke bawah = menunduk
  mclLookX = mclLookY = 0;

  mc_update(mclW, &mclP, &in, dt);
  if(mclMp) mpFrame(in.brk || in.place);
  mc_gfx_light(mclG, mclP.tod);
  int hit[3], prv[3];
  const int has = mc_pick(mclW, &mclP, hit, prv);
  mc_render(mclW, mclG, &mclP, mclFb, mclSharp ? 2 : 4, has ? hit[0] : 0, has ? hit[1] : -1, has ? hit[2] : 0);
  mclBlit(s);
  if(mclMp) mpDraw(s, mclDx0, mclDy0, mclDw, mclDh);
  mclOverlay(s);
  drawToast(s);

  if((int32_t)(now - mclSaveAt) >= 0){ mclSave(); mclSaveAt = millis() + MCL_AUTOSAVE_MS; mclLast = millis(); }
  needRedraw = true;      // game: gambar terus
  delay(1);               // beri waktu task idle (watchdog)
}

#if !RP_LFX_LINK
void mcEnter(){ mclEnter(); }
void mcExit(){ mclExit(); }
void drawMc(LGFX_Sprite& s){ mclDraw(s); }
void mcTouch(int x, int y, bool held, bool isNew){ mclTouch1(x, y, held, isNew); }
#endif
void mcTouch2(int x, int y, bool held, bool isNew){ mclTouch2(x, y, held, isNew); }

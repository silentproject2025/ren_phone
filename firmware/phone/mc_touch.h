#pragma once
// MC_TOUCH_V1 -- Minecraft layar penuh 480x320 + kontrol sentuh: joystick kiri (dorong penuh ke depan = lari),
// geser kanan = lihat, ketuk = taruh, tahan = hancurkan, tombol lompat, ketuk hotbar = pilih blok (9 slot, MC_CORE_V2).
// Di-include dari doom_renphone.ino (memakai variabel di sana).
#define MC_JX 76
#define MC_JY (SCR_H - 76)
#define MC_JR 52
#define MC_AX (SCR_W - 56)     // tombol lompat
#define MC_AY (SCR_H - 76)
#define MC_AR 32
static uint8_t mcSlotPick = 0;
static uint32_t mcSlotUntil = 0;     // MC3_V1: ketukan hotbar = pulsa 180 ms (dulu nilai tetap yang tak pernah dikosongkan)
static int32_t mcLookY = 0;
static volatile uint16_t mcTapX = 0, mcTapY = 0; static volatile uint8_t mcTapSeq = 0;   // MC_TOUCHMENU_V1: ketukan terakhir (layar 480x320), seq 1..63
static struct { uint8_t role; int sx, sy, x, y, lx, ly; uint32_t t0; bool moved, breaking; } mcF[2];   // role: 1 joystick, 2 lihat, 3 lompat
static uint32_t mcPlaceUntil = 0;

static inline bool mcFull(){ return emuSys == 4 && doomLfxMode && doomWide(); }

static void mcSlotTouch(int s,int x,int y,bool held,bool isNew){
  auto &f = mcF[s];
  if(!held && !isNew){
    if(f.role == 2 && !f.moved && !f.breaking && millis() - f.t0 < 300){
      mcPlaceUntil = millis() + 120;
      mcTapX = (uint16_t)constrain(f.x, 0, 511); mcTapY = (uint16_t)constrain(f.y, 0, 1023);   // MC_TOUCHMENU_V1: Luckfox memakai ini hanya kalau menu terbuka
      __atomic_store_n(&mcTapSeq, (uint8_t)(mcTapSeq >= 63 ? 1 : mcTapSeq + 1), __ATOMIC_RELEASE);
    }
    f.role = 0; return;
  }
  if(isNew){
    f = {};
    f.sx = f.x = f.lx = x; f.sy = f.y = f.ly = y; f.t0 = millis();
    if(x < 56 && y < 44){ if(doomExitGuard()) navBack(); return; }            // keluar (ketuk 2x)
    if(y < 42 && x >= SCR_W - 90){ if(x < SCR_W - 48) doomRecUntil = millis() + DOOM_EXT_LATCH_MS; else doomShotUntil = millis() + DOOM_EXT_LATCH_MS; return; }   // REC_LFX_V1: REC / FOTO
    const int hx = (SCR_W - 270) / 2;                                          // hotbar 9 slot x 30 px (= 9 x 20 px di frame 320x200)
    if(y >= SCR_H - 40 && x >= hx && x < hx + 270){ mcSlotPick = (x - hx) / 30 + 1; mcSlotUntil = millis() + 180; return; }
    if(doomInCirc(x,y,MC_JX,MC_JY,MC_JR + 24)) f.role = 1;
    else if(doomInCirc(x,y,MC_AX,MC_AY,MC_AR + 10)) f.role = 3;
    else f.role = 2;
    return;
  }
  f.x = x; f.y = y;
  if(f.role == 2){
    if(abs(x - f.sx) > 8 || abs(y - f.sy) > 8) f.moved = true;
    if(f.moved){
      __atomic_fetch_add(&doomMouseAcc, (int32_t)(x - f.lx), __ATOMIC_RELAXED);
      __atomic_fetch_add(&mcLookY, (int32_t)(y - f.ly), __ATOMIC_RELAXED);
    }
    f.lx = x; f.ly = y;
  }
}

static uint16_t mcTouchButtons(){
  uint16_t b = 0;
  const uint32_t now = millis();
  for(auto &f : mcF){
    if(f.role == 1){
      const int ox = f.x - MC_JX, oy = f.y - MC_JY;
      if(oy < -14) b |= BTN_UP;
      if(oy >  14) b |= BTN_DOWN;
      if(ox < -20) b |= BTN_SLEFT;
      if(ox >  20) b |= BTN_SRIGHT;
      if(oy < -(MC_JR - 6)) b |= BTN_RUN;
    } else if(f.role == 2){
      if(!f.moved && now - f.t0 >= 300) f.breaking = true;
      if(f.breaking) b |= BTN_FIRE;
    } else if(f.role == 3) b |= BTN_OK;
  }
  if((int32_t)(mcPlaceUntil - now) > 0) b |= BTN_USE;
  return b;
}

static inline void mcShade(uint16_t &p, bool light){          // piksel panel (byte tertukar)
  uint16_t v = __builtin_bswap16(p);
  v = (v >> 1) & 0x7BEF;
  if(light) v += 0x7BEF;
  p = __builtin_bswap16(v);
}

// Perbesar pita sumber (baris y..y+n dari 320x200) ke layar penuh, tempel kontrol, kirim per 8 baris.
static void mcBlit(const uint8_t* fb, const uint16_t* palx, int y, int n, uint16_t** dmab, int &c){
  const int W = 480, H = 320;                                  // 8 baris x 480 = 3840 piksel = ukuran buffer DMA
  const int y0 = (y * H + VF_H - 1) / VF_H, y1 = ((y + n) * H + VF_H - 1) / VF_H;
  int kx = 0, ky = 0;
  if(mcF[0].role == 1 || mcF[1].role == 1){
    const auto &f = mcF[0].role == 1 ? mcF[0] : mcF[1];
    kx = constrain(f.x - MC_JX, -30, 30); ky = constrain(f.y - MC_JY, -30, 30);
  }
  const bool armed = doomBackArmed();
  for(int top = y0; top < y1; top += 8){
    const int h = min(8, y1 - top);
    uint16_t* o = dmab[c];
    for(int j = 0; j < h; j++, o += W){
      const int dy = top + j;
      const uint8_t* src = fb + (size_t)(dy * VF_H / H) * VF_W;
      for(int x = 0; x < W; x++) o[x] = palx[src[x * 2 / 3]];
      // joystick: cincin + kenop
      if(abs(dy - MC_JY) <= MC_JR) for(int x = MC_JX - MC_JR; x <= MC_JX + MC_JR; x++){
        const int a = x - MC_JX, b = dy - MC_JY, d = a*a + b*b, e = (a-kx)*(a-kx) + (b-ky)*(b-ky);
        if(e <= 22*22) mcShade(o[x], true);
        else if(d <= MC_JR*MC_JR) mcShade(o[x], d >= (MC_JR-3)*(MC_JR-3));
      }
      // lompat: lingkaran + panah atas
      if(abs(dy - MC_AY) <= MC_AR) for(int x = MC_AX - MC_AR; x <= MC_AX + MC_AR; x++){
        const int a = x - MC_AX, b = dy - MC_AY;
        if(a*a + b*b <= MC_AR*MC_AR) mcShade(o[x], b >= -14 && b <= 8 && abs(a) <= (b + 14) * 3 / 4);
      }
      // tombol keluar "<" (merah = ketuk sekali lagi)
      if(dy >= 6 && dy < 36) for(int x = 8; x < 44; x++){
        const bool ar = abs(x - (20 + abs(dy - 21))) < 3 && abs(dy - 21) <= 9;
        if(armed && !ar) o[x] = __builtin_bswap16((uint16_t)0xF800); else mcShade(o[x], ar);
      }
      // REC_LFX_V1: REC (titik putih = siap, kotak putih = sedang merekam) dan FOTO (cincin; hijau sebentar setelah tersimpan) di pojok kanan atas
      if(dy >= 10 && dy < 38) for(int i = 0; i < 2; i++){
        const int cx = i ? W - 26 : W - 70, cy = 24, b = dy - cy; if(abs(b) > 14) continue;
        const bool ok = i && (int32_t)(doomShotOkUntil - millis()) > 0;
        for(int x = cx - 14; x <= cx + 14; x++){
          const int a = x - cx, d = a*a + b*b; if(d > 14*14) continue;
          if(!i){ o[x] = __builtin_bswap16((uint16_t)(doomLfxRecOn ? 0xF800 : 0x7800)); if(doomLfxRecOn ? (abs(a) <= 4 && abs(b) <= 4) : d <= 25) o[x] = 0xFFFF; }
          else { if(ok) o[x] = __builtin_bswap16((uint16_t)0x07E0); else mcShade(o[x], false); if(d >= 25 && d <= 49) o[x] = 0xFFFF; }
        }
      }
    }
    display.waitDMA();
    display.pushImageDMA(0, top, W, h, (const lgfx::swap565_t*)dmab[c]);
    c ^= 1;
  }
}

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
static uint8_t mcView = 0;           // MC_VIEW_V1: 0 = penuh, 1 = selang-seling, 2 = kecil 320x200
#define MC_KX 80                     // posisi frame di mode kecil
#define MC_KY 60
#define MC_LX 40                     // MC_LEBAR_V1: mode 3 = frame 400x250 di tengah
#define MC_LY 35
static uint8_t mcSlotPick = 0;
static uint32_t mcSlotUntil = 0;     // MC3_V1: ketukan hotbar = pulsa 180 ms (dulu nilai tetap yang tak pernah dikosongkan)
static int32_t mcLookY = 0;
static volatile uint16_t mcTapX = 0, mcTapY = 0; static volatile uint8_t mcTapSeq = 0;   // MC_TOUCHMENU_V1: ketukan terakhir (layar 480x320), seq 1..63
static struct { uint8_t role; int sx, sy, x, y, lx, ly; uint32_t t0; bool moved, breaking; } mcF[2];   // role: 1 joystick, 2 lihat, 3 lompat
static uint32_t mcPlaceUntil = 0;

static inline bool mcFull(){ return emuSys == 4 && doomLfxMode && doomWide(); }

static int32_t mcZoomMs = 0;     // VIEWER_ZOOM_V2: sisa zoom (ms), + dekat, - jauh
static bool mcBersihOn = false;   // VIEWER_BERSIH_V1: diisi gpuLaunch()
static inline bool mcBersih(){ return mcBersihOn && agpuRun; }
// VIEWER_WARNA_V1: 0 = warna asli model
#define MC_WARNA_N 8
static uint8_t mcWarna = 0;
static void mcWarnaMuat(){ Preferences p; if(p.begin("ui", true)){ mcWarna = p.getUChar("sgwarna", 0) % MC_WARNA_N; p.end(); } }
static void mcWarnaLanjut(){
  mcWarna = (mcWarna + 1) % MC_WARNA_N;
  Preferences p; if(p.begin("ui", false)){ p.putUChar("sgwarna", mcWarna); p.end(); }
}
// k = indeks palet: 0..219 bahan model, 242..255 tepi halus. Lantai dan latar tidak diubah.
static inline uint16_t mcWarnai(int k, uint16_t v){
  static const uint8_t W[MC_WARNA_N][3] = { {0,0,0}, {235,235,235}, {255,60,60}, {60,220,90}, {70,140,255}, {255,215,40}, {180,100,255}, {40,220,230} };
  if(!mcBersih() || !mcWarna || (k >= 220 && k < 242)) return v;
  const int r = (v >> 11) << 3, g = ((v >> 5) & 63) << 2, b = (v & 31) << 3;
  const int t = max(r, max(g, b));   // terang asli dipertahankan
  return (uint16_t)((((W[mcWarna][0] * t / 255) >> 3) << 11) | (((W[mcWarna][1] * t / 255) >> 2) << 5) | ((W[mcWarna][2] * t / 255) >> 3));
}

// VIEWER_HUD_V1: bilah 11 kotak 36x34 di x 72..468, y 46..80 (8 warna, model <, model >, AA)
static uint32_t mcHudSampai = 0, mcHudPulsa = 0;
static uint16_t mcHudBtn = 0;
static inline bool mcHudBuka(){ return mcBersih() && (int32_t)(mcHudSampai - millis()) > 0; }
static inline uint32_t mcHudSig(){ return mcBersih() ? ((mcHudBuka() ? 1u << 19 : 0) | ((uint32_t)mcWarna << 20)) : 0; }
static inline uint16_t mcHudWarna(int i){   // warna bulatan, byte sudah dibalik utk panel
  static const uint16_t C[MC_WARNA_N] = { 0xFD06, 0xEF5D, 0xF9E7, 0x3EEB, 0x447F, 0xFEA5, 0xB33F, 0x2EFC };
  return __builtin_bswap16(C[i]);
}
// VIEWER_HUD_V2: campur warna (RGB565 biasa) ke piksel panel, alpha 0..256
static inline void mcMix(uint16_t &p, uint16_t c, int al){
  if(al <= 0) return;
  const uint16_t v = __builtin_bswap16(p);
  const int r = v >> 11, g = (v >> 5) & 63, b = v & 31;
  const int nr = r + ((((c >> 11) - r) * al) >> 8), ng = g + (((((c >> 5) & 63) - g) * al) >> 8), nb = b + ((((c & 31) - b) * al) >> 8);
  p = __builtin_bswap16((uint16_t)((nr << 11) | (ng << 5) | nb));
}
// cakupan 0..1 kotak bersudut tumpul (tepi halus); dx, dy = jarak dari pusat
static inline float mcKotak(float dx, float dy, float hw, float hh, float r){
  const float qx = fabsf(dx) - (hw - r), qy = fabsf(dy) - (hh - r);
  const float d = (qx > 0 && qy > 0 ? sqrtf(qx*qx + qy*qy) : max(qx, qy)) - r;
  return d <= -0.5f ? 1.0f : d >= 0.5f ? 0.0f : 0.5f - d;
}
static void mcHudGambar(int dy, int xa, int xb, uint16_t* o){
  const uint16_t HITAM = 0x0000, TERANG = 0xDEFB, GARIS = 0x4208;
  const float y = dy + 0.5f;
  if(dy >= 8 && dy < 36) for(int x = max(438, xa); x < min(474, xb); x++){   // tombol: ikon pengatur
    const float px = x + 0.5f - 456, py = y - 22;
    const float luar = mcKotak(px, py, 17, 13, 7);
    if(luar <= 0) continue;
    uint16_t &p = o[x - xa];
    mcMix(p, GARIS, (int)(luar * 230));
    mcMix(p, HITAM, (int)(mcKotak(px, py, 16, 12, 6) * 225));
    static const int8_t KY[3] = { -5, 0, 5 }, KX[3] = { 3, -4, 1 };
    for(int i = 0; i < 3; i++){
      mcMix(p, TERANG, (int)(mcKotak(px, py - KY[i], 9, 0.75f, 0.5f) * 170));
      mcMix(p, TERANG, (int)(mcKotak(px - KX[i], py - KY[i], 2, 2.5f, 1) * 256));
    }
  }
  if(!mcHudBuka() || dy < 46 || dy >= 80) return;
  static const uint8_t A[7] = { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 };
  for(int x = max(72, xa); x < min(468, xb); x++){
    const float px = x + 0.5f - 270, py = y - 63;
    const float luar = mcKotak(px, py, 198, 17, 9);
    if(luar <= 0) continue;
    uint16_t &p = o[x - xa];
    mcMix(p, GARIS, (int)(luar * 230));
    mcMix(p, HITAM, (int)(mcKotak(px, py, 197, 16, 8) * 225));
    const int i = (x - 72) / 36, a = (x - 72) % 36 - 18, b = dy - 63;
    if(i == MC_WARNA_N && a == -18 && abs(b) <= 9) mcMix(p, GARIS, 256);   // pemisah warna | tombol
    if(i < MC_WARNA_N){
      mcMix(p, __builtin_bswap16(mcHudWarna(i)), (int)(mcKotak(a + 0.5f, py - (i == mcWarna ? -2 : 0), 8, 8, 4) * 256));
      if(i == mcWarna) mcMix(p, TERANG, (int)(mcKotak(a + 0.5f, py - 11, 6, 1.25f, 1) * 256));
    } else if(i < 10){
      const int u = i == 8 ? a : -a;
      if(abs(b) <= 7){ const int e = abs(u - (abs(b) - 3)); mcMix(p, TERANG, e == 0 ? 256 : e == 1 ? 140 : 0); }
    } else {
      const int gx = a + 11, gy = b + 7;   // "AA"
      if(gx >= 0 && gx < 22 && gy >= 0 && gy < 14 && gx % 12 < 10 && (A[gy / 2] & (0x10 >> ((gx % 12) / 2)))) mcMix(p, TERANG, 256);
    }
  }
}
// true = ketukan dipakai HUD
static bool mcHudSentuh(int x, int y){
  if(x >= 432 && y < 44){ mcHudSampai = mcHudBuka() ? 0 : millis() + 4000; return true; }
  if(!mcHudBuka() || y < 44 || y >= 84 || x < 72 || x >= 468) return false;
  const int i = (x - 72) / 36;
  if(i < MC_WARNA_N){
    mcWarna = i;
    Preferences p; if(p.begin("ui", false)){ p.putUChar("sgwarna", mcWarna); p.end(); }
  } else {
    mcHudBtn = i == 8 ? BTN_USE : i == 9 ? BTN_FIRE : BTN_OK;
    mcHudPulsa = millis() + 150;
  }
  mcHudSampai = millis() + 4000;
  return true;
}

static void mcSlotTouch(int s,int x,int y,bool held,bool isNew){
  auto &f = mcF[s];
  if(!held && !isNew){
    if(f.role == 2 && !f.moved && !f.breaking && millis() - f.t0 < 300){
      mcPlaceUntil = millis() + 120;
      mcTapX = (uint16_t)constrain(mcView == 2 ? (f.x - MC_KX) * 3 / 2 : mcView == 3 ? (f.x - MC_LX) * 6 / 5 : f.x, 0, 511); mcTapY = (uint16_t)constrain(mcView == 2 ? (f.y - MC_KY) * 8 / 5 : mcView == 3 ? (f.y - MC_LY) * 32 / 25 : f.y, 0, 1023);   // MC_TOUCHMENU_V1: Luckfox memakai ini hanya kalau menu terbuka
      __atomic_store_n(&mcTapSeq, (uint8_t)(mcTapSeq >= 63 ? 1 : mcTapSeq + 1), __ATOMIC_RELEASE);
    }
    f.role = 0; return;
  }
  if(isNew){
    f = {};
    f.sx = f.x = f.lx = x; f.sy = f.y = f.ly = y; f.t0 = millis();
    if(x < 56 && y < 44){ if(doomExitGuard()) navBack(); return; }            // keluar (ketuk 2x)
    if(mcBersih() && mcHudSentuh(x, y)){ f.role = 0; return; }   // VIEWER_HUD_V1
    if(mcBersih()){ f.role = x >= SCR_W - 90 ? 4 : 2; mcZoomMs = 0; return; }   // VIEWER_BERSIH_V1
    if(y < 42 && x >= SCR_W - 90){ if(x < SCR_W - 48) doomRecUntil = millis() + DOOM_EXT_LATCH_MS; else doomShotUntil = millis() + DOOM_EXT_LATCH_MS; return; }   // REC_LFX_V1: REC / FOTO
    const int hx = (SCR_W - 270) / 2;                                          // hotbar 9 slot x 30 px (= 9 x 20 px di frame 320x200)
    if(mcView != 2 && mcView != 3 && y >= SCR_H - 40 && x >= hx && x < hx + 270){ mcSlotPick = (x - hx) / 30 + 1; mcSlotUntil = millis() + 180; return; }
    if(mcView == 3 && y >= MC_LY + 219 && y < MC_LY + 250 && x >= MC_LX + 88 && x < MC_LX + 313){ mcSlotPick = (x - MC_LX - 88) * 2 / 45 + 1; mcSlotUntil = millis() + 180; return; }
    if(mcView == 2 && y >= MC_KY + 175 && y < MC_KY + 200 && x >= MC_KX + 70 && x < MC_KX + 250){ mcSlotPick = (x - MC_KX - 70) / 20 + 1; mcSlotUntil = millis() + 180; return; }
    if(doomInCirc(x,y,MC_JX,MC_JY,MC_JR + 24)) f.role = 1;
    else if(doomInCirc(x,y,MC_AX,MC_AY,MC_AR + 10)) f.role = 3;
    else f.role = 2;
    return;
  }
  f.x = x; f.y = y;
  if(f.role == 4 && !f.moved){
    if(abs(y - f.sy) <= 8) return;   // VIEWER_WARNA_V1: masih dianggap ketukan
    f.moved = true;
  }
  if(f.role == 4){   // VIEWER_ZOOM_V2: 1 px = 10 ms, geser 200 px = seluruh rentang zoom
    mcZoomMs = constrain(mcZoomMs + (int32_t)(f.ly - y) * 10, -2000, 2000);
    f.ly = y; return;
  }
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
  {   // VIEWER_ZOOM_V2: kirim maju/mundur selama jatah zoom belum habis
    static uint32_t lalu = 0;
    const int32_t dt = (int32_t)min(now - lalu, (uint32_t)50); lalu = now;
    if(!mcBersih()) mcZoomMs = 0;
    else if(mcZoomMs > 0){ b |= BTN_UP;   mcZoomMs = max((int32_t)0, (int32_t)(mcZoomMs - dt)); }
    else if(mcZoomMs < 0){ b |= BTN_DOWN; mcZoomMs = min((int32_t)0, (int32_t)(mcZoomMs + dt)); }
  }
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
  if(mcBersih() && (int32_t)(mcHudPulsa - now) > 0) b |= mcHudBtn;   // VIEWER_HUD_V1
  return b;
}

static inline void mcShade(uint16_t &p, bool light){          // piksel panel (byte tertukar)
  uint16_t v = __builtin_bswap16(p);
  v = (v >> 1) & 0x7BEF;
  if(light) v += 0x7BEF;
  p = __builtin_bswap16(v);
}

static uint8_t* mcPrev = nullptr;    // MC_HALUS_V1: salinan frame sebelumnya (64000 byte, PSRAM)

// AGPU_HD_V1: salinan frame 480x320 (PSRAM), dipakai tampilan Penuh di AGPU.
static uint8_t* sgHdFb = nullptr;
static bool sgHdCap = false, sgHdOn = false, sgHdPal = false;

// MC_VIEW_V1: susun piksel layar baris dy, kolom [xa, xb) ke o[0..xb-xa), lalu tempel kontrol.
static void mcCompose(const uint8_t* fb, const uint16_t* palx, int dy, int xa, int xb, uint16_t* o){
  const int W = 480, H = 320;
  if(sgHdOn){   // AGPU_HD_V1: 1:1, tanpa skala
    const uint8_t* src = fb + (size_t)dy * W;
    for(int x = xa; x < xb; x++) o[x - xa] = palx[src[x]];
  } else if(mcView == 3){
    const bool in = dy >= MC_LY && dy < MC_LY + 250;
    const uint8_t* src = in ? fb + (size_t)((dy - MC_LY) * 4 / 5) * VF_W : nullptr;
    for(int x = xa; x < xb; x++) o[x - xa] = (in && x >= MC_LX && x < MC_LX + 400) ? palx[src[(x - MC_LX) * 4 / 5]] : 0;
  } else if(mcView == 2){
    const bool in = dy >= MC_KY && dy < MC_KY + VF_H;
    const uint8_t* src = in ? fb + (size_t)(dy - MC_KY) * VF_W : nullptr;
    for(int x = xa; x < xb; x++) o[x - xa] = (in && x >= MC_KX && x < MC_KX + VF_W) ? palx[src[x - MC_KX]] : 0;
  } else {
    const uint8_t* src = fb + (size_t)(dy * VF_H / H) * VF_W;
    if(mcView == 4 && mcPrev){
      const uint8_t* old = mcPrev + (src - fb);
      for(int x = xa; x < xb; x++){
        const int i = x * 2 / 3; uint16_t p = palx[src[i]];
        if(old[i] != src[i]){   // rata-rata RGB565 (palx tersimpan terbalik byte-nya)
          const uint16_t a = __builtin_bswap16(p), b = __builtin_bswap16(palx[old[i]]);
          p = __builtin_bswap16((uint16_t)(((a & 0xF7DE) >> 1) + ((b & 0xF7DE) >> 1)));
        }
        o[x - xa] = p;
      }
    } else for(int x = xa; x < xb; x++) o[x - xa] = palx[src[x * 2 / 3]];
  }
  int kx = 0, ky = 0;
  if(mcF[0].role == 1 || mcF[1].role == 1){
    const auto &f = mcF[0].role == 1 ? mcF[0] : mcF[1];
    kx = constrain(f.x - MC_JX, -30, 30); ky = constrain(f.y - MC_JY, -30, 30);
  }
  // joystick: cincin + kenop
  if(!mcBersih() && abs(dy - MC_JY) <= MC_JR) for(int x = max(MC_JX - MC_JR, xa); x <= min(MC_JX + MC_JR, xb - 1); x++){
    const int a = x - MC_JX, b = dy - MC_JY, d = a*a + b*b, e = (a-kx)*(a-kx) + (b-ky)*(b-ky);
    if(e <= 22*22) mcShade(o[x - xa], true);
    else if(d <= MC_JR*MC_JR) mcShade(o[x - xa], d >= (MC_JR-3)*(MC_JR-3));
  }
  // lompat: lingkaran + panah atas
  if(!mcBersih() && abs(dy - MC_AY) <= MC_AR) for(int x = max(MC_AX - MC_AR, xa); x <= min(MC_AX + MC_AR, xb - 1); x++){
    const int a = x - MC_AX, b = dy - MC_AY;
    if(a*a + b*b <= MC_AR*MC_AR) mcShade(o[x - xa], (b >= -14 && b <= 8 && abs(a) <= (b + 14) * 3 / 4) || ((mcView == 2 || mcView == 3) && a*a + b*b >= (MC_AR-3)*(MC_AR-3)));
  }
  // tombol keluar "<" (merah = ketuk sekali lagi)
  if(dy >= 6 && dy < 36 && (!mcBersih() || doomBackArmed())){
    const bool armed = doomBackArmed();
    for(int x = max(8, xa); x < min(44, xb); x++){
      const bool ar = abs(x - (20 + abs(dy - 21))) < 3 && abs(dy - 21) <= 9;
      if(armed && !ar) o[x - xa] = __builtin_bswap16((uint16_t)0xF800); else mcShade(o[x - xa], ar);
    }
  }
  // REC_LFX_V1: REC dan FOTO di pojok kanan atas
  if(!mcBersih() && dy >= 10 && dy < 38) for(int i = 0; i < 2; i++){
    const int cx = i ? W - 26 : W - 70, b = dy - 24; if(abs(b) > 14) continue;
    const bool ok = i && (int32_t)(doomShotOkUntil - millis()) > 0;
    for(int x = max(cx - 14, xa); x <= min(cx + 14, xb - 1); x++){
      const int a = x - cx, d = a*a + b*b; if(d > 14*14) continue;
      uint16_t &p = o[x - xa];
      if(!i){ p = __builtin_bswap16((uint16_t)(doomLfxRecOn ? 0xF800 : 0x7800)); if(doomLfxRecOn ? (abs(a) <= 4 && abs(b) <= 4) : d <= 25) p = 0xFFFF; }
      else { if(ok) p = __builtin_bswap16((uint16_t)0x07E0); else mcShade(p, false); if(d >= 25 && d <= 49) p = 0xFFFF; }
    }
  }
  if(mcBersih()) mcHudGambar(dy, xa, xb, o);   // VIEWER_HUD_V1
}

// Kirim kotak layar (x, y, w, h), maks 3840 piksel per transaksi DMA.
static void mcRect(const uint8_t* fb, const uint16_t* palx, int x, int y, int w, int h, uint16_t** dmab, int &c){
  const int step = 3840 / w;
  for(int top = y; top < y + h; top += step){
    const int n = min(step, y + h - top);
    for(int j = 0; j < n; j++) mcCompose(fb, palx, top + j, x, x + w, dmab[c] + j * w);
    display.waitDMA();
    display.pushImageDMA(x, top, w, n, (const lgfx::swap565_t*)dmab[c]);
    c ^= 1;
  }
}

static bool mcViewFresh = true;
static uint8_t mcField = 0;
static uint32_t mcPend2 = 0;
static uint32_t mcPend = 0, mcSig = 0xFFFFFFFFu;
static void mcViewReset(){ mcViewFresh = true; sgHdOn = false; }

// Satu frame: mask = blok yang baru diterima (blok terakhir selalu ikut, jadi fungsi ini jalan tiap frame).
// AGPU_DIRTY_V1: bandingkan dengan isi layar (sgPrev), kirim hanya kolom yang berubah per blok.
static uint8_t* sgPrev = nullptr;
static EXT_RAM_BSS_ATTR uint16_t sgPal[256];
static bool sgValid = false;
static bool agpuDrawDirty(const uint8_t* fb, const uint16_t* palx, uint16_t** dmab, int &c){
  if(!sgPrev) sgPrev = (uint8_t*)ps_malloc(VF_W * VF_H);
  if(!sgPrev) return false;
  const bool all = !sgValid || memcmp(sgPal, palx, sizeof sgPal) != 0;
  for(int i = 0; i < VF_PKTS; i++){
    const int y = i * VF_LINES, n = min((int)VF_LINES, VF_H - y);
    int l = all ? 0 : VF_W, r = all ? VF_W - 1 : -1;
    if(!all) for(int row = y; row < y + n; row++){
      const uint8_t* a = fb + (size_t)row * VF_W;
      const uint8_t* b = sgPrev + (size_t)row * VF_W;
      for(int x = 0; x < l; x++) if(a[x] != b[x]){ l = x; break; }
      for(int x = VF_W - 1; x > r; x--) if(a[x] != b[x]){ r = x; break; }
    }
    if(r < l) continue;
    memcpy(sgPrev + (size_t)y * VF_W, fb + (size_t)y * VF_W, (size_t)n * VF_W);
    if(mcView == 0){
      const int x0 = ((l * 3 + 1) / 2) & ~1, x1 = min(480, (((r + 1) * 3 + 1) / 2 + 1) & ~1);
      const int y0 = (y * 320 + VF_H - 1) / VF_H, y1 = ((y + n) * 320 + VF_H - 1) / VF_H;
      mcRect(fb, palx, x0, y0, x1 - x0, y1 - y0, dmab, c);
    } else if(mcView == 2){
      const int x0 = l & ~1, x1 = (r + 2) & ~1;
      mcRect(fb, palx, MC_KX + x0, MC_KY + y, x1 - x0, n, dmab, c);
    } else {
      const int x0 = ((l * 5 + 3) / 4) & ~1, x1 = min(400, (((r + 1) * 5 + 3) / 4 + 1) & ~1);
      const int l0 = (y * 5 + 3) / 4, l1 = ((y + n) * 5 + 3) / 4;
      mcRect(fb, palx, MC_LX + x0, MC_LY + l0, x1 - x0, l1 - l0, dmab, c);
    }
  }
  memcpy(sgPal, palx, sizeof sgPal);
  sgValid = true;
  // tombol sentuh: gambar ulang hanya kalau tampilannya berubah
  int kx = 0, ky = 0;
  for(auto &f : mcF) if(f.role == 1){ kx = constrain(f.x - MC_JX, -30, 30); ky = constrain(f.y - MC_JY, -30, 30); break; }
  const uint32_t sig = (uint32_t)(kx + 30) | ((uint32_t)(ky + 30) << 8) | (doomBackArmed() ? 1u << 16 : 0)
                     | (doomLfxRecOn ? 1u << 17 : 0) | ((int32_t)(doomShotOkUntil - millis()) > 0 ? 1u << 18 : 0) | mcHudSig();
  if(sig != mcSig){
    mcSig = sig;
    mcRect(fb, palx, MC_JX - MC_JR, MC_JY - MC_JR, 2 * MC_JR + 1, 2 * MC_JR + 1, dmab, c);
    mcRect(fb, palx, MC_AX - MC_AR, MC_AY - MC_AR, 2 * MC_AR + 1, 2 * MC_AR + 1, dmab, c);
    mcRect(fb, palx, 8, 6, 36, 30, dmab, c);
    if(mcBersih()) mcRect(fb, palx, 64, 6, 416, 76, dmab, c);
    mcRect(fb, palx, 480 - 84, 10, 72, 29, dmab, c);
  }
  return true;
}

static void mcDrawFrame(const uint8_t* fb, const uint16_t* palx, uint32_t mask, uint16_t** dmab, int &c){
  if(sgHdOn){ sgHdOn = false; mcViewFresh = true; }   // AGPU_HD_V1
  if(mcViewFresh){
    mcViewFresh = false; mcPend = 0; mcPend2 = 0; sgValid = false;
    if(mcView == 4){ if(!mcPrev) mcPrev = (uint8_t*)ps_malloc(VF_W * VF_H); if(mcPrev) memcpy(mcPrev, fb, VF_W * VF_H); } mcSig = 0xFFFFFFFFu;
    display.waitDMA(); display.fillScreen(TFT_BLACK);
  }
  if(agpuRun && !sgDirtyOff && (mcView == 0 || mcView == 2 || mcView == 3) && agpuDrawDirty(fb, palx, dmab, c)) return;   // AGPU_DIRTY_V1
  uint32_t draw = mask;
  if(mcView == 4){       // butuh satu giliran ekstra supaya baris campuran ikut bersih saat diam
    mcField ^= 1;
    draw |= mcPend | mcPend2;
    mcPend2 = mcPend & ~mask;
    mcPend = mask;
  }
  if(mcView == 1){
    mcField ^= 1;
    draw |= mcPend;      // blok yang baru tergambar separuh: lengkapi walau Luckfox tidak mengirimnya lagi
    mcPend = mask;
  }
  for(int i = 0; i < VF_PKTS; i++){
    if(!(draw & (1u << i))) continue;
    const int y = i * VF_LINES, n = min((int)VF_LINES, VF_H - y);
    if(mcView == 3){ const int l0 = (y * 5 + 3) / 4, l1 = ((y + n) * 5 + 3) / 4; mcRect(fb, palx, MC_LX, MC_LY + l0, 400, l1 - l0, dmab, c); continue; }
    if(mcView == 2){ mcRect(fb, palx, MC_KX, MC_KY + y, VF_W, n, dmab, c); continue; }
    const int y0 = (y * 320 + VF_H - 1) / VF_H, y1 = ((y + n) * 320 + VF_H - 1) / VF_H;
    if(mcView == 0){ mcRect(fb, palx, 0, y0, 480, y1 - y0, dmab, c); continue; }
    for(int dy = y0 + ((y0 ^ mcField) & 1); dy < y1; dy += 2) mcRect(fb, palx, 0, dy, 480, 1, dmab, c);
  }
  if(mcView == 4 && mcPrev) for(int i = 0; i < VF_PKTS; i++){
    if(!(mask & (1u << i))) continue;
    const int y = i * VF_LINES, n = min((int)VF_LINES, VF_H - y);
    memcpy(mcPrev + (size_t)y * VF_W, fb + (size_t)y * VF_W, (size_t)n * VF_W);
  }
  if(mcView == 2 || mcView == 3){       // kontrol di bingkai hitam: gambar ulang hanya kalau berubah
    int kx = 0, ky = 0;
    for(auto &f : mcF) if(f.role == 1){ kx = constrain(f.x - MC_JX, -30, 30); ky = constrain(f.y - MC_JY, -30, 30); break; }
    const uint32_t sig = (uint32_t)(kx + 30) | ((uint32_t)(ky + 30) << 8) | (doomBackArmed() ? 1u << 16 : 0)
                       | (doomLfxRecOn ? 1u << 17 : 0) | ((int32_t)(doomShotOkUntil - millis()) > 0 ? 1u << 18 : 0) | mcHudSig();
    if(sig != mcSig){
      mcSig = sig;
      mcRect(fb, palx, MC_JX - MC_JR, MC_JY - MC_JR, 2 * MC_JR + 1, 2 * MC_JR + 1, dmab, c);
      mcRect(fb, palx, MC_AX - MC_AR, MC_AY - MC_AR, 2 * MC_AR + 1, 2 * MC_AR + 1, dmab, c);
      mcRect(fb, palx, 8, 6, 36, 30, dmab, c);
      if(mcBersih()) mcRect(fb, palx, 64, 6, 416, 76, dmab, c);
      mcRect(fb, palx, 480 - 84, 10, 72, 29, dmab, c);
    }
  }
}

// AGPU_HD_V1: satu paket 'G' (baris penuh / palet) atau 'K' (kotak). true = penutup frame (paket palet).
// AGPU_DUAL_V1: kotak berubah dikumpulkan per pita 8 baris selama satu frame, digambar saat frame lengkap.
#define SG_BANDS (VFH_H / 8)
uint8_t* sgHdShow = nullptr;                       // salinan yang dibaca core gambar (tanpa tearing antar-frame)
static int16_t sgL[SG_BANDS], sgR[SG_BANDS];       // frame yang sedang diterima (R = 0 berarti kosong)
static int16_t sgJL[SG_BANDS], sgJR[SG_BANDS];     // pekerjaan yang sedang digambar
static bool sgJFull, sgJBtn;
static void sgHdCopy(int x, int y, int w, int h){   // AGPU_DUAL_V2: salin satu kotak saja ke buffer gambar
  for(int row = y; row < y + h; row++) memcpy(sgHdShow + (size_t)row * VFH_W + x, sgHdFb + (size_t)row * VFH_W + x, w);
}
static void sgHdDrawJob(const uint8_t* fb, const uint16_t* palx, uint16_t** dmab, int &c){
  if(sgJFull){ mcRect(fb, palx, 0, 0, VFH_W, VFH_H, dmab, c); return; }
  for(int b = 0; b < SG_BANDS; b++) if(sgJR[b]) mcRect(fb, palx, sgJL[b], b * 8, sgJR[b] - sgJL[b], 8, dmab, c);
  if(sgJBtn){
    mcRect(fb, palx, MC_JX - MC_JR, MC_JY - MC_JR, 2 * MC_JR + 1, 2 * MC_JR + 1, dmab, c);
    mcRect(fb, palx, MC_AX - MC_AR, MC_AY - MC_AR, 2 * MC_AR + 1, 2 * MC_AR + 1, dmab, c);
    mcRect(fb, palx, 8, 6, 36, 30, dmab, c);
    if(mcBersih()) mcRect(fb, palx, 64, 6, 416, 76, dmab, c);
    mcRect(fb, palx, VFH_W - 84, 10, 72, 29, dmab, c);
  }
}
#include "aqc.h"   // AGPU_AQC_V2
#include "aqct.h"  // CODEC_PILIH
static bool sgHdPacket(const uint8_t* p, uint16_t len, bool rect, bool rle, bool aqc, bool turbo, uint16_t* pal, uint16_t* palx, bool swapRB, uint16_t** dmab, int &c){
  if(!sgHdFb || len < VF_HDR) return false;
  const int y = sl_get16(p + 4), n = sl_get16(p + 6);
  const bool isPal = !rect && y == VFH_H && n == 0 && len == VF_HDR + 512;
  int x = 0, w = VFH_W, hdr = VF_HDR;
  if(rect){   // AGPU_RECT_V1
    if(len < VFR_HDR) return false;
    x = sl_get16(p + 8); w = sl_get16(p + 10); hdr = VFR_HDR;
    if(w <= 0 || x + w > VFH_W || n <= 0 || y + n > VFH_H || (turbo && ((x | w) & 3)) || (!rle && !aqc && !turbo && len != VFR_HDR + n * w)) return false;
  } else if(!isPal && (n <= 0 || n > VFH_LINES || y + n > VFH_H || len != VF_HDR + n * VFH_W)) return false;
  if(!sgHdOn){
    sgHdOn = true; sgHdPal = false; sgValid = false; vdWait(); memset(sgHdFb, 0, (size_t)VFH_W * VFH_H); memset(sgR, 0, sizeof sgR);
    if(sgHdShow) memset(sgHdShow, 0, (size_t)VFH_W * VFH_H);
    if(mcViewFresh){ mcViewFresh = false; display.waitDMA(); display.fillScreen(TFT_BLACK); }
  }
  if(!isPal){   // kirim ke layar hanya kolom yang berubah
    int at = hdr;   // AGPU_RLE_V1
    static uint8_t line[VFH_W];
    for(int row = 0; row < n; row++){
      const uint8_t* a = p + hdr + (size_t)row * w;
      if(aqc || turbo){   // AGPU_AQC_V1: DIAM = isi lama, ATAS = baris sebelumnya di paket ini
        const uint8_t* old = sgHdFb + (size_t)(y + row) * VFH_W + x;
        memcpy(line, old, w);
        const int used = turbo ? aqct_dec_row(p + at, len - at, line, row ? old - VFH_W : nullptr, w)
                               : aqc_dec_row(p + at, len - at, line, row ? old - VFH_W : nullptr, w);
        if(used < 0) return false;   // paket rusak: buang
        at += used; a = line;
      } else if(rle){
        int k = 0;
        while(k < w){
          if(at + 2 > len || !p[at] || k + p[at] > w) return false;   // paket rusak: buang
          memset(line + k, p[at + 1], p[at]); k += p[at]; at += 2;
        }
        a = line;
      }
      uint8_t* d = sgHdFb + (size_t)(y + row) * VFH_W + x;
      if(!memcmp(a, d, w)) continue;   // baris diam: lewati cepat
      int l = 0, r = w - 1;
      while(a[l] == d[l]) l++;
      while(a[r] == d[r]) r--;
      memcpy(d, a, w);
      const int bd = (y + row) / 8, x0 = (x + l) & ~1, x1 = (x + r + 2) & ~1;
      if(!sgR[bd]){ sgL[bd] = x0; sgR[bd] = x1; }
      else { if(x0 < sgL[bd]) sgL[bd] = x0; if(x1 > sgR[bd]) sgR[bd] = x1; }
    }
    return false;
  }
  bool changed = !sgHdPal;
  for(int k = 0; k < 256; k++){
    uint16_t v = sl_get16(p + VF_HDR + k * 2);
    pal[k] = v;
    if(swapRB) v = (uint16_t)(((v & 0x1F) << 11) | (v & 0x07E0) | (v >> 11));
    v = __builtin_bswap16(mcWarnai(k, v));   // VIEWER_WARNA_V1
    if(palx[k] != v){ palx[k] = v; changed = true; }
  }
  sgHdPal = true;
  int kx = 0, ky = 0;
  for(auto &f : mcF) if(f.role == 1){ kx = constrain(f.x - MC_JX, -30, 30); ky = constrain(f.y - MC_JY, -30, 30); break; }
  const uint32_t sig = (uint32_t)(kx + 30) | ((uint32_t)(ky + 30) << 8) | (doomBackArmed() ? 1u << 16 : 0)
                     | (doomLfxRecOn ? 1u << 17 : 0) | ((int32_t)(doomShotOkUntil - millis()) > 0 ? 1u << 18 : 0) | mcHudSig();
  const bool btn = sig != mcSig;
  mcSig = sig;
  if(sgHdShow){ vdWait(); }   // gambar frame sebelumnya harus selesai sebelum pekerjaan diganti
  sgJFull = changed; sgJBtn = btn;
  memcpy(sgJL, sgL, sizeof sgJL); memcpy(sgJR, sgR, sizeof sgJR); memset(sgR, 0, sizeof sgR);
  if(!sgHdShow){ const uint32_t d0 = micros(); sgHdDrawJob(sgHdFb, palx, dmab, c); const uint32_t d = micros() - d0; sgLcdUs = d; return true; }
  // salin hanya daerah yang akan digambar
  if(changed) memcpy(sgHdShow, sgHdFb, (size_t)VFH_W * VFH_H);
  else {
    for(int bd = 0; bd < SG_BANDS; bd++) if(sgJR[bd]) sgHdCopy(sgJL[bd], bd * 8, sgJR[bd] - sgJL[bd], 8);
    if(btn){   // stik digerakkan: cukup salin kotak tombol, bukan seluruh 150 KB
      sgHdCopy(MC_JX - MC_JR, MC_JY - MC_JR, 2 * MC_JR + 1, 2 * MC_JR + 1);
      sgHdCopy(MC_AX - MC_AR, MC_AY - MC_AR, 2 * MC_AR + 1, 2 * MC_AR + 1);
      sgHdCopy(8, 6, 36, 30);
      if(mcBersih()) sgHdCopy(64, 6, 416, 76);
      sgHdCopy(VFH_W - 84, 10, 72, 29);
    }
  }
  display.clearClipRect();
  memcpy(vd.pal, palx, sizeof vd.pal);
  vd.mc = false; vd.hi = false; vd.hd = true;
  __atomic_store_n(&vd.busy, true, __ATOMIC_RELEASE);
  xTaskNotifyGive(vd.task);
  return true;
}

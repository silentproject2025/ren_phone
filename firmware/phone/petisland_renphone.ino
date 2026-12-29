// PET_ISLAND_V1: pet di Dynamic Island: sesekali di Home diam / AOD, dan bereaksi ke musik, charger, WiFi, screenshot.
#include "petisland_core.h"
#ifndef RP_PET_ISLAND
#define RP_PET_ISLAND 1
#endif
#define PI_IDLE_MS 8000UL        // layar harus diam dulu
#define PI_FIRST_MS 30000UL      // kemunculan pertama sesudah boot
#define PI_GAP_MIN_MS 90000UL   // jeda acak 1,5..3,5 menit
#define PI_GAP_MAX_MS 210000UL

#define PI_EVENT_MS 5000UL       // lama reaksi kejadian
#define PI_EVENT_GAP_MS 15000UL  // jeda antar reaksi (charger dikecualikan)
#define PI_COOL_MS 60000UL       // jenis kejadian yang sama paling cepat 1x per menit

enum { PIE_MUSIC, PIE_CHARGE, PIE_UNPLUG, PIE_LOWBATT, PIE_WIFI, PIE_SHOT, PIE_N };

static bool piOn = false, piBgOk = false;
static int piAct = 0, piLastAct = -1, piEvent = -1;
static unsigned long piT0 = 0, piNext = PI_FIRST_MS, piTouchMs = 0, piFrameMs = 0, piEventAt = 0, piEndMs = 0;
static unsigned long piCool[PIE_N] = {0}, piScreenMs = 0, piMusNext = 0;
static uint32_t piTotal = PI_SHOW_MS;
static uint16_t piBg[(PI_W + 4) * (PI_H + 2)] EXT_RAM_BSS_ATTR;   // latar di bawah pil, supaya app tak perlu digambar ulang

static bool piAod() { return locked ? aodActive : (curScreen() == SCR_HOME && homeAodActive); }
// layar yang aman: semua digambar lewat canvas. Game, video, kamera, dll sengaja tidak masuk.
static bool piScreenOk() {
  switch (curScreen()) {
    case SCR_SETTINGS: case SCR_FILEEXPLORER: case SCR_UPDATE: case SCR_BATTERY: case SCR_ABOUT: case SCR_OWNER:
    case SCR_HOMEEDIT: case SCR_BACKUP: case SCR_CHAT: case SCR_CLOCK: case SCR_SENSOR: case SCR_HWMON:
    case SCR_POMODORO: case SCR_MEMO: case SCR_STOPWATCH: case SCR_MUSIC: return true;
    default: return false;
  }
}
static bool piAllowed() {
  if (batSaverOn || chgAnimActive || aodFxMode != AODFX_NONE) return false;
  if (diState != DI_IDLE || diTargetState != DI_IDLE || diMenuOpen) return false;   // notif selalu menang
  if (powerMenuOpen || lcOpen || callOverlayActive() || callBannerActive() || vaOvActive()) return false;
  if (!petCfg.on) return false;
  if (piAod()) return petCfg.aod;
  if (locked || appSwitcherOpen || controlCenterOpen || notifShadeOpen || panelPullActive || kbVisible || nyxShotThumbActive()) return false;
  if (curScreen() == SCR_HOME)   // Home pakai cache geser (warm): hanya saat diam
    return !homeJiggle && !homeScrollSpringing && !hpMotionNow() && !toastVisibleNow();
  return piScreenOk();
}
void petIslandInvalidate() { piBgOk = false; }

static void piPatch(LGFX_Sprite& s, bool save) {
  const int x0 = SCR_W / 2 - (PI_W + 4) / 2;
  for (int y = 0; y < PI_H + 2; y++)
    for (int x = 0; x < PI_W + 4; x++) {
      uint16_t& p = piBg[y * (PI_W + 4) + x];
      if (save) p = s.readPixel(x0 + x, 1 + y); else s.drawPixel(x0 + x, 1 + y, p);
    }
}
static void piPaint(LGFX_Sprite& s) {
  static EXT_RAM_BSS_ATTR PiScene sc;
  const bool aod = piAod();
  piBuild(sc, piAct, millis() - piT0, piTotal, piRgb888(petCfg.color), &petCfg);
  const float k = PI_SIZE_K[petCfg.size];
  const int cx = SCR_W / 2, half = (int)(sc.w * k / 2) + 2, h = (int)(sc.h * k) + 1;
  for (int y = 0; y < h; y++)
    for (int x = -half; x < half; x++) {
      const uint16_t bg = s.readPixel(cx + x, 2 + y);
      const uint16_t c = piShade(sc, (x + 0.5f) / k, (y + 0.5f) / k, bg, aod ? 180 : 256, k);   // AOD: sedikit diredupkan
      if (c != bg) s.drawPixel(cx + x, 2 + y, c);
    }
}
// dipanggil sesudah layar digambar: simpan latar, lalu gambar pet
void petIslandDraw(LGFX_Sprite& s) {
  if (!piOn || !piAllowed()) return;
  piPatch(s, true); piBgOk = true;
  piPaint(s);
}
// satu frame animasi: pulihkan latar -> gambar pet -> push (app tidak digambar ulang, aman selagi digeser)
static void piStep() {
  uiBoostKick();
  if (!piBgOk) { needRedraw = true; return; }
  piPatch(canvas, false); piPaint(canvas); push();
}
static void piStop(bool redraw) {
  piOn = false; piEndMs = millis();
  if (redraw || !piBgOk) needRedraw = true; else { piPatch(canvas, false); push(); }
  piBgOk = false;
  const uint32_t lo = petCfg.freq == 0 ? 180000UL : petCfg.freq == 2 ? 30000UL : PI_GAP_MIN_MS;
  const uint32_t hi = petCfg.freq == 0 ? 360000UL : petCfg.freq == 2 ? 75000UL : PI_GAP_MAX_MS;
  piNext = millis() + random(lo, hi);
}
static void piStart(int act, uint32_t total) {
  piAct = act; piTotal = total; piT0 = millis(); piOn = true; piBgOk = false; needRedraw = true; uiBoostKick();
}
static void piPost(int ev) {
  const unsigned long now = millis();
  if (piCool[ev] && now - piCool[ev] < PI_COOL_MS) return;
  piCool[ev] = now | 1; piEvent = ev; piEventAt = now;
}
// kejadian dibaca dari perubahan status; membuka app BUKAN kejadian
static void piWatch() {
  static unsigned long last = 0;
  static bool first = true, chg = false, low = false, wifi = false, shot = false, mus = false;
  static uint32_t song = 0;
  const unsigned long now = millis();
  if (now - last < 500UL) return;
  last = now;
  const bool c = battCharging, l = battPercent <= 15 && !c, w = wifiConnected, sh = nyxShotThumbActive(), m = homeMusPlaying();
  const uint32_t k = m ? sysMusKey() : song;
  if (!first) {
    if (c && !chg) piPost(PIE_CHARGE);
    if (!c && chg) piPost(PIE_UNPLUG);
    if (l && !low) piPost(PIE_LOWBATT);
    if (w && !wifi) piPost(PIE_WIFI);
    if (!sh && shot) piPost(PIE_SHOT);
  }
  if (m && (!mus || k != song)) { piEvent = PIE_MUSIC; piEventAt = now; }
  if (m && !piMusNext) piMusNext = now + random(45000, 90000);
  if (!m) piMusNext = 0;
  if (piMusNext && (long)(now - piMusNext) >= 0) { piEvent = PIE_MUSIC; piEventAt = now; piMusNext = now + random(45000, 90000); }
  first = false; chg = c; low = l; wifi = w; shot = sh; mus = m; song = k;
}

// true = sentuhan ini milik pet (jangan diteruskan ke layar)
bool petIslandTick(bool touched, bool newT, int tx, int ty) {
#if !RP_PET_ISLAND
  return false;
#endif
  static bool eat = false;
  static int lastScreen = -1;
  const unsigned long now = millis();
  petCfgLoad();
  piWatch();
  if ((int)curScreen() != lastScreen) {   // baru pindah layar: tunggu dulu, jangan ikut nongol
    lastScreen = (int)curScreen(); piScreenMs = now;
    if (piOn) piStop(true);
  }
  if (eat) { if (!touched) eat = false; piTouchMs = now; lastHomeActivityMs = now; return true; }
  if (touched) {
    piTouchMs = now;
    if (piOn) {
      if (newT && !piAod() && piAllowed() && ty <= PI_H + 8 && abs(tx - SCR_W / 2) <= PI_W / 2) {
        piAct = 3; piT0 = now - PI_GROW_MS; piTotal = 3000; vibTap();
        eat = true; lastHomeActivityMs = now; return true;
      }
      if (curScreen() == SCR_HOME || piAod()) piStop(true);   // Home/AOD: minggir. Layar lain: tetap jalan.
    }
  }
  if (piOn) {
    if (now - piT0 >= piTotal) piStop(false);
    else if (!piAllowed()) piStop(true);
    else if (now - piFrameMs >= 33) { piFrameMs = now; piStep(); }
    return false;
  }
  if (piEvent >= 0 && (now - piEventAt > 15000UL || !(petCfg.events & (1 << piEvent)))) piEvent = -1;   // basi / dimatikan user
  const bool charger = piEvent == PIE_CHARGE || piEvent == PIE_UNPLUG;
  const bool still = curScreen() != SCR_HOME || now - piTouchMs >= 2000;
  if (piEvent >= 0) {
    if (now - piScreenMs >= 1500 && still && (charger || !piEndMs || now - piEndMs >= PI_EVENT_GAP_MS) && piAllowed()) {
      static const uint8_t ACT[PIE_N] = {7, 8, 6, 4, 2, 1};
      piStart(ACT[piEvent], PI_EVENT_MS); piEvent = -1;
    }
  } else if (!touched && (long)(now - piNext) >= 0 && now - piTouchMs >= PI_IDLE_MS && (piAod() || curScreen() == SCR_HOME) && piAllowed()) {
    int pool[PI_ACTS], n = 0;
    for (int i = 0; i < PI_ACTS; i++) if ((petCfg.acts >> i) & 1) pool[n++] = i;
    if (n) {
      int a; do a = pool[random(n)]; while (n > 1 && a == piLastAct);
      piLastAct = a; piStart(a, PI_DUR_MS[petCfg.dur]);
    }
  }
  return false;
}

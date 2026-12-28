// PET_ISLAND_V1: sesekali wajah pet muncul di Dynamic Island (Home diam / AOD). Ketuk (di Home) = mata hati.
#include "petisland_core.h"
#ifndef RP_PET_ISLAND
#define RP_PET_ISLAND 1
#endif
#define PI_IDLE_MS 6000UL        // layar harus diam dulu
#define PI_FIRST_MS 45000UL      // kemunculan pertama sesudah boot
#define PI_GAP_MIN_MS 120000UL   // jeda acak 2..5 menit
#define PI_GAP_MAX_MS 300000UL

static bool piOn = false;
static int piAct = 0, piLastAct = -1;
static unsigned long piT0 = 0, piNext = PI_FIRST_MS, piTouchMs = 0, piFrameMs = 0;
static uint32_t piTotal = PI_SHOW_MS;

static bool piAod() { return locked ? aodActive : (curScreen() == SCR_HOME && homeAodActive); }
static bool piAllowed() {
  if (batSaverOn || chgAnimActive || aodFxMode != AODFX_NONE) return false;
  if (diState != DI_IDLE || diTargetState != DI_IDLE || diMenuOpen) return false;   // notif selalu menang
  if (powerMenuOpen || lcOpen || callOverlayActive() || callBannerActive() || vaOvActive()) return false;
  if (piAod()) return true;
  return !locked && curScreen() == SCR_HOME && !appSwitcherOpen && !controlCenterOpen && !notifShadeOpen && !panelPullActive
         && !kbVisible && !homeJiggle && !homeScrollSpringing && !hpMotionNow() && !toastVisibleNow() && !nyxShotThumbActive();
}
static void piRedraw() {
  uiBoostKick();
  if (!piAod() && diStripPossible()) diStripReq = true; else needRedraw = true;   // di Home cukup strip atas
}
static void piStop() { piOn = false; needRedraw = true; piNext = millis() + random(PI_GAP_MIN_MS, PI_GAP_MAX_MS); }

// true = sentuhan ini milik pet (jangan diteruskan ke layar)
bool petIslandTick(bool touched, bool newT, int tx, int ty) {
#if !RP_PET_ISLAND
  return false;
#endif
  static bool eat = false;
  const unsigned long now = millis();
  if (eat) { if (!touched) eat = false; piTouchMs = now; lastHomeActivityMs = now; if (piOn) piRedraw(); return true; }
  if (touched) {
    piTouchMs = now;
    if (piOn) {
      if (newT && !piAod() && piAllowed() && ty <= PI_H + 8 && abs(tx - SCR_W / 2) <= PI_W / 2) {
        piAct = 3; piT0 = now - PI_GROW_MS; piTotal = 3000; vibTap();
        eat = true; lastHomeActivityMs = now; return true;
      }
      piStop();
    }
    return false;
  }
  if (piOn) {
    if (now - piT0 >= piTotal || !piAllowed()) piStop();
    else if (now - piFrameMs >= 33) { piFrameMs = now; piRedraw(); }
  } else if ((long)(now - piNext) >= 0 && now - piTouchMs >= PI_IDLE_MS && piAllowed()) {
    do piAct = random(PI_ACTS); while (piAct == piLastAct);
    piLastAct = piAct; piOn = true; piT0 = now; piTotal = PI_SHOW_MS; piRedraw();
  }
  return false;
}

void petIslandDraw(LGFX_Sprite& s) {
  if (!piOn || !piAllowed()) return;
  static PiScene sc;
  const bool aod = piAod();
  piBuild(sc, piAct, millis() - piT0, piTotal, piRgb(60, 235, 255));
  const int cx = SCR_W / 2, half = (int)(sc.w / 2) + 2, h = (int)sc.h + 1;
  for (int y = 0; y < h; y++)
    for (int x = -half; x < half; x++) {
      const uint16_t bg = s.readPixel(cx + x, 2 + y);
      const uint16_t c = piShade(sc, x + 0.5f, y + 0.5f, bg, aod ? 180 : 256);   // AOD: sedikit diredupkan
      if (c != bg) s.drawPixel(cx + x, 2 + y, c);
    }
}

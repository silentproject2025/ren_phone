// =====================================================================
// ptr_renphone.ino -- 2 gestur sistem baru (dipasang di phone.ino lewat 3 baris hook):
//
//  1) PULL-TO-REFRESH: tarik ke bawah dari strip atas layar (y 18..70, di kiri tombol cari) pada app yg punya
//     aksi "muat ulang": Update (Cek update), NEO Asteroid, Bumi EPIC, Galeri NASA. Ada lingkaran penunjuk yg
//     turun mengikuti jari & terisi; lepas setelah penuh = refresh. Hanya menimpa gambar app (tidak menggeser isinya).
//
//  2) SWIPE-BACK dari TEPI KIRI: sentuh x<=12 lalu geser ke kanan; gelembung "<" mengikuti jari, lepas setelah
//     cukup jauh = navBack(). Hanya di app non-game/non-editor (daftar putih di edgeBackScreenOk()) supaya
//     tidak mengganggu dpad game, kanvas gambar, atau pengetikan.
//
// File ini HARUS dikompilasi SETELAH phone.ino (urutan abjad Arduino sudah menjamin: "ptr" > "phone").
// =====================================================================

#define PTR_ZONE_TOP 18
#define PTR_ZONE_BOT 70
#define PTR_MAX      56
#define PTR_TRIGGER  40
static bool  ptrTracking = false, ptrActive = false;
static int   ptrSy = 0;
static float ptrPull = 0;

static bool ptrScreenOk() {
  if (locked || appSwitcherOpen || controlCenterOpen || notifShadeOpen || diMenuOpen || powerMenuOpen || kbVisible) return false;
  switch (curScreen()) {
    case SCR_UPDATE:  return !updBusy;
#if !RP_NO_NASAAPPS
    case SCR_NEOWS:   return neoPage == NEO_LIST && !numPadVisible;
    case SCR_EPIC:    return epicPage == EPIC_VIEW && !numPadVisible;
    case SCR_NASAIMG: return imgLibPage == ILIB_VIEW && imgLibQuery.length() > 0;
#endif // RP_NO_NASAAPPS
    default:          return false;
  }
}

static void ptrFire() {
  switch (curScreen()) {
    case SCR_UPDATE:  otaCheckAndFill(); break;
#if !RP_NO_NASAAPPS
    case SCR_NEOWS:   neoRetry();        break;
    case SCR_EPIC:    epicRetry();       break;
    case SCR_NASAIMG: imgLibRetry();     break;
#endif // RP_NO_NASAAPPS
    default: break;
  }
}

// GESTUR_V5 (v3): kembali dari tepi kiri ATAU kanan, di semua app kecuali game, kanvas, dan kamera.
static bool edgeRight = false;
#if RP_LFX_LINK
static bool edgeExtraScreen(Screen sc) {   // app yg baru dapat gestur: "kembali"-nya lewat logika app sendiri (sub-menu dulu)
  switch (sc) {
    case SCR_CALC: case SCR_WIKI: case SCR_WEATHER: case SCR_THEME: case SCR_TERM: case SCR_EBOOK: case SCR_MAPS: case SCR_AICHAT:
    case SCR_VOICEAI: case SCR_DEVOPT: case SCR_GEMPA: case SCR_FLIGHT: case SCR_SAT: case SCR_WCSI: case SCR_CALL:
    case SCR_TRIVIA: case SCR_MICLEVEL: case SCR_NEOPIXEL: case SCR_NOTEPAD: case SCR_NYX: case SCR_ACPET:
      return true;
    default: return false;
  }
}
static void edgeExtraBack() {
  const int x = SCR_W / 2, y = SCR_H - 4;               // sama dengan ketuk home indicator
  if (curScreen() == SCR_EBOOK) { ebookPointerTick(true, false, x, y); ebookPointerTick(false, true, x, y); }
  const int i = appIndexForScreen(curScreen());
  if (i >= 0) apps[i].touch(x, y, false, true);
  needRedraw = true;
}
#endif

static bool edgeBackScreenOk() {
  if (locked || appSwitcherOpen || controlCenterOpen || notifShadeOpen || diMenuOpen || powerMenuOpen || kbVisible || updBusy) return false;
#if RP_LFX_LINK
  if (edgeExtraScreen(curScreen())) return true;
#endif
  return screenHasEdgeBack(curScreen());
}

static bool  edgeTracking = false, edgeActive = false;
static int   edgeSx = 0, edgeSy = 0, edgeLastX = 0;
static float edgeDx = 0, edgeVel = 0;
static unsigned long edgeLastMs = 0;

#if RP_LFX_LINK
// GESTUR_TAHAN_V6: sentuhan yg MULAI di tepi disembunyikan dari app sampai jelas maksudnya, supaya tombol di tepi
// tidak ikut tertekan saat menggeser "kembali". Ketuk biasa diputar ulang saat jari diangkat; geser vertikal diteruskan.
void edgeGuard(bool& touched, bool& wasT, int& tx, int& ty) {
  static uint8_t st = 0;                       // 0 biasa, 1 ditahan, 2 putar-tekan, 3 putar-lepas
  static int sx, sy;
  static bool moved;
  if (st == 0) {
    if (!(touched && !wasT && (tx <= 12 || tx >= SCR_W - 12) && ty < backY() && edgeBackScreenOk())) return;
    st = 1; sx = tx; sy = ty; moved = false; touched = false;
  } else if (st == 1) {
    if (!touched) { st = moved ? 0 : 2; wasT = false; return; }
    const int dx = abs(tx - sx), dy = abs(ty - sy);
    if (dx > 8 || dy > 8) moved = true;
    if (dy > 12 && dy > dx) { st = 0; tx = sx; ty = sy; wasT = false; return; }   // menggulir di tepi: teruskan ke app
    touched = false; wasT = false;
  } else if (st == 2) {
    st = 3; touched = true; wasT = false; tx = sx; ty = sy;
  } else {
    st = 0; touched = false; wasT = true; tx = sx; ty = sy;
  }
}
#endif

void ptrPointerTick(bool touched, bool wasT, int tx, int ty) {
  bool newT = touched && !wasT;
  unsigned long now = millis();

  // ---------- swipe-back tepi kiri ----------
  if (!edgeBackScreenOk() || (curScreen() == SCR_GALLERY && galMode == GM_VIEW)   /* di penampil foto, geser dari tepi = foto sebelumnya */) {
    if (edgeActive) { edgeActive = false; needRedraw = true; }
    edgeTracking = false;
  } else if (newT) {
#if RP_LFX_LINK
    edgeRight = tx >= SCR_W - 12;
#endif
    edgeTracking = (tx <= 12) || edgeRight;
    edgeActive = false; edgeSx = tx; edgeSy = ty; edgeLastX = tx; edgeLastMs = now; edgeDx = 0; edgeVel = 0;
  } else if (touched && edgeTracking) {
    int dx = edgeRight ? edgeSx - tx : tx - edgeSx, dy = ty - edgeSy;   // positif = menjauh dari tepi
    if (!edgeActive && dx > 12 && dx * 10 > abs(dy) * 15) edgeActive = true;
    if (edgeActive) {
      edgeDx = (float)dx;
      unsigned long dt = now - edgeLastMs;
      if (dt > 0) edgeVel = edgeVel * 0.6f + ((float)(edgeRight ? edgeLastX - tx : tx - edgeLastX) / (float)dt) * 0.4f;
      edgeLastX = tx; edgeLastMs = now;
      needRedraw = true;
    }
  } else if (!touched && wasT && edgeTracking) {
    bool go = edgeActive && (edgeDx >= 70.0f || (edgeDx >= 35.0f && edgeVel > 0.5f));
    edgeTracking = false; edgeActive = false; needRedraw = true;
    if (go) {
      vibTap();
#if RP_LFX_LINK
      if (edgeExtraScreen(curScreen())) { edgeExtraBack(); return; }
#endif
      if (curScreen() == SCR_GALLERY) galBack(); else navBack();
      return;
    }
  }

  // ---------- pull-to-refresh ----------
  if (!ptrScreenOk()) {
    if (ptrActive) { ptrActive = false; needRedraw = true; }
    ptrTracking = false;
    return;
  }
  if (newT) {
    ptrTracking = (ty >= PTR_ZONE_TOP && ty <= PTR_ZONE_BOT && tx < SCR_W - 70 && !edgeTracking);
    ptrSy = ty; ptrActive = false; ptrPull = 0;
  } else if (touched && ptrTracking) {
    int dy = ty - ptrSy;
    if (dy > 10 || ptrActive) {
      ptrActive = true;
      float p = (float)(dy - 10) * 0.8f;
      ptrPull = p < 0 ? 0 : (p > (float)PTR_MAX ? (float)PTR_MAX : p);
      needRedraw = true;
    }
  } else if (!touched && wasT && ptrTracking) {
    bool fire = ptrActive && ptrPull >= (float)PTR_TRIGGER;
    ptrActive = false; ptrTracking = false; needRedraw = true;
    if (fire) { vibTap(); ptrFire(); }
  }
}

// dipanggil renderCurrentFrame() setelah app menggambar dirinya
void ptrDraw(LGFX_Sprite& s) {
  if (ptrActive) {
    float p = ptrPull / (float)PTR_TRIGGER; if (p > 1.0f) p = 1.0f;
    int cx = SCR_W / 2 - 20, cy = PTR_ZONE_TOP + 4 + (int)ptrPull * 6 / 10;
    nyxAaCircle(s, cx, cy, 13, T().surface2);
    if (p >= 1.0f) {
      nyxAaCircle(s, cx, cy, 13, T().accent);
      s.drawLine(cx, cy - 5, cx, cy + 5, T().bg); s.drawLine(cx - 4, cy + 1, cx, cy + 5, T().bg); s.drawLine(cx + 4, cy + 1, cx, cy + 5, T().bg);
    } else {
      nyxAaArc(s, cx, cy, 13, 11, 270, 270 + (int)(360.0f * p), T().accent);
      s.drawLine(cx, cy - 5, cx, cy + 5, T().subtext); s.drawLine(cx - 4, cy + 1, cx, cy + 5, T().subtext); s.drawLine(cx + 4, cy + 1, cx, cy + 5, T().subtext);
    }
  }
  if (edgeActive) {
    float p = edgeDx / 70.0f; if (p > 1.0f) p = 1.0f; if (p < 0.0f) p = 0.0f;
    int cx = (int)(edgeDx * 0.55f) - 4; if (cx > 40) cx = 40;
    int cy = edgeSy; if (cy < 30) cy = 30; if (cy > SCR_H - 30) cy = SCR_H - 30;
    uint16_t bg = (p >= 1.0f) ? (uint16_t)T().accent : (uint16_t)T().surface2;
    uint16_t fg = (p >= 1.0f) ? (uint16_t)T().bg : (uint16_t)T().text;
    if (edgeRight) cx = SCR_W - cx;
    nyxAaCircle(s, cx, cy, 15, bg);
    const int m = edgeRight ? -1 : 1;   // panah dicerminkan di tepi kanan
    s.drawLine(cx + 3 * m, cy - 7, cx - 3 * m, cy, fg); s.drawLine(cx - 3 * m, cy, cx + 3 * m, cy + 7, fg);
    s.drawLine(cx + 4 * m, cy - 7, cx - 2 * m, cy, fg); s.drawLine(cx - 2 * m, cy, cx + 4 * m, cy + 7, fg);
  }
}


// =====================================================================
// PANEL-PULL -- Control Center (tepi atas kanan) & Notification Shade (tepi atas kiri) MENGIKUTI JARI.
// Dulu swipe-turun >28 px langsung memicu animasi buka. Sekarang tinggi panel = jarak jari (ditambah tarikan karet
// kalau melewati tinggi penuh); lepas: cukup jauh (>=35% tinggi) atau lemparan cepat -> animasi BUKA dari posisi
// jari (kurva easeOutBackSoft yg sudah ada = melenting sedikit di ujung), kalau tidak -> animasi TUTUP.
// Animasi buka/tutup yg dipakai tetap milik openControlCenter()/openNotifShade() (From = offset saat ini).
// =====================================================================
bool panelPullActive = false;
static bool  ppShade = false;
static int   ppSy = 0, ppLastY = 0;
static float ppVel = 0;
static unsigned long ppLastMs = 0;

void ccWarmAdopt(bool shade);   // CC_WARM_V1 (phone.ino)
void panelPullBegin(bool shade, int startY) {
  ccWarmAdopt(shade);
  ppShade = shade; ppSy = startY; ppLastY = startY; ppVel = 0; ppLastMs = millis();
  panelPullActive = true;
  if (shade) {
    notifShadeOpen = true; nsAnimating = false; nsOffset = 0; nsScrollY = 0; nsPressedRow = -1; nsIsSwiping = false;
  } else {
    ccSnapBtnAnim();
    controlCenterOpen = true; ccAnimating = false; ccOffset = 0;
  }
  needRedraw = true;
}

void panelPullHandle(bool touched, int tx, int ty) {
  (void)tx;
  float panelH = (float)(ppShade ? nsPanelH() : ccPanelH());
  unsigned long now = millis();
  if (touched) {
    float dy = (float)(ty - ppSy);
    float off = dy < 0 ? 0 : (dy > panelH ? panelH + (dy - panelH) * 0.25f : dy);   // lewat penuh = tarikan karet
    if (ppShade) nsOffset = off; else ccOffset = off;
    unsigned long dt = now - ppLastMs;
    if (dt > 0) ppVel = ppVel * 0.6f + ((float)(ty - ppLastY) / (float)dt) * 0.4f;
    ppLastY = ty; ppLastMs = now;
    needRedraw = true;
    return;
  }
  // jari lepas
  panelPullActive = false;
  if (now - ppLastMs > 90) ppVel = 0;
  float cur = ppShade ? nsOffset : ccOffset;
  bool open = (cur >= panelH * 0.35f) || (ppVel > 0.4f && cur > 12.0f);
  if (ppShade) { if (open) openNotifShade(); else closeNotifShade(); }
  else         { if (open) openControlCenter(); else closeControlCenter(); }
  needRedraw = true;
}

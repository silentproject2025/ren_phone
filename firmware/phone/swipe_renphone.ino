// GESTUR_V4 (Accretion v3): geser kiri/kanan menggantikan tombol panah. Harus dikompilasi setelah ptr_renphone.ino.
// Handler app bereaksi saat jari MENYENTUH; di layar yang itemnya bisa terpicu saat mulai menggeser (daftar video,
// daftar tautan), sentuhan ditunda dan baru diputar ulang saat jari diangkat tanpa bergeser.
#if RP_LFX_LINK
bool uiReplay = false;
void mjpegDragTo(int px);   // VIDLIST_V1
void apodSwipe(int dir); void brwSwipe(int dir); bool brwLinksOpen();
void mjpegLongPress(int x, int y); void vidBgTick(); void vidSwitchTick();   // VIDBG_V2 + VID_SWITCH_V1

void uiGestureTick(bool touched, bool wasT, int tx, int ty) {
  static bool track = false, moved = false;
  static int sx, sy, lx, ly;
  static Screen sc;
  static uint32_t t0;
  static int scroll0;
  vidBgTick();
  vidSwitchTick();
  if (touched && !wasT) {
    t0 = millis();
    track = edgeBackScreenOk() && tx > 12 && tx < SCR_W - 12 && ty < backY();   // tepi kiri = mundur, strip bawah = home
    scroll0 = mjpegScrollPx;
    moved = false; sx = lx = tx; sy = ly = ty; sc = curScreen();
    return;
  }
  if (touched) {
    lx = tx; ly = ty;
    if (abs(tx - sx) > 8 || abs(ty - sy) > 8) moved = true;
    if (track && !moved && sc == SCR_MJPEG && curScreen() == sc && millis() - t0 >= 600) {   // VIDBG_V2: tekan lama
      track = false;   // angkat jari sesudahnya tidak memutar video
      mjpegLongPress(sx, sy);
    }
    if (track && moved && sc == SCR_MJPEG && curScreen() == sc && sy >= 44 && vidMenuIdx < 0 && !vidWarn)
      mjpegDragTo(scroll0 + sy - ly);   // VIDLIST_V1: daftar mengikuti jari
    return;
  }
  if (!wasT || !track) return;
  track = false;
  if (curScreen() != sc || !edgeBackScreenOk()) return;
  const int dx = lx - sx, dy = ly - sy;
  const bool swipe = abs(dx) >= 60 && abs(dx) > abs(dy) * 3 / 2;
  const int dir = dx < 0 ? 1 : -1;                              // geser ke kiri = berikutnya
  if (sc == SCR_MJPEG) {
    if (!moved) { uiReplay = true; mjpegTouch(sx, sy, false, true); uiReplay = false; }
  } else if (sc == SCR_APOD) {
    if (swipe) apodSwipe(dir);
  } else if (sc == SCR_BROWSER && brwLinksOpen()) {
    if (swipe) brwSwipe(dir);
    else if (!moved) { uiReplay = true; browserTouch(sx, sy, false, true); uiReplay = false; }
  }
}
#endif

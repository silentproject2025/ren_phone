// ============================================================
//  lockcred_renphone.ino -- Kunci layar: PIN (4-6 digit) atau Pola 3x3   (LOCKCRED_V1)
//
//  - Dipasang/ganti/dimatikan dari  Pengaturan > Sensor & Layar > Kunci Layar.
//  - Kalau aktif: geser ke atas di lock screen -> muncul papan PIN / pola.
//    Benar -> Home terbuka. Salah 5x -> terkunci bertingkat (60 dtk, 5/15/60 mnt, sama dgn login web).
//  - Yang disimpan di NVS (namespace "lockcred") cuma hash PBKDF2-HMAC-SHA256 + salt acak (sec_core.h),
//    BUKAN PIN/polanya. Hitungan salah + status penguncian ikut tersimpan, jadi restart tidak mereset.
//  - Ganti / matikan kunci harus memasukkan PIN/pola lama dulu.
//
//  Catatan jujur: ini kunci di tingkat UI. Orang yang memegang perangkat dan bisa membaca flash
//  lewat kabel USB tetap bisa mengakses data. PIN 4 digit juga ruangnya kecil kalau flash dibongkar.
// ============================================================



#include <Preferences.h>
#include "sec_core.h"

#define LC_PIN_MIN     4
#define LC_PIN_MAX     6
#define LC_PAT_MIN     4
#define LC_PAT_MAX     9
#define LC_MAX_FAILS   5
#define LC_IDLE_MS     30000UL    // tanpa sentuhan selama ini -> papan menutup sendiri
#define LC_TOP         72         // y awal papan angka / grid pola
#define LC_ITER        300        // putaran PBKDF2 utk kunci layar (PIN kecil ruangnya; yg melindungi = penguncian bertingkat, bukan putaran). Web login tetap 2000.

enum { LCM_NONE = 0, LCM_PIN = 1, LCM_PAT = 2 };
enum { LCV_MENU = 0, LCV_ENTRY = 1 };
enum { LCP_GATE = 0, LCP_OLD = 1, LCP_NEW1 = 2, LCP_NEW2 = 3 };

bool lcOpen = false;                       // papan/menu kunci sedang tampil (dibaca phone.ino)

static bool     lcLoaded = false;
static uint8_t  lcMode = LCM_NONE, lcPlen = LC_PIN_MIN, lcFails = 0, lcLvl = 0;
static uint8_t  lcSalt[16], lcHash[32];
static bool lcSubPend = false;   // LOCK_DEFER_V1: submit PIN menunggu satu frame
static uint32_t lcIter = SEC_PW_ITER;     // putaran yg dipakai hash tersimpan (kunci lama = 2000, baru = LC_ITER)
static bool     lcBgReady = false;         // latar papan sudah di-cache di transShot
static uint32_t lcLockUntil = 0;           // millis() sampai kapan terkunci (0 = tidak)
static bool     lcGate = false;            // dibuka dari lock screen (true) / dari Pengaturan (false)
static uint8_t  lcView = LCV_MENU, lcPurpose = LCP_GATE, lcKind = LCM_PIN, lcTarget = LCM_NONE;
static char     lcBuf[LC_PAT_MAX + 1], lcFirst[LC_PAT_MAX + 1];
static uint8_t  lcLen = 0;
static char     lcMsg[40] EXT_RAM_BSS_ATTR;
static bool     lcMsgBad = false;
static int      lcPress = -1;
static unsigned long lcLastMs = 0, lcMsgMs = 0;
static int      lcFx = 0, lcFy = 0;
static bool     lcPatDown = false;
static unsigned long lcShakeMs = 0, lcPressMs = 0;   // LC_UX_V2: awal animasi PIN salah / awal tekan tombol Hapus
static bool     lcClrDone = false;                   // LC_UX_V2: tahan-Hapus sudah menghapus semua

// ---------------------------------------------------------------- penyimpanan
static void lcLoad() {
  lcLoaded = true; lcMode = LCM_NONE;
  Preferences p;
  if (!p.begin("lockcred", true)) return;
  uint8_t m = p.getUChar("mode", 0);
  if ((m == LCM_PIN || m == LCM_PAT) && p.getBytes("salt", lcSalt, 16) == 16 && p.getBytes("hash", lcHash, 32) == 32) {
    lcMode = m;
    lcIter = p.getUInt("it", SEC_PW_ITER);
    if (lcIter < 50 || lcIter > 20000) lcIter = SEC_PW_ITER;
    lcPlen = p.getUChar("plen", LC_PIN_MIN);
    if (lcPlen < LC_PIN_MIN || lcPlen > LC_PIN_MAX) lcPlen = LC_PIN_MIN;
  }
  lcLvl = p.getUChar("lvl", 0); if (lcLvl > 3) lcLvl = 3;
  lcFails = p.getUChar("fails", 0);
  bool pend = p.getBool("pend", false);
  p.end();
  if (lcMode != LCM_NONE && pend) {                      // restart saat masih terkunci -> kunci lagi
    lcLockUntil = millis() + secLockSecs(lcLvl > 0 ? lcLvl - 1 : 0) * 1000UL;
    if (!lcLockUntil) lcLockUntil = 1;
  }
}
static void lcPersistFail(bool pend) {
  Preferences p;
  if (!p.begin("lockcred", false)) return;
  p.putUChar("fails", lcFails); p.putUChar("lvl", lcLvl); p.putBool("pend", pend);
  p.end();
}
static bool lcLockedNow() {
  if (!lcLockUntil) return false;
  if ((int32_t)(millis() - lcLockUntil) < 0) return true;
  lcLockUntil = 0; lcPersistFail(false);
  return false;
}
static uint32_t lcLockLeft() { return (uint32_t)((lcLockUntil - millis()) / 1000UL) + 1; }
static void lcFmtLeft(char* o, size_t n, uint32_t sec) {   // LC_LOCKOUT_V1: 59s / 4:59 / 1:00:00
  if (sec >= 3600) snprintf(o, n, "%u:%02u:%02u", (unsigned)(sec / 3600), (unsigned)(sec / 60 % 60), (unsigned)(sec % 60));
  else if (sec >= 60) snprintf(o, n, "%u:%02u", (unsigned)(sec / 60), (unsigned)(sec % 60));
  else snprintf(o, n, "%us", (unsigned)sec);
}

static size_t lcMaterial(uint8_t kind, const char* b, uint8_t n, char* out) {   // prefiks beda: PIN "1234" != pola "1234"
  out[0] = (kind == LCM_PIN) ? 'P' : 'G';
  memcpy(out + 1, b, n); out[n + 1] = 0;
  return (size_t)n + 1;
}
static bool lcCheck(const char* b, uint8_t n) {
  char m[LC_PAT_MAX + 2]; size_t ml = lcMaterial(lcMode, b, n, m);
  uiBoostKick();   // UNLOCK_FAST_V1: hash jangan jalan di clock idle
  uint32_t t0 = millis();
  uint8_t h[32]; bkPbkdf2((const uint8_t*)m, ml, lcSalt, 16, lcIter, h, 32);
  bool ok = bkCtEq(h, lcHash, 32);
  memset(m, 0, sizeof(m)); memset(h, 0, sizeof(h));
  Serial.printf("[LOCK] verifikasi %lu ms (iter=%u)\n", (unsigned long)(millis() - t0), (unsigned)lcIter);
  return ok;
}
static bool lcSave(uint8_t kind, const char* b, uint8_t n) {
  uint8_t salt[16], hash[32];
  for (int i = 0; i < 16; i += 4) { uint32_t r = esp_random(); memcpy(salt + i, &r, 4); }
  char m[LC_PAT_MAX + 2]; size_t ml = lcMaterial(kind, b, n, m);
  bkPbkdf2((const uint8_t*)m, ml, salt, 16, LC_ITER, hash, 32);
  memset(m, 0, sizeof(m));
  Preferences p;
  if (!p.begin("lockcred", false)) return false;
  bool ok = p.putUChar("mode", kind) && p.putBytes("salt", salt, 16) == 16 && p.putBytes("hash", hash, 32) == 32;
  p.putUInt("it", LC_ITER);
  p.putUChar("plen", kind == LCM_PIN ? n : 0);
  p.putUChar("fails", 0); p.putUChar("lvl", 0); p.putBool("pend", false);
  p.end();
  if (!ok) return false;
  memcpy(lcSalt, salt, 16); memcpy(lcHash, hash, 32);
  lcMode = kind; lcIter = LC_ITER; lcPlen = (kind == LCM_PIN) ? n : LC_PIN_MIN;
  lcFails = 0; lcLvl = 0; lcLockUntil = 0;
  return true;
}
static void lcClearAll() {
  Preferences p;
  if (p.begin("lockcred", false)) { p.clear(); p.end(); }
  lcMode = LCM_NONE; lcFails = 0; lcLvl = 0; lcLockUntil = 0;
}

// ---------------------------------------------------------------- API untuk phone.ino
bool lockcredEnabled() { if (!lcLoaded) lcLoad(); return lcMode != LCM_NONE; }
const char* lockcredModeLabel() {
  lockcredEnabled();
  return lcMode == LCM_PIN ? "PIN" : lcMode == LCM_PAT ? RPTR("Pola") : RPTR("Mati");
}
bool lockcredFullscreen() { return lcOpen && lcView == LCV_ENTRY; }

// ---------------------------------------------------------------- status papan
static void lcSetMsg(const char* m, bool bad) { strlcpy(lcMsg, m, sizeof(lcMsg)); lcMsgBad = bad; lcMsgMs = millis(); }
static void lcResetEntry() { lcLen = 0; lcBuf[0] = 0; lcPatDown = false; }
static void lcClose() {
  lcOpen = false; lcGate = false; lcBgReady = false; lcResetEntry();
  memset(lcFirst, 0, sizeof(lcFirst)); lcMsg[0] = 0; lcPress = -1;
  lastLockActivityMs = millis(); needRedraw = true;
}
static void lcStartEntry(uint8_t purpose, uint8_t kind) {
  lcView = LCV_ENTRY; lcPurpose = purpose; lcKind = kind; lcBgReady = false;
  if (purpose == LCP_NEW1) memset(lcFirst, 0, sizeof(lcFirst));
  lcResetEntry(); lcMsg[0] = 0; lcPress = -1; lcLastMs = millis(); needRedraw = true;
}
void lockcredOpenGate() {
  if (!lockcredEnabled()) return;
  lcGate = true; lcOpen = true; lcTarget = LCM_NONE;
  lcStartEntry(LCP_GATE, lcMode);
}
void lockcredOpenMenu() {
  lockcredEnabled();
  lcGate = false; lcOpen = true; lcView = LCV_MENU;
  lcResetEntry(); lcMsg[0] = 0; lcLastMs = millis(); needRedraw = true;
}

static void lcOkReset() { if (lcFails || lcLvl) { lcFails = 0; lcLvl = 0; lcPersistFail(false); } }
static void lcWrong() {
  lcFails++; vibError();
  if (lcFails >= LC_MAX_FAILS) {
    uint32_t sec = secLockSecs(lcLvl);
    if (lcLvl < 3) lcLvl++;
    lcFails = 0;
    lcLockUntil = millis() + sec * 1000UL; if (!lcLockUntil) lcLockUntil = 1;
    lcPersistFail(true);
    lcSetMsg(RPTR("Terlalu banyak percobaan"), true);
  } else {
    lcPersistFail(false);
    char b[40]; snprintf(b, sizeof(b), "%s (%d/%d)", lcKind == LCM_PIN ? RPTR("PIN salah") : RPTR("Pola salah"), (int)lcFails, LC_MAX_FAILS);
    lcSetMsg(b, true);
  }
  lcShakeMs = millis(); if (!lcShakeMs) lcShakeMs = 1;   // LC_UX_V2: titik merah + getar
}
static void lcUnlock() {
  uint32_t t0 = millis();
  lcClose();
  locked = false; lockDragY = 0; lockDragging = false; unlockFollowActive = false;
  unlockZoomHome();
  Serial.printf("[LOCK] animasi buka %lu ms\n", (unsigned long)(millis() - t0));
  diNotify('D', RPTR("Terbuka"), T().accent, 1100, false);
}
static uint8_t lcWantLen() {                 // PIN: panjang yang memicu kirim otomatis
  if (lcKind != LCM_PIN) return 0;
  switch (lcPurpose) {
    case LCP_GATE: case LCP_OLD: return lcPlen;
    case LCP_NEW1: return LC_PIN_MAX;
    case LCP_NEW2: return (uint8_t)strlen(lcFirst);
  }
  return 0;
}
static void lcSubmit() {
  switch (lcPurpose) {
    case LCP_GATE: case LCP_OLD: {
      if (lcLockedNow()) { lcResetEntry(); return; }
      if (!lcCheck(lcBuf, lcLen)) { lcWrong(); lcResetEntry(); return; }
      lcOkReset();
      if (lcPurpose == LCP_GATE && lcIter != LC_ITER) lcSave(lcMode, lcBuf, lcLen);   // LOCK_REHASH_V1
      if (lcPurpose == LCP_GATE) { lcUnlock(); return; }
      if (lcTarget == LCM_NONE) { lcClearAll(); lcClose(); vibSuccess(); showToast(RPTR("Kunci layar dimatikan")); return; }
      lcStartEntry(LCP_NEW1, lcTarget);
      return;
    }
    case LCP_NEW1:
      if (lcLen < (lcKind == LCM_PIN ? LC_PIN_MIN : LC_PAT_MIN)) {
        vibWarn(); lcSetMsg(lcKind == LCM_PIN ? RPTR("Minimal 4 digit") : RPTR("Hubungkan minimal 4 titik"), true);
        lcResetEntry(); return;
      }
      memcpy(lcFirst, lcBuf, lcLen + 1);
      lcStartEntry(LCP_NEW2, lcKind);
      return;
    case LCP_NEW2:
      if (strcmp(lcFirst, lcBuf) != 0) {
        vibError(); lcStartEntry(LCP_NEW1, lcKind); lcSetMsg(RPTR("Tidak cocok, ulangi"), true);
        return;
      }
      if (lcSave(lcKind, lcBuf, lcLen)) {
        uint8_t k = lcKind; lcClose(); vibSuccess();
        showToast(k == LCM_PIN ? RPTR("PIN dipasang") : RPTR("Pola dipasang"));
      } else {
        vibError(); lcClose(); showToast(RPTR("Gagal menyimpan kunci layar"));
      }
      return;
  }
}

// ---------------------------------------------------------------- menu (Pengaturan)
static void lcMenuLayout(int& px, int& py, int& pw, int& ph, int& bh, int& gap) {
  pw = min(SCR_W - 28, 250); bh = 32; gap = 6;
  ph = 34 + 4 * bh + 3 * gap + 12;
  px = (SCR_W - pw) / 2; py = (SCR_H - ph) / 2;
}
static void lcMenuPick(int i) {              // 0 tanpa kunci, 1 PIN, 2 pola, 3 batal
  if (i == 3) { lcClose(); return; }
  lcTarget = (uint8_t)i;
  if (lcMode == LCM_NONE) {
    if (i == LCM_NONE) { lcClose(); showToast(RPTR("Kunci layar sudah mati")); return; }
    lcStartEntry(LCP_NEW1, (uint8_t)i);
  } else {
    lcStartEntry(LCP_OLD, lcMode);           // ganti / matikan: buktikan dulu
  }
}

// ---------------------------------------------------------------- geometri papan
static void lcKeyGeom(int idx, int& cx, int& cy, int& r) {
  int rowH = (SCR_H - LC_TOP - 6) / 4;
  int colW = min(SCR_W / 3, 96);
  int x0 = (SCR_W - colW * 3) / 2;
  int d = min(rowH - 5, 52); if (d < 24) d = 24;
  r = d / 2; cx = x0 + (idx % 3) * colW + colW / 2; cy = LC_TOP + (idx / 3) * rowH + rowH / 2;
}
static void lcPatGeom(int& gx, int& gy, int& cell) {
  int side = min(SCR_W - 16, SCR_H - LC_TOP - 8);
  cell = side / 3; gx = (SCR_W - cell * 3) / 2; gy = LC_TOP + (SCR_H - LC_TOP - cell * 3) / 2;
}
static int lcPatHit(int x, int y) {
  int gx, gy, cell; lcPatGeom(gx, gy, cell);
  int rad = (cell * 34) / 100;
  for (int n = 0; n < 9; n++) {
    int cx = gx + (n % 3) * cell + cell / 2, cy = gy + (n / 3) * cell + cell / 2;
    int dx = x - cx, dy = y - cy;
    if (dx * dx + dy * dy <= rad * rad) return n;
  }
  return -1;
}
static bool lcPatHas(int n) { for (int i = 0; i < lcLen; i++) if (lcBuf[i] == (char)('1' + n)) return true; return false; }
static void lcPatPush(int n) { if (lcLen < LC_PAT_MAX && !lcPatHas(n)) { lcBuf[lcLen++] = (char)('1' + n); lcBuf[lcLen] = 0; vibTap(); } }
static void lcPatAdd(int n) {
  if (n < 0 || lcPatHas(n)) return;
  if (lcLen > 0) {                            // garis lurus melewati titik tengah -> ikut terpilih (seperti Android)
    int prev = lcBuf[lcLen - 1] - '1';
    int dr = n / 3 - prev / 3, dc = n % 3 - prev % 3;
    if ((dr == 0 || abs(dr) == 2) && (dc == 0 || abs(dc) == 2)) lcPatPush((prev / 3 + n / 3) / 2 * 3 + (prev % 3 + n % 3) / 2);
  }
  lcPatPush(n);
}
static bool lcInBox(int x, int y, int bx, int by, int bw, int bh) { return x >= bx && x < bx + bw && y >= by && y < by + bh; }
static bool lcLanjutShown() { return lcKind == LCM_PIN && lcPurpose == LCP_NEW1 && lcLen >= LC_PIN_MIN; }

static void lcDigit(char d) {
  if (lcLockedNow() || lcLen >= LC_PIN_MAX) return;
  lcBuf[lcLen++] = d; lcBuf[lcLen] = 0;
  vibTap();
  if (lcLen == lcWantLen()) { needRedraw = true; lcSubPend = true; }   // LOCK_DEFER_V1: submit di loop berikutnya, sesudah titik terakhir digambar
  else needRedraw = true;
}

// ---------------------------------------------------------------- input
void lockcredInput(bool touched, bool newT, int tx, int ty) {
  unsigned long now = millis();
  if (touched || newT) lcLastMs = now;
  if (now - lcLastMs > LC_IDLE_MS) { lcClose(); return; }
  if (lcSubPend) {   // LOCK_DEFER_V1
    lcSubPend = false;
    if (lcOpen && lcLen > 0 && lcLen == lcWantLen()) { lcSubmit(); needRedraw = true; }
    return;
  }
  if (lcGate) lastLockActivityMs = now;       // jangan masuk AOD selagi papan terbuka

  if (lcShakeMs) { if (now - lcShakeMs >= 450) lcShakeMs = 0; needRedraw = true; }   // LC_UX_V2: animasi PIN salah
  static uint32_t lastSec = 0;                // hitung mundur penguncian: gambar ulang tiap detik
  if (lcLockedNow()) { uint32_t sl = lcLockLeft(); if (sl != lastSec) { lastSec = sl; needRedraw = true; } }
  else if (lastSec) { lastSec = 0; lcMsg[0] = 0; needRedraw = true; }
  if (lcMsg[0] && !lcLockedNow() && now - lcMsgMs > 2500) { lcMsg[0] = 0; needRedraw = true; }

  if (lcView == LCV_MENU) {
    if (!newT) return;
    int px, py, pw, ph, bh, gap; lcMenuLayout(px, py, pw, ph, bh, gap);
    if (!lcInBox(tx, ty, px, py, pw, ph)) { lcClose(); return; }
    for (int i = 0; i < 4; i++) {
      if (lcInBox(tx, ty, px + 12, py + 34 + i * (bh + gap), pw - 24, bh)) { vibTap(); lcMenuPick(i); return; }
    }
    return;
  }

  // ---- ENTRY ----
  if (newT && lcInBox(tx, ty, 8, 8, 60, 24)) { vibTap(); lcClose(); return; }                       // Batal
  if (newT && lcLanjutShown() && lcInBox(tx, ty, SCR_W - 68, 8, 60, 24)) { vibTap(); lcSubmit(); needRedraw = true; return; }

  if (lcKind == LCM_PAT) {
    if (newT) {
      if (lcLockedNow()) return;
      lcResetEntry(); lcPatDown = true; lcFx = tx; lcFy = ty;
      lcPatAdd(lcPatHit(tx, ty)); needRedraw = true;
    } else if (touched && lcPatDown) {
      lcFx = tx; lcFy = ty; lcPatAdd(lcPatHit(tx, ty)); needRedraw = true;
    } else if (!touched && lcPatDown) {
      lcPatDown = false;
      if (lcLen > 0) {
        if ((lcPurpose == LCP_GATE || lcPurpose == LCP_OLD) && lcLen < LC_PAT_MIN) {
          vibWarn(); lcSetMsg(RPTR("Hubungkan minimal 4 titik"), true); lcResetEntry();
        } else lcSubmit();
      }
      needRedraw = true;
    }
    return;
  }

  // PIN
  if (!touched) { if (lcPress != -1) { lcPress = -1; needRedraw = true; } return; }
  if (!newT) {   // LC_UX_V2: tahan Hapus ~0,6 dtk = hapus semua
    if (lcPress == 11 && lcLen && !lcClrDone && now - lcPressMs > 600) { lcLen = 0; lcBuf[0] = 0; lcClrDone = true; vibTap(); needRedraw = true; }
    return;
  }
  for (int i = 0; i < 12; i++) {
    if (i == 9) continue;
    int cx, cy, r; lcKeyGeom(i, cx, cy, r);
    int dx = tx - cx, dy = ty - cy;
    if (dx * dx + dy * dy > (r + 6) * (r + 6)) continue;
    if (lcLockedNow()) return;   // LC_LOCKOUT_V1: terkunci = abaikan sentuhan, tanpa efek tekan
    lcPress = i; needRedraw = true;
    if (i == 11) { lcPressMs = now; lcClrDone = false; if (lcLen) { lcBuf[--lcLen] = 0; vibTap(); } }
    else lcDigit(i == 10 ? '0' : (char)('1' + i));
    return;
  }
}

// ---------------------------------------------------------------- gambar
static void lcPill(LGFX_Sprite& s, int x, int y, int w, const char* t, uint16_t bg, uint16_t fg) {
  nyxAaRR(s, x, y, w, 24, 12, bg);
  s.setTextColor(fg); s.setCursor(x + w / 2 - s.textWidth(t) / 2, y + 8); s.print(t);
}
static void lcCenter(LGFX_Sprite& s, const char* t, int y, uint16_t col, int size) {
  s.setTextSize(size);
  if (size > 1 && s.textWidth(t) > SCR_W - 20) s.setTextSize(1);
  s.setTextColor(col); s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, y); s.print(t);
  s.setTextSize(1);
}

void drawLockCred(LGFX_Sprite& s) {
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);

  if (lcView == LCV_MENU) {                    // panel kecil di atas layar Pengaturan
    int px, py, pw, ph, bh, gap; lcMenuLayout(px, py, pw, ph, bh, gap);
    drawGlassPanel(s, 0, 0, SCR_W, SCR_H, 0, 0x0000, 150);
    drawGlassPanel(s, px, py, pw, ph, 18, T().surface, 235);
    nyxAaRRRing(s, px, py, pw, ph, 18, blend565(T().surface, T().text, 40));   // LC_MENU_V1: cincin tipis
    lcCenter(s, RPTR("Kunci Layar"), py + 13, T().text, 1);
    const char* lbl[4] = { RPTR("Tanpa Kunci"), "PIN", RPTR("Pola"), RPTR("Batal") };
    for (int i = 0; i < 4; i++) {
      int bx = px + 12, by = py + 34 + i * (bh + gap), bw = pw - 24;
      bool cur = (i < 3 && i == lcMode);
      uint16_t c = cur ? T().accent : T().surface2;
      if (i < 3) nyxAaRR(s, bx, by, bw, bh, bh / 2, c);                            // LC_MENU_V1: pil; Batal = tombol hantu
      nyxAaRRRing(s, bx, by, bw, bh, bh / 2, blend565(c, cur ? (uint16_t)0xFFFF : T().text, 50));
      char b[32]; snprintf(b, sizeof(b), cur ? "%s  (%s)" : "%s", lbl[i], RPTR("aktif"));
      s.setTextColor(cur ? appIconInk(T().accent) : (i == 3 ? T().subtext : T().text));   // LC_MENU_V1
      s.setCursor(bx + bw / 2 - s.textWidth(b) / 2, by + bh / 2 - 4); s.print(b);
    }
    drawToast(s);
    return;
  }

  // ---- papan angka / pola layar penuh ----
  // Latar (wallpaper + redup / backdrop) mahal digambar tiap sentuhan -> cache sekali di transShot, lalu cukup disalin.
  const bool cacheOk = transShot.getBuffer() && transShot.width() == SCR_W && transShot.height() == SCR_H;
  if (cacheOk && lcBgReady) transShot.pushSprite(&s, 0, 0);
  else {
    const bool wp = lcGate && wallpaperReady;
    if (wp) wallpaperImg.pushSprite(&s, 0, 0); else iosBackdrop(s);
    if (wp && !drawBlurBackdrop(s, GLASS_BACKDROP_DIM)) drawGlassPanel(s, 0, 0, SCR_W, SCR_H, 0, 0x0000, 170);   // GLASS_BACKDROP_V1: wallpaper buram asli; gagal -> kabut lama
    if (cacheOk) { s.pushSprite(&transShot, 0, 0); lcBgReady = true; }
  }
  const uint16_t fg  = lcGate ? (uint16_t)0xFFFF : T().text;
  const uint16_t fg2 = lcGate ? (uint16_t)0xDEFB : T().subtext;
  const uint16_t pillBg = lcGate ? blend565(0x0000, 0xFFFF, 50) : T().surface2;
  const uint16_t keyBg  = lcGate ? blend565(0x0000, 0xFFFF, 45) : T().surface2;
  const uint16_t keyRing = lcGate ? blend565(0x0000, 0xFFFF, 95) : blend565(T().surface2, T().text, 45);   // LC_UI_V3
  const uint16_t dotBg   = lcGate ? blend565(0x0000, 0xFFFF, 34) : T().surface2;                           // LC_UI_V3
  const bool pin = (lcKind == LCM_PIN);

  const char* title = "";
  switch (lcPurpose) {
    case LCP_GATE: title = pin ? RPTR("Masukkan PIN") : RPTR("Gambar pola"); break;
    case LCP_OLD:  title = pin ? RPTR("PIN saat ini") : RPTR("Pola saat ini"); break;
    case LCP_NEW1: title = pin ? RPTR("PIN baru (4-6 digit)") : RPTR("Gambar pola baru"); break;
    case LCP_NEW2: title = pin ? RPTR("Ulangi PIN") : RPTR("Ulangi pola"); break;
  }
  s.setTextSize(1); s.setTextColor(fg2); s.setCursor(14, 16); s.print(RPTR("Batal"));   // LC_UI_V3: teks polos (area sentuh tetap 8,8,60x24)
  if (lcLanjutShown()) lcPill(s, SCR_W - 68, 8, 60, RPTR("Lanjut"), T().accent, appIconInk(T().accent));
  lcCenter(s, title, 14, fg, 2);

  char mb[40]; const char* msg = lcMsg; uint16_t mc = lcMsgBad ? T().danger : fg2;
  if (lcLockedNow()) { char tl[16]; lcFmtLeft(tl, sizeof(tl), lcLockLeft()); snprintf(mb, sizeof(mb), "%s %s", RPTR("Coba lagi dalam"), tl); msg = mb; mc = T().danger; }   // LC_LOCKOUT_V1
  if (msg[0]) lcCenter(s, msg, 38, mc, 1);

  if (pin) {
    int n = (lcPurpose == LCP_NEW1) ? LC_PIN_MAX : lcWantLen();
    int sp = 18, x0 = SCR_W / 2 - (n * sp) / 2 + sp / 2;
    unsigned long shT = lcShakeMs ? millis() - lcShakeMs : 9999UL;   // LC_UX_V2
    bool shk = shT < 450UL;
    int shOff = shk ? (int)(sinf(shT * 0.045f) * 9.0f * (1.0f - shT / 450.0f)) : 0;
    {   // LC_UI_V3: kapsul kaca di belakang titik, memerah kalau PIN salah
      int pw = n * sp + 24, px0 = SCR_W / 2 - pw / 2;
      nyxAaRR(s, px0, 46, pw, 20, 10, shk ? blend565(dotBg, T().danger, 90) : dotBg);
    }
    for (int i = 0; i < n; i++) {
      int pdx = x0 + i * sp + shOff;
      if (shk)            nyxAaCircle(s, pdx, 56, 5, T().danger);
      else if (i < lcLen) nyxAaCircle(s, pdx, 56, 5, fg);
      else                nyxAaCircle(s, pdx, 56, 2, fg2);
    }
    for (int i = 0; i < 12; i++) {
      if (i == 9) continue;
      int cx, cy, r; lcKeyGeom(i, cx, cy, r);
      bool pr = (lcPress == i) && !lcLockedNow();   // LC_LOCKOUT_V1: terkunci = tidak ada efek tekan
      if (pr) nyxAaCircleRing(s, cx, cy, r + 3, blend565(keyBg, T().accent, 140));   // LC_UI_V3: halo saat ditekan
      nyxAaCircle(s, cx, cy, r, pr ? T().accent : keyBg);
      if (!pr) nyxAaCircleRing(s, cx, cy, r, keyRing);                               // LC_UI_V3: cincin tipis
      uint16_t tc = pr ? appIconInk(T().accent) : fg;
      if (lcLockedNow()) tc = blend565(keyBg, fg, 90);   // LC_LOCKOUT_V1: angka diredupkan saat terkunci
      if (i == 11) {   // LC_UX_V2: ikon backspace, redup kalau kosong
        uint16_t ic = (lcLen || pr) ? tc : fg2;
        int ax = cx - 12, bx2 = cx - 4, rx = cx + 12, ty2 = cy - 8, by2 = cy + 8;
        s.drawLine(ax, cy, bx2, ty2, ic); s.drawLine(bx2, ty2, rx, ty2, ic); s.drawLine(rx, ty2, rx, by2, ic);
        s.drawLine(rx, by2, bx2, by2, ic); s.drawLine(bx2, by2, ax, cy, ic);
        s.drawLine(cx - 1, cy - 4, cx + 7, cy + 4, ic); s.drawLine(cx + 7, cy - 4, cx - 1, cy + 4, ic);
      } else {
        char d[2] = { (char)(i == 10 ? '0' : '1' + i), 0 };
        static const char* const LC_ABC[10] = { "", "", "ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ" };   // LC_UI_V3
        bool lt = (r >= 22);   // huruf kecil hanya kalau tombolnya cukup besar
        s.setTextSize(2); s.setTextColor(tc); s.setCursor(cx - s.textWidth(d) / 2, cy - (lt ? 13 : 8)); s.print(d); s.setTextSize(1);
        if (lt && d[0] >= '2' && d[0] <= '9') {
          const char* ab = LC_ABC[d[0] - '0'];
          s.setTextColor(pr ? tc : fg2); s.setCursor(cx - s.textWidth(ab) / 2, cy + 5); s.print(ab);
        }
      }
    }
  } else {
    int gx, gy, cell; lcPatGeom(gx, gy, cell);
    auto NX = [&](int n) { return gx + (n % 3) * cell + cell / 2; };
    auto NY = [&](int n) { return gy + (n / 3) * cell + cell / 2; };
    for (int i = 1; i < lcLen; i++) {         // garis tebal (3 garis bergeser)
      int a = lcBuf[i - 1] - '1', b = lcBuf[i] - '1';
      s.drawLine(NX(a), NY(a), NX(b), NY(b), T().accent);
      s.drawLine(NX(a) + 1, NY(a), NX(b) + 1, NY(b), T().accent);
      s.drawLine(NX(a), NY(a) + 1, NX(b), NY(b) + 1, T().accent);
    }
    if (lcPatDown && lcLen > 0) {
      int a = lcBuf[lcLen - 1] - '1';
      s.drawLine(NX(a), NY(a), lcFx, lcFy, T().accent);
      s.drawLine(NX(a) + 1, NY(a), lcFx + 1, lcFy, T().accent);
    }
    for (int n = 0; n < 9; n++) {
      if (lcPatHas(n)) { nyxAaCircleRing(s, NX(n), NY(n), 13, T().accent); nyxAaCircle(s, NX(n), NY(n), 7, T().accent); }
      else             { nyxAaCircleRing(s, NX(n), NY(n), 12, keyRing); nyxAaCircle(s, NX(n), NY(n), 5, fg2); }   // LC_UI_V3
    }
  }
  drawToast(s);
}

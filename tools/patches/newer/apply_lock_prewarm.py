#!/usr/bin/env python3
"""LOCK_PREWARM_V1: pager Home landscape sudah "hangat" begitu layar dibuka kunci.

Masalah: gambar halaman Home (pager landscape, hardware scroll ST7796) baru dibangun SETELAH unlock, dan mode cepat baru
aktif setelah Home diam 250 ms. Geseran pertama sesudah unlock masih lewat jalur lambat.

Perubahan:
  1. Selagi layar TERKUNCI dan diam (landscape, Home), gambar halaman sekarang + tetangga dirender ke PSRAM di belakang
     layar (satu halaman per loop, locked dimatikan sebentar seperti unlockFollowBegin()). Lock screen digambar ulang
     setelahnya, jadi panel tidak berubah. hpLoopGuard() tidak lagi membuang gambar halaman saat terkunci.
  2. Begitu unlock selesai (kedua jalur: zoom dan ikut-jari), mode cepat langsung dimasuki tanpa menunggu diam 250 ms dan
     tanpa penyegaran tetangga dulu (penyegaran dijalankan SETELAH mode aktif).
  3. Wallpaper dimuat ulang saat Luckfox baru tersambung (lfxTick) -> gambar halaman dibuang supaya tidak memakai wallpaper lama.
  4. unlockFollowFinish() kini juga memanggil homeWarmMarkReady() (seperti unlockZoomHome()).
Matikan dengan -DRP_LOCK_PREWARM=0. Cuma mengubah berkas yang sudah ada (tidak ada berkas baru di firmware/phone/).
BETA: belum dites di perangkat.

Pakai dari root repo:
  python3 apply_lock_prewarm.py --check
  python3 apply_lock_prewarm.py
Idempoten. Kalau satu anchor tidak cocok persis 1x, TIDAK ADA berkas yang diubah.
"""
import sys, pathlib
CHECK = "--check" in sys.argv
MARK = "LOCK_PREWARM_V1"
PAGER = pathlib.Path("firmware/phone/pager_renphone.ino")
PHONE = pathlib.Path("firmware/phone/phone.ino")
LOG = pathlib.Path("CHANGELOG.md")
for p in (PAGER, PHONE, LOG):
    if not p.exists():
        sys.exit(f"GAGAL: {p} tidak ada (jalankan dari root repo)")
rd = lambda p: p.read_text(encoding="utf-8", errors="surrogateescape")
pg, ph, cl = rd(PAGER), rd(PHONE), rd(LOG)
if MARK in pg or MARK in ph:
    sys.exit("sudah terpasang (LOCK_PREWARM_V1)")

def sub(text, old, new, name):
    n = text.count(old)
    if n != 1:
        sys.exit(f"GAGAL: anchor '{name}' cocok {n}x (harus 1x). Tidak ada berkas diubah.")
    return text.replace(old, new, 1)

# ---------------- pager_renphone.ino ----------------
pg = sub(pg,
 "static unsigned long hpIdleSince = 0;\nstatic void hpPrewarm(){\n",
 "static unsigned long hpIdleSince = 0;\nstatic unsigned long hpFastUntil = 0;   // LOCK_PREWARM_V1: sampai kapan (millis) mode cepat boleh dimasuki tanpa jeda diam (diisi hpAfterUnlock())\nstatic void hpPrewarm(){\n",
 "hpIdleSince")
pg = sub(pg,
 "  if(now - hpIdleSince < (hpEng.active ? 60UL : 250UL)) return;",
 "  const bool hpFastIn = (int32_t)(hpFastUntil - now) > 0;   // LOCK_PREWARM_V1: baru dibuka kunci -> tak perlu menunggu diam 250 ms\n"
 "  if(!hpFastIn && now - hpIdleSince < (hpEng.active ? 60UL : 250UL)) return;",
 "idle-wait")
pg = sub(pg,
 "  for(int d = -1; d <= 1; d += 2){ ",
 "  for(int d = -1; d <= 1 && (!hpFastIn || hpEng.active); d += 2){   // LOCK_PREWARM_V1: sesudah unlock, penyegaran tetangga menunggu mode aktif\n  ",
 "stale-loop")
pg = sub(pg,
 '    Serial.printf("[hp] pemanasan saat diam: halaman siap + mode aktif (flip=%d)\\n", (int)g.flip);\n',
 '    Serial.printf("[hp] pemanasan saat diam: halaman siap + mode aktif (flip=%d)\\n", (int)g.flip);\n    hpFastUntil = 0;   // LOCK_PREWARM_V1\n',
 "mode-entered")

BLOCK = r'''// ---- LOCK_PREWARM_V1 ----
// Selagi terkunci + diam: render halaman sekarang & tetangganya ke PSRAM (satu per loop) supaya sesudah unlock mode cepat
// langsung aktif. Hardware scroll TIDAK disentuh (panel masih menampilkan lock screen). -DRP_LOCK_PREWARM=0 = mati.
#ifndef RP_LOCK_PREWARM
#define RP_LOCK_PREWARM 1
#endif
static bool hpLockKeep(){ return RP_LOCK_PREWARM && hwlModeLoad() != 0 && hpHwOk(); }
void hpAfterUnlock(){ hpFastUntil = millis() + 3000UL; hpIdleSince = 0; }
void hpFlushImages(){ hpImgInvalidateAll(); hpCanvasPg = -2; hpCurDirty = true; }   // wallpaper/isi Home berubah di belakang layar
static void hpLockPrewarm(){
#if RP_LOCK_PREWARM
  static unsigned long idleSince = 0, blockUntil = 0;
  const unsigned long now = millis();
  const bool diBusy = diPulse || (diState != diTargetState);
  if(!locked || hwlModeLoad() == 0 || !hpGeomOk() || curScreen() != SCR_HOME || !hpHwOk()
     || needRedraw || wasTouched || lockDragging || unlockFollowActive || homeAodActive || appSwitcherOpen
     || controlCenterOpen || notifShadeOpen || powerMenuOpen || diMenuOpen || diBusy
     || callOverlayActive() || lockcredFullscreen() || lcOpen || toastVisibleNow() || nyxThFreezeFrame()){ idleSince = 0; return; }
  if((int32_t)(blockUntil - now) > 0) return;
  if(idleSince == 0){ idleSince = now; return; }
  if(now - idleSince < 800UL) return;
  if(hpN == 0){ homeLayoutEnsure(); homeRecomputeFilter(); }   // boot: Home belum pernah digambar -> homeShowN masih 0
  hpEnsurePages();
  if(hpN < 2){ blockUntil = now + 5000UL; return; }
  const int cur = hpCur;
  const int cand[3] = { cur, cur + 1, cur - 1 };
  int q = -1;
  for(int i = 0; i < 3; i++){ const int c = cand[i]; if(c < 0 || c >= hpN) continue; if(!hpImgGet(c, false)){ q = c; break; } }
  if(q < 0) return;                                              // semua sudah hangat
  const bool sl = locked, sa = homeAodActive;
  locked = false; homeAodActive = false;                         // pola unlockFollowBegin(): render Home, lalu kembalikan
  LGFX_Sprite* im = hpImgGet(q, true);
  locked = sl; homeAodActive = sa;
  hpCanvasPg = -2; needRedraw = true;                            // canvas sekarang berisi Home -> lock screen digambar ulang sebelum push berikutnya
  if(!im){ blockUntil = now + 10000UL; Serial.println("[hp] pemanasan saat terkunci gagal (PSRAM kurang?)"); }
  else { idleSince = now - 650UL; Serial.printf("[hp] pemanasan saat terkunci: halaman %d siap\n", q); }
#endif
}
// ---- /LOCK_PREWARM_V1 ----

'''
pg = sub(pg,
 "void hpLoopGuard(){\n  if(!hpEng.active && (curScreen() != SCR_HOME || locked || !hpGeomOk())",
 BLOCK + "void hpLoopGuard(){\n  if(!hpEng.active && (curScreen() != SCR_HOME || (locked && !hpLockKeep()) || !hpGeomOk())",
 "hpLoopGuard-free")
pg = sub(pg,
 "  if(on) hpPrewarm();\n}\n",
 "  if(on) hpPrewarm();\n  else if(locked) hpLockPrewarm();   // LOCK_PREWARM_V1\n}\n",
 "hpLoopGuard-end")
pg = sub(pg,
 "void hpLoopGuard(){}\n",
 "void hpLoopGuard(){}\nvoid hpAfterUnlock(){}   // LOCK_PREWARM_V1\nvoid hpFlushImages(){}   // LOCK_PREWARM_V1\n",
 "stub")

# ---------------- phone.ino ----------------
ph = sub(ph,
 "void hpLeaveHook(const char*,int); int hpModeGet(); bool hpModeSet(int);",
 "void hpLeaveHook(const char*,int); int hpModeGet(); bool hpModeSet(int); void hpAfterUnlock(); void hpFlushImages();   // LOCK_PREWARM_V1",
 "decl")
ph = sub(ph,
 "  unlockFollowActive=false; lockDragging=false; lockDragY=0;\n  renderCurrentFrame(); push(); needRedraw=false;\n  homeAodWake();\n",
 "  unlockFollowActive=false; lockDragging=false; lockDragY=0;\n  renderCurrentFrame(); push(); needRedraw=false;\n  homeWarmMarkReady(); hpAfterUnlock();   // LOCK_PREWARM_V1: frame Home penuh sudah di panel; mode cepat pager langsung boleh aktif\n  homeAodWake();\n",
 "unlockFollowFinish")
ph = sub(ph,
 "pemanasan cache/pager boleh jalan\n  homeAodWake();\n}\n",
 "pemanasan cache/pager boleh jalan\n  hpAfterUnlock();   // LOCK_PREWARM_V1\n  homeAodWake();\n}\n",
 "unlockZoomHome")
ph = sub(ph,
 'needRedrawNow(); Serial.println("[sd] Luckfox tersambung");',
 'hpFlushImages(); needRedrawNow(); Serial.println("[sd] Luckfox tersambung");  /* LOCK_PREWARM_V1: wallpaper baru -> gambar halaman pager lama dibuang */',
 "lfxTick")

# ---------------- CHANGELOG.md ----------------
ENTRY = ("- Improved: the landscape Home pager is warmed up while the screen is still locked (LOCK_PREWARM_V1). With the lock screen idle, "
 "the current page and its neighbours are rendered into PSRAM in the background, and right after unlock the fast mode starts at once "
 "instead of after 250 ms of stillness. Page images are dropped when the wallpaper is reloaded after Luckfox connects. "
 "Turn off with `-DRP_LOCK_PREWARM=0`. Not yet tested on a device. Script: `apply_lock_prewarm.py`\n")
cl = sub(cl, "## Unreleased\n\n", "## Unreleased\n\n" + ENTRY, "changelog")

if CHECK:
    print("OK: semua anchor cocok 1x (--check, tidak ada berkas diubah)")
else:
    w = lambda p, t: p.write_text(t, encoding="utf-8", errors="surrogateescape")
    w(PAGER, pg); w(PHONE, ph); w(LOG, cl)
    print("OK: LOCK_PREWARM_V1 terpasang di pager_renphone.ino, phone.ino, CHANGELOG.md")

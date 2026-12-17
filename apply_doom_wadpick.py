#!/usr/bin/env python3
"""DOOM_WADPICK_V1: pilih WAD dulu sebelum Doom jalan, tapi HANYA kalau ada lebih dari satu WAD.

Sebelum: Doom otomatis memakai WAD pertama yang ketemu menurut urutan prioritas (doom2, doom1, doom, freedoom2,
freedoom1, plutonia, tnt). Punya beberapa WAD = yang lain tidak pernah bisa dimainkan.

Sesudah: saat app DOOM dibuka, dihitung WAD yang ada di tempat yang akan dipakai (folder Luckfox bila Doom jalan di Luckfox,
selain itu SD lalu FFat). 0 atau 1 WAD = jalur lama persis (langsung main / pesan error lama). 2+ WAD = layar daftar,
ketuk satu untuk mulai. Pilihan terakhir disorot (NVS "doompick"/"last"). Nama file tetap harus salah satu dari 7 nama
yang dikenal engine. Back di layar daftar = keluar ke Home. GBA/NES/Video (emuSys != 0) tidak terpengaruh.

Perubahan hanya di firmware/phone/doom_renphone.ino + CHANGELOG.md (tidak ada berkas baru di firmware/phone/).
BETA: belum dites di perangkat.

Pakai dari root repo:
  python3 apply_doom_wadpick.py --check
  python3 apply_doom_wadpick.py
Idempoten. Kalau satu anchor tidak cocok persis 1x, TIDAK ADA berkas yang diubah.
"""
import sys, pathlib
CHECK = "--check" in sys.argv
MARK = "DOOM_WADPICK_V1"
DOOM = pathlib.Path("firmware/phone/doom_renphone.ino")
LOG = pathlib.Path("CHANGELOG.md")
for p in (DOOM, LOG):
    if not p.exists():
        sys.exit(f"GAGAL: {p} tidak ada (jalankan dari root repo)")
rd = lambda p: p.read_text(encoding="utf-8", errors="surrogateescape")
dm, cl = rd(DOOM), rd(LOG)
if MARK in dm:
    sys.exit("sudah terpasang (DOOM_WADPICK_V1)")

def sub(text, old, new, name):
    n = text.count(old)
    if n != 1:
        sys.exit(f"GAGAL: anchor '{name}' cocok {n}x (harus 1x). Tidak ada berkas diubah.")
    return text.replace(old, new, 1)

# 1. state + doomFindWad menghormati pilihan
dm = sub(dm,
 "static const char* doomFindWad(){\n  const size_t n = sizeof(DOOM_WAD_CANDIDATES)/sizeof(DOOM_WAD_CANDIDATES[0]);\n",
 r'''// DOOM_WADPICK_V1: pilihan WAD dari layar daftar (hanya muncul kalau WAD > 1). doomForceFs: 0 = SD, 1 = FFat, 2 = Luckfox.
static const char* doomForceWad = nullptr;
static int  doomForceFs = -1;
static bool doomPickActive = false, doomPickGo = false;
static const char* doomFindWad(){
  const size_t n = sizeof(DOOM_WAD_CANDIDATES)/sizeof(DOOM_WAD_CANDIDATES[0]);
  if(doomForceWad && doomForceFs == 0 && sdReady && SD_MMC.exists(doomForceWad)){ doomWadFs = &SD_MMC; return doomForceWad; }   // DOOM_WADPICK_V1
  if(doomForceWad && doomForceFs == 1 && ffatReady && FFat.exists(doomForceWad)){ doomWadFs = &FFat; return doomForceWad; }
''', "doomFindWad")

# 2. blok layar pilih (daftar, gambar, sentuh)
BLOCK = r'''
// ---- DOOM_WADPICK_V1 ----
// Layar pilih WAD. Hidup di SCR_DOOM selagi doomPickActive (task Doom belum start, jadi core 0 boleh menggambar).
#define DOOM_PICK_MAX 8
static const char* doomPickName[DOOM_PICK_MAX];
static uint8_t doomPickWhere[DOOM_PICK_MAX];   // 0 SD, 1 FFat, 2 Luckfox
static int doomPickN = 0, doomPickSel = 0;
static void doomPickAdd(const char* nm, uint8_t where){ if(doomPickN < DOOM_PICK_MAX){ doomPickName[doomPickN] = nm; doomPickWhere[doomPickN] = where; doomPickN++; } }
// Daftar WAD di tempat yang AKAN dipakai doomEnter(): folder Luckfox bila Doom jalan di Luckfox (sama syaratnya dgn doomLfxEnter()),
// selain itu SD lalu FFat (nama yang sama di SD dan FFat = satu entri, SD menang, sama dgn doomFindWad()).
static int doomPickBuild(){
  doomPickN = 0;
  const size_t n = sizeof(DOOM_WAD_CANDIDATES)/sizeof(DOOM_WAD_CANDIDATES[0]);
  bool lfx = false;
#if RP_LFX_LINK
  lfx = sdReady && lfxSD.ping() && lfxSD.exists("/.update/play.ok");
  if(lfx){
    for(size_t i = 0; i < n; i++) if(lfxSD.exists(DOOM_WAD_CANDIDATES[i])) doomPickAdd(DOOM_WAD_CANDIDATES[i], 2);
    if(doomPickN == 0) lfx = false;   // WAD tak ada di Luckfox -> jalur lokal, persis doomLfxEnter()
  }
#endif
#if RP_DOOM_LOCAL
  if(!lfx){
    for(size_t i = 0; i < n; i++){
      if(sdReady && SD_MMC.exists(DOOM_WAD_CANDIDATES[i])) doomPickAdd(DOOM_WAD_CANDIDATES[i], 0);
      else if(ffatReady && FFat.exists(DOOM_WAD_CANDIDATES[i])) doomPickAdd(DOOM_WAD_CANDIDATES[i], 1);
    }
  }
#endif
  return doomPickN;
}
static void doomPickLoadLast(){
  doomPickSel = 0;
  Preferences pr;
  if(!pr.begin("doompick", true)) return;
  String last = pr.getString("last", "");
  pr.end();
  if(last.length()) for(int i = 0; i < doomPickN; i++) if(last == doomPickName[i]){ doomPickSel = i; break; }
}
static void doomPickGeom(int& top, int& rowH){
  top = 46;
  int avail = SCR_H - top - 12;
  rowH = avail / (doomPickN > 0 ? doomPickN : 1);
  if(rowH > 40) rowH = 40;
  if(rowH < 22) rowH = 22;
}
static void doomPickDraw(LGFX_Sprite& s){
  s.fillSprite(TFT_BLACK);
  s.setTextColor(TFT_WHITE); s.setTextSize(2);
  s.setCursor(SCR_W/2 - 54, 14); s.print("Pilih WAD");
  int top, rowH; doomPickGeom(top, rowH);
  for(int i = 0; i < doomPickN; i++){
    const int y = top + i * rowH, h = rowH - 4;
    const bool sel = (i == doomPickSel);
    s.fillRoundRect(14, y, SCR_W - 28, h, 6, sel ? T().accent : T().surface2);
    s.setTextSize(2); s.setTextColor(sel ? TFT_BLACK : TFT_WHITE);
    s.setCursor(24, y + (h - 16) / 2); s.print(doomPickName[i] + 1);   // tanpa "/" di depan
    const char* tag = doomPickWhere[i] == 0 ? "SD" : doomPickWhere[i] == 1 ? "FFat" : "Luckfox";
    s.setTextSize(1); s.setTextColor(sel ? TFT_BLACK : T().subtext);
    s.setCursor(SCR_W - 24 - (int)strlen(tag) * 6, y + (h - 8) / 2); s.print(tag);
  }
  drawBack(s);
}
static void doomPickChoose(int i){
  if(i < 0 || i >= doomPickN) return;
  { Preferences pr; if(pr.begin("doompick", false)){ pr.putString("last", doomPickName[i]); pr.end(); } }
  doomForceWad = doomPickName[i]; doomForceFs = doomPickWhere[i];
  doomPickActive = false; doomPickGo = true;   // doomEnter() jangan hapus pilihan ini & jangan tampilkan daftar lagi
  doomEnter();
  needRedrawNow();
}
static void doomPickTouch(int x, int y, bool isNew){
  if(!isNew) return;
  if(isBack(x, y)){ navBack(); return; }       // doomExit() mereset layar pilih
  int top, rowH; doomPickGeom(top, rowH);
  if(x < 14 || x > SCR_W - 14 || y < top) return;
  doomPickChoose((y - top) / rowH);
}
// ---- /DOOM_WADPICK_V1 ----
'''
dm = sub(dm, "\nextern volatile uint32_t padFrames; // gamepad_renphone.ino\n",
         BLOCK + "\nextern volatile uint32_t padFrames; // gamepad_renphone.ino\n", "padFrames")

# 3. doomEnter: reset pilihan lama + tampilkan daftar kalau WAD > 1
dm = sub(dm, 'void doomEnter(){\n  doomErrorMsg = "";\n',
 'void doomEnter(){\n  doomErrorMsg = "";\n'
 '  if(!doomPickGo){ doomForceWad = nullptr; doomForceFs = -1; }   // DOOM_WADPICK_V1: dibuka baru = pilih ulang\n'
 '  doomPickGo = false; doomPickActive = false;\n', "doomEnter-top")
dm = sub(dm,
 '#if RP_LFX_LINK\n  if(emuSys){ if(!doomLfxEnter()) doomErrorMsg = "Luckfox tidak menjawab."; return; }   // EMU_LFX_V1\n',
 '  if(!emuSys && !doomForceWad && doomPickBuild() >= 2){   // DOOM_WADPICK_V1: lebih dari satu WAD -> pilih dulu\n'
 '    doomPrevOrient = currentOrient;   // doomExit() dari layar pilih tidak boleh memutar ke orientasi basi\n'
 '    doomPickLoadLast();\n'
 '    doomPickActive = true; needRedrawNow(); return;\n'
 '  }\n'
 '#if RP_LFX_LINK\n  if(emuSys){ if(!doomLfxEnter()) doomErrorMsg = "Luckfox tidak menjawab."; return; }   // EMU_LFX_V1\n',
 "doomEnter-pick")

# 4. doomExit mereset
dm = sub(dm, "void doomExit(){\n  if(doomTaskHandle != nullptr){\n",
 "void doomExit(){\n  doomPickActive = false; doomPickGo = false; doomForceWad = nullptr; doomForceFs = -1;   // DOOM_WADPICK_V1\n  if(doomTaskHandle != nullptr){\n",
 "doomExit")

# 5. sentuh
dm = sub(dm,
 "void doomTouch(int x,int y,bool held,bool isNew){ if(emuSys == 3){ vidTouch(x,y,isNew); return; } doomTouchSlot(0,x,y,held,isNew); }\n"
 "void doomTouch2(int x,int y,bool held,bool isNew){ if(emuSys != 3) doomTouchSlot(1,x,y,held,isNew); }\n",
 "void doomTouch(int x,int y,bool held,bool isNew){ if(emuSys == 3){ vidTouch(x,y,isNew); return; } if(doomPickActive){ doomPickTouch(x,y,isNew); return; } doomTouchSlot(0,x,y,held,isNew); }   // DOOM_WADPICK_V1\n"
 "void doomTouch2(int x,int y,bool held,bool isNew){ if(emuSys != 3 && !doomPickActive) doomTouchSlot(1,x,y,held,isNew); }\n",
 "doomTouch")

# 6. gambar
dm = sub(dm, "void drawDoom(LGFX_Sprite& s){\n  s.fillSprite(TFT_BLACK);\n",
 "void drawDoom(LGFX_Sprite& s){\n  s.fillSprite(TFT_BLACK);\n  if(doomPickActive && !emuSys){ doomPickDraw(s); return; }   // DOOM_WADPICK_V1\n",
 "drawDoom")

# 7. jalur Luckfox menghormati pilihan
dm = sub(dm,
 "  for(size_t i = 0; i < n; i++) if(lfxSD.exists(DOOM_WAD_CANDIDATES[i])){ doomWadSel = DOOM_WAD_CANDIDATES[i]; break; }\n",
 "  if(doomForceWad && doomForceFs == 2 && lfxSD.exists(doomForceWad)) doomWadSel = doomForceWad;   // DOOM_WADPICK_V1\n"
 "  if(!doomWadSel) for(size_t i = 0; i < n; i++) if(lfxSD.exists(DOOM_WAD_CANDIDATES[i])){ doomWadSel = DOOM_WAD_CANDIDATES[i]; break; }\n",
 "doomLfxEnter-scan")

ENTRY = ("- New: choose the Doom WAD before playing (DOOM_WADPICK_V1). When more than one supported WAD is present (doom2, doom1, doom, "
 "freedoom2, freedoom1, plutonia, tnt; in the Luckfox folder when Doom runs on Luckfox, otherwise on SD then FFat), opening *DOOM* shows a "
 "list and a tap starts that WAD; the last choice is highlighted. With zero or one WAD nothing changes. Not yet tested on a device. "
 "Script: `apply_doom_wadpick.py`\n")
cl = sub(cl, "## Unreleased\n\n", "## Unreleased\n\n" + ENTRY, "changelog")

if CHECK:
    print("OK: semua anchor cocok 1x (--check, tidak ada berkas diubah)")
else:
    w = lambda p, t: p.write_text(t, encoding="utf-8", errors="surrogateescape")
    w(DOOM, dm); w(LOG, cl)
    print("OK: DOOM_WADPICK_V1 terpasang di doom_renphone.ino dan CHANGELOG.md")

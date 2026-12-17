#!/usr/bin/env python3
# apply_mc_app.py (MC_APP_V1): app "Minecraft" di HP + peluncur di Luckfox.
# Jalankan dari root repo (setelah apply_mc_release.py):  python3 apply_mc_app.py
# Mengubah 5 berkas:
#   firmware/phone/phone.ino               enum SCR_MC, entri apps[] "Minecraft", APP_COUNT, kategori Game, ikon kubus, warna
#   firmware/phone/doom_renphone.ino       emuSys = 4 (Minecraft), layar peluncur (mcEnter/drawMc/mcTouch), kontrol blok
#   firmware/spi_link/luckfox/updater.sh   mccap + mcrun (baca /.update/MC, jalankan mc)
#   firmware/spi_link/accretion_mc/README.md, CHANGELOG-accretion-v3.md
import sys, os

TAG = "MC_APP_V1"

def patch(path, pairs):
    s = open(path, encoding="utf-8").read()
    if TAG in s:
        print("lewati (sudah dipatch):", path); return
    for old, new in pairs:
        n = s.count(old)
        if n != 1:
            sys.exit("GAGAL %s: potongan ditemukan %d kali (harus 1):\n%s" % (path, n, old[:200]))
        s = s.replace(old, new)
    open(path, "w", encoding="utf-8").write(s)
    print("ok:", path)

PH   = "firmware/phone/phone.ino"
DM   = "firmware/phone/doom_renphone.ino"
UPD  = "firmware/spi_link/luckfox/updater.sh"
RD   = "firmware/spi_link/accretion_mc/README.md"
CL   = "CHANGELOG-accretion-v3.md"
for f in (PH, DM, UPD, RD, CL, "firmware/spi_link/accretion_mc/mc_core.h"):
    if not os.path.exists(f):
        sys.exit("berkas tidak ada: %s (jalankan dari root repo, setelah apply_mc_release.py)" % f)
if "MC_LFX_V1" not in open(UPD, encoding="utf-8").read():
    sys.exit("jalankan apply_mc_release.py dulu (updater.sh belum mengenal program mc)")

# =====================================================================
# 1. phone.ino
# =====================================================================
ICON_T = r'''    case '&': { // MC_APP_V1: Minecraft: kubus isometrik (atas + kanan terisi, kiri garis)
      const int w = max(9, r - 5), dx = (w * 7) / 8, hy = w / 2;
      nyxAaTri(s, cx, cy - w, cx + dx, cy - hy, cx, cy, ic);
      nyxAaTri(s, cx, cy - w, cx, cy, cx - dx, cy - hy, ic);
      nyxAaTri(s, cx + dx, cy - hy, cx + dx, cy + hy, cx, cy + w, ic);
      nyxAaTri(s, cx + dx, cy - hy, cx, cy + w, cx, cy, ic);
      s.drawLine(cx, cy, cx + dx, cy - hy, bgCircle);                 // pemisah atas / kanan
      s.drawLine(cx, cy, cx, cy + w, bgCircle);                       // pemisah kiri / kanan
      s.drawLine(cx - dx, cy - hy, cx - dx, cy + hy, ic);
      s.drawLine(cx - dx, cy + hy, cx, cy + w - 1, ic);
      s.drawLine(cx - dx + 1, cy - hy, cx - dx + 1, cy + hy, ic);
      break;
    }
'''
patch(PH, [
  ("SCR_LANGIT, SCR_TERM };",
   "SCR_LANGIT, SCR_TERM,\n              SCR_MC };   // MC_APP_V1: peluncur Minecraft (permainannya memakai layar SCR_DOOM)"),
  ("void emuEnter(); void emuExit(); void drawEmu(LGFX_Sprite&); void emuTouch(int,int,bool,bool);   // EMU_LFX_V1\n",
   "void emuEnter(); void emuExit(); void drawEmu(LGFX_Sprite&); void emuTouch(int,int,bool,bool);   // EMU_LFX_V1\n"
   "void mcEnter(); void mcExit(); void drawMc(LGFX_Sprite&); void mcTouch(int,int,bool,bool);   // MC_APP_V1\n"),
  ("  { \"Terminal\", '$', 0, termEnter, termExit, drawTerm, termTouch, SCR_TERM },   // LFX_TERM_V1\n#endif\n};",
   "  { \"Terminal\", '$', 0, termEnter, termExit, drawTerm, termTouch, SCR_TERM },   // LFX_TERM_V1\n"
   "  { \"Minecraft\", '&', 0, mcEnter, mcExit, drawMc, mcTouch, SCR_MC },   // MC_APP_V1: paling akhir, indeks apps[] lain tidak bergeser\n#endif\n};"),
  ("#define APP_COUNT (56 - RP_NASA_N)   // LFX_TERM_V1 + MAPS_V1",
   "#define APP_COUNT (57 - RP_NASA_N)   // LFX_TERM_V1 + MAPS_V1 + MC_APP_V1"),
  ("    case SCR_MAZE: case SCR_INF: case SCR_NES: case SCR_DOOM: case SCR_PPU: case SCR_CHESS:\n",
   "    case SCR_MAZE: case SCR_INF: case SCR_NES: case SCR_DOOM: case SCR_PPU: case SCR_CHESS: case SCR_MC:   // MC_APP_V1\n"),
  ("curScreen()==SCR_LANGIT || curScreen()==SCR_TERM){",
   "curScreen()==SCR_LANGIT || curScreen()==SCR_TERM || curScreen()==SCR_MC){"),
  ("    case '$': { // LFX_TERM_V1: Terminal: >_\n", ICON_T + "    case '$': { // LFX_TERM_V1: Terminal: >_\n"),
  ("  for(int i=0;i<APP_COUNT;i++) apps[i].color=modernTone(apps[i].color); // UI-MODERN: lembutkan warna neon\n",
   "#if RP_LFX_LINK\n  apps[APP_COUNT-1].color=0x5DC9; // MC_APP_V1: Minecraft - hijau rumput\n#endif\n"
   "  for(int i=0;i<APP_COUNT;i++) apps[i].color=modernTone(apps[i].color); // UI-MODERN: lembutkan warna neon\n"),
])

# =====================================================================
# 2. doom_renphone.ino
# =====================================================================
LAUNCHER = r'''
// =================================================================
// MC_APP_V1 -- app "Minecraft": layar peluncur. Dunianya (program `mc`, accretion_mc/) jalan di Luckfox dan tampil lewat
// layar main DOOM yang sama (emuSys = 4): ketuk Main -> /.update/MC ditulis -> updater.sh menjalankan mc -> frame datang.
// Kontrol sama dengan DOOM (joystick kiri, geser kanan = lihat, tombol bulat), lihat README accretion_mc.
// =================================================================
static bool mcReady = false, mcDown = false;
static int mcDX = 0, mcDY = 0;
#define MC_BTN_H 44
static int mcPlayY(){ return SCR_H - 88; }
static int mcDetY(){ return SCR_H - 38; }

void mcEnter(){
  mcReady = false; mcDown = false; mcDetail = false;
  { Preferences pr; if(pr.begin("ui", false)){ mcDetail = pr.getInt("mcdet", 0) != 0; pr.end(); } }
  if(sdReady && lfxSD.ping()) mcReady = lfxSD.exists("/.update/mc.ok");
  needRedraw = true;
}
void mcExit(){ mcDown = false; }

static void mcStart(){
  if(!mcReady){ showToast("Jalankan Update Luckfox dulu"); return; }
  emuRom[0] = 0; emuSys = 4;
  vibTap();
  navPush(SCR_DOOM);
}

void drawMc(LGFX_Sprite& s){
  s.fillSprite(T().bg);
  drawStatusBar(s);
  // logo blok rumput 7x7 kotak
  const int L = min(56, (SCR_H - STATUS_H) / 5), p = max(3, L / 7);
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
  s.setTextColor(mcReady ? T().subtext : T().danger);
  { const char* t = mcReady ? "Dunia blok - jalan di Luckfox" : "Jalankan Update Luckfox dulu"; s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, y); s.print(t); }
  y += 18;
  if(SCR_H >= 300){
    static const char* const HINT[4] = {
      "HAN hancurkan blok   TAR taruh blok",
      "LOM lompat   LARI lari   < > ganti blok",
      "tahan LIHAT + stik atas/bawah: dongak",
      "QS/QL simpan/muat (keluar = tersimpan)" };
    s.setTextColor(T().subtext);
    for(int i = 0; i < 4; i++){ s.setCursor(SCR_W / 2 - s.textWidth(HINT[i]) / 2, y); s.print(HINT[i]); y += 14; }
  }
  const int py = mcPlayY(), dy = mcDetY();
  s.fillRoundRect(16, py, SCR_W - 32, MC_BTN_H, 10, mcReady ? T().accent : T().surface);
  s.setTextSize(2); s.setTextColor(mcReady ? T().bg : T().subtext);
  { const char* t = "Main"; s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, py + 15); s.print(t); }
  s.fillRoundRect(16, dy, SCR_W - 32, 30, 8, T().surface);
  s.setTextSize(1); s.setTextColor(T().text);
  { const char* t = mcDetail ? "Detail: Tajam (berat)" : "Detail: Ringan (cepat)"; s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, dy + 11); s.print(t); }
  drawBack(s); drawToast(s);
}

void mcTouch(int x, int y, bool held, bool isNew){
  if(isNew){
    if(isBack(x, y)){ mcDown = false; navBack(); return; }
    mcDown = true; mcDX = x; mcDY = y;
    return;
  }
  if(held || !mcDown) return;                       // aksi dijalankan saat jari dilepas
  mcDown = false;
  if(mcDY >= mcPlayY() && mcDY < mcPlayY() + MC_BTN_H){ mcStart(); return; }
  if(mcDY >= mcDetY() - 4 && mcDY < mcDetY() + 34){
    mcDetail = !mcDetail;
    { Preferences pr; if(pr.begin("ui", false)){ pr.putInt("mcdet", mcDetail ? 1 : 0); pr.end(); } }
    vibTap(); needRedraw = true;
  }
}
'''

SEND_MC = r'''  if(emuSys == 4){                                         // MC_APP_V1: baris 1 = skala render (1 tajam, 2 ringan)
    lfxSD.mkdir("/.update"); lfxSD.remove("/.update/MC.tmp");
    File m = lfxSD.open("/.update/MC.tmp", "w");
    if(!m) return false;
    m.print(mcDetail ? "1\n" : "2\n"); m.close();
    return lfxSD.rename("/.update/MC.tmp", "/.update/MC");
  }
'''

patch(DM, [
  ("static uint8_t emuSys = 0;          // EMU_LFX_V1: 0 = DOOM, 1 = GBA, 2 = NES, 3 = video mp4 (layar main dipakai bersama)\n",
   "static uint8_t emuSys = 0;          // EMU_LFX_V1: 0 = DOOM, 1 = GBA, 2 = NES, 3 = video mp4, 4 = Minecraft (MC_APP_V1) (layar main dipakai bersama)\n"
   "static bool mcDetail = false;       // MC_APP_V1: true = render tajam (scale 1), false = ringan (scale 2)\n"
   "#define EMU_PAD (emuSys && emuSys != 4)   // MC_APP_V1: tata letak gamepad emulator (GBA/NES/video); Minecraft memakai tata letak DOOM\n"),
  # label tombol bulat (overlay band)
  ('  doomOvlAdd(doomFireCx()-22, doomFireCy()-22, 45, 45, 0, 22, emuSys ? "A" : "F",  0xF800);\n'
   '  doomOvlAdd(doomUseCx()-16,  doomUseCy()-16,  33, 33, 0, 16, emuSys ? "B" : "U",  0x07E0);\n'
   '  doomOvlAdd(doomOkCx()-14,   doomOkCy()-14,   29, 29, 0, 14, emuSys ? "ST" : "OK", 0x001F);\n',
   '  doomOvlAdd(doomFireCx()-22, doomFireCy()-22, 45, 45, 0, 22, emuSys == 4 ? "HAN" : emuSys ? "A" : "F",  0xF800);   // MC_APP_V1\n'
   '  doomOvlAdd(doomUseCx()-16,  doomUseCy()-16,  33, 33, 0, 16, emuSys == 4 ? "TAR" : emuSys ? "B" : "U",  0x07E0);\n'
   '  doomOvlAdd(doomOkCx()-14,   doomOkCy()-14,   29, 29, 0, 14, emuSys == 4 ? "LOM" : emuSys ? "ST" : "OK", 0x001F);\n'),
  ('  if(emuSys){                       // EMU: L/R; tombol pause = SELECT\n',
   '  if(EMU_PAD){                      // EMU: L/R; tombol pause = SELECT\n'),
  ('  lbl(SCR_W-40, doomWpCy()+24, "SENJATA", EDGE);\n',
   '  lbl(SCR_W-40, doomWpCy()+24, emuSys == 4 ? "BLOK" : "SENJATA", EDGE);   // MC_APP_V1\n'),
  ('  lbl(doomRunCx(),doomRunCy(),"RUN",TFT_BLACK);\n',
   '  lbl(doomRunCx(),doomRunCy(),emuSys == 4 ? "LARI" : "RUN",TFT_BLACK);\n'),
  ('  lbl(doomMapCx(),doomMapCy(),"MAP",TFT_WHITE);\n',
   '  lbl(doomMapCx(),doomMapCy(),emuSys == 4 ? "LIHAT" : "MAP",TFT_WHITE);\n'),
  # label tombol bulat (digambar langsung)
  ('  btn(doomFireCx(),  doomFireCy(),  22, emuSys ? "A" : "F",  0xF800 /*red*/);\n'
   '  btn(doomUseCx(),   doomUseCy(),   16, emuSys ? "B" : "U",  0x07E0 /*green*/);\n'
   '  btn(doomOkCx(),    doomOkCy(),    14, emuSys ? "ST" : "OK", 0x001F /*blue*/);\n',
   '  btn(doomFireCx(),  doomFireCy(),  22, emuSys == 4 ? "HAN" : emuSys ? "A" : "F",  0xF800 /*red*/);   // MC_APP_V1\n'
   '  btn(doomUseCx(),   doomUseCy(),   16, emuSys == 4 ? "TAR" : emuSys ? "B" : "U",  0x07E0 /*green*/);\n'
   '  btn(doomOkCx(),    doomOkCy(),    14, emuSys == 4 ? "LOM" : emuSys ? "ST" : "OK", 0x001F /*blue*/);\n'),
  # sentuhan
  ('      else if(emuSys && doomInCirc(x,y,doomWpPrevCx(),doomWpCy(),17)){ doomSlotExt[s] = DEXT_STRAFE_L; doomSlotBtn[s]=true; }   // EMU: L (ditahan)\n'
   '      else if(emuSys && doomInCirc(x,y,doomWpNextCx(),doomWpCy(),17)){ doomSlotExt[s] = DEXT_STRAFE_R; doomSlotBtn[s]=true; }   // EMU: R (ditahan)\n'
   '      else if(!emuSys && doomInCirc(x,y,doomWpPrevCx(),doomWpCy(),17)){    doomExtLatch(DEXT_WPN_PREV); doomSlotBtn[s]=true; }\n'
   '      else if(!emuSys && doomInCirc(x,y,doomWpNextCx(),doomWpCy(),17)){    doomExtLatch(DEXT_WPN_NEXT); doomSlotBtn[s]=true; }\n'
   '      else if(!emuSys && doomInCirc(x,y,doomMapCx(),doomMapCy(),20)){      doomExtLatch(DEXT_MAP);      doomSlotBtn[s]=true; }\n'
   '      else if(!emuSys && doomInCirc(x,y,doomRunCx(),doomRunCy(),22)){      doomSlotExt[s] = doomSlotExt[s] | DEXT_RUN; doomSlotBtn[s]=true; }\n',
   '      else if(EMU_PAD && doomInCirc(x,y,doomWpPrevCx(),doomWpCy(),17)){ doomSlotExt[s] = DEXT_STRAFE_L; doomSlotBtn[s]=true; }   // EMU: L (ditahan)\n'
   '      else if(EMU_PAD && doomInCirc(x,y,doomWpNextCx(),doomWpCy(),17)){ doomSlotExt[s] = DEXT_STRAFE_R; doomSlotBtn[s]=true; }   // EMU: R (ditahan)\n'
   '      else if(!EMU_PAD && doomInCirc(x,y,doomWpPrevCx(),doomWpCy(),17)){    doomExtLatch(DEXT_WPN_PREV); doomSlotBtn[s]=true; }\n'
   '      else if(!EMU_PAD && doomInCirc(x,y,doomWpNextCx(),doomWpCy(),17)){    doomExtLatch(DEXT_WPN_NEXT); doomSlotBtn[s]=true; }\n'
   '      else if(!EMU_PAD && doomInCirc(x,y,doomMapCx(),doomMapCy(),20)){      // MC_APP_V1: Minecraft menahan LIHAT (dongak/tunduk), DOOM cukup sekali ketuk\n'
   '        if(emuSys == 4) doomSlotExt[s] = doomSlotExt[s] | DEXT_MAP; else doomExtLatch(DEXT_MAP);\n'
   '        doomSlotBtn[s]=true; }\n'
   '      else if(!EMU_PAD && doomInCirc(x,y,doomRunCx(),doomRunCy(),22)){      doomSlotExt[s] = doomSlotExt[s] | DEXT_RUN; doomSlotBtn[s]=true; }\n'),
  ('      if(ox < -SD){ if(emuSys) m |= (1u<<DBTN_LEFT);  else e |= DEXT_STRAFE_L; }\n'
   '      if(ox >  SD){ if(emuSys) m |= (1u<<DBTN_RIGHT); else e |= DEXT_STRAFE_R; }\n',
   '      if(ox < -SD){ if(EMU_PAD) m |= (1u<<DBTN_LEFT);  else e |= DEXT_STRAFE_L; }\n'
   '      if(ox >  SD){ if(EMU_PAD) m |= (1u<<DBTN_RIGHT); else e |= DEXT_STRAFE_R; }\n'),
  ('  if(emuSys){ doomApplyMasks(); return; }   // EMU: tidak ada geser-toleh\n',
   '  if(EMU_PAD){ doomApplyMasks(); return; }   // EMU: tidak ada geser-toleh\n'),
  # kirim perintah main
  ('  if(emuSys){                                              // EMU_LFX_V1: baris 1 = sistem, baris 2 = ROM\n',
   SEND_MC + '  if(emuSys){                                              // EMU_LFX_V1: baris 1 = sistem, baris 2 = ROM\n'),
  # pesan galat
  ('          err = emuSys ? "Emulator tidak mengirim gambar.\\nCek: Update Luckfox sudah dijalankan\\ndan file ROM tidak rusak." :',
   '          err = emuSys == 4 ? "Minecraft tidak mengirim gambar.\\nCek: Update Luckfox sudah dijalankan\\n(program mc terpasang), kabel SPI." : emuSys ? "Emulator tidak mengirim gambar.\\nCek: Update Luckfox sudah dijalankan\\ndan file ROM tidak rusak." :'),
  ('err = emuSys ? "Emulator di Luckfox berhenti." : "DOOM di Luckfox sudah selesai.";',
   'err = emuSys == 4 ? "Minecraft di Luckfox berhenti." : emuSys ? "Emulator di Luckfox berhenti." : "DOOM di Luckfox sudah selesai.";'),
  # geser-lihat (mouse) aktif untuk Minecraft
  ('      doomLfxMouseOK = !emuSys && (h.flags & DOOM_LFX_FLAG_MOUSE) != 0;   // DOOM_LFX_SPARSE_MOUSE_V1\n',
   '      doomLfxMouseOK = (!emuSys || emuSys == 4) && (h.flags & DOOM_LFX_FLAG_MOUSE) != 0;   // DOOM_LFX_SPARSE_MOUSE_V1 (+ MC_APP_V1)\n'),
  # nama di layar fallback
  ('s.print(emuSys == 1 ? "GBA" : emuSys == 2 ? "NES" : emuSys == 3 ? "VIDEO" : "DOOM");',
   's.print(emuSys == 1 ? "GBA" : emuSys == 2 ? "NES" : emuSys == 3 ? "VIDEO" : emuSys == 4 ? "MINECRAFT" : "DOOM");'),
  # layar peluncur
  ('  navPush(SCR_DOOM);\n}\n#endif  // RP_LFX_LINK\n',
   '  navPush(SCR_DOOM);\n}\n' + LAUNCHER + '#endif  // RP_LFX_LINK\n'),
])

# =====================================================================
# 3. updater.sh (Luckfox)
# =====================================================================
MCRUN = r'''# MC_APP_V1: ESP32 menulis $UP/MC (baris 1: skala render 1 = tajam, 2 = ringan). Program $ROOT/.bin/mc, dunia disimpan di
# $ROOT/.savegame/mcworld.dat (mc dijalankan dari $ROOT).
mccap() {
  if [ -f "$ROOT/.bin/mc" ]; then [ -f "$UP/mc.ok" ] || echo 1 >"$UP/mc.ok"; else rm -f "$UP/mc.ok"; fi
}
mcrun() {
  { IFS= read -r sc; } <"$UP/MC"; rm -f "$UP/MC"
  sc=$(printf %s "$sc" | tr -d '\r')
  case "$sc" in 1|2) ;; *) sc=2 ;; esac
  d=$ROOT/.bin/mc
  if [ ! -f "$d" ]; then state playerr nofile mc; return; fi
  x=$(xbin "$d") || { state playerr noexec mc; return; }
  cl=$(tr -d '\r' <"$CONF" | grep -v '^#' | head -n 1)
  hs=$(echo "$cl" | sed -n 's/.*-g *\([0-9][0-9]*\).*/\1/p'); [ -n "$hs" ] || hs=54
  sp=$(echo "$cl" | sed -n 's/.*-s *\([0-9][0-9]*\).*/\1/p')
  halt_d
  ( cd "$ROOT" && exec "$x" -scale "$sc" -hs "$hs" ${sp:+-spihz $sp} ) >>"$LOG" 2>&1 &
  DP=$!
  state playing mc
  wait $DP; DP=
  [ "$x" = "$d" ] || rm -f "$x"
  state play-ended mc
  start_d
}
'''
patch(UPD, [
  ('"$new/.update/MP4" "$new/.update/state"',
   '"$new/.update/MP4" "$new/.update/MC" "$new/.update/state"'),
  ('restore() { [ -f "$1.old" ] && mv -f "$1.old" "$1"; rm -f "$1.trial"; sync; }\n',
   MCRUN + 'restore() { [ -f "$1.old" ] && mv -f "$1.old" "$1"; rm -f "$1.trial"; sync; }\n'),
  ('  mp4cap\n  wppcap\n', '  mp4cap\n  mccap\n  wppcap\n'),
  ('  [ -f "$UP/MP4" ] && mp4run\n', '  [ -f "$UP/MP4" ] && mp4run\n  [ -f "$UP/MC" ] && mcrun\n'),
])

# =====================================================================
# 4. dokumentasi
# =====================================================================
s = open(RD, encoding="utf-8").read()
if TAG not in s:
    a = s.index("## Belum ada")
    s = s[:a] + (
"## App di HP (MC_APP_V1)\n"
"App **Minecraft** ada di Home (kategori Game). Ketuk **Main**: HP menulis `/.update/MC`, `updater.sh` menjalankan `mc`, frame tampil di\n"
"layar main DOOM yang sama. Tombol *Detail* memilih render ringan (`-scale 2`, bawaan) atau tajam (`-scale 1`, berat); pilihan tersimpan.\n"
"Kalau tombol Main abu-abu: jalankan **Update > Luckfox** supaya `mc` dan `updater.sh` terbaru terpasang (`/.update/mc.ok` muncul).\n"
"Dunia tersimpan otomatis saat keluar (ketuk Back 2x) atau link putus.\n\n"
"| Tombol di HP | Fungsi |\n|---|---|\n"
"| Joystick kiri | maju / mundur / geser samping |\n| Geser jari di kanan layar | lihat kiri-kanan |\n"
"| HAN (bulat merah, tahan) | hancurkan blok yang disorot |\n| TAR (bulat hijau) | taruh blok hotbar |\n| LOM (bulat biru) | lompat |\n"
"| LARI (kuning, tahan) | lari |\n| LIHAT (tahan) + stik atas/bawah | dongak / tunduk |\n| < > atau tombol jeda | ganti blok hotbar |\n| QS / QL | simpan / muat dunia |\n\n"
"## Belum ada\n"
"Geseran vertikal untuk dongak/tunduk (sementara: tahan LIHAT + stik), suara, air, siang-malam, mob. Renderer ESP32-S3 untuk varian lain juga belum.\n")
    open(RD, "w", encoding="utf-8").write(s); print("ok:", RD)

s = open(CL, encoding="utf-8").read()
if TAG not in s:
    marker = "## Unreleased\n"
    if s.count(marker) != 1: sys.exit("GAGAL %s: '## Unreleased' tidak ditemukan sekali" % CL)
    s = s.replace(marker, marker +
      "- New: **Minecraft** app on the phone (MC_APP_V1). A launcher screen (Home, Game category) writes `/.update/MC`; `updater.sh` (`mccap`/`mcrun`) runs `mc` on the Luckfox with `-scale 2` (light, default) or `-scale 1` (sharp), and the world shows on the DOOM play screen with the DOOM touch layout (joystick, drag to look, break/place/jump, hold LIHAT + stick to look up/down). Needs *Update > Luckfox* once. Script: `apply_mc_app.py`.\n")
    open(CL, "w", encoding="utf-8").write(s); print("ok:", CL)
print("selesai")

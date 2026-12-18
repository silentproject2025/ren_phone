#!/usr/bin/env python3
# apply_tgl_app.py (TGL_APP_V1): app "TinyGL" di HP (Home, kategori Game) yang menjalankan program `tgl` di Luckfox.
# Jalankan dari root repo, SESUDAH apply_mc_app.py dan apply_tgl_release.py:  python3 apply_tgl_app.py
# Memakai jalur yang sama dengan app Minecraft: HP menulis /.update/MC (baris 1 = skala, baris 2 = "tgl"),
# updater.sh menjalankan $ROOT/.bin/tgl, frame tampil di layar main DOOM.
# Mengubah: phone.ino, doom_renphone.ino, updater.sh, tgl_demo/README.md, CHANGELOG-accretion-v3.md
import sys, os

TAG = "TGL_APP_V1"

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

PH  = "firmware/phone/phone.ino"
DM  = "firmware/phone/doom_renphone.ino"
UPD = "firmware/spi_link/luckfox/updater.sh"
RD  = "firmware/spi_link/tgl_demo/README.md"
CL  = "CHANGELOG-accretion-v3.md"
for f in (PH, DM, UPD, RD, CL):
    if not os.path.exists(f):
        sys.exit("berkas tidak ada: %s (jalankan dari root repo)" % f)
if "MC_APP_V1" not in open(PH, encoding="utf-8").read():
    sys.exit("jalankan apply_mc_app.py dulu (app Minecraft belum ada)")
if "TGL_LFX_V1" not in open(UPD, encoding="utf-8").read():
    sys.exit("jalankan apply_tgl_release.py dulu (updater.sh belum mengenal program tgl)")

# =====================================================================
# 1. phone.ino
# =====================================================================
ICON = r'''    case '^': { // TGL_APP_V1: TinyGL: kubus kawat (dua persegi digeser + empat rusuk)
      const int w = max(8, r - 8), o = max(4, w / 2);
      const int fx = cx - w - o / 2, fy = cy - w + o / 2, bx = cx - w + o / 2, by = cy - w - o / 2;
      s.drawRect(fx, fy, 2 * w, 2 * w, ic); s.drawRect(fx + 1, fy + 1, 2 * w - 2, 2 * w - 2, ic);
      s.drawRect(bx, by, 2 * w, 2 * w, ic);
      s.drawLine(fx, fy, bx, by, ic); s.drawLine(fx + 2 * w, fy, bx + 2 * w, by, ic);
      s.drawLine(fx, fy + 2 * w, bx, by + 2 * w, ic); s.drawLine(fx + 2 * w, fy + 2 * w, bx + 2 * w, by + 2 * w, ic);
      break;
    }
'''
patch(PH, [
  (r"SCR_MC };   // MC_APP_V1: peluncur Minecraft (permainannya memakai layar SCR_DOOM)",
   r"SCR_MC, SCR_TGL };   // MC_APP_V1: peluncur Minecraft (permainannya memakai layar SCR_DOOM); TGL_APP_V1: peluncur TinyGL"),
  (r"void mcEnter(); void mcExit(); void drawMc(LGFX_Sprite&); void mcTouch(int,int,bool,bool);   // MC_APP_V1",
   "void mcEnter(); void mcExit(); void drawMc(LGFX_Sprite&); void mcTouch(int,int,bool,bool);   // MC_APP_V1\n"
   "void tglEnter(); void tglExit(); void drawTgl(LGFX_Sprite&); void tglTouch(int,int,bool,bool);   // TGL_APP_V1"),
  (r'''  { "Minecraft", '&', 0, mcEnter, mcExit, drawMc, mcTouch, SCR_MC },   // MC_APP_V1: paling akhir, indeks apps[] lain tidak bergeser''',
   r'''  { "Minecraft", '&', 0, mcEnter, mcExit, drawMc, mcTouch, SCR_MC },   // MC_APP_V1: paling akhir, indeks apps[] lain tidak bergeser''' "\n"
   r'''  { "TinyGL", '^', 0, tglEnter, tglExit, drawTgl, tglTouch, SCR_TGL },   // TGL_APP_V1: sesudah Minecraft'''),
  (r"#define APP_COUNT (57 - RP_NASA_N)   // LFX_TERM_V1 + MAPS_V1 + MC_APP_V1",
   r"#define APP_COUNT (58 - RP_NASA_N)   // LFX_TERM_V1 + MAPS_V1 + MC_APP_V1 + TGL_APP_V1"),
  (r"case SCR_CHESS: case SCR_MC:   // MC_APP_V1",
   r"case SCR_CHESS: case SCR_MC: case SCR_TGL:   // MC_APP_V1 + TGL_APP_V1"),
  (r"curScreen()==SCR_TERM || curScreen()==SCR_MC){",
   r"curScreen()==SCR_TERM || curScreen()==SCR_MC || curScreen()==SCR_TGL){"),
  (r"    case '&': { // MC_APP_V1: Minecraft: kubus isometrik (atas + kanan terisi, kiri garis)",
   ICON + r"    case '&': { // MC_APP_V1: Minecraft: kubus isometrik (atas + kanan terisi, kiri garis)"),
  (r"  apps[APP_COUNT-1].color=0x5DC9; // MC_APP_V1: Minecraft - hijau rumput",
   "  apps[APP_COUNT-2].color=0x5DC9; // MC_APP_V1: Minecraft - hijau rumput\n"
   "  apps[APP_COUNT-1].color=0x3D7F; // TGL_APP_V1: TinyGL - biru"),
])

# =====================================================================
# 2. doom_renphone.ino
# =====================================================================
LAUNCHER = r'''
// =================================================================
// TGL_APP_V1 -- app "TinyGL": layar peluncur. Program `tgl` (firmware/spi_link/tgl_demo) jalan di Luckfox, tampil lewat layar
// main DOOM yang sama (emuSys = 4, mcTgl = true): ketuk Main -> /.update/MC (baris 2 = tgl) -> updater.sh menjalankan tgl.
// =================================================================
static bool tglReady = false, tglDown = false;
static int tglDX = 0, tglDY = 0;

void tglEnter(){
  tglReady = false; tglDown = false;
  if(sdReady && lfxSD.ping()) tglReady = lfxSD.exists("/.update/tgl.ok");
  needRedraw = true;
}
void tglExit(){ tglDown = false; }

static void tglStart(){
  if(!tglReady){ showToast("Jalankan Update Luckfox dulu"); return; }
  emuRom[0] = 0; emuSys = 4; mcTgl = true;
  vibTap();
  navPush(SCR_DOOM);
}

void drawTgl(LGFX_Sprite& s){
  s.fillSprite(T().bg);
  drawStatusBar(s);
  // logo: kubus kawat
  const int L = min(56, (SCR_H - STATUS_H) / 5), w = max(10, L / 2 - 2), o = max(4, w / 2);
  const int cx = SCR_W / 2, cy = STATUS_H + 14 + L / 2;
  const int fx = cx - w - o / 2, fy = cy - w + o / 2, bx = cx - w + o / 2, by = cy - w - o / 2;
  const auto c = T().accent;
  s.drawRect(fx, fy, 2 * w, 2 * w, c); s.drawRect(fx + 1, fy + 1, 2 * w - 2, 2 * w - 2, c);
  s.drawRect(bx, by, 2 * w, 2 * w, c);
  s.drawLine(fx, fy, bx, by, c); s.drawLine(fx + 2 * w, fy, bx + 2 * w, by, c);
  s.drawLine(fx, fy + 2 * w, bx, by + 2 * w, c); s.drawLine(fx + 2 * w, fy + 2 * w, bx + 2 * w, by + 2 * w, c);
  int y = STATUS_H + 14 + L + 14;
  s.setTextSize(2); s.setTextColor(T().text);
  { const char* t = "TinyGL"; s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, y); s.print(t); }
  y += 24;
  s.setTextSize(1);
  s.setTextColor(tglReady ? T().subtext : T().danger);
  { const char* t = tglReady ? "Demo 3D - dirender CPU Luckfox" : "Jalankan Update Luckfox dulu"; s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, y); s.print(t); }
  y += 18;
  if(SCR_H >= 300){
    s.setTextColor(T().subtext);
    { const char* t = "kubus berputar + lighting + z-buffer"; s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, y); s.print(t); y += 14; }
    { const char* t = "keluar: ketuk Back 2x"; s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, y); s.print(t); }
  }
  const int py = mcPlayY();
  s.fillRoundRect(16, py, SCR_W - 32, MC_BTN_H, 10, tglReady ? T().accent : T().surface);
  s.setTextSize(2); s.setTextColor(tglReady ? T().bg : T().subtext);
  { const char* t = "Main"; s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, py + 15); s.print(t); }
  drawBack(s); drawToast(s);
}

void tglTouch(int x, int y, bool held, bool isNew){
  if(isNew){
    if(isBack(x, y)){ tglDown = false; navBack(); return; }
    tglDown = true; tglDX = x; tglDY = y;
    return;
  }
  if(held || !tglDown) return;                      // aksi dijalankan saat jari dilepas
  tglDown = false;
  if(tglDY >= mcPlayY() && tglDY < mcPlayY() + MC_BTN_H) tglStart();
}
'''
patch(DM, [
  (r'static bool mcDetail = false;       // MC_APP_V1: true = render tajam (scale 1), false = ringan (scale 2)',
   r'static bool mcDetail = false;       // MC_APP_V1: true = render tajam (scale 1), false = ringan (scale 2)' "\n"
   r'static bool mcTgl = false;          // TGL_APP_V1: true = jalur Minecraft menjalankan program tgl (demo TinyGL), bukan mc'),
  (r'  mcReady = false; mcDown = false; mcDetail = false;',
   r'  mcReady = false; mcDown = false; mcDetail = false; mcTgl = false;   // TGL_APP_V1'),
  (r'    m.print(mcDetail ? "1\n" : "2\n"); m.close();',
   r'    m.print(mcDetail ? "1\n" : "2\n"); if(mcTgl) m.print("tgl\n"); m.close();   // TGL_APP_V1: baris 2 = program'),
  (r'emuSys == 4 ? "Minecraft tidak mengirim gambar.\nCek: Update Luckfox sudah dijalankan\n(program mc terpasang), kabel SPI." :',
   r'emuSys == 4 ? (mcTgl ? "TinyGL tidak mengirim gambar.\nCek: Update Luckfox sudah dijalankan\n(program tgl terpasang), kabel SPI." : "Minecraft tidak mengirim gambar.\nCek: Update Luckfox sudah dijalankan\n(program mc terpasang), kabel SPI.") :'),
  (r'emuSys == 4 ? "Minecraft di Luckfox berhenti." :',
   r'emuSys == 4 ? (mcTgl ? "TinyGL di Luckfox berhenti." : "Minecraft di Luckfox berhenti.") :'),
  (r'emuSys == 4 ? "MINECRAFT" : "DOOM");',
   r'emuSys == 4 ? (mcTgl ? "TINYGL" : "MINECRAFT") : "DOOM");'),
  ("    vibTap(); needRedraw = true;\n  }\n}\n#endif  // RP_LFX_LINK\n",
   "    vibTap(); needRedraw = true;\n  }\n}\n" + LAUNCHER + "#endif  // RP_LFX_LINK\n"),
])

# =====================================================================
# 3. updater.sh (Luckfox)
# =====================================================================
patch(UPD, [
  ('  { IFS= read -r sc; } <"$UP/MC"; rm -f "$UP/MC"\n',
   '  { IFS= read -r sc; IFS= read -r pg; } <"$UP/MC"; rm -f "$UP/MC"   # TGL_APP_V1: baris 2 = program (tgl; selain itu mc)\n'
   '  pg=$(printf %s "$pg" | tr -d \'\\r\'); [ "$pg" = tgl ] || pg=mc\n'),
  ('  d=$ROOT/.bin/mc\n  if [ ! -f "$d" ]; then state playerr nofile mc; return; fi\n  x=$(xbin "$d") || { state playerr noexec mc; return; }\n',
   '  d=$ROOT/.bin/$pg\n  if [ ! -f "$d" ]; then state playerr nofile $pg; return; fi\n  x=$(xbin "$d") || { state playerr noexec $pg; return; }\n'),
  ('  state playing mc\n', '  state playing $pg\n'),
  ('  state play-ended mc\n', '  state play-ended $pg\n'),
  ('mcrun() {\n',
   '# TGL_APP_V1: $UP/tgl.ok muncul kalau $ROOT/.bin/tgl terpasang (app TinyGL di HP aktif)\n'
   'tglcap() {\n'
   '  if [ -f "$ROOT/.bin/tgl" ]; then [ -f "$UP/tgl.ok" ] || echo 1 >"$UP/tgl.ok"; else rm -f "$UP/tgl.ok"; fi\n'
   '}\n'
   'mcrun() {\n'),
  ('  mccap\n  wppcap\n', '  mccap\n  tglcap\n  wppcap\n'),
])

# =====================================================================
# 4. dokumentasi
# =====================================================================
s = open(RD, encoding="utf-8").read()
if TAG not in s:
    s += ("\n## App di HP (TGL_APP_V1)\n"
          "App **TinyGL** ada di Home (kategori Game), sesudah Minecraft. Ketuk **Main**: HP menulis `/.update/MC` dengan baris 2 `tgl`,\n"
          "`updater.sh` menjalankan `<folder SD>/.bin/tgl`, dan kubus tampil di layar main DOOM. Keluar: ketuk Back 2x.\n"
          "Kalau tombol Main abu-abu: jalankan **Update > Luckfox** (muncul `/.update/tgl.ok`). Butuh firmware HP terbaru.\n")
    open(RD, "w", encoding="utf-8").write(s); print("ok:", RD)

s = open(CL, encoding="utf-8").read()
if TAG not in s:
    marker = "## Unreleased\n"
    if s.count(marker) != 1: sys.exit("GAGAL %s: '## Unreleased' tidak ditemukan sekali" % CL)
    s = s.replace(marker, marker +
      "- New: **TinyGL** app on the phone (TGL_APP_V1). Home (Game) launcher that runs the `tgl` demo (rotating lit cube, software-rendered by TinyGL on the Luckfox) through the same path as the Minecraft app: `/.update/MC` line 2 = `tgl`, `updater.sh` (`tglcap`/`mcrun`) runs `$ROOT/.bin/tgl`, frames show on the DOOM play screen. Needs *Update > Luckfox* once and new phone firmware. Script: `apply_tgl_app.py`.\n")
    open(CL, "w", encoding="utf-8").write(s); print("ok:", CL)
print("selesai")

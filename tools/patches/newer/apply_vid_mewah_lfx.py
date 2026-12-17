#!/usr/bin/env python3
"""VID_LFX_MEWAH: panel Luckfox bergaya pemutar ESP32. Jalankan SETELAH apply_vid_panel.py."""
import pathlib, sys
S = pathlib.Path("firmware/phone/doom_renphone.ino"); V = pathlib.Path("firmware/spi_link/vid/vid.c")
t = {p: p.read_text(encoding="utf-8", errors="surrogateescape") for p in (S, V)}
if "VID_PANEL_V2" not in t[S]: sys.exit("Jalankan apply_vid_panel.py dulu.")
if "VID_LFX_MEWAH" in t[S]: sys.exit("Patch sudah terpasang.")
def sub(p, a, b, n=1):
    if t[p].count(a) != n: sys.exit(f"GAGAL anchor ({t[p].count(a)}x): {a[:60]!r}. Tidak ada file diubah.")
    t[p] = t[p].replace(a, b)
def block(p, a, z, b):
    s = t[p]; i = s.find(a); j = s.find(z, i)
    if i < 0 or j < 0: sys.exit(f"GAGAL blok: {a[:60]!r}. Tidak ada file diubah.")
    t[p] = s[:i] + b + s[j:]
sub(S, "#define VID_HUD_H 86   // VID_PANEL_V2\n", """#define VID_HUD_H 120   // VID_LFX_MEWAH
#define VID_TOP_H 44
#define VID_SL_W 44
static volatile uint16_t vidVal = 0;       // nilai perintah: posisi (permil) / kecepatan (%)
static int vidSpd = 2, vidDrag = -1, vidSlide = 0;
static const uint8_t VID_SPD[5] = { 50, 75, 100, 125, 150 };
""")
block(S, "static void vidTouch(int x, int y, bool isNew){", "static void vidTime(", r"""static int vidPermil(int x){ const int v = (x - 16) * 1000 / (display.width() - 32); return v < 0 ? 0 : v > 999 ? 999 : v; }
static void vidTouch(int x, int y, bool held, bool isNew){   // VID_LFX_MEWAH
  static uint32_t tapAt = 0; static int tapSide = 0;
  const uint32_t now = millis();
  const int W = display.width(), H = display.height(), by = H - VID_HUD_H;
  if(!isNew){
    if(vidDrag >= 0){
      if(held) vidDrag = vidPermil(x);
      else { vidVal = vidDrag; vidSend(8192); vidPaused = false; vidDrag = -1; }
      vidDirty = true; vidHudUntil = now + 3500;
    }
    if(vidSlide){
      if(held){ const int top = VID_TOP_H + 34, bot = by - 16; int p = (bot - y) * 255 / (bot - top); aviSetBri(p); vidDirty = true; vidHudUntil = now + 3500; }
      else vidSlide = 0;
    }
    return;
  }
  if(vidDone){ void navBack(); navBack(); return; }
  const bool shown = vidPaused || (int32_t)(vidHudUntil - now) > 0;
  vidHudUntil = now + 3500; vidDirty = true;
  if(vidLocked){ if(shown && y >= by && abs(x - W/2) < 50) vidLocked = false; return; }
  if(shown && y < VID_TOP_H){
    if(x > W - 44){ void navBack(); navBack(); }
    else if(x > W - 88){ vidBigPref = !vidBigPref; vidResize = true; }
    else if(x > W - 132){ vidSend(1); vidPaused = false; }
    return;
  }
  if(shown && x < VID_SL_W && y < by){ vidSlide = 1; return; }
  if(shown && y >= by){
    if(y < by + 56){ vidDrag = vidPermil(x); return; }
    const int sp = 58, dx = x - W/2 + sp*5/2;
    switch(dx < 0 ? -1 : dx / sp){
      case 0: vidLocked = true; break;
      case 1: vidSend(4); vidPaused = false; break;
      case 2: vidSend(128); vidPaused = !vidPaused; break;
      case 3: vidSend(8); vidPaused = false; break;
      case 4: vidSpd = (vidSpd + 1) % 5; vidVal = VID_SPD[vidSpd]; vidSend(16384); break;
    }
    return;
  }
  const int side = x < W/3 ? -1 : x > W*2/3 ? 1 : 0;   // ketuk 2x tepi = -/+10 dtk
  if(side && side == tapSide && now - tapAt < 400){ vidSend(side < 0 ? 4 : 8); vidPaused = false; tapSide = 0; }
  else { tapSide = side; tapAt = now; }
}
""")
block(S, "static void vidPanelDraw(LGFX_Sprite& g){", "void doomTouch(int x,int y,bool held,bool isNew){", r"""static void vidBtnDraw(LGFX_Sprite& g, int x, int y, int r){ nyxAaCircle(g, x, y, r, AVI_GLASS); nyxAaCircleRing(g, x, y, r, AVI_RING); }
static void vidPanelDraw(LGFX_Sprite& g){   // lembar bawah, sama gayanya dengan pemutar ESP32
  const int W = g.width(), cy = 52 + (VID_HUD_H - 52) / 2, sp = 58, m = W/2;
  g.fillScreen(0x0000);
  nyxAaRR(g, 0, 0, W, VID_HUD_H + 24, 22, AVI_SHEET);
  g.setFont(&fonts::Font0); g.setTextSize(1);
  if(vidLocked){ vidBtnDraw(g, m, cy, 22); aviIcLock(g, m, cy + 1, true, TFT_WHITE, AVI_GLASS); aviGText(g, "Terkunci, ketuk gembok", m, 26, 1, AVI_TXT2); return; }
  nyxAaRR(g, m - 14, 7, 28, 4, 2, AVI_RING);
  const int bw = W - 32, ty = 38;
  const int pm = vidDrag >= 0 ? vidDrag : vidDurMs ? (int)min((uint64_t)1000, (uint64_t)vidPosMs * 1000 / vidDurMs) : 0;
  char a[12], b[12];
  vidTime(a, sizeof a, vidDrag >= 0 ? (uint32_t)((uint64_t)vidDurMs * pm / 1000) : vidPosMs); vidTime(b, sizeof b, vidDurMs);
  g.setTextColor(TFT_WHITE); g.setCursor(16, 17); g.print(a);
  g.setTextColor(AVI_TXT2); g.setCursor(16 + bw - g.textWidth(b), 17); g.print(b);
  const int fw = bw * pm / 1000;
  nyxAaRR(g, 16, ty - 3, bw, 6, 3, AVI_GLASS_H);
  if(fw > 5) nyxAaRR(g, 16, ty - 3, fw, 6, 3, AVI_ACC);
  nyxAaCircle(g, 16 + fw, ty, vidDrag >= 0 ? 10 : 7, TFT_WHITE);
  vidBtnDraw(g, m - 2*sp, cy, 16); aviIcLock(g, m - 2*sp, cy + 1, false, TFT_WHITE, AVI_GLASS);
  for(int d = -1; d <= 1; d += 2){
    const int x = m + d*sp; vidBtnDraw(g, x, cy, 17);
    aviIcChev(g, x + d*8, cy, d, 4, 1.7f, TFT_WHITE);
    g.setTextColor(TFT_WHITE); g.setCursor(d < 0 ? x - 2 : x - 10, cy - 3); g.print("10");
  }
  nyxAaCircle(g, m, cy, 21, AVI_ACC);
  if(vidPaused) aviAaTri(g, m - 6, cy - 9, m - 6, cy + 9, m + 10, cy, AVI_PILL);
  else { nyxAaRR(g, m - 7, cy - 9, 5, 18, 2, AVI_PILL); nyxAaRR(g, m + 2, cy - 9, 5, 18, 2, AVI_PILL); }
  char s[8]; const int v = VID_SPD[vidSpd]; snprintf(s, sizeof s, "%d.%02dx", v / 100, v % 100);
  nyxAaRR(g, m + 2*sp - 22, cy - 13, 44, 26, 13, AVI_GLASS);
  aviGText(g, s, m + 2*sp, cy - 3, 1, v == 100 ? (uint16_t)TFT_WHITE : (uint16_t)AVI_ACC);
}
static void vidExtraDraw(){   // pil judul + tombol atas + slider cerah
  const int W = display.width(), by = display.height() - VID_HUD_H;
  LGFX_Sprite g(&display); g.setPsram(true); g.setColorDepth(16);
  if(g.createSprite(W, VID_TOP_H)){
    g.fillScreen(0x0000);
    if(!vidLocked){
      nyxAaRR(g, 8, 6, W - 148, 32, 16, AVI_PILL); nyxAaCircle(g, 22, 22, 3, AVI_ACC);
      const char* n = strrchr(emuRom, '/'); n = n ? n + 1 : emuRom;
      char tt[40]; snprintf(tt, sizeof tt, "%.*s", min(38, (W - 180) / 6), n);
      g.setTextColor(TFT_WHITE); g.setCursor(32, 18); g.print(tt);
      vidBtnDraw(g, W - 22, 22, 15); aviIcX(g, W - 22, 22, TFT_WHITE);
      vidBtnDraw(g, W - 66, 22, 15); g.drawRoundRect(W - 74, 16, 16, 12, 3, TFT_WHITE);
      vidBtnDraw(g, W - 110, 22, 15); g.drawArc(W - 110, 22, 8, 6, 320, 240, TFT_WHITE); g.fillTriangle(W - 119, 13, W - 111, 14, W - 117, 20, TFT_WHITE);
    }
    g.pushSprite(0, 0); g.deleteSprite();
  }
  const int h = by - VID_TOP_H;
  if(g.createSprite(VID_SL_W, h)){
    g.fillScreen(0x0000);
    if(!vidLocked){
      const int t0 = 34, t1 = h - 16, fh = (t1 - t0) * brightness / 255;
      nyxAaRR(g, 7, 2, 30, h - 6, 15, AVI_PILL); aviIcSun(g, 22, 18, TFT_WHITE);
      nyxAaRR(g, 18, t0, 8, t1 - t0, 4, AVI_GLASS_H);
      if(fh > 7) nyxAaRR(g, 18, t1 - fh, 8, fh, 4, AVI_ACC);
      nyxAaCircle(g, 22, t1 - fh, 6, TFT_WHITE);
    }
    g.pushSprite(0, VID_TOP_H); g.deleteSprite();
  }
}
""")
sub(S, "{ vidTouch(x,y,isNew); return; }", "{ vidTouch(x,y,held,isNew); return; }")
sub(S, "vidLocked = false; vidPosMs = 0;", "vidLocked = false; vidSpd = 2; vidDrag = -1; vidSlide = 0; vidPosMs = 0;")
sub(S, "if(want && pnlOk){ vidPanelDraw(pnl); pnl.pushSprite(0, hy); }\n          else display.fillRect(0, hy, display.width(), VID_HUD_H, TFT_BLACK);",
"""if(want && pnlOk){ vidPanelDraw(pnl); pnl.pushSprite(0, hy); vidExtraDraw(); }
          else { display.fillScreen(TFT_BLACK); doomDrawOverlay(); }""")
sub(S, "      // tampilkan 12 baris ini langsung", """      if(hudOn) display.setClipRect(VID_SL_W, VID_TOP_H, display.width() - VID_SL_W, display.height() - VID_HUD_H - VID_TOP_H);
      else display.clearClipRect();
      // tampilkan 12 baris ini langsung""")
sub(S, "      DLP_T(dlp.draw += micros() - tw; dlp.n++;)\n", """      DLP_T(dlp.draw += micros() - tw; dlp.n++;)
      if(hudOn){ display.waitDMA(); display.clearClipRect(); }
""")
# perintah bernilai dikirim lewat kolom fps (tidak dipakai pemutar video)
for a in ("doomLfxArm(btn, shown,", "doomLfxXfer(btn, shown,"):
    i = t[S].find("while(!doomStopRequested){", t[S].find("vidLocked = false; vidSpd"))
    head, body = t[S][:i], t[S][i:]
    t[S] = head + body.replace(a, a.replace("shown", "(btn & (BTN_QSAVE|BTN_QLOAD)) ? vidVal : shown"))

sub(V, "    if (rise & BTN_UP)    {", """    if (rise & BTN_QSAVE) { pos = src_dur * vtx_s3_fps / 1000.0; seek = 1; }   // VID_LFX_MEWAH: geser progres
    if (rise & BTN_QLOAD && vtx_s3_fps >= 25 && vtx_s3_fps <= 200) spd = vtx_s3_fps / 100.0;
    if (rise & BTN_UP)    {""")
sub(V, "  vtx_use_sparse = 0;", "  double spd = 1.0;\n  vtx_use_sparse = 0;")
sub(V, "next += wstep;\n", "next += wstep / spd;\n")
for p in (S, V): p.write_text(t[p], encoding="utf-8", errors="surrogateescape")
print("OK: panel mewah terpasang.")

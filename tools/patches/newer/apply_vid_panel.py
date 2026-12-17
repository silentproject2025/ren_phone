#!/usr/bin/env python3
"""VID_PANEL_V2: panel modern pemutar video Luckfox. Jalankan dari root repo: python apply_vid_panel.py"""
import pathlib, sys
S = pathlib.Path("firmware/phone/doom_renphone.ino"); V = pathlib.Path("firmware/spi_link/vid/vid.c")
t = {p: p.read_text(encoding="utf-8", errors="surrogateescape") for p in (S, V)}
if any("VID_PANEL_V2" in x for x in t.values()): sys.exit("Patch sudah terpasang.")
def sub(p, a, b):
    if t[p].count(a) != 1: sys.exit(f"GAGAL anchor ({t[p].count(a)}x): {a[:60]!r}. Tidak ada file diubah.")
    t[p] = t[p].replace(a, b)
def block(p, a, z, b):
    s = t[p]
    if s.count(a) != 1 or z not in s[s.index(a):]: sys.exit(f"GAGAL blok: {a[:60]!r}. Tidak ada file diubah.")
    i = s.index(a); j = s.index(z, i); t[p] = s[:i] + b + s[j:]

# ---------- S3 ----------
sub(S, "#define VID_HUD_H 44\n", """#define VID_HUD_H 86   // VID_PANEL_V2
static volatile uint32_t vidPosMs = 0, vidDurMs = 0;
static volatile bool vidLocked = false, vidDirty = false;
""")
block(S, "static void vidTouch(int x, int y, bool isNew){", "void doomTouch(int x,int y,bool held,bool isNew){", r"""static void vidSend(uint16_t b){
#if RP_LFX_LINK
  vidBtn = b; vidBtnUntil = millis() + 250;
#endif
}
static void vidTouch(int x, int y, bool isNew){   // VID_PANEL_V2
  if(!isNew) return;
  if(vidDone){ void navBack(); navBack(); return; }
  static uint32_t tapAt = 0; static int tapSide = 0;
  const uint32_t now = millis();
  const bool shown = vidPaused || (int32_t)(vidHudUntil - now) > 0;
  vidHudUntil = now + 3500; vidDirty = true;
  const bool inPanel = y >= display.height() - VID_HUD_H;
  if(vidLocked){ if(shown && inPanel && abs(x - display.width()/2) < 50) vidLocked = false; return; }
  if(!inPanel){                                   // ketuk 2x tepi = -/+10 dtk
    const int side = x < display.width()/3 ? -1 : x > display.width()*2/3 ? 1 : 0;
    if(side && side == tapSide && now - tapAt < 400){ vidSend(side < 0 ? 4 : 8); tapSide = 0; }
    else { tapSide = side; tapAt = now; }
    return;
  }
  if(!shown || y < display.height() - 56) return;
  switch(x * 8 / display.width()){
    case 0: { void navBack(); navBack(); } break;
    case 1: aviSetBri(brightness >= 250 ? 64 : brightness + 64); break;
    case 2: vidSend(4); break;
    case 3: vidSend(128); vidPaused = !vidPaused; break;
    case 4: vidSend(8); break;
    case 5: vidSend(1); break;
    case 6: vidBigPref = !vidBigPref; vidResize = true; break;
    default: vidLocked = true;
  }
}
static void vidTime(char* o, size_t n, uint32_t ms){
  const uint32_t s = ms / 1000;
  if(s >= 3600) snprintf(o, n, "%u:%02u:%02u", (unsigned)(s/3600), (unsigned)(s/60%60), (unsigned)(s%60));
  else snprintf(o, n, "%u:%02u", (unsigned)(s/60), (unsigned)(s%60));
}
static void vidPanelDraw(LGFX_Sprite& g){
  const int W = g.width(), cy = 56;
  const uint16_t sheet = 0x0862, soft = 0x2125, acc = 0xFC44, dim = 0x94B4, wh = 0xFFFF;
  g.fillScreen(0x0000);
  nyxAaRR(g, 4, 0, W - 8, VID_HUD_H - 4, 18, sheet);
  g.setFont(&fonts::Font2); g.setTextSize(1); g.setTextColor(dim);
  if(vidLocked){
    nyxAaCircle(g, W/2, cy - 8, 22, soft);
    g.drawArc(W/2, cy - 13, 7, 5, 180, 360, wh); g.fillRoundRect(W/2 - 10, cy - 12, 20, 15, 3, wh);
    g.setTextDatum(textdatum_t::top_center); g.drawString("Terkunci, ketuk gembok", W/2, cy + 16);
    g.setTextDatum(textdatum_t::top_left); return;
  }
  if(vidDurMs){
    char a[12], b[12]; vidTime(a, sizeof a, vidPosMs); vidTime(b, sizeof b, vidDurMs);
    const int x0 = 64, bw = W - 128;
    int f = (int)((uint64_t)vidPosMs * bw / vidDurMs); if(f > bw) f = bw;
    g.setTextDatum(textdatum_t::middle_left); g.drawString(a, 16, 16);
    g.setTextDatum(textdatum_t::middle_right); g.drawString(b, W - 16, 16);
    g.setTextDatum(textdatum_t::top_left);
    nyxAaRR(g, x0, 13, bw, 6, 3, soft);
    if(f > 5) nyxAaRR(g, x0, 13, f, 6, 3, acc);
    nyxAaCircle(g, x0 + f, 16, 7, wh);
  }
  const int cw = W / 8;
  auto cx = [&](int i){ return i * cw + cw / 2; };
  int x = cx(0);                                  // tutup
  g.drawWideLine(x-7, cy-7, x+7, cy+7, 1.4f, wh); g.drawWideLine(x+7, cy-7, x-7, cy+7, 1.4f, wh);
  x = cx(1); nyxAaCircle(g, x, cy, 5, wh);        // cerah
  for(int k = 0; k < 8; k++){ const float a = k * 0.7854f; g.drawWideLine(x + 8*cosf(a), cy + 8*sinf(a), x + 11*cosf(a), cy + 11*sinf(a), 1.0f, wh); }
  for(int s = -1; s <= 1; s += 2){                // -10 / +10
    x = cx(3 + s);
    g.fillTriangle(x - 8*s, cy-12, x - 8*s, cy, x + s, cy-6, wh);
    g.fillTriangle(x + s, cy-12, x + s, cy, x + 10*s, cy-6, wh);
    g.setTextDatum(textdatum_t::top_center); g.drawString("10", x, cy + 4);
    g.setTextDatum(textdatum_t::top_left);
  }
  x = cx(3); nyxAaCircle(g, x, cy, 24, acc);      // play / jeda
  if(vidPaused) g.fillTriangle(x-6, cy-11, x-6, cy+11, x+12, cy, wh);
  else { g.fillRoundRect(x-9, cy-10, 6, 20, 2, wh); g.fillRoundRect(x+3, cy-10, 6, 20, 2, wh); }
  x = cx(5);                                      // putar
  g.drawArc(x, cy, 11, 9, 320, 240, wh); g.fillTriangle(x-11, cy-12, x-1, cy-10, x-8, cy-3, wh);
  x = cx(6); g.drawRoundRect(x-12, cy-9, 24, 18, 4, wh);   // ukuran
  if(vidBigPref) g.fillRoundRect(x-8, cy-5, 16, 10, 2, wh); else g.fillRoundRect(x-5, cy-3, 10, 6, 1, wh);
  x = cx(7);                                      // kunci
  g.drawArc(x, cy-4, 7, 5, 180, 360, wh); g.fillRoundRect(x-10, cy-3, 20, 15, 3, wh);
}
""")
sub(S, "    vidPaused = false; vidDone = false; vidBtnUntil = 0; vidHudUntil = 0;\n",
"""    vidPaused = false; vidDone = false; vidBtnUntil = 0; vidHudUntil = 0;
    vidLocked = false; vidPosMs = 0; vidDurMs = 0; uint32_t hudSec = 0;
    LGFX_Sprite pnl(&display); pnl.setPsram(true); pnl.setColorDepth(16);
    const bool pnlOk = emuSys == 3 && pnl.createSprite(display.width(), VID_HUD_H);
""")
block(S, "        const bool want = vidPaused || (int32_t)(vidHudUntil - millis()) > 0;\n",
      "      const bool armed = doomBackArmed();\n", """        const bool want = vidPaused || (int32_t)(vidHudUntil - millis()) > 0;
        const bool redraw = want && (!hudOn || hudPause != vidPaused || vidDirty || hudSec != vidPosMs / 1000);
        if(redraw || (!want && hudOn)){
          const int hy = display.height() - VID_HUD_H;
          hudOn = want; hudPause = vidPaused; hudSec = vidPosMs / 1000; vidDirty = false;
          display.waitDMA();
          if(want && pnlOk){ vidPanelDraw(pnl); pnl.pushSprite(0, hy); }
          else display.fillRect(0, hy, display.width(), VID_HUD_H, TFT_BLACK);
        }
      }
""")
sub(S, "      if(ropen != SL_OK || h.type != SL_T_VIDEO", """      if(ropen == SL_OK && emuSys == 3 && h.type == 'S' && h.len >= 8){   // VID_PANEL_V2: posisi & durasi
        vidPosMs = sl_get32(rxf + SL_HDR); vidDurMs = sl_get32(rxf + SL_HDR + 4); tLast = millis(); continue; }
      if(ropen != SL_OK || h.type != SL_T_VIDEO""")
sub(S, "        display.pushImageDMA(GX, GY + y, VF_W, n, (const lgfx::swap565_t*)d);\n        c ^= 1;\n",
"""        const int vh = hudOn ? min((int)n, (int)(display.height() - VID_HUD_H - (GY + y))) : (int)n;   // VID_PANEL_V2
        if(vh > 0){ display.pushImageDMA(GX, GY + y, VF_W, vh, (const lgfx::swap565_t*)d); c ^= 1; }
""")

# ---------- Luckfox ----------
sub(V, "static int pending;\n", """static int pending;
static volatile uint32_t st_pos, st_dur;   // VID_PANEL_V2 (ms)
static void send_status(void) {            // hanya dari tx_thread
  static uint8_t tx[SL_FRAME], rx[SL_FRAME];
  sl_put32(tx + SL_HDR, st_pos); sl_put32(tx + SL_HDR + 4, st_dur);
  sl_seal(tx, 'S', 0, ++vtx_seq, 0, 8);
  if (hs_wait(200) != 0) return;
  struct spi_ioc_transfer tr; memset(&tr, 0, sizeof tr);
  tr.tx_buf = (unsigned long)tx; tr.rx_buf = (unsigned long)rx;
  tr.len = SL_FRAME; tr.speed_hz = vtx_hz; tr.bits_per_word = 8;
  if (ioctl(vtx_fd, SPI_IOC_MESSAGE(1), &tr) != SL_FRAME) return;
}
""")
sub(V, "{ t_ok = now_s(); ever_ok = 1; sent++; }", "{ t_ok = now_s(); ever_ok = 1; sent++; if (sent % 7 == 1) send_status(); }")
sub(V, "  while (!stop) {\n    const unsigned b = dump", """  vtx_use_sparse = 0;   // VID_PANEL_V2: frame penuh, supaya area bekas panel langsung tergambar lagi
  while (!stop) {
    st_pos = (uint32_t)(pos * 1000); st_dur = (uint32_t)(src_dur * 1000);
    const unsigned b = dump""")
for p in (S, V): p.write_text(t[p], encoding="utf-8", errors="surrogateescape")
print("OK: panel video baru terpasang.")

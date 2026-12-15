#!/usr/bin/env python3
"""CLKPICK_STRIP_V1: pemilih gaya jam Layar Kunci yang lebih modern.
- Preview besar: geser kiri/kanan untuk ganti gaya (jam mengikuti jari, gaya baru masuk meluncur).
- Titik halaman (21 titik) di bawah preview.
- Strip thumbnail yang bisa digeser (ada momentum); ketuk thumbnail = langsung pilih gaya itu.
- Tombol panah < > dihapus. Tombol "Pakai gaya ini" dan "Atur jam" tetap.
Mengubah firmware/phone/clock_styles_renphone.h dan firmware/phone/phone.ino.
Jalankan dari root repo:  python apply_clock_picker_strip.py
(pasang setelah apply_clock_outline.py / apply_clock_styles_more3.py)"""
import sys, pathlib

P = pathlib.Path("firmware/phone")
INO, HDR = P / "phone.ino", P / "clock_styles_renphone.h"
ino = INO.read_text(encoding="utf-8", errors="surrogateescape")
hdr = HDR.read_text(encoding="utf-8", errors="surrogateescape")
if "CLKPICK_STRIP_V1" in hdr or "CLKPICK_STRIP_V1" in ino:
    sys.exit("Patch sudah terpasang.")

START = "// tata letak pemilih (dipakai gambar & sentuh)\n"
END = "// =====================================================================\n//  CLKEDIT_V1 -- atur jam Layar Kunci"
if hdr.count(START) != 1 or hdr.count(END) != 1:
    sys.exit("GAGAL: penanda blok pemilih di clock_styles_renphone.h tidak ditemukan / ganda.\nTidak ada file yang diubah.")
i0, i1 = hdr.index(START), hdr.index(END)
if i1 < i0:
    sys.exit("GAGAL: urutan penanda tidak sesuai.\nTidak ada file yang diubah.")

NEW = r'''// CLKPICK_STRIP_V1 -- pemilih gaya jam: preview besar (geser kiri/kanan ganti gaya) + titik halaman
// + strip thumbnail (geser & ketuk). Thumbnail dirender sekali ke sprite kecil di PSRAM (satu per frame),
// dibuang lagi saat pemilih ditutup.
struct ClkPickLay { int bx, by, bw, bh, dotsY, stripY, stripH, thW, thH, pitch, btnY, btnH; };
static ClkPickLay clkPickLay(){
  ClkPickLay L;
  L.bx = 10; L.bw = SCR_W - 20; L.by = 36;
  L.btnH = 28; L.btnY = SCR_H - 12 - L.btnH;
  L.stripH = (SCR_H >= 300) ? 54 : 44;
  L.thH = L.stripH - 6;                       // sisa 3 px atas/bawah untuk cincin pilihan
  L.thW = (SCR_H >= 300) ? 84 : 72;
  L.pitch = L.thW + 6;
  L.stripY = L.btnY - 6 - L.stripH;
  L.dotsY = L.stripY - 10;
  L.bh = L.dotsY - 6 - L.by; if(L.bh < 60) L.bh = 60;
  return L;
}

static LGFX_Sprite* clkTh[CLK_COUNT];         // thumbnail per gaya (nullptr = belum dibuat)
static LGFX_Sprite* clkThScr = nullptr;       // kanvas sementara tempat gaya digambar ukuran asli
static int   clkThNext = 0;
static int   clkPkOff = 0;                    // geser preview (px) saat jari menyeret / animasi masuk
static bool  clkPkAnim = false;
static float clkStripX = 0, clkStripV = 0, clkStripTgt = -1;
static bool  clkStripGlide = false;
static unsigned long clkStripT = 0, clkPkAT = 0, clkPkLT = 0;
static int   clkPkMode = 0;                   // 0 tidak ada, 1 preview, 2 strip, 3 tombol
static int   clkPkSX = 0, clkPkLX = 0;
static bool  clkPkMoved = false;

static float clkStripMax(const ClkPickLay& L){ float m = (float)(CLK_COUNT * L.pitch - L.bw); return m < 0 ? 0 : m; }
static float clkStripCenterFor(const ClkPickLay& L, int i){
  float t = 3.0f + i * L.pitch + L.thW * 0.5f - L.bw * 0.5f, m = clkStripMax(L);
  return t < 0 ? 0 : (t > m ? m : t);
}

static void clkPickFree(){
  for(int i = 0; i < CLK_COUNT; i++){ if(clkTh[i]){ clkTh[i]->deleteSprite(); delete clkTh[i]; clkTh[i] = nullptr; } }
  if(clkThScr){ clkThScr->deleteSprite(); delete clkThScr; clkThScr = nullptr; }
  clkThNext = 0; clkPkOff = 0; clkPkAnim = false; clkPkMode = 0;
  clkStripGlide = false; clkStripV = 0; clkStripTgt = -1;
}
static void clkPickOpenInit(){
  clkPickFree();
  clkPickSel = clkStyle;
  clkStripX = clkStripCenterFor(clkPickLay(), clkPickSel);
}
static void clkPickSelect(int i){
  const ClkPickLay L = clkPickLay();
  clkPickSel = ((i % CLK_COUNT) + CLK_COUNT) % CLK_COUNT;
  clkStripTgt = clkStripCenterFor(L, clkPickSel); clkStripGlide = false;
  needRedraw = true;
}

// Bangun SATU thumbnail per panggilan. true = masih ada yang belum dibuat.
static bool clkThBuildOne(const ClkPickLay& L, const char* tb, bool ok){
  while(clkThNext < CLK_COUNT && clkTh[clkThNext]) clkThNext++;
  if(clkThNext >= CLK_COUNT) return false;
  if(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < 1500000UL){ clkThNext = CLK_COUNT; return false; }   // PSRAM tipis: lewati thumbnail
  if(!clkThScr){
    clkThScr = new LGFX_Sprite(&display);
    clkThScr->setColorDepth(16); clkThScr->setPsram(true);
    if(!clkThScr->createSprite(SCR_W, L.bh)){ delete clkThScr; clkThScr = nullptr; clkThNext = CLK_COUNT; return false; }
  }
  const int st = clkThNext;
  LGFX_Sprite& g = *clkThScr;
  // latar = potongan wallpaper yang sama dgn kotak preview, jam ukuran asli (100%)
  if(wallpaperReady) wallpaperImg.pushSprite(&g, 0, -L.by); else g.fillScreen(0x1A0B);
  g.setFont(emjF(&lgfx::fonts::FreeSansBold9pt7b));
  int tw, fh; float sc;
  const int svPct = clkSizePct; clkSizePct = 100; clkStyleGeom(st, tb, tw, fh, sc); clkSizePct = svPct;
  clkStyleDraw(g, st, tb, ok, SCR_W/2 - tw/2, (L.bh - fh)/2, tw, fh, sc, 0xFFFF);
  g.setFont(emjF(&lgfx::fonts::Font0)); g.setTextSize(1);

  LGFX_Sprite* t = new LGFX_Sprite(&display);
  t->setColorDepth(16); t->setPsram(true);
  if(!t->createSprite(L.thW, L.thH)){ delete t; clkThNext = CLK_COUNT; return false; }
  t->fillScreen(0x0001);                      // 0x0001 = transparan saat di-push (sudut membulat)
  float z = (L.thW - 10) / (float)tw; { float z2 = (L.thH - 10) / (float)fh; if(z2 < z) z = z2; }
  if(z > 0.6f) z = 0.6f;
  const float R = 8.0f, cxs = SCR_W * 0.5f, cys = L.bh * 0.5f;
  for(int dy = 0; dy < L.thH; dy++){
    for(int dx = 0; dx < L.thW; dx++){
      const float fx = dx + 0.5f, fy = dy + 0.5f;
      float ex = fx < R ? R - fx : (fx > L.thW - R ? fx - (L.thW - R) : 0.0f);
      float ey = fy < R ? R - fy : (fy > L.thH - R ? fy - (L.thH - R) : 0.0f);
      if(ex > 0 && ey > 0 && ex*ex + ey*ey > R*R) continue;          // di luar sudut membulat
      int ix0 = (int)floorf(cxs + (dx - L.thW * 0.5f) / z), ix1 = (int)ceilf(cxs + (dx + 1 - L.thW * 0.5f) / z);
      int iy0 = (int)floorf(cys + (dy - L.thH * 0.5f) / z), iy1 = (int)ceilf(cys + (dy + 1 - L.thH * 0.5f) / z);
      if(ix1 <= ix0) ix1 = ix0 + 1;
      if(iy1 <= iy0) iy1 = iy0 + 1;
      if(ix0 < 0) ix0 = 0;
      if(iy0 < 0) iy0 = 0;
      if(ix1 > SCR_W) ix1 = SCR_W;
      if(iy1 > L.bh) iy1 = L.bh;
      if(ix1 <= ix0 || iy1 <= iy0){ t->drawPixel(dx, dy, 0x1A0B); continue; }
      int stx = (ix1 - ix0 + 3) / 4, sty = (iy1 - iy0 + 3) / 4; if(stx < 1) stx = 1; if(sty < 1) sty = 1;
      uint32_t r = 0, gg = 0, b = 0, n = 0;
      for(int y = iy0; y < iy1; y += sty){
        for(int x = ix0; x < ix1; x += stx){
          uint16_t c = (uint16_t)g.readPixel(x, y);
          r += (c >> 11) & 31; gg += (c >> 5) & 63; b += c & 31; n++;
        }
      }
      t->drawPixel(dx, dy, (uint16_t)(((r / n) << 11) | ((gg / n) << 5) | (b / n)));
    }
  }
  clkTh[st] = t;
  return true;
}

static void clkPickDraw(LGFX_Sprite& s){
  const ClkPickLay L = clkPickLay();
  glassBackdrop(s); drawStatusBar(s);
  struct tm t; bool ok = ntpSynced && getLocalTime(&t);
  char tb[6]; if(ok) sprintf(tb, "%02d:%02d", t.tm_hour, t.tm_min); else strcpy(tb, "09:10");

  // kotak preview: potongan wallpaper asli, jam ukuran sebenarnya, ikut jari saat digeser
  s.setClipRect(L.bx, L.by, L.bw, L.bh);
  if(wallpaperReady) wallpaperImg.pushSprite(&s, 0, 0); else s.fillRect(L.bx, L.by, L.bw, L.bh, 0x1A0B);
  s.setFont(emjF(&lgfx::fonts::FreeSansBold9pt7b));
  int tw, fh; float sc; clkStyleGeom(clkPickSel, tb, tw, fh, sc);
  clkStyleDraw(s, clkPickSel, tb, ok, SCR_W/2 - tw/2 + clkPkOff, L.by + (L.bh - fh)/2, tw, fh, sc, 0xFFFF);
  s.clearClipRect();
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);

  // nama + nomor gaya (pil kaca di atas preview)
  char nm[40]; snprintf(nm, sizeof(nm), "%s  %d/%d", clkStyleName(clkPickSel), clkPickSel + 1, CLK_COUNT);
  const int nw = (int)s.textWidth(nm) + 20;
  drawGlassCard(s, SCR_W/2 - nw/2, L.by + 6, nw, 18, 9, T().surface2, 170);
  s.setTextColor(T().text); s.setCursor(SCR_W/2 - (int)s.textWidth(nm)/2, L.by + 11); s.print(nm);

  // titik halaman
  { int step = (SCR_W - 40) / CLK_COUNT; if(step > 10) step = 10;
    const int x0 = SCR_W/2 - step * (CLK_COUNT - 1) / 2, cy = L.dotsY + 3;
    const uint16_t dim = blend565(T().bg, T().text, 90);
    for(int i = 0; i < CLK_COUNT; i++){
      if(i == clkPickSel) nyxAaCircle(s, x0 + i*step, cy, 3, T().accent);
      else                nyxAaCircle(s, x0 + i*step, cy, 2, dim);
    }
  }

  // strip thumbnail (satu thumbnail baru dibuat per frame sampai lengkap)
  if(clkThBuildOne(L, tb, ok)) needRedraw = true;
  s.setClipRect(L.bx, L.stripY, L.bw, L.stripH);
  { const int ty0 = L.stripY + 3;
    for(int i = 0; i < CLK_COUNT; i++){
      const int x = L.bx + 3 + i * L.pitch - (int)clkStripX;
      if(x + L.thW < L.bx || x > L.bx + L.bw) continue;
      if(clkTh[i]) clkTh[i]->pushSprite(&s, x, ty0, 0x0001);
      else nyxAaRR(s, x, ty0, L.thW, L.thH, 8, T().surface2);
      if(i == clkStyle) nyxAaCircle(s, x + L.thW - 9, ty0 + 9, 4, T().accent);   // penanda: sedang dipakai
      if(i == clkPickSel) nyxAaRRRing(s, x - 2, ty0 - 2, L.thW + 4, L.thH + 4, 10, T().accent);
    }
  }
  s.clearClipRect();

  // tombol bawah
  const bool used = clkPickSel == clkStyle;
  const char* lb = used ? RPTR("Sedang dipakai") : RPTR("Pakai gaya ini");
  const int bwid = SCR_W/2 - 14, ty = L.btnY + (L.btnH - 8)/2;
  nyxAaRR(s, 10, L.btnY, bwid, L.btnH, L.btnH/2, used ? T().surface2 : T().accent);
  s.setTextColor(used ? T().subtext : T().bg);
  s.setCursor(10 + bwid/2 - (int)s.textWidth(lb)/2, ty); s.print(lb);
  const char* lb2 = RPTR("Atur jam");   // CLKEDIT_V1: buka editor posisi/ukuran/warna
  nyxAaRR(s, SCR_W/2 + 4, L.btnY, bwid, L.btnH, L.btnH/2, T().surface2);
  s.setTextColor(T().accent);
  s.setCursor(SCR_W/2 + 4 + bwid/2 - (int)s.textWidth(lb2)/2, ty); s.print(lb2);
  drawBack(s);
  drawToast(s);
}

static int clkStripHit(const ClkPickLay& L, int x){
  const float rel = x - (L.bx + 3) + clkStripX;
  if(rel < 0) return -1;
  const int i = (int)(rel / L.pitch);
  if(i >= CLK_COUNT || rel - i * L.pitch > L.thW) return -1;
  return i;
}

// dipanggil tiap iterasi loop() selagi pemilih terbuka (settingsPointerTick)
static void clkPickPointer(bool touched, bool wasT, int tx, int ty){
  const ClkPickLay L = clkPickLay();
  const unsigned long now = millis();
  if(touched && !wasT){
    clkPkSX = tx; clkPkLX = tx; clkPkMoved = false; clkPkLT = now;
    clkPkAnim = false; clkPkOff = 0; clkStripGlide = false; clkStripTgt = -1; clkStripV = 0;
    if(ty >= L.by && ty < L.by + L.bh) clkPkMode = 1;
    else if(ty >= L.stripY - 2 && ty < L.stripY + L.stripH + 2) clkPkMode = 2;
    else if(ty >= L.btnY && ty < L.btnY + L.btnH) clkPkMode = 3;
    else clkPkMode = 0;
    needRedraw = true; return;
  }
  if(touched && clkPkMode){
    if(!clkPkMoved && abs(tx - clkPkSX) > 8) clkPkMoved = true;
    if(clkPkMode == 1 && clkPkMoved){
      int o = clkClampI(tx - clkPkSX, -L.bw, L.bw);
      if(o != clkPkOff){ clkPkOff = o; needRedraw = true; }
    } else if(clkPkMode == 2 && clkPkMoved){
      const unsigned long dt = now - clkPkLT; const float d = (float)(tx - clkPkLX);
      float nx = clkStripX - d, mx = clkStripMax(L);
      clkStripX = nx < 0 ? 0 : (nx > mx ? mx : nx);
      if(dt > 0) clkStripV = 0.6f * clkStripV + 0.4f * (-d / (float)dt);
      clkPkLX = tx; clkPkLT = now; needRedraw = true;
    }
    return;
  }
  if(!touched && wasT){                       // jari diangkat
    if(clkPkMode == 1){
      const int thr = clkClampI(L.bw / 5, 30, 60);
      if(clkPkMoved && abs(clkPkOff) >= thr){
        const int off = clkPkOff;
        clkPickSelect(clkPickSel + (off < 0 ? 1 : -1));       // geser kiri = gaya berikutnya
        clkPkOff = off + (off < 0 ? L.bw : -L.bw);            // gaya baru masuk dari sisi seberang
        clkPkAnim = true; clkPkAT = now;
      } else if(clkPkOff != 0){ clkPkAnim = true; clkPkAT = now; }   // balik ke tengah
    } else if(clkPkMode == 2){
      if(!clkPkMoved){
        const int hit = clkStripHit(L, clkPkSX);
        if(hit >= 0){ clkPickSelect(hit); clkPkOff = 0; }
      } else if(fabsf(clkStripV) > 0.05f){ clkStripGlide = true; clkStripT = now; }
    } else if(clkPkMode == 3 && !clkPkMoved){
      if(clkPkSX >= 10 && clkPkSX < SCR_W/2 - 4){
        if(clkPickSel != clkStyle){ clkStyle = clkPickSel; clkStyleSave(); }
      } else if(clkPkSX >= SCR_W/2 + 4 && clkPkSX < SCR_W - 10){   // CLKEDIT_V1
        clkPickOpen = false; clkEditOpen = true; clkPickFree();
      }
    }
    clkPkMode = 0; needRedraw = true; return;
  }
  // idle: animasi preview masuk / balik, momentum strip, strip menuju gaya terpilih
  if(clkPkAnim){
    unsigned long dt = now - clkPkAT; if(dt > 50) dt = 50; clkPkAT = now;
    clkPkOff = (int)(clkPkOff * powf(0.5f, dt / 45.0f));
    if(abs(clkPkOff) < 2){ clkPkOff = 0; clkPkAnim = false; }
    needRedraw = true;
  }
  if(clkStripGlide){
    unsigned long dt = now - clkStripT; if(dt > 50) dt = 50; clkStripT = now;
    float nx = clkStripX + clkStripV * (float)dt, mx = clkStripMax(L);
    if(nx < 0 || nx > mx){ nx = nx < 0 ? 0 : mx; clkStripV = 0; }
    clkStripX = nx; clkStripV *= (1.0f - 0.0045f * (float)dt);
    if(fabsf(clkStripV) < 0.02f){ clkStripGlide = false; clkStripV = 0; }
    needRedraw = true;
  } else if(clkStripTgt >= 0){
    const float d = clkStripTgt - clkStripX;
    if(fabsf(d) < 1.0f){ clkStripX = clkStripTgt; clkStripTgt = -1; } else clkStripX += d * 0.3f;
    needRedraw = true;
  }
}

'''

hdr = hdr[:i0] + NEW + hdr[i1:]

def sub(old, new):
    global ino
    n = ino.count(old)
    if n != 1:
        sys.exit(f"GAGAL: anchor ketemu {n}x di phone.ino: {old[:80]!r}\nTidak ada file yang diubah.")
    ino = ino.replace(old, new)

sub("  clkPickOpen=false; clkEditOpen=false;   // CLKEDIT_V1\n",
    "  clkPickOpen=false; clkEditOpen=false; clkPickFree();   // CLKEDIT_V1 + CLKPICK_STRIP_V1\n")
sub("  if(clkPickOpen){ clkPickOpen=false; return true; }\n",
    "  if(clkPickOpen){ clkPickOpen=false; clkPickFree(); return true; }   // CLKPICK_STRIP_V1\n")
sub("      clkPickOpen=true; clkPickSel=clkStyle; needRedraw=true; break;",
    "      clkPickOpen=true; clkPickOpenInit(); needRedraw=true; break;   // CLKPICK_STRIP_V1")
sub("  if(clkPickOpen){ if(touched && !wasT) clkPickTouch(tx,ty); return; }\n",
    "  if(clkPickOpen){ clkPickPointer(touched,wasT,tx,ty); return; }   // CLKPICK_STRIP_V1\n")

HDR.write_text(hdr, encoding="utf-8", errors="surrogateescape")
INO.write_text(ino, encoding="utf-8", errors="surrogateescape")
print("OK: CLKPICK_STRIP_V1 terpasang (clock_styles_renphone.h + phone.ino).")

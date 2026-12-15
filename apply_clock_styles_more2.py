#!/usr/bin/env python3
"""CLKSTYLE_MORE2_V1: 8 gaya jam Layar Kunci tambahan (dari 12 jadi 20): Garis, Neon, Gradien, Timbul, Besar-Kecil,
Progres, Analog Romawi, Orbit. Dipasang SETELAH apply_clock_styles_more.py. Mengubah firmware/phone/clock_styles_renphone.h,
kata kunci pencarian di phone.ino dan CHANGELOG.md. Jalankan dari root repo:  python apply_clock_styles_more2.py
Nomor gaya 0..11 tidak berubah, jadi pilihan user yang sudah tersimpan tetap valid."""
import sys, pathlib

P = pathlib.Path("firmware/phone")
HDR, INO, CHL = P / "clock_styles_renphone.h", P / "phone.ino", pathlib.Path("CHANGELOG.md")
h = HDR.read_text(encoding="utf-8", errors="surrogateescape")
ino = INO.read_text(encoding="utf-8", errors="surrogateescape")
chl = CHL.read_text(encoding="utf-8", errors="surrogateescape")
if "CLKSTYLE_MORE2_V1" in h:
    sys.exit("Patch sudah terpasang.")
if "CLKSTYLE_MORE_V1" not in h:
    sys.exit("Jalankan apply_clock_styles_more.py dulu (patch ini menumpang di atasnya).")


def sub(text, old, new, what):
    n = text.count(old)
    if n != 1:
        sys.exit(f"GAGAL ({what}): anchor ketemu {n}x: {old[:70]!r}\nTidak ada file yang diubah.")
    return text.replace(old, new)


h = sub(h, "CLK_ANAMIN, CLK_ANANGKA, CLK_COUNT };",
        "CLK_ANAMIN, CLK_ANANGKA,\n"
        "       CLK_GARIS, CLK_NEON, CLK_GRADIEN, CLK_TIMBUL, CLK_SPLIT, CLK_PROGRES, CLK_ANAROM, CLK_ORBIT, CLK_COUNT };", "enum")
h = sub(h, '    case CLK_ANANGKA:  return "Analog Angka";\n',
        '    case CLK_ANANGKA:  return "Analog Angka";\n'
        '    case CLK_GARIS:    return "Garis";\n'
        '    case CLK_NEON:     return "Neon";\n'
        '    case CLK_GRADIEN:  return "Gradien";\n'
        '    case CLK_TIMBUL:   return "Timbul";\n'
        '    case CLK_SPLIT:    return "Besar-Kecil";\n'
        '    case CLK_PROGRES:  return "Progres";\n'
        '    case CLK_ANAROM:   return "Analog Romawi";\n'
        '    case CLK_ORBIT:    return "Orbit";\n', "nama")
h = sub(h, "static bool clkIsRound(int st){ return st==CLK_ANALOG || st==CLK_CINCIN || st==CLK_ANAMIN || st==CLK_ANANGKA; }",
        "static bool clkIsRound(int st){ return st==CLK_ANALOG || st==CLK_CINCIN || st==CLK_ANAMIN || st==CLK_ANANGKA || st==CLK_ANAROM || st==CLK_ORBIT; }",
        "bulat")

MORE2 = r'''// =====================================================================
//  CLKSTYLE_MORE2_V1 -- 8 gaya lagi. Gaya "goresan" (Garis, Neon, Gradien, Timbul, Progres, Orbit) menggambar langsung
//  garis tengah digit dari clock_outline_core.h (coBuild) dgn drawWideLine: tanpa bitmap cache, tanpa PSRAM per-menit.
// =====================================================================
static CoSeg* clkSegBuf(){   // satu buffer goresan (PSRAM) dipakai bersama; dibuat sekali
  static CoSeg* p = nullptr;
  if(!p) p = (CoSeg*)heap_caps_malloc(sizeof(CoSeg) * CO_MAXSEG, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p;
}
// susun goresan teks tb agar muat di kotak (tx,ty,tw,fh), rata tengah. Hasil: jumlah segmen (-1 = gagal alokasi)
static int clkStrokes(const char* tb, int tx, int ty, int tw, int fh, CoSeg*& sg, float& sc, float& ox){
  sg = clkSegBuf(); if(!sg) return -1;
  const float wu = coMeasure(tb);
  sc = tw / wu; const float sh = (fh - 6) / CO_HU; if(sh < sc) sc = sh;
  ox = tx + (tw - wu*sc) / 2;
  const float oy = ty + (fh - CO_HU*sc) / 2;
  return coBuild(tb, sc, ox, oy, sg, CO_MAXSEG);
}
static inline bool clkIsDot(const CoSeg& g){ const float dx = g.x1-g.x0, dy = g.y1-g.y0; return dx*dx + dy*dy < 0.25f; }   // titik dua = segmen nol
static void clkStroke(LGFX_Sprite& s, const CoSeg& g, float r, uint16_t c){
  if(clkIsDot(g)){ s.fillCircle((int)(g.x0 + .5f), (int)(g.y0 + .5f), (int)(r + .5f), c); return; }
  s.drawWideLine(g.x0, g.y0, g.x1, g.y1, r, c);
}

static void clkGarisDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  CoSeg* sg; float sc, ox; const int n = clkStrokes(tb, tx, ty, tw, fh, sg, sc, ox);
  if(n < 0){ clkFallbackText(s, tb, tx, ty, tw, fg); return; }
  float r = sc * 0.03f; if(r < 1.3f) r = 1.3f;
  for(int i=0;i<n;i++) clkStroke(s, sg[i], clkIsDot(sg[i]) ? r*1.8f : r, clkIsDot(sg[i]) ? CLK_HI : fg);
}
static void clkNeonDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  CoSeg* sg; float sc, ox; const int n = clkStrokes(tb, tx, ty, tw, fh, sg, sc, ox);
  if(n < 0){ clkFallbackText(s, tb, tx, ty, tw, fg); return; }
  const uint16_t base = clkColorIdx > 0 ? fg : (uint16_t)0xFA9F;         // otomatis = merah muda neon
  const uint16_t glow = blend565(base, 0x0000, 110), core = blend565(base, 0xFFFF, 170);
  float r1 = sc * 0.10f, r2 = sc * 0.04f; if(r2 < 1.2f) r2 = 1.2f; if(r1 < r2 + 1.5f) r1 = r2 + 1.5f;
  for(int i=0;i<n;i++) clkStroke(s, sg[i], r1, glow);
  for(int i=0;i<n;i++) clkStroke(s, sg[i], r2, core);
}
static void clkGradDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  CoSeg* sg; float sc, ox; const int n = clkStrokes(tb, tx, ty, tw, fh, sg, sc, ox);
  if(n < 0){ clkFallbackText(s, tb, tx, ty, tw, fg); return; }
  const float wu = coMeasure(tb) * sc, r = sc * CO_R * 0.95f;
  for(int i=0;i<n;i++){
    float t = ((sg[i].x0 + sg[i].x1) * 0.5f - ox) / wu; if(t < 0) t = 0; if(t > 1) t = 1;
    clkStroke(s, sg[i], r, blend565(fg, 0xFB56, (uint8_t)(t * 255)));
  }
}
static void clkTimbulDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  const int depth = 6;
  float d = 0.0f;
  int fw = tw - depth*2, fhh = fh - depth*2; if(fw < 20) fw = 20; if(fhh < 20) fhh = 20;
  CoSeg* sg; float sc, ox; const int n = clkStrokes(tb, tx, ty, fw, fhh, sg, sc, ox);
  if(n < 0){ clkFallbackText(s, tb, tx, ty, tw, fg); return; }
  d = sc * 0.022f; if(d < 1.0f) d = 1.0f;
  const float r = sc * CO_R * 0.8f;
  const uint16_t side = blend565(fg, 0x0000, 150);
  for(int k=depth;k>=1;k--)
    for(int i=0;i<n;i++){
      CoSeg g = sg[i]; g.x0 += k*d; g.x1 += k*d; g.y0 += k*d; g.y1 += k*d;
      clkStroke(s, g, r, side);
    }
  for(int i=0;i<n;i++) clkStroke(s, sg[i], r, fg);
}

// ---- Besar-Kecil: jam raksasa, menit kecil di sebelah kanan sejajar dasar ----
static void clkSplitDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  char hs[3] = { tb[0], tb[1], 0 }, ms[3] = { tb[3], tb[4], 0 };
  const float u2 = coMeasure("00");
  float sc1 = tw / (u2 + 0.14f + u2 * 0.5f); const float sh = (fh - 6) / CO_HU; if(sh < sc1) sc1 = sh;
  const float sc2 = sc1 * 0.5f;
  const int tw1 = (int)ceilf(u2*sc1), tw2 = (int)ceilf(u2*sc2), gap = (int)(0.14f*sc1);
  const int lh1 = (int)ceilf(CO_HU*sc1), lh2 = (int)ceilf(CO_HU*sc2);
  const int x0 = tx + (tw - (tw1 + gap + tw2)) / 2, y0 = ty + (fh - lh1) / 2;
  const bool a = clkODraw(1, s, hs, x0, y0, tw1, lh1 + 6, sc1, fg, 255);
  const bool b = clkODraw(2, s, ms, x0 + tw1 + gap, y0 + lh1 - lh2, tw2, lh2 + 6, sc2, CLK_HI, 255);
  if(!(a && b)) clkFallbackText(s, tb, tx, ty, tw, fg);
}

// ---- Progres: jam tipis + batang kemajuan hari (00:00 -> 24:00) ----
static void clkProgDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  const int hd = fh * 70 / 100;
  CoSeg* sg; float sc, ox; const int n = clkStrokes(tb, tx, ty, tw, hd, sg, sc, ox);
  if(n < 0){ clkFallbackText(s, tb, tx, ty, tw, fg); return; }
  float r = sc * 0.05f; if(r < 1.5f) r = 1.5f;
  for(int i=0;i<n;i++) clkStroke(s, sg[i], r, clkIsDot(sg[i]) ? CLK_HI : fg);
  int hh, mm; const bool v = clkTbDigits(tb, hh, mm);
  int bh = fh * 8 / 100; if(bh < 5) bh = 5;
  const int by = ty + fh - bh - 2;
  nyxAaRR(s, tx, by, tw, bh, bh/2, blend565(fg, 0x0000, 150));          // jalur
  if(v){
    int w = tw * (hh*60 + mm) / 1440; if(w < bh) w = bh;
    nyxAaRR(s, tx, by, w, bh, bh/2, CLK_HI);                              // terisi
  }
  for(int q=1;q<4;q++) s.fillRect(tx + tw*q/4 - 1, by - 5, 2, 4, fg);   // tanda 06 / 12 / 18
}

// ---- jarum jam bersama (Analog Romawi) ----
static void clkHandsDraw(LGFX_Sprite& s, int cx, int cy, int r, bool ok, float lh, float lm, uint16_t fg){
  struct tm t;
  if(!(ok && getLocalTime(&t))) return;
  const float m = t.tm_min * (float)M_PI / 30.0f;
  const float h = ((t.tm_hour % 12) + t.tm_min / 60.0f) * (float)M_PI / 6.0f;
  const float wh = r * 0.055f > 3.0f ? r * 0.055f : 3.0f, wm = r * 0.034f > 1.8f ? r * 0.034f : 1.8f;
  s.drawWideLine(cx - sinf(h)*r*0.10f, cy + cosf(h)*r*0.10f, cx + sinf(h)*r*lh, cy - cosf(h)*r*lh, wh, fg);
  s.drawWideLine(cx - sinf(m)*r*0.14f, cy + cosf(m)*r*0.14f, cx + sinf(m)*r*lm, cy - cosf(m)*r*lm, wm, fg);
}
static void clkRomDraw(LGFX_Sprite& s, bool ok, int tx, int ty, int tw, int fh, uint16_t fg){
  const int cx = tx + tw/2, cy = ty + fh/2, r = fh/2 - 2;
  s.drawCircle(cx, cy, r, fg);
  for(int i=0;i<12;i++){
    const float a = i * (float)M_PI / 6.0f, sn = sinf(a), cs = cosf(a);
    const bool q = (i % 3) == 0;
    s.drawWideLine(cx + sn*(r-(q?10:6)), cy - cs*(r-(q?10:6)), cx + sn*(r-2), cy - cs*(r-2), q ? 1.8f : 1.0f, fg);
  }
  static const char* const N[4] = { "XII", "III", "VI", "IX" };
  s.setTextSize(1); s.setTextColor(fg);
  const int fhh = (int)s.fontHeight(), nr = r - 26;
  for(int i=0;i<4;i++){
    const float a = i * (float)M_PI / 2.0f;
    const int px = cx + (int)(sinf(a)*nr), py = cy - (int)(cosf(a)*nr);
    s.setCursor(px - (int)s.textWidth(N[i])/2, py - fhh/2); s.print(N[i]);
  }
  clkHandsDraw(s, cx, cy, r, ok, 0.46f, 0.70f, fg);
  int cr = r/14; if(cr < 4) cr = 4;
  s.fillCircle(cx, cy, cr, CLK_HI);
}

// ---- Orbit: cincin 60 titik menit (menit sekarang menyala), titik jam mengorbit, digit tipis di tengah ----
static void clkOrbitDraw(LGFX_Sprite& s, const char* tb, bool ok, int tx, int ty, int tw, int fh, uint16_t fg){
  const int cx = tx + tw/2, cy = ty + fh/2, r = fh/2 - 2;
  int hh, mm; const bool v = clkTbDigits(tb, hh, mm);
  for(int i=0;i<60;i++){
    const float a = i * (float)M_PI / 30.0f, sn = sinf(a), cs = cosf(a);
    const bool now = v && i == mm, big = (i % 5) == 0;
    const int l = now ? 13 : (big ? 8 : 4);
    s.drawWideLine(cx + sn*(r-l), cy - cs*(r-l), cx + sn*r, cy - cs*r, now ? 2.4f : (big ? 1.5f : 0.8f), now ? CLK_HI : fg);
  }
  if(v){
    const float h = ((hh % 12) + mm / 60.0f) * (float)M_PI / 6.0f;
    int dr = r/18; if(dr < 3) dr = 3;
    nyxAaCircle(s, cx + (int)(sinf(h)*(r-17)), cy - (int)(cosf(h)*(r-17)), dr, fg);
  }
  const int iw = (int)((r - 21) * 1.75f), ih = (int)((r - 21) * 0.74f);
  CoSeg* sg; float sc, ox; const int n = clkStrokes(tb, cx - iw/2, cy - ih/2, iw, ih, sg, sc, ox);
  if(n < 0) return;
  float rr = sc * 0.06f; if(rr < 1.3f) rr = 1.3f;
  for(int i=0;i<n;i++) clkStroke(s, sg[i], clkIsDot(sg[i]) ? rr*1.8f : rr, clkIsDot(sg[i]) ? CLK_HI : fg);
}

'''
h = sub(h, "static void clkMoreDraw(LGFX_Sprite& s, int st, const char* tb, bool ok, int tx, int ty, int tw, int fh, uint16_t fg){",
        MORE2 + "static void clkMoreDraw(LGFX_Sprite& s, int st, const char* tb, bool ok, int tx, int ty, int tw, int fh, uint16_t fg){", "blok")
h = sub(h, "    default:          clkAnaDraw (s, st, ok, tx, ty, tw, fh, fg); break;   // CLK_ANAMIN, CLK_ANANGKA",
        "    case CLK_GARIS:   clkGarisDraw (s, tb, tx, ty, tw, fh, fg); break;   // CLKSTYLE_MORE2_V1\n"
        "    case CLK_NEON:    clkNeonDraw  (s, tb, tx, ty, tw, fh, fg); break;\n"
        "    case CLK_GRADIEN: clkGradDraw  (s, tb, tx, ty, tw, fh, fg); break;\n"
        "    case CLK_TIMBUL:  clkTimbulDraw(s, tb, tx, ty, tw, fh, fg); break;\n"
        "    case CLK_SPLIT:   clkSplitDraw (s, tb, tx, ty, tw, fh, fg); break;\n"
        "    case CLK_PROGRES: clkProgDraw  (s, tb, tx, ty, tw, fh, fg); break;\n"
        "    case CLK_ANAROM:  clkRomDraw   (s, ok, tx, ty, tw, fh, fg); break;\n"
        "    case CLK_ORBIT:   clkOrbitDraw (s, tb, ok, tx, ty, tw, fh, fg); break;\n"
        "    default:          clkAnaDraw (s, st, ok, tx, ty, tw, fh, fg); break;   // CLK_ANAMIN, CLK_ANANGKA", "dispatch")

ino = sub(ino, "dot ring binary word layar kunci",
          "dot ring binary word garis neon gradien timbul besar kecil progres romawi orbit layar kunci", "pencarian")
chl = sub(chl, "## Unreleased\n\n",
          "## Unreleased\n\n- New: 8 more Lock Screen clock styles on top of the previous 12, 20 in total (CLKSTYLE_MORE2_V1): *Garis* (thin monoline), *Neon* (glowing tube), "
          "*Gradien* (colour gradient), *Timbul* (3D extruded), *Besar-Kecil* (big hours, small minutes), *Progres* (time plus a day-progress bar), "
          "*Analog Romawi* (Roman numerals) and *Orbit* (60-dot minute ring, hour dot orbiting, thin digits inside). Style numbers 0-11 are unchanged. "
          "Script: `apply_clock_styles_more2.py` (run after `apply_clock_styles_more.py`). Not yet tested on a device.\n", "changelog")

HDR.write_text(h + "\n// CLKSTYLE_MORE2_V1\n", encoding="utf-8", errors="surrogateescape")
INO.write_text(ino, encoding="utf-8", errors="surrogateescape")
CHL.write_text(chl, encoding="utf-8", errors="surrogateescape")
print("OK: 8 gaya jam baru lagi terpasang (total 20).")

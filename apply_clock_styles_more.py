#!/usr/bin/env python3
"""CLKSTYLE_MORE_V1: 8 gaya jam Layar Kunci baru (dari 4 jadi 12): Segmen, Titik, Flip, Cincin, Biner, Kata,
Analog Mini, Analog Angka. Mengubah firmware/phone/clock_styles_renphone.h, kata kunci pencarian di phone.ino
dan CHANGELOG.md. Jalankan dari root repo:  python apply_clock_styles_more.py
Nomor gaya lama (0..3) tidak berubah, jadi pilihan user yang sudah tersimpan di NVS tetap aman."""
import sys, pathlib

P = pathlib.Path("firmware/phone")
HDR, INO, CHL = P / "clock_styles_renphone.h", P / "phone.ino", pathlib.Path("CHANGELOG.md")
h = HDR.read_text(encoding="utf-8", errors="surrogateescape")
ino = INO.read_text(encoding="utf-8", errors="surrogateescape")
chl = CHL.read_text(encoding="utf-8", errors="surrogateescape")
if "CLKSTYLE_MORE_V1" in h:
    sys.exit("Patch sudah terpasang.")


def sub(text, old, new, what):
    n = text.count(old)
    if n != 1:
        sys.exit(f"GAGAL ({what}): anchor ketemu {n}x: {old[:70]!r}\nTidak ada file yang diubah.")
    return text.replace(old, new)


# 1. enum (nomor lama tetap) -------------------------------------------------------------
h = sub(h, "enum { CLK_OUTLINE=0, CLK_TEBAL, CLK_TUMPUK, CLK_ANALOG, CLK_COUNT };",
        "// CLKSTYLE_MORE_V1: nomor 0..3 TIDAK boleh berubah (tersimpan di NVS \"clkst\"); gaya baru ditambah di belakang.\n"
        "enum { CLK_OUTLINE=0, CLK_TEBAL, CLK_TUMPUK, CLK_ANALOG,\n"
        "       CLK_SEGMEN, CLK_TITIK, CLK_FLIP, CLK_CINCIN, CLK_BINER, CLK_KATA, CLK_ANAMIN, CLK_ANANGKA, CLK_COUNT };", "enum")

# 2. nama --------------------------------------------------------------------------------
h = sub(h, '  return st==CLK_TEBAL ? "Tebal" : st==CLK_TUMPUK ? "Tumpuk" : st==CLK_ANALOG ? "Analog" : "Outline";',
        '  switch(st){\n'
        '    case CLK_TEBAL:    return "Tebal";\n'
        '    case CLK_TUMPUK:   return "Tumpuk";\n'
        '    case CLK_ANALOG:   return "Analog";\n'
        '    case CLK_SEGMEN:   return "Segmen";\n'
        '    case CLK_TITIK:    return "Titik";\n'
        '    case CLK_FLIP:     return "Flip";\n'
        '    case CLK_CINCIN:   return "Cincin";\n'
        '    case CLK_BINER:    return "Biner";\n'
        '    case CLK_KATA:     return "Kata";\n'
        '    case CLK_ANAMIN:   return "Analog Mini";\n'
        '    case CLK_ANANGKA:  return "Analog Angka";\n'
        '    default:           return "Outline";\n'
        '  }', "nama")

# 3. geometri ----------------------------------------------------------------------------
a = h.index("// ukuran kotak jam per gaya\nstatic void clkStyleGeom")
b = h.index("static void clkStyleDraw(LGFX_Sprite& s, int st")
GEOM = r'''// ukuran kotak jam per gaya
static bool clkIsRound(int st){ return st==CLK_ANALOG || st==CLK_CINCIN || st==CLK_ANAMIN || st==CLK_ANANGKA; }
// gaya dgn kotak sendiri (bukan lebar-teks outline): tw (dan sc utk Tumpuk) diturunkan dari fh
static void clkOwnFix(int st, int fh, int& tw, float& sc){
  if(st==CLK_TUMPUK){ sc = (fh/2 - 6) / CO_HU; tw = (int)ceilf(coMeasure("00")*sc); }
  else if(st==CLK_BINER){ tw = (fh/4) * 46 / 10; }
  else tw = fh;
}
static void clkStyleGeom(int st, const char* tb, int& tw, int& fh, float& sc){
  clkOGeom(tb, tw, fh, sc);
  const bool own = (st==CLK_TUMPUK || st==CLK_BINER || clkIsRound(st));
  if(own){
    fh = SCR_H * (st==CLK_BINER ? 34 : 38) / 100;
    clkOwnFix(st, fh, tw, sc);
  }
  if(clkSizePct != 100){   // CLKEDIT_V1: skala ukuran dari user
    const float k = clkSizePct / 100.0f;
    if(own){
      int h = (int)(fh * k);
      const int hmax = SCR_H*55/100; if(h > hmax) h = hmax;
      if(clkIsRound(st) && h > SCR_W-8) h = SCR_W-8;
      if(h < 40) h = 40;
      fh = h;
      clkOwnFix(st, fh, tw, sc);
    } else {
      const float wu = coMeasure(tb);
      sc *= k;
      const float mx = (SCR_W-8) / wu; if(sc > mx) sc = mx;
      if(sc < 8.0f) sc = 8.0f;
      tw = (int)ceilf(wu * sc);
      fh = (int)ceilf(CO_HU * sc) + 6;
    }
  }
}

'''
h = h[:a] + GEOM + h[b:]

# 4. gaya baru: blok gambar sebelum clkStyleDraw -----------------------------------------
MORE = r'''// =====================================================================
//  CLKSTYLE_MORE_V1 -- 8 gaya jam tambahan. Semua memakai kotak (tx,ty,tw,fh) dari clkStyleGeom, jadi
//  geser/ukuran/warna/rata tanggal dari editor jam ikut bekerja. tb = "HH:MM" (atau "--:--" bila waktu belum ada).
// =====================================================================
static const uint16_t CLK_HI = 0xFE2B;   // kuning hangat (sama dgn Tumpuk/Analog)

static bool clkTbDigits(const char* tb, int& hh, int& mm){
  for(int i=0;i<5;i++){ if(i==2) continue; if(tb[i]<'0' || tb[i]>'9') return false; }
  hh = (tb[0]-'0')*10 + (tb[1]-'0'); mm = (tb[3]-'0')*10 + (tb[4]-'0'); return true;
}
static int clkLum565(uint16_t c){   // kecerahan 0..255 dari RGB565
  const int r=((c>>11)&31)*255/31, g=((c>>5)&63)*255/63, b=(c&31)*255/31;
  return (r*30 + g*59 + b*11) / 100;
}
// 4 digit + titik dua dlm kotak lebar tw
struct ClkCols { int x[4]; int cw, colX, colW; };
static ClkCols clkCols(int tx, int tw){
  ClkCols c; int gap = tw/60; if(gap < 2) gap = 2;
  c.colW = tw/9; c.cw = (tw - c.colW - 4*gap) / 4;
  c.x[0] = tx; c.x[1] = tx + c.cw + gap; c.colX = c.x[1] + c.cw + gap;
  c.x[2] = c.colX + c.colW + gap; c.x[3] = c.x[2] + c.cw + gap;
  return c;
}
static void clkFallbackText(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, uint16_t fg){
  s.setTextSize(3); s.setTextColor(fg); s.setCursor(tx + tw/2 - (int)s.textWidth(tb)/2, ty); s.print(tb);
  s.setTextSize(1);
}

// ---- Segmen: LCD 7-segmen, batang membulat ----
static const uint8_t CLK_SEG7[10] = { 0x3F,0x06,0x5B,0x4F,0x66,0x6D,0x7D,0x07,0x7F,0x6F };   // bit0=a atas, b kanan-atas, c kanan-bawah, d bawah, e kiri-bawah, f kiri-atas, g tengah
static void clkSeg7Digit(LGFX_Sprite& s, int x, int y, int w, int h, uint8_t m, uint16_t fg){
  int th = h/9; if(th < 3) th = 3; if(th > w/3) th = w/3;
  const int g = 1, r = th/2, mid = y + (h-th)/2;
  const int hw = w - 2*th - 2*g;
  const int vh1 = (mid - (y+th)) - 2*g, vh2 = ((y+h-th) - (mid+th)) - 2*g;
  if(m & 0x01) nyxAaRR(s, x+th+g, y,        hw, th, r, fg);   // a
  if(m & 0x40) nyxAaRR(s, x+th+g, mid,      hw, th, r, fg);   // g
  if(m & 0x08) nyxAaRR(s, x+th+g, y+h-th,   hw, th, r, fg);   // d
  if(m & 0x20) nyxAaRR(s, x,        y+th+g,   th, vh1, r, fg); // f
  if(m & 0x02) nyxAaRR(s, x+w-th,   y+th+g,   th, vh1, r, fg); // b
  if(m & 0x10) nyxAaRR(s, x,        mid+th+g, th, vh2, r, fg); // e
  if(m & 0x04) nyxAaRR(s, x+w-th,   mid+th+g, th, vh2, r, fg); // c
}
static void clkSegDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  const ClkCols c = clkCols(tx, tw);
  const int idx[4] = {0,1,3,4};
  for(int i=0;i<4;i++){
    const char ch = tb[idx[i]];
    const uint8_t m = (ch>='0' && ch<='9') ? CLK_SEG7[ch-'0'] : (ch=='-' ? 0x40 : 0);
    clkSeg7Digit(s, c.x[i], ty, c.cw, fh, m, fg);
  }
  int d = fh/9; if(d < 3) d = 3;
  const int cx = c.colX + c.colW/2;
  nyxAaRR(s, cx-d/2, ty + fh*30/100 - d/2, d+1, d+1, d/2, CLK_HI);
  nyxAaRR(s, cx-d/2, ty + fh*70/100 - d/2, d+1, d+1, d/2, CLK_HI);
}

// ---- Titik: matriks titik 5x7 ----
static const uint8_t CLK_DOT57[10][7] = {
  {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
  {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, {0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E},
  {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
  {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
  {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C} };
static void clkDotDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  const ClkCols c = clkCols(tx, tw);
  float p = c.cw / 5.0f; const float p2 = fh / 7.0f; if(p2 < p) p = p2;
  int r = (int)(p * 0.42f + 0.5f); if(r < 1) r = 1;
  const int oy = ty + (int)((fh - 7*p) / 2);
  const int idx[4] = {0,1,3,4};
  for(int i=0;i<4;i++){
    const char ch = tb[idx[i]];
    const int ox = c.x[i] + (int)((c.cw - 5*p) / 2);
    if(ch >= '0' && ch <= '9'){
      for(int row=0;row<7;row++){
        const uint8_t bits = CLK_DOT57[ch-'0'][row];
        for(int col=0;col<5;col++) if(bits & (0x10 >> col))
          nyxAaCircle(s, ox + (int)((col+0.5f)*p), oy + (int)((row+0.5f)*p), r, fg);
      }
    } else if(ch == '-'){
      for(int col=0;col<5;col++) nyxAaCircle(s, ox + (int)((col+0.5f)*p), oy + (int)(3.5f*p), r, fg);
    }
  }
  const int cx = c.colX + c.colW/2;
  nyxAaCircle(s, cx, oy + (int)(2.5f*p), r, CLK_HI);
  nyxAaCircle(s, cx, oy + (int)(4.5f*p), r, CLK_HI);
}

// ---- Flip: dua kartu (jam | menit) dgn belahan tengah ----
static void clkFlipDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  char hs[3] = { tb[0], tb[1], 0 }, ms[3] = { tb[3], tb[4], 0 };
  int gp = tw/28; if(gp < 6) gp = 6;
  const int cw = (tw - gp) / 2;
  const bool light = clkLum565(fg) > 110;                  // teks terang -> kartu gelap, dan sebaliknya
  const uint16_t card = light ? 0x2104 : 0xDEFB, seam = light ? 0x0000 : 0x8410;
  int rad = fh/9; if(rad > 14) rad = 14; if(rad < 4) rad = 4;
  const float u2 = coMeasure("00");
  float sc2 = (cw * 0.84f) / u2; const float sc3 = (fh * 0.76f) / CO_HU; if(sc3 < sc2) sc2 = sc3;
  const int tw2 = (int)ceilf(u2 * sc2), fh2 = (int)ceilf(CO_HU * sc2) + 6;
  for(int k=0;k<2;k++){
    const int cx = tx + k*(cw + gp);
    nyxAaRR(s, cx, ty, cw, fh, rad, card);
    const bool ok = clkODraw(k+1, s, k ? ms : hs, cx + (cw - tw2)/2, ty + (fh - fh2)/2, tw2, fh2, sc2, fg, 255);
    if(!ok) clkFallbackText(s, k ? ms : hs, cx, ty + fh/2 - 12, cw, fg);
    s.fillRect(cx + 3, ty + fh/2 - 1, cw - 6, 2, seam);   // belahan tengah (di dalam kartu)
  }
}

// ---- Cincin: busur menit melingkar, jam di atas menit di tengah ----
static void clkRingDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  const int cx = tx + tw/2, cy = ty + fh/2, R = fh/2 - 2;
  int th = fh/22; if(th < 4) th = 4;
  int hh, mm; const bool v = clkTbDigits(tb, hh, mm);
  s.drawCircle(cx, cy, R - th/2, fg);                     // jalur tipis (satu putaran = 60 menit)
  if(v){
    int deg = mm * 6; if(deg < 8) deg = 8;
    s.fillArc(cx, cy, R, R - th, -90, -90 + deg, fg);
  }
  const int ri = R - th - 8;
  const float u2 = coMeasure("00");
  float sc2 = (ri * 2 * 0.72f) / u2; const float sc3 = (ri * 2 * 0.80f) / (2*CO_HU + 0.15f); if(sc3 < sc2) sc2 = sc3;
  const int tw2 = (int)ceilf(u2 * sc2), lh = (int)ceilf(CO_HU * sc2), fh2 = lh + 6;
  char hs[3] = { tb[0], tb[1], 0 }, ms[3] = { tb[3], tb[4], 0 };
  clkODraw(1, s, hs, cx - tw2/2, cy - lh - 3, tw2, fh2, sc2, fg, 255);
  clkODraw(2, s, ms, cx - tw2/2, cy + 3,      tw2, fh2, sc2, CLK_HI, 255);
}

// ---- Biner: jam & menit sebagai BCD (4 kolom; titik terang = 1) ----
static void clkBinDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  int hh, mm; const bool v = clkTbDigits(tb, hh, mm);
  const int d[4] = { hh/10, hh%10, mm/10, mm%10 };
  const int nrow[4] = { 2, 4, 3, 4 };                     // jumlah bit per kolom (puluhan jam 0..2, puluhan menit 0..5)
  const int p = fh/4;
  int rr = p * 34 / 100; if(rr < 2) rr = 2;
  const int x0 = tx + (tw - 4*p) / 2;
  for(int c=0;c<4;c++) for(int r=0;r<4;r++){
    if(r < 4 - nrow[c]) continue;
    const int cx = x0 + c*p + p/2, cy = ty + r*p + p/2;
    const bool on = v && ((d[c] >> (3 - r)) & 1);
    if(on) nyxAaCircle(s, cx, cy, rr, (c & 1) ? fg : CLK_HI);
    else   nyxAaCircle(s, cx, cy, rr/4 > 1 ? rr/4 : 1, fg);
  }
}

// ---- Kata: jam dibaca dgn kata Indonesia ("tiga" / "lewat sepuluh") ----
static const char* clkNumWord(int m){
  switch(m){ case 5: return "lima"; case 10: return "sepuluh"; case 20: return "dua puluh";
             case 25: return "dua puluh lima"; case 30: return "tiga puluh"; default: return ""; }
}
static const char* clkHourWord(int h){
  static const char* const W[12] = { "dua belas","satu","dua","tiga","empat","lima","enam","tujuh","delapan","sembilan","sepuluh","sebelas" };
  return W[((h % 12) + 12) % 12];
}
static void clkKataText(int hh, int mm, char* l1, size_t n1, char* l2, size_t n2){
  int m5 = ((mm + 2) / 5) * 5, h = hh;
  if(m5 >= 60){ m5 = 0; h++; }
  if(m5 == 0){ snprintf(l1, n1, "%s", clkHourWord(h)); snprintf(l2, n2, "tepat"); }
  else if(m5 <= 30){
    snprintf(l1, n1, "%s", clkHourWord(h));
    if(m5 == 15) snprintf(l2, n2, "lewat seperempat"); else snprintf(l2, n2, "lewat %s", clkNumWord(m5));
  } else {
    snprintf(l1, n1, "%s", clkHourWord(h + 1));
    if(m5 == 45) snprintf(l2, n2, "kurang seperempat"); else snprintf(l2, n2, "kurang %s", clkNumWord(60 - m5));
  }
}
static void clkKataDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  int hh, mm;
  if(!clkTbDigits(tb, hh, mm)){ clkFallbackText(s, tb, tx, ty + fh/2 - 12, tw, fg); return; }
  char l1[16], l2[28]; clkKataText(hh, mm, l1, sizeof(l1), l2, sizeof(l2));
  int z1 = 4;
  for(; z1 > 1; z1--){ s.setTextSize(z1); if((int)s.textWidth(l1) <= tw && (int)s.fontHeight() <= fh*74/100) break; }
  s.setTextSize(z1); const int w1 = (int)s.textWidth(l1), h1 = (int)s.fontHeight();
  int z2 = 2;
  for(; z2 > 1; z2--){ s.setTextSize(z2); if((int)s.textWidth(l2) <= tw && (int)s.fontHeight() <= fh*30/100) break; }
  s.setTextSize(z2); const int w2 = (int)s.textWidth(l2), h2 = (int)s.fontHeight();
  const int y = ty + (fh - (h1 + 4 + h2)) / 2;
  s.setTextSize(z1); s.setTextColor(fg);     s.setCursor(tx + tw/2 - w1/2, y);          s.print(l1);
  s.setTextSize(z2); s.setTextColor(CLK_HI); s.setCursor(tx + tw/2 - w2/2, y + h1 + 4); s.print(l2);
  s.setTextSize(1);
}

// ---- Analog Mini & Analog Angka ----
static void clkAnaDraw(LGFX_Sprite& s, int st, bool ok, int tx, int ty, int tw, int fh, uint16_t fg){
  const int cx = tx + tw/2, cy = ty + fh/2, r = fh/2 - 2;
  if(st == CLK_ANAMIN){
    int dr = r/22; if(dr < 2) dr = 2;
    for(int i=0;i<4;i++){
      const float a = i * (float)M_PI / 2.0f;
      nyxAaCircle(s, cx + (int)(sinf(a)*(r-4)), cy - (int)(cosf(a)*(r-4)), i==0 ? dr+1 : dr, i==0 ? CLK_HI : fg);
    }
  } else {
    for(int i=0;i<60;i++){
      const float a = i * (float)M_PI / 30.0f, sn = sinf(a), cs = cosf(a);
      const bool big = (i % 5) == 0;
      const int l = big ? 9 : 4;
      s.drawWideLine(cx + sn*(r-l), cy - cs*(r-l), cx + sn*r, cy - cs*r, big ? 1.6f : 0.8f, fg);
    }
    static const char* const N[4] = { "12", "3", "6", "9" };
    s.setTextSize(1); s.setTextColor(fg);
    const int fhh = (int)s.fontHeight(), nr = r - 22;
    for(int i=0;i<4;i++){
      const float a = i * (float)M_PI / 2.0f;
      const int px = cx + (int)(sinf(a)*nr), py = cy - (int)(cosf(a)*nr);
      s.setCursor(px - (int)s.textWidth(N[i])/2, py - fhh/2); s.print(N[i]);
    }
  }
  struct tm t;
  if(ok && getLocalTime(&t)){
    const float m = t.tm_min * (float)M_PI / 30.0f;
    const float h = ((t.tm_hour % 12) + t.tm_min / 60.0f) * (float)M_PI / 6.0f;
    const float wh = r * 0.055f > 3.0f ? r * 0.055f : 3.0f, wm = r * 0.034f > 1.8f ? r * 0.034f : 1.8f;
    const float lh = st==CLK_ANAMIN ? 0.50f : 0.46f, lm = st==CLK_ANAMIN ? 0.84f : 0.70f;
    s.drawWideLine(cx - sinf(h)*r*0.10f, cy + cosf(h)*r*0.10f, cx + sinf(h)*r*lh, cy - cosf(h)*r*lh, wh, fg);
    s.drawWideLine(cx - sinf(m)*r*0.14f, cy + cosf(m)*r*0.14f, cx + sinf(m)*r*lm, cy - cosf(m)*r*lm, wm, fg);
  }
  int cr = r/14; if(cr < 4) cr = 4;
  s.fillCircle(cx, cy, cr, CLK_HI);
}

static void clkMoreDraw(LGFX_Sprite& s, int st, const char* tb, bool ok, int tx, int ty, int tw, int fh, uint16_t fg){
  switch(st){
    case CLK_SEGMEN:  clkSegDraw (s, tb, tx, ty, tw, fh, fg); break;
    case CLK_TITIK:   clkDotDraw (s, tb, tx, ty, tw, fh, fg); break;
    case CLK_FLIP:    clkFlipDraw(s, tb, tx, ty, tw, fh, fg); break;
    case CLK_CINCIN:  clkRingDraw(s, tb, tx, ty, tw, fh, fg); break;
    case CLK_BINER:   clkBinDraw (s, tb, tx, ty, tw, fh, fg); break;
    case CLK_KATA:    clkKataDraw(s, tb, tx, ty, tw, fh, fg); break;
    default:          clkAnaDraw (s, st, ok, tx, ty, tw, fh, fg); break;   // CLK_ANAMIN, CLK_ANANGKA
  }
}

'''
h = sub(h, "static void clkStyleDraw(LGFX_Sprite& s, int st, const char* tb, bool ok,",
        MORE + "static void clkStyleDraw(LGFX_Sprite& s, int st, const char* tb, bool ok,", "blok gaya baru")
h = sub(h, "  const uint16_t hi = 0xFE2B;   // kuning hangat: menit (Tumpuk) & titik tengah (Analog)\n",
        "  const uint16_t hi = 0xFE2B;   // kuning hangat: menit (Tumpuk) & titik tengah (Analog)\n"
        "  if(st >= CLK_SEGMEN){ clkMoreDraw(s, st, tb, ok, tx, ty, tw, fh, fg); return; }   // CLKSTYLE_MORE_V1\n", "dispatch")

# 5. kata kunci pencarian Settings -------------------------------------------------------
ino = sub(ino, "gaya jam clock style outline tebal tumpuk analog layar kunci",
          "gaya jam clock style outline tebal tumpuk analog segmen titik flip cincin biner kata minimal angka digital dot ring binary word layar kunci", "pencarian")

# 6. changelog ---------------------------------------------------------------------------
chl = sub(chl, "## Unreleased\n\n",
          "## Unreleased\n\n- New: 8 more Lock Screen clock styles, 12 in total (CLKSTYLE_MORE_V1): *Segmen* (7-segment LCD), *Titik* (5x7 dot matrix), *Flip* "
          "(two flip cards), *Cincin* (minute ring), *Biner* (binary clock), *Kata* (the time in Indonesian words), *Analog Mini* and *Analog Angka*. "
          "Pick them in *Settings > Lock Screen > Clock style*; size, colour, position and date alignment from *Atur jam* work for all of them. "
          "Style numbers 0-3 are unchanged, so a saved choice stays valid. Script: `apply_clock_styles_more.py`. Not yet tested on a device.\n", "changelog")

HDR.write_text(h + "\n// CLKSTYLE_MORE_V1\n", encoding="utf-8", errors="surrogateescape")
INO.write_text(ino, encoding="utf-8", errors="surrogateescape")
CHL.write_text(chl, encoding="utf-8", errors="surrogateescape")
print("OK: 8 gaya jam baru terpasang (total 12).")

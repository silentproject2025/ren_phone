// clock_styles_renphone.h -- multi gaya jam Layar Kunci + pemilih dgn preview.
// Di-include dari phone.ino SETELAH clkOGeom/clkODraw (memakai keduanya).
#pragma once

// CLKSTYLE_MORE_V1: nomor 0..3 TIDAK boleh berubah (tersimpan di NVS "clkst"); gaya baru ditambah di belakang.
enum { CLK_OUTLINE=0, CLK_TEBAL, CLK_TUMPUK, CLK_ANALOG,
       CLK_SEGMEN, CLK_TITIK, CLK_FLIP, CLK_CINCIN, CLK_BINER, CLK_KATA, CLK_ANAMIN, CLK_ANANGKA,
       CLK_GARIS, CLK_NEON, CLK_GRADIEN, CLK_TIMBUL, CLK_SPLIT, CLK_PROGRES, CLK_ANAROM, CLK_ORBIT,
       CLK_KACA, CLK_JANGKUNG, CLK_SURYA, CLK_KAPSUL, CLK_BALON, CLK_COUNT };
int  clkStyle = CLK_OUTLINE;    // yg dipakai
int  clkPickSel = CLK_OUTLINE;  // yg sedang di-preview
bool clkPickOpen = false;

// CLKEDIT_V1: jam Layar Kunci bisa diatur user (posisi, ukuran, warna, rata tanggal). Tersimpan di NVS "ui".
int  clkSizePct   = 100;       // 60..140 (langkah 10)
int  clkColorIdx  = 0;         // 0 = otomatis (ikut wallpaper/tema), 1.. = palet CLK_PAL
int  clkDateAlign = 1;         // 0 kiri, 1 tengah, 2 kanan (relatif ke kotak jam)
int  clkOffX = 0, clkOffY = 0; // geser dari posisi bawaan (px)
bool clkEditOpen = false;
#define CLK_PAL_N 8
static const uint16_t CLK_PAL[CLK_PAL_N] = { 0x0000, 0xFFFF, 0xFE2B, 0x665F, 0x7F2F, 0xFC77, 0xFD06, 0xBCBF };  // [0] dummy (otomatis)
static int clkClampI(int v,int lo,int hi){ return v<lo ? lo : (v>hi ? hi : v); }
static uint16_t clkFgColor(uint16_t autoFg){ return (clkColorIdx>0 && clkColorIdx<CLK_PAL_N) ? CLK_PAL[clkColorIdx] : autoFg; }

static const char* clkStyleName(int st){
  switch(st){
    case CLK_TEBAL:    return "Tebal";
    case CLK_TUMPUK:   return "Tumpuk";
    case CLK_ANALOG:   return "Analog";
    case CLK_SEGMEN:   return "Segmen";
    case CLK_TITIK:    return "Titik";
    case CLK_FLIP:     return "Flip";
    case CLK_CINCIN:   return "Cincin";
    case CLK_BINER:    return "Biner";
    case CLK_KATA:     return "Kata";
    case CLK_ANAMIN:   return "Analog Mini";
    case CLK_ANANGKA:  return "Analog Angka";
    case CLK_GARIS:    return "Garis";
    case CLK_NEON:     return "Neon";
    case CLK_GRADIEN:  return "Gradien";
    case CLK_TIMBUL:   return "Timbul";
    case CLK_SPLIT:    return "Besar-Kecil";
    case CLK_PROGRES:  return "Progres";
    case CLK_ANAROM:   return "Analog Romawi";
    case CLK_ORBIT:    return "Orbit";
    case CLK_KACA:     return "Kaca";
    case CLK_JANGKUNG: return "Jangkung";
    case CLK_SURYA:    return "Surya";
    case CLK_KAPSUL:   return "Kapsul";
    case CLK_BALON:    return "Balon";
    default:           return "Outline";
  }
}
void clkStyleLoad(){
  Preferences p; p.begin("ui",true);
  int v=p.getInt("clkst",0);
  clkSizePct   = clkClampI(p.getInt("clksz",100),60,140);   // CLKEDIT_V1
  clkColorIdx  = clkClampI(p.getInt("clkcl",0),0,CLK_PAL_N-1);
  clkDateAlign = clkClampI(p.getInt("clkda",1),0,2);
  clkOffX      = clkClampI(p.getInt("clkox",0),-400,400);
  clkOffY      = clkClampI(p.getInt("clkoy",0),-400,400);
  p.end();
  clkStyle = (v>=0 && v<CLK_COUNT) ? v : CLK_OUTLINE;
}
static void clkEditSave(){
  Preferences p; p.begin("ui",false);
  p.putInt("clksz",clkSizePct); p.putInt("clkcl",clkColorIdx); p.putInt("clkda",clkDateAlign);
  p.putInt("clkox",clkOffX); p.putInt("clkoy",clkOffY);
  p.end();
}
static void clkStyleSave(){ Preferences p; p.begin("ui",false); p.putInt("clkst",clkStyle); p.end(); }

// ukuran kotak jam per gaya
static bool clkIsRound(int st){ return st==CLK_ANALOG || st==CLK_CINCIN || st==CLK_ANAMIN || st==CLK_ANANGKA || st==CLK_ANAROM || st==CLK_ORBIT || st==CLK_SURYA; }
// gaya dgn kotak sendiri (bukan lebar-teks outline): tw (dan sc utk Tumpuk) diturunkan dari fh
static void clkOwnFix(int st, int fh, int& tw, float& sc){
  if(st==CLK_TUMPUK){ sc = (fh/2 - 6) / CO_HU; tw = (int)ceilf(coMeasure("00")*sc); }
  else if(st==CLK_BINER){ tw = (fh/4) * 46 / 10; }
  else if(st==CLK_JANGKUNG){ tw = fh * 40 / 100; }                 // sempit: digit diregangkan ke atas
  else tw = fh;
}
static void clkStyleGeom(int st, const char* tb, int& tw, int& fh, float& sc){
  clkOGeom(tb, tw, fh, sc);
  const bool own = (st==CLK_TUMPUK || st==CLK_BINER || st==CLK_JANGKUNG || clkIsRound(st));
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

// =====================================================================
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
  nyxAaCircleRing(s, cx, cy, R - th/2, fg);                     // jalur tipis (satu putaran = 60 menit)
  if(v){
    int deg = mm * 6; if(deg < 8) deg = 8;
    nyxAaArc(s, cx, cy, R - th, R, -90, -90 + deg, fg);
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
  if(uiLang == LANG_EN){   // I18N_EN_FIX_V1: jam kata versi Inggris
    static const char* const H[12] = { "twelve","one","two","three","four","five","six","seven","eight","nine","ten","eleven" };
    if(m5 == 0){ snprintf(l1, n1, "%s", H[((h % 12) + 12) % 12]); snprintf(l2, n2, "o'clock"); return; }
    const bool past = m5 <= 30;
    const int d = past ? m5 : 60 - m5;
    const char* w = d == 5 ? "five" : d == 10 ? "ten" : d == 15 ? "quarter" : d == 20 ? "twenty" : d == 25 ? "twenty-five" : "half";
    snprintf(l1, n1, "%s", w);
    snprintf(l2, n2, "%s %s", past ? "past" : "to", H[(((past ? h : h + 1) % 12) + 12) % 12]);
    return;
  }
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
  nyxAaCircle(s, cx, cy, cr, CLK_HI);
}

// =====================================================================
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
  if(clkIsDot(g)){ nyxAaCircle(s, (int)(g.x0 + .5f), (int)(g.y0 + .5f), (int)(r + .5f), c); return; }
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
  nyxAaCircleRing(s, cx, cy, r, fg);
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
  nyxAaCircle(s, cx, cy, cr, CLK_HI);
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

// =====================================================================
//  CLKSTYLE_MORE3_V1 -- 5 gaya terinspirasi tren lock screen 2026 (iOS 26 Liquid Glass & jam yang diregangkan,
//  Pixel Material 3 Expressive, jam informatif Samsung/Vivo). Memakai helper goresan dari CLKSTYLE_MORE2_V1.
// =====================================================================
// ---- Kaca: digit kaca buram (isi lebih tebal dari Outline, tepi terang) ----
static void clkGlassDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  float sc = tw / coMeasure(tb); const float sh = (fh - 6) / CO_HU; if(sh < sc) sc = sh;
  if(!clkODraw(0, s, tb, tx, ty, tw, fh, sc, fg, 120)) clkFallbackText(s, tb, tx, ty, tw, fg);
}

// ---- Jangkung: jam di atas menit, diregangkan ke atas mengisi tinggi kotak (cf. jam "stretch" iOS 26) ----
static void clkTallDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  CoSeg* sg = clkSegBuf();
  if(!sg){ clkFallbackText(s, tb, tx, ty, tw, fg); return; }
  char hs[3] = { tb[0], tb[1], 0 }, ms[3] = { tb[3], tb[4], 0 };
  int gap = fh * 4 / 100; if(gap < 4) gap = 4;
  const int lh = (fh - gap) / 2;
  const float u2 = coMeasure("00");
  const float sc = (tw - 2) / u2, k = lh / (CO_HU * sc);          // k = faktor regang vertikal
  const float ox = tx + (tw - u2*sc) / 2, r = sc * CO_R * 1.3f;     // lebih tebal supaya tetap kokoh saat diregangkan
  for(int L=0; L<2; L++){
    const float oy = ty + L * (lh + gap);
    const int n = coBuild(L ? ms : hs, sc, ox, 0.0f, sg, CO_MAXSEG);
    for(int i=0;i<n;i++){
      CoSeg g = sg[i]; g.y0 = oy + g.y0 * k; g.y1 = oy + g.y1 * k;
      clkStroke(s, g, r, L ? CLK_HI : fg);
    }
  }
}

// ---- Surya: busur hari (06-18 matahari kuning, malam bulan biru), jam di bawah garis cakrawala ----
static void clkSunDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  const int cx = tx + tw/2, hy = ty + fh * 50 / 100;
  int R = fh/2 - 4; if(R > tw/2 - 4) R = tw/2 - 4;
  int hh, mm; const bool v = clkTbDigits(tb, hh, mm);
  s.drawWideLine(cx - R - 6, hy, cx + R + 6, hy, 1.0f, fg);        // cakrawala
  nyxAaArc(s, cx, hy, R - 2, R, 180, 360, fg);                         // busur langit
  for(int q=0;q<3;q++){                                              // tanda 06 / 12 / 18
    const float a = (float)M_PI + q * (float)M_PI / 2.0f;
    s.drawWideLine(cx + cosf(a)*(R-8), hy + sinf(a)*(R-8), cx + cosf(a)*(R+3), hy + sinf(a)*(R+3), 1.0f, fg);
  }
  if(v){
    const float t = hh + mm / 60.0f;
    const bool day = (t >= 6.0f && t < 18.0f);
    float f = day ? (t - 6.0f) / 12.0f : ((t < 6.0f ? t + 24.0f : t) - 18.0f) / 12.0f;
    if(f < 0) f = 0; if(f > 1) f = 1;
    const float a = (float)M_PI + f * (float)M_PI;
    const int px = cx + (int)(cosf(a) * (R - 1)), py = hy + (int)(sinf(a) * (R - 1));
    int sr = R / 8; if(sr < 4) sr = 4;
    if(day){
      nyxAaCircle(s, px, py, sr + 3, blend565(CLK_HI, 0x0000, 110));  // halo
      nyxAaCircle(s, px, py, sr, CLK_HI);
    } else {
      nyxAaCircle(s, px, py, sr, 0xBDFF);                              // bulan
      nyxAaCircle(s, px + sr/2, py - sr/3, sr - 1 > 1 ? sr - 1 : 1, blend565(0xBDFF, 0x0000, 200));
    }
  }
  const int iw = tw * 95 / 100, ih = ty + fh - (hy + 8);
  CoSeg* sg; float sc, ox; const int n = clkStrokes(tb, cx - iw/2, hy + 8, iw, ih > 12 ? ih : 12, sg, sc, ox);
  if(n < 0) return;
  float rr = sc * 0.07f; if(rr < 1.4f) rr = 1.4f;
  for(int i=0;i<n;i++) clkStroke(s, sg[i], clkIsDot(sg[i]) ? rr*1.8f : rr, clkIsDot(sg[i]) ? CLK_HI : fg);
}

// ---- Kapsul: jam dan menit dalam dua kapsul berwarna, digit gelap/terang kontras (Material 3 Expressive) ----
static void clkCapsDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  char hs[3] = { tb[0], tb[1], 0 }, ms[3] = { tb[3], tb[4], 0 };
  int gp = tw/28; if(gp < 6) gp = 6;
  const int pw = (tw - gp) / 2;
  int rad = fh/2; if(rad > pw/2) rad = pw/2;
  for(int k=0;k<2;k++){
    const int px = tx + k * (pw + gp);
    const uint16_t pill = k ? CLK_HI : fg;
    const uint16_t ink = clkLum565(pill) > 140 ? (uint16_t)0x0000 : (uint16_t)0xFFFF;
    nyxAaRR(s, px, ty, pw, fh, rad, pill);
    CoSeg* sg; float sc, ox;
    const int n = clkStrokes(k ? ms : hs, px + pw/8, ty + fh/6, pw*3/4, fh*2/3, sg, sc, ox);
    if(n < 0) continue;
    float r = sc * CO_R * 0.9f; if(r < 1.5f) r = 1.5f;
    for(int i=0;i<n;i++) clkStroke(s, sg[i], r, ink);
  }
}

// ---- Balon: digit menggembung dgn bayangan & kilau (cf. gaya "Inflated" Pixel) ----
static void clkBalloonDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  CoSeg* sg; float sc, ox; const int n = clkStrokes(tb, tx + 3, ty + 3, tw - 6, fh - 6, sg, sc, ox);
  if(n < 0){ clkFallbackText(s, tb, tx, ty, tw, fg); return; }
  const uint16_t base = clkColorIdx > 0 ? fg : (uint16_t)0xFC77;         // otomatis = merah muda
  const uint16_t shade = blend565(base, 0x0000, 130), shine = blend565(base, 0xFFFF, 175);
  const float r = sc * 0.15f;
  float d = sc * 0.025f; if(d < 1.5f) d = 1.5f;
  float sr = sc * 0.032f; if(sr < 1.2f) sr = 1.2f;
  const float sh = sc * 0.05f;
  for(int i=0;i<n;i++){ CoSeg g = sg[i]; g.x0 += d; g.x1 += d; g.y0 += d; g.y1 += d; clkStroke(s, g, r, shade); }
  for(int i=0;i<n;i++) clkStroke(s, sg[i], r, base);
  for(int i=0;i<n;i++){ CoSeg g = sg[i]; g.x0 -= sh; g.x1 -= sh; g.y0 -= sh; g.y1 -= sh; clkStroke(s, g, sr, shine); }
}

static void clkMoreDraw(LGFX_Sprite& s, int st, const char* tb, bool ok, int tx, int ty, int tw, int fh, uint16_t fg){
  switch(st){
    case CLK_SEGMEN:  clkSegDraw (s, tb, tx, ty, tw, fh, fg); break;
    case CLK_TITIK:   clkDotDraw (s, tb, tx, ty, tw, fh, fg); break;
    case CLK_FLIP:    clkFlipDraw(s, tb, tx, ty, tw, fh, fg); break;
    case CLK_CINCIN:  clkRingDraw(s, tb, tx, ty, tw, fh, fg); break;
    case CLK_BINER:   clkBinDraw (s, tb, tx, ty, tw, fh, fg); break;
    case CLK_KATA:    clkKataDraw(s, tb, tx, ty, tw, fh, fg); break;
    case CLK_GARIS:   clkGarisDraw (s, tb, tx, ty, tw, fh, fg); break;   // CLKSTYLE_MORE2_V1
    case CLK_NEON:    clkNeonDraw  (s, tb, tx, ty, tw, fh, fg); break;
    case CLK_GRADIEN: clkGradDraw  (s, tb, tx, ty, tw, fh, fg); break;
    case CLK_TIMBUL:  clkTimbulDraw(s, tb, tx, ty, tw, fh, fg); break;
    case CLK_SPLIT:   clkSplitDraw (s, tb, tx, ty, tw, fh, fg); break;
    case CLK_PROGRES: clkProgDraw  (s, tb, tx, ty, tw, fh, fg); break;
    case CLK_ANAROM:  clkRomDraw   (s, ok, tx, ty, tw, fh, fg); break;
    case CLK_ORBIT:   clkOrbitDraw (s, tb, ok, tx, ty, tw, fh, fg); break;
    case CLK_KACA:     clkGlassDraw  (s, tb, tx, ty, tw, fh, fg); break;   // CLKSTYLE_MORE3_V1
    case CLK_JANGKUNG: clkTallDraw   (s, tb, tx, ty, tw, fh, fg); break;
    case CLK_SURYA:    clkSunDraw    (s, tb, tx, ty, tw, fh, fg); break;
    case CLK_KAPSUL:   clkCapsDraw   (s, tb, tx, ty, tw, fh, fg); break;
    case CLK_BALON:    clkBalloonDraw(s, tb, tx, ty, tw, fh, fg); break;
    default:          clkAnaDraw (s, st, ok, tx, ty, tw, fh, fg); break;   // CLK_ANAMIN, CLK_ANANGKA
  }
}

static void clkStyleDraw(LGFX_Sprite& s, int st, const char* tb, bool ok,
                         int tx, int ty, int tw, int fh, float sc, uint16_t fg){
  const uint16_t hi = 0xFE2B;   // kuning hangat: menit (Tumpuk) & titik tengah (Analog)
  if(st >= CLK_SEGMEN){ clkMoreDraw(s, st, tb, ok, tx, ty, tw, fh, fg); return; }   // CLKSTYLE_MORE_V1
  if(st==CLK_ANALOG){
    const int cx=tx+tw/2, cy=ty+fh/2, r=fh/2-2;
    for(int i=0;i<12;i++){
      float a=i*(float)M_PI/6.0f;
      s.drawWideLine(cx+sinf(a)*(r-7), cy-cosf(a)*(r-7), cx+sinf(a)*r, cy-cosf(a)*r, 1.3f, fg);
    }
    struct tm t;
    if(ok && getLocalTime(&t)){
      float m=t.tm_min*(float)M_PI/30.0f;
      float h=((t.tm_hour%12)+t.tm_min/60.0f)*(float)M_PI/6.0f;
      s.drawWideLine(cx, cy, cx+sinf(h)*r*0.52f, cy-cosf(h)*r*0.52f, 3.2f, fg);
      s.drawWideLine(cx, cy, cx+sinf(m)*r*0.80f, cy-cosf(m)*r*0.80f, 2.0f, fg);
    }
    nyxAaCircle(s, cx, cy, 5, hi);
    return;
  }
  if(st==CLK_TUMPUK){
    char hh[3]={tb[0],tb[1],0}, mm[3]={tb[3],tb[4],0};
    const int half=fh/2;
    bool a=clkODraw(1, s, hh, tx, ty, tw, half, sc, fg, 255);
    bool b=clkODraw(2, s, mm, tx, ty+half, tw, half, sc, hi, 255);
    if(a && b) return;
  } else if(clkODraw(0, s, tb, tx, ty, tw, fh, sc, fg, st==CLK_TEBAL ? 255 : 46)) return;
  // gagal alokasi PSRAM -> teks biasa
  s.setTextSize(3); s.setTextColor(fg); s.setCursor(SCR_W/2-(int)s.textWidth(tb)/2,ty); s.print(tb);
  s.setTextSize(1);
}

// CLKPICK_STRIP_V1 -- pemilih gaya jam: preview besar (geser kiri/kanan ganti gaya) + titik halaman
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

// CLKPICK_DEPTH_V1: posisi jam bawaan Layar Kunci (rumus yg sama dgn clkBaseTy, lift = 0) dan potongan
// wallpaper yang ditampilkan kotak preview/thumbnail: baris layar cropY .. cropY+bh.
static int clkPickBaseTy(int fh){ int top = SCR_H*34/100 - (52+fh)/2; if(top < 34) top = 34; return top + 52; }
static int clkPickCropY(const ClkPickLay& L){
  const int fh0 = SCR_H*38/100;
  return clkClampI(clkPickBaseTy(fh0) + fh0/2 - L.bh/2, 0, SCR_H - L.bh);
}

// CLKPICK_FAST_V1 -- bangun SATU thumbnail per panggilan (yang terdekat dari gaya terpilih dulu).
// true = satu thumbnail berhasil dibuat; false = tidak ada lagi yang perlu / bisa dibuat.
static int clkThPickNext(){
  for(int d = 0; d < CLK_COUNT; d++){
    const int a = clkPickSel + d, b = clkPickSel - d;
    if(a < CLK_COUNT && !clkTh[a]) return a;
    if(b >= 0 && !clkTh[b]) return b;
  }
  return -1;
}
static inline uint16_t clkSw16(uint16_t v){ return (uint16_t)((v >> 8) | (v << 8)); }
static int clkBufMode = -1;   // cara baca buffer sprite: 0 mentah, 1 byte-swap, 2 readPixel (dideteksi otomatis)

static bool clkThBuildOne(const ClkPickLay& L, const char* tb, bool ok){
  if(clkThNext >= CLK_COUNT) return false;                       // CLK_COUNT = berhenti (alokasi gagal)
  const int st = clkThPickNext();
  if(st < 0) return false;
  if(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < 1500000UL){ clkThNext = CLK_COUNT; return false; }   // PSRAM tipis: lewati thumbnail
  if(!clkThScr){
    clkThScr = new LGFX_Sprite(&display);
    clkThScr->setColorDepth(16); clkThScr->setPsram(true);
    if(!clkThScr->createSprite(SCR_W, L.bh)){ delete clkThScr; clkThScr = nullptr; clkThNext = CLK_COUNT; return false; }
  }
  LGFX_Sprite& g = *clkThScr;
  int tw, fh; float sc;
  const int svPct = clkSizePct; clkSizePct = 100; clkStyleGeom(st, tb, tw, fh, sc); clkSizePct = svPct;
  float z = (L.thW - 10) / (float)tw; { float z2 = (L.thH - 10) / (float)fh; if(z2 < z) z = z2; }
  if(z > 0.6f) z = 0.6f;
  const int cropY = clkPickCropY(L);                             // CLKPICK_DEPTH_V1
  const int tyS = clkPickBaseTy(fh) - cropY;                     // posisi jam di kanvas sementara
  const float cxs = SCR_W * 0.5f, cys = tyS + fh * 0.5f;
  // area sumber yang akan dibaca; wallpaper hanya digambar di sini
  int rx0 = (int)floorf(cxs - L.thW * 0.5f / z) - 1, rx1 = (int)ceilf(cxs + L.thW * 0.5f / z) + 1;
  int ry0 = (int)floorf(cys - L.thH * 0.5f / z) - 1, ry1 = (int)ceilf(cys + L.thH * 0.5f / z) + 1;
  if(rx0 < 0) rx0 = 0;
  if(ry0 < 0) ry0 = 0;
  if(rx1 > SCR_W) rx1 = SCR_W;
  if(ry1 > L.bh) ry1 = L.bh;
  g.setClipRect(rx0, ry0, rx1 - rx0, ry1 - ry0);
  if(wallpaperReady) wallpaperImg.pushSprite(&g, 0, -cropY); else g.fillScreen(0x1A0B);
  g.setFont(emjF(&lgfx::fonts::FreeSansBold9pt7b));
  clkStyleDraw(g, st, tb, ok, SCR_W/2 - tw/2, tyS, tw, fh, sc, 0xFFFF);
  wpDepthApplyRows(g, cropY, SCR_W/2 - tw/2 - 2, tyS, tw + 8, fh + 5);   // objek wallpaper di depan jam
  g.setFont(emjF(&lgfx::fonts::Font0)); g.setTextSize(1);
  g.clearClipRect();

  const uint16_t* buf = (const uint16_t*)g.getBuffer();
  const int gw = g.width();
  if(clkBufMode < 0 && buf){                  // deteksi urutan byte buffer dgn membandingkan ke readPixel
    for(int x = rx0; x < rx1; x += 3){
      const uint16_t raw = buf[(size_t)(L.bh/2) * gw + x];
      if(raw == clkSw16(raw)) continue;
      const uint16_t rp = (uint16_t)g.readPixel(x, L.bh/2);
      clkBufMode = (rp == clkSw16(raw)) ? 1 : (rp == raw ? 0 : 2);
      break;
    }
  }
  const int mode = buf ? (clkBufMode < 0 ? 1 : clkBufMode) : 2;

  LGFX_Sprite* t = new LGFX_Sprite(&display);
  t->setColorDepth(16); t->setPsram(true);
  if(!t->createSprite(L.thW, L.thH)){ delete t; clkThNext = CLK_COUNT; return false; }
  t->fillScreen(0x0001);                      // 0x0001 = transparan saat di-push (sudut membulat)
  const float R = 8.0f;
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
      if(ix0 < rx0) ix0 = rx0;
      if(iy0 < ry0) iy0 = ry0;
      if(ix1 > rx1) ix1 = rx1;
      if(iy1 > ry1) iy1 = ry1;
      if(ix1 <= ix0 || iy1 <= iy0){ t->drawPixel(dx, dy, 0x1A0B); continue; }
      int stx = (ix1 - ix0 + 2) / 3, sty = (iy1 - iy0 + 2) / 3; if(stx < 1) stx = 1; if(sty < 1) sty = 1;
      uint32_t r = 0, gg = 0, b = 0, n = 0;
      for(int y = iy0; y < iy1; y += sty){
        const uint16_t* row = buf ? buf + (size_t)y * gw : nullptr;
        for(int x = ix0; x < ix1; x += stx){
          uint16_t c = mode == 2 ? (uint16_t)g.readPixel(x, y) : (mode == 1 ? clkSw16(row[x]) : row[x]);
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
  const int cropY = clkPickCropY(L);                             // CLKPICK_DEPTH_V1
  if(wallpaperReady) wallpaperImg.pushSprite(&s, 0, L.by - cropY); else s.fillRect(L.bx, L.by, L.bw, L.bh, 0x1A0B);
  s.setFont(emjF(&lgfx::fonts::FreeSansBold9pt7b));
  int tw, fh; float sc; clkStyleGeom(clkPickSel, tb, tw, fh, sc);
  const int ptx = SCR_W/2 - tw/2 + clkPkOff, pty = L.by + clkPickBaseTy(fh) - cropY;
  clkStyleDraw(s, clkPickSel, tb, ok, ptx, pty, tw, fh, sc, 0xFFFF);
  { int dx0 = ptx - 2, dy0 = pty, dw = tw + 8, dh = fh + 5;     // objek wallpaper di depan jam, dibatasi kotak preview
    if(dx0 < L.bx){ dw -= L.bx - dx0; dx0 = L.bx; }
    if(dy0 < L.by){ dh -= L.by - dy0; dy0 = L.by; }
    if(dx0 + dw > L.bx + L.bw) dw = L.bx + L.bw - dx0;
    if(dy0 + dh > L.by + L.bh) dh = L.by + L.bh - dy0;
    wpDepthApplyRows(s, cropY - L.by, dx0, dy0, dw, dh); }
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
  // CLKPICK_FAST_V1: bangun thumbnail hanya saat diam, beberapa sekaligus (anggaran ~30 ms per frame)
  if(clkPkMode == 0 && !clkPkAnim){
    const unsigned long tb0 = millis(); bool again = false;
    while(clkThBuildOne(L, tb, ok)){ if(millis() - tb0 >= 30){ again = true; break; } }
    if(again) needRedraw = true;
  }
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

// =====================================================================
//  CLKEDIT_V1 -- atur jam Layar Kunci: seret = pindah posisi; panel bawah = ukuran, warna, rata tanggal.
//  clkPlace() dipakai Layar Kunci DAN editor, jadi tampilannya pasti sama.
// =====================================================================
struct ClkPlace { int tx, ty, tw, fh, tyBase; float sc; };

static int clkBaseTy(int fh, int lift){        // posisi bawaan (tengah ~34% tinggi layar, di bawah gembok+tanggal)
  int top = SCR_H*34/100 - (52+fh)/2; if(top < 34) top = 34;
  return top - lift + 52;
}
static void clkOffRange(int tw, int fh, int& xl, int& xh, int& yl, int& yh){
  xl = -(SCR_W/2 - tw/2) + 2; xh = (SCR_W/2 - tw/2) - 2; if(xh < xl){ xl = 0; xh = 0; }
  const int b0 = clkBaseTy(fh, 0);
  yl = 58 - b0;                        // sisakan ruang utk tanggal di atas jam (di bawah chip baterai/WiFi)
  yh = (SCR_H - fh - 24) - b0;         // sisakan ruang utk home bar
  if(yh < yl) yh = yl;
}
static ClkPlace clkPlace(const char* tb, int lift){
  ClkPlace p; clkStyleGeom(clkStyle, tb, p.tw, p.fh, p.sc);
  int xl, xh, yl, yh; clkOffRange(p.tw, p.fh, xl, xh, yl, yh);
  p.tyBase = clkBaseTy(p.fh, lift);
  p.tx = SCR_W/2 - p.tw/2 + clkClampI(clkOffX, xl, xh);
  p.ty = p.tyBase + clkClampI(clkOffY, yl, yh);
  return p;
}
static int clkAlignX(int tx, int tw, int w){
  int x = clkDateAlign==0 ? tx : clkDateAlign==2 ? tx+tw-w : tx+tw/2-w/2;
  return clkClampI(x, 6, SCR_W-6-w);
}
// tanggal di atas jam (ikon gembok dihapus), rata sesuai pilihan. Panggil saat font sudah FreeSansBold9pt.
static void clkDrawDateBlock(LGFX_Sprite& s, const ClkPlace& p, const char* db, uint16_t fg, uint16_t fg2){
  s.setTextSize(1);
  (void)fg;
  if(db && db[0]){
    const int dw = (int)s.textWidth(db);
    uiText(s, clkAlignX(p.tx, p.tw, dw), p.ty-26, db, fg2, true, false);
  }
}

#define CLKE_ROW 26
static bool clkeDrag = false;
static int  clkeSX, clkeSY, clkeOX, clkeOY;
static int clkePanelH(){ return 4*CLKE_ROW + 12; }
static int clkePanelY(){ return SCR_H - 14 - clkePanelH(); }
static int clkeRowY(int i){ return clkePanelY() + 6 + i*CLKE_ROW; }   // tinggi kontrol 22
static int clkePlusX(){ return SCR_W - 46; }
static int clkeMinusX(){ return clkePlusX() - 74; }
static int clkeSwStep(){ return (SCR_W - 16 - 62) / CLK_PAL_N; }
static int clkeAlBw(){ return (SCR_W - 16 - 62 - 8) / 3; }
static int clkeBtnBw(){ return (SCR_W - 12 - 20 - 8) / 2; }

static void clkeBtn(LGFX_Sprite& s, int x, int y, int w, int h, const char* lb, bool on, bool accentTxt=false){
  nyxAaRR(s, x, y, w, h, h/2, on ? T().accent : T().surface2);
  s.setTextColor(on ? T().bg : (accentTxt ? T().accent : T().text));
  s.setCursor(x + w/2 - (int)s.textWidth(lb)/2, y + (h-8)/2); s.print(lb);
}

static void clkEditDraw(LGFX_Sprite& s){
  if(wallpaperReady) wallpaperImg.pushSprite(&s,0,0); else s.fillSprite(T().bg);
  struct tm t; bool ok = ntpSynced && getLocalTime(&t);
  char tb[6]; if(ok) sprintf(tb,"%02d:%02d",t.tm_hour,t.tm_min); else strcpy(tb,"09:41");
  const char* ldays[]={RPTR("Minggu"),RPTR("Senin"),RPTR("Selasa"),RPTR("Rabu"),RPTR("Kamis"),RPTR("Jumat"),RPTR("Sabtu")};
  const char* lmons[]={"Jan","Feb","Mar","Apr",RPTR("Mei"),"Jun","Jul",RPTR("Agu"),"Sep",RPTR("Okt"),"Nov",RPTR("Des")};
  char db[32]; if(ok) snprintf(db,sizeof(db),"%s, %d %s",ldays[t.tm_wday],t.tm_mday,lmons[t.tm_mon]); else snprintf(db,sizeof(db),"%s, 15 %s",ldays[1],lmons[11]);
  const uint16_t fg  = wallpaperReady ? (uint16_t)0xFFFF : T().text;
  const uint16_t fg2 = wallpaperReady ? (uint16_t)0xDEFB : T().subtext;

  s.setFont(emjF(&lgfx::fonts::FreeSansBold9pt7b));
  ClkPlace p = clkPlace(tb, 0);
  if(!clkeDrag){ clkOffX = p.tx - (SCR_W/2 - p.tw/2); clkOffY = p.ty - p.tyBase; }   // rapikan ke batas layar
  if(clkeDrag && clkOffX==0) s.drawFastVLine(SCR_W/2, 0, SCR_H, 0x8410);               // garis bantu: tepat di tengah
  clkStyleDraw(s, clkStyle, tb, ok, p.tx, p.ty, p.tw, p.fh, p.sc, clkFgColor(fg));
  clkDrawDateBlock(s, p, db, fg, fg2);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);

  const char* hint = RPTR("Seret jam untuk memindahkan");
  uiText(s, SCR_W/2-(int)s.textWidth(hint)/2, 10, hint, fg2, true, false);
  if(clkeDrag) return;   // saat menyeret panel disembunyikan supaya tidak menutupi jam

  const int px = 6, pw = SCR_W-12, py = clkePanelY();
  drawGlassCard(s, px, py, pw, clkePanelH(), 14, T().surface, 215);
  const int lx = px + 10;
  s.setTextColor(T().subtext);
  s.setCursor(lx, clkeRowY(0)+7); s.print(RPTR("Ukuran"));
  s.setCursor(lx, clkeRowY(1)+7); s.print(RPTR("Warna"));
  s.setCursor(lx, clkeRowY(2)+7); s.print(RPTR("Tanggal"));
  { // baris 0: ukuran  [-] 100% [+]
    const int y = clkeRowY(0);
    clkeBtn(s, clkeMinusX(), y, 30, 22, "-", false);
    clkeBtn(s, clkePlusX(),  y, 30, 22, "+", false);
    char v[8]; snprintf(v,sizeof(v),"%d%%",clkSizePct);
    s.setTextColor(T().text);
    s.setCursor((clkeMinusX()+30+clkePlusX())/2 - (int)s.textWidth(v)/2, y+7); s.print(v);
  }
  { // baris 1: warna
    const int y = clkeRowY(1), st = clkeSwStep();
    for(int i=0;i<CLK_PAL_N;i++){
      const int cx = 62 + st*i + st/2, cy = y + 11;
      if(i==0){ nyxAaCircle(s, cx, cy, 7, T().surface2); s.setTextColor(T().text); s.setCursor(cx-2, cy-3); s.print("A"); }
      else nyxAaCircle(s, cx, cy, 7, CLK_PAL[i]);
      if(i==clkColorIdx) nyxAaCircleRing(s, cx, cy, 10, T().accent);
    }
  }
  { // baris 2: rata tanggal
    const int y = clkeRowY(2), bw = clkeAlBw();
    const char* nm[3] = { RPTR("Kiri"), RPTR("Tengah"), RPTR("Kanan") };
    for(int i=0;i<3;i++) clkeBtn(s, 62+i*(bw+4), y, bw, 22, nm[i], i==clkDateAlign);
  }
  { // baris 3: Reset | Selesai
    const int y = clkeRowY(3), bw = clkeBtnBw();
    clkeBtn(s, px+10, y, bw, 22, "Reset", false);
    clkeBtn(s, px+10+bw+8, y, bw, 22, RPTR("Selesai"), true);
  }
  drawToast(s);
}

static void clkeTap(int x, int y){
  const int rel = y - (clkePanelY() + 6);
  if(rel < 0) return;
  const int r = rel / CLKE_ROW, in = rel % CLKE_ROW;
  if(r > 3 || in >= 24) return;
  if(r==0){
    if(x >= clkeMinusX()-6 && x < clkeMinusX()+36) clkSizePct = clkClampI(clkSizePct-10, 60, 140);
    else if(x >= clkePlusX()-6 && x < clkePlusX()+36) clkSizePct = clkClampI(clkSizePct+10, 60, 140);
  } else if(r==1){
    const int i = (x-62) / clkeSwStep();
    if(x >= 62 && i >= 0 && i < CLK_PAL_N) clkColorIdx = i;
  } else if(r==2){
    const int bw = clkeAlBw();
    for(int i=0;i<3;i++){ const int x0 = 62+i*(bw+4); if(x >= x0 && x < x0+bw) clkDateAlign = i; }
  } else {
    const int bw = clkeBtnBw(), x0 = 6+10;
    if(x >= x0 && x < x0+bw){ clkSizePct=100; clkColorIdx=0; clkDateAlign=1; clkOffX=0; clkOffY=0; }
    else if(x >= x0+bw+8 && x < x0+2*bw+8){ clkEditOpen=false; }
  }
  clkEditSave();
}

// dipanggil tiap iterasi loop() selagi editor terbuka
void clkEditPointer(bool touched, bool wasT, int tx, int ty){
  if(touched && !wasT){
    if(ty >= clkePanelY()){ clkeTap(tx, ty); needRedraw = true; return; }
    clkeDrag = true; clkeSX = tx; clkeSY = ty; clkeOX = clkOffX; clkeOY = clkOffY; needRedraw = true;
  } else if(touched && clkeDrag){
    clkOffX = clkeOX + (tx - clkeSX);
    clkOffY = clkeOY + (ty - clkeSY);
    if(clkOffX > -6 && clkOffX < 6) clkOffX = 0;   // tempel ke tengah
    needRedraw = true;
  } else if(!touched && wasT){
    if(clkeDrag){ clkeDrag = false; clkEditSave(); }
    needRedraw = true;
  }
}

// CLKSTYLE_MORE_V1

// CLKSTYLE_MORE2_V1

// CLKSTYLE_MORE3_V1

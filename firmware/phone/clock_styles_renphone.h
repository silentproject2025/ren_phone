// clock_styles_renphone.h -- multi gaya jam Layar Kunci + pemilih dgn preview.
// Di-include dari phone.ino SETELAH clkOGeom/clkODraw (memakai keduanya).
#pragma once

enum { CLK_OUTLINE=0, CLK_TEBAL, CLK_TUMPUK, CLK_ANALOG, CLK_COUNT };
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
  return st==CLK_TEBAL ? "Tebal" : st==CLK_TUMPUK ? "Tumpuk" : st==CLK_ANALOG ? "Analog" : "Outline";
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
static void clkStyleGeom(int st, const char* tb, int& tw, int& fh, float& sc){
  clkOGeom(tb, tw, fh, sc);
  if(st==CLK_TUMPUK || st==CLK_ANALOG){
    fh = SCR_H*38/100;
    if(st==CLK_TUMPUK){ sc = (fh/2 - 6) / CO_HU; tw = (int)ceilf(coMeasure("00")*sc); }
    else tw = fh;
  }
  if(clkSizePct != 100){   // CLKEDIT_V1: skala ukuran dari user
    const float k = clkSizePct / 100.0f;
    if(st==CLK_TUMPUK || st==CLK_ANALOG){
      int h = (int)(fh * k);
      const int hmax = SCR_H*55/100; if(h > hmax) h = hmax;
      if(st==CLK_ANALOG && h > SCR_W-8) h = SCR_W-8;
      if(h < 40) h = 40;
      fh = h;
      if(st==CLK_TUMPUK){ sc = (fh/2 - 6) / CO_HU; tw = (int)ceilf(coMeasure("00")*sc); }
      else tw = fh;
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

static void clkStyleDraw(LGFX_Sprite& s, int st, const char* tb, bool ok,
                         int tx, int ty, int tw, int fh, float sc, uint16_t fg){
  const uint16_t hi = 0xFE2B;   // kuning hangat: menit (Tumpuk) & titik tengah (Analog)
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
    s.fillCircle(cx, cy, 5, hi);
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

// tata letak pemilih (dipakai gambar & sentuh)
static int clkPickBoxY(){ return 36; }
static int clkPickBoxH(){ return SCR_H*50/100; }
static int clkPickNavY(){ return clkPickBoxY()+clkPickBoxH()+8; }
static int clkPickUseY(){ return clkPickNavY()+34; }

static void clkPickDraw(LGFX_Sprite& s){
  glassBackdrop(s); drawStatusBar(s);
  const int by=clkPickBoxY(), bh=clkPickBoxH();
  // kotak preview: potongan wallpaper asli, jam ukuran sebenarnya
  s.setClipRect(10,by,SCR_W-20,bh);
  if(wallpaperReady) wallpaperImg.pushSprite(&s,0,0); else s.fillRect(10,by,SCR_W-20,bh,0x1A0B);
  struct tm t; bool ok=ntpSynced&&getLocalTime(&t);
  char tb[6]; if(ok) sprintf(tb,"%02d:%02d",t.tm_hour,t.tm_min); else strcpy(tb,"09:10");
  s.setFont(emjF(&lgfx::fonts::FreeSansBold9pt7b));
  int tw, fh; float sc; clkStyleGeom(clkPickSel, tb, tw, fh, sc);
  clkStyleDraw(s, clkPickSel, tb, ok, SCR_W/2-tw/2, by+(bh-fh)/2, tw, fh, sc, 0xFFFF);
  s.clearClipRect();
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);

  const int ny=clkPickNavY(), uy=clkPickUseY();
  drawGlassCard(s,10,ny,44,28,14,T().surface2,200);
  s.setTextColor(T().accent); s.setCursor(29,ny+10); s.print("<");
  drawGlassCard(s,SCR_W-54,ny,44,28,14,T().surface2,200);
  s.setCursor(SCR_W-35,ny+10); s.print(">");
  const char* nm=clkStyleName(clkPickSel);
  s.setTextColor(T().text); s.setCursor(SCR_W/2-(int)s.textWidth(nm)/2,ny+10); s.print(nm);

  const bool used = clkPickSel==clkStyle;
  const char* lb = used ? RPTR("Sedang dipakai") : RPTR("Pakai gaya ini");
  const int bwid = SCR_W/2-14;
  nyxAaRR(s, 10,uy,bwid,30,15, used ? T().surface2 : T().accent);
  s.setTextColor(used ? T().subtext : T().bg);
  s.setCursor(10+bwid/2-(int)s.textWidth(lb)/2,uy+11); s.print(lb);
  const char* lb2 = RPTR("Atur jam");   // CLKEDIT_V1: buka editor posisi/ukuran/warna
  nyxAaRR(s, SCR_W/2+4,uy,bwid,30,15, T().surface2);
  s.setTextColor(T().accent);
  s.setCursor(SCR_W/2+4+bwid/2-(int)s.textWidth(lb2)/2,uy+11); s.print(lb2);
  drawBack(s);
  drawToast(s);
}

static void clkPickTouch(int x,int y){
  const int ny=clkPickNavY(), uy=clkPickUseY();
  if(y>=ny-4 && y<ny+32){
    if(x<70) clkPickSel=(clkPickSel+CLK_COUNT-1)%CLK_COUNT;
    else if(x>SCR_W-70) clkPickSel=(clkPickSel+1)%CLK_COUNT;
  } else if(y>=uy && y<uy+30 && x>=10 && x<SCR_W/2-4 && clkPickSel!=clkStyle){
    clkStyle=clkPickSel; clkStyleSave();
  } else if(y>=uy && y<uy+30 && x>=SCR_W/2+4 && x<SCR_W-10){   // CLKEDIT_V1
    clkPickOpen=false; clkEditOpen=true;
  }
  needRedraw=true;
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
  yl = 74 - b0;                        // sisakan ruang utk gembok + tanggal di atas jam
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
// gembok + tanggal di atas jam, rata sesuai pilihan. Panggil saat font sudah FreeSansBold9pt (seperti sebelumnya).
static void clkDrawDateBlock(LGFX_Sprite& s, const ClkPlace& p, const char* db, uint16_t fg, uint16_t fg2){
  s.setTextSize(1);
  const int ix = clkAlignX(p.tx, p.tw, 14), iy = p.ty - 42;
  nyxAaRRRing(s, ix, iy-1, 14, 11, 2, fg);
  nyxAaArc(s, ix+7, iy-3, 6, 5, 180, 360, fg);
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

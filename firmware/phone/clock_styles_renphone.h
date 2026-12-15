// clock_styles_renphone.h -- multi gaya jam Layar Kunci + pemilih dgn preview.
// Di-include dari phone.ino SETELAH clkOGeom/clkODraw (memakai keduanya).
#pragma once

enum { CLK_OUTLINE=0, CLK_TEBAL, CLK_TUMPUK, CLK_ANALOG, CLK_COUNT };
int  clkStyle = CLK_OUTLINE;    // yg dipakai
int  clkPickSel = CLK_OUTLINE;  // yg sedang di-preview
bool clkPickOpen = false;

static const char* clkStyleName(int st){
  return st==CLK_TEBAL ? "Tebal" : st==CLK_TUMPUK ? "Tumpuk" : st==CLK_ANALOG ? "Analog" : "Outline";
}
void clkStyleLoad(){
  Preferences p; p.begin("ui",true); int v=p.getInt("clkst",0); p.end();
  clkStyle = (v>=0 && v<CLK_COUNT) ? v : CLK_OUTLINE;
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
    bool a=clkODraw(clkC[1], s, hh, tx, ty, tw, half, sc, fg, 255);
    bool b=clkODraw(clkC[2], s, mm, tx, ty+half, tw, half, sc, hi, 255);
    if(a && b) return;
  } else if(clkODraw(clkC[0], s, tb, tx, ty, tw, fh, sc, fg, st==CLK_TEBAL ? 255 : 46)) return;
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
  nyxAaRR(s, 40,uy,SCR_W-80,30,15, used ? T().surface2 : T().accent);
  s.setTextColor(used ? T().subtext : T().bg);
  s.setCursor(SCR_W/2-(int)s.textWidth(lb)/2,uy+11); s.print(lb);
  drawBack(s);
  drawToast(s);
}

static void clkPickTouch(int x,int y){
  const int ny=clkPickNavY(), uy=clkPickUseY();
  if(y>=ny-4 && y<ny+32){
    if(x<70) clkPickSel=(clkPickSel+CLK_COUNT-1)%CLK_COUNT;
    else if(x>SCR_W-70) clkPickSel=(clkPickSel+1)%CLK_COUNT;
  } else if(y>=uy && y<uy+30 && x>=40 && x<SCR_W-40 && clkPickSel!=clkStyle){
    clkStyle=clkPickSel; clkStyleSave();
  }
  needRedraw=true;
}

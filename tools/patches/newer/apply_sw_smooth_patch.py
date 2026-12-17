#!/usr/bin/env python3
# SW_SMOOTH_V1: scroll Recent Apps lebih mulus. Jalankan dari root repo ren_phone.
import sys
P, C = "firmware/phone/phone.ino", "CHANGELOG.md"
src = {f: open(f, encoding="utf-8", newline="").read() for f in (P, C)}
if "SW_SMOOTH_V1" in src[P]:
    sys.exit("Patch sudah terpasang.")

def rep(f, old, new):
    nl = "\r\n" if "\r\n" in src[f] else "\n"
    old, new = old.replace("\n", nl), new.replace("\n", nl)
    if src[f].count(old) != 1:
        sys.exit("GAGAL, tidak ada file yang diubah. Teks tidak cocok di %s:\n%s" % (f, old))
    src[f] = src[f].replace(old, new)

# 1) Penyimpanan cache kartu + kecepatan pegas
rep(P, "#define SWITCHER_TITLE_H 30",
r'''// SW_SMOOTH_V1: tiap kartu dirender SEKALI ke PSRAM, selagi digeser tinggal disalin per baris.
static LGFX_Sprite* swCC[SWITCHER_MAX]={nullptr};
static int swCCApp[SWITCHER_MAX];
static float swVel=0.0f;   // kecepatan carousel (kartu per ms)
static void swCardCacheFree(){ for(int i=0;i<SWITCHER_MAX;i++){ if(swCC[i]){ delete swCC[i]; swCC[i]=nullptr; } } }
#define SWITCHER_TITLE_H 30''')

# 2) Kartu versi datar (untuk cache)
rep(P, "static void swDrawCard(LGFX_Sprite& s,int ai,int bx,int by,int dyOff,float ci,bool pressed,bool fast,bool focus){",
       "static void swDrawCard(LGFX_Sprite& s,int ai,int bx,int by,int dyOff,float ci,bool pressed,bool fast,bool focus,bool flat){")
rep(P, "  drawGlassPanel(s, bx, by+dyOff, bw, bh, 14, armed?T().danger:T().surface2, tintA);",
       "  if(flat) s.fillRect(bx,by,bw,bh,T().surface2);   // SW_SMOOTH_V1: sudut bulat dipotong saat disalin\n"
       "  else drawGlassPanel(s, bx, by+dyOff, bw, bh, 14, armed?T().danger:T().surface2, tintA);")
rep(P, "void drawAppSwitcher(LGFX_Sprite& s){",
r'''// SW_SMOOTH_V1: salin kartu dari cache ke (bx,by). false = tidak bisa, pakai jalur biasa.
static bool swBlitCard(LGFX_Sprite& s,int ai,int bx,int by){
  const int bw=swCardW(), bh=swCardH(), R=14;
  if(!s.getBuffer() || s.getColorDepth()!=16) return false;
  int slot=-1, empty=-1;
  for(int i=0;i<SWITCHER_MAX;i++){
    if(swCC[i] && swCCApp[i]==ai){ slot=i; break; }
    if(!swCC[i] && empty<0) empty=i;
  }
  if(slot>=0 && (swCC[slot]->width()!=bw || swCC[slot]->height()!=bh)){ delete swCC[slot]; swCC[slot]=nullptr; empty=slot; slot=-1; }
  if(slot<0){
    if(empty<0){ swCardCacheFree(); empty=0; }
    if(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < (size_t)bw*bh*2 + 1500000UL) return false;
    LGFX_Sprite* c=new LGFX_Sprite(&display);
    c->setColorDepth(16); c->setPsram(true);
    if(!c->createSprite(bw,bh)){ delete c; return false; }
    c->setFont(s.getFont());
    swDrawCard(*c,ai,0,0,0,1.0f,false,true,false,true);
    swCC[empty]=c; swCCApp[empty]=ai; slot=empty;
  }
  const uint16_t* a=(const uint16_t*)swCC[slot]->getBuffer();
  uint16_t* d=(uint16_t*)s.getBuffer();
  const int W=s.width(), H=s.height();
  for(int y=0;y<bh;y++){
    const int sy=by+y; if(sy<0 || sy>=H) continue;
    int in=0;
    const int e = y<R ? R-y : (y>=bh-R ? y-(bh-R-1) : 0);
    if(e>0) in=R-(int)sqrtf((float)(R*R-e*e));
    int x0=bx+in, x1=bx+bw-in;
    if(x0<0) x0=0; if(x1>W) x1=W;
    if(x1>x0) memcpy(d+(size_t)sy*W+x0, a+(size_t)y*bw+(x0-bx), (size_t)(x1-x0)*2);
  }
  return true;
}

void drawAppSwitcher(LGFX_Sprite& s){''')

rep(P, "    swDrawCard(s, switcherIdx[i], bx, ctop, dyOff, ci, pressed, fast, focus);",
r'''    // SW_SMOOTH_V1: gerak mendatar saja -> pakai cache
    if(fast && !swAnimating && !pressed && dyOff==0 && ci>=1.0f && swBlitCard(s, switcherIdx[i], bx, ctop)){
      if(focus) nyxAaRRRing(s, bx,ctop,cw,swCardH(),14,blend565(T().surface2,T().accent,150));
    } else swDrawCard(s, switcherIdx[i], bx, ctop, dyOff, ci, pressed, fast, focus, false);''')
rep(P, "ctop, gdy, 1.0f-gp, false, fast, false);", "ctop, gdy, 1.0f-gp, false, fast, false, false);")
rep(P, "fabsf(swPos-(float)swTarget)>0.01f", "fabsf(swPos-(float)swTarget)>0.01f || fabsf(swVel)>0.0002f")

# 3) Bersihkan cache saat buka/tutup
rep(P, "swPos=0.0f; swTarget=0; swHDrag=false; swMode=0; swDragPos0=0.0f;",
       "swCardCacheFree(); swVel=0.0f; swPos=0.0f; swTarget=0; swHDrag=false; swMode=0; swDragPos0=0.0f;")
rep(P, "swGhostOn=false; swBgDimFree(); swUnderFree();   // SW_BGCACHE_V1",
       "swGhostOn=false; swBgDimFree(); swUnderFree(); swCardCacheFree();   // SW_BGCACHE_V1")
rep(P, "swProg=1.0f; swBgDimFree(); swUnderFree(); rpPushForceFull(); }",
       "swProg=1.0f; swBgDimFree(); swUnderFree(); swCardCacheFree(); rpPushForceFull(); }")

# 4) Pegas yang meneruskan kecepatan jari
rep(P, r'''      if(fabsf(dd)>0.002f){
        unsigned long nm=millis(); float dtp=pl?(float)(nm-pl):16.0f; pl=nm; if(dtp>60.0f) dtp=60.0f;
        swPos+=dd*(1.0f-expf(-dtp/75.0f));
        uiBoostKick(); needRedraw=true;
      } else { swPos=(float)swTarget; pl=0; }
    } else pl=0;''',
r'''      if(fabsf(dd)>0.002f || fabsf(swVel)>0.00002f){   // SW_SMOOTH_V1: pegas redaman kritis
        unsigned long nm=millis(); float dtp=pl?(float)(nm-pl):16.0f; pl=nm; if(dtp>60.0f) dtp=60.0f;
        const float w=0.018f;
        for(float left=dtp; left>0.0f; left-=4.0f){
          const float h=left<4.0f?left:4.0f;
          swVel+=(w*w*((float)swTarget-swPos)-2.0f*w*swVel)*h;
          swPos+=swVel*h;
        }
        uiBoostKick(); needRedraw=true;
      } else { swPos=(float)swTarget; swVel=0.0f; pl=0; }
    } else pl=0;''')
rep(P, "    swMode=0; swHDrag=false; swDragPos0=swPos;\n",
       "    swMode=0; swHDrag=false; swVel=0.0f; swDragPos0=swPos;\n")
rep(P, "    swTarget=t;\n  } else if(swMode==2",
       "    swTarget=t;\n    swVel = (millis()-lastMs>80) ? 0.0f : -vx/(float)swPitch();   // SW_SMOOTH_V1: jari diam dulu = tanpa lemparan\n  } else if(swMode==2")
rep(P, "    swTarget--; swPos-=1.0f;\n", "    swTarget--; swPos-=1.0f; swVel=0.0f;\n")

rep(C, "## Unreleased\n", "## Unreleased\n- Improved: smoother *Recent Apps* scrolling (SW_SMOOTH_V1): cards are rendered once into PSRAM and copied while moving, and the snap is a critically damped spring that keeps the finger velocity. Not yet tested on a device.\n")
for f, t in src.items():
    open(f, "w", encoding="utf-8", newline="").write(t)
print("OK, patch terpasang.")

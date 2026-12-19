// Uji PC RP_CC_REVEAL_V1: mesin state restore/blit tirai + hint push HARUS identik dgn gambar penuh.
// g++ -O2 -fsanitize=address,undefined -o t tests/test_cc_reveal.cpp && ./t
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <algorithm>
using namespace std;
static const int W=48, H=32, PH=20, R=5, MX=4, PW=W-2*MX, MARG=4;
static const uint16_t KEY=0xF81F;
typedef uint16_t Buf[H][W];
static Buf bg, canvas, ref, shadow, shadowRef;
static uint16_t panelPx(int y,int x){            // isi cache panel (final), KEY di sudut membulat
  bool band = (y<R || y>=PH-R); int cx=x-MX;
  if(band && (cx<3 || cx>=PW-3)) return KEY;
  return (uint16_t)(0x4000 + y*13 + x);
}
static void blitRows(Buf c,int a,int b,int now){ // salinan baris [a,b) panel ke canvas (tiga pita spt ccCacheBlitReveal)
  a=max(a,0); b=min(b,now);
  for(int y=a;y<b;y++) for(int x=MX;x<MX+PW;x++){ uint16_t v=panelPx(y,x); if(v!=KEY) c[y][x]=v; }
}
static void drawLive(Buf c){ for(int y=0;y<PH;y++) for(int x=MX;x<MX+PW;x++){ uint16_t v=panelPx(y,x); if(v!=KEY) c[y][x]=v; } }
static void drawExtra(Buf c){ for(int y=H-6;y<H-2;y++) for(int x=W-12;x<W-3;x++) c[y][x]=0x2222; }
// --- state mesin (cermin kode firmware) ---
static int ccRevPainted=-1, ccRevFrom=0, ccFullLeft=0, rpLo=-1, rpHi=-1; static bool ccCacheValid=false, ccBgValid=false, ccSliderKeep=false;
static bool dirty(const uint16_t* a,const uint16_t* b,int rows,int&y0,int&y1){
  int t=0; while(t<rows && !memcmp(a+t*W,b+t*W,W*2)) t++; if(t==rows) return false;
  int u=rows-1; while(u>t && !memcmp(a+u*W,b+u*W,W*2)) u--; y0=t;y1=u; return true; }
static void push(Buf c,Buf sh,int lo,int hi,bool motion){
  int sLo=0,sHi=H; if(lo>=0&&hi>lo&&hi<=H&&motion){sLo=lo;sHi=hi;}
  int y0,y1; if(!dirty(&c[sLo][0],&sh[sLo][0],sHi-sLo,y0,y1)) return; y0+=sLo;y1+=sLo;
  memcpy(sh[y0],c[y0],(size_t)W*2*(y1-y0+1)); }
int main(){
  long frames=0,rowsSent=0,bad=0,hintFrames=0; 
  for(int seed=0;seed<600;seed++){
    srand(seed);
    for(int y=0;y<H;y++) for(int x=0;x<W;x++) bg[y][x]=(uint16_t)(y*3+x+1);
    memcpy(canvas,bg,sizeof bg); memcpy(shadow,bg,sizeof bg); memcpy(shadowRef,bg,sizeof bg);
    ccRevPainted=-1; ccFullLeft=0; ccBgValid=false; ccCacheValid=false; ccSliderKeep=false;
    int phase=0; // 0 tarik buka, 1 idle(+slider), 2 tutup
    float ph=0; int idleLeft=0; bool first=true;
    for(int f=0; f<400 && !(phase==2 && ph<=0 && f>20); f++){
      bool motion=false, slider=false;
      if(phase==0){ ph += (rand()%9)-2; if(ph<0) ph=0; if(ph>=PH+6){ ph=PH+6; if(rand()%4==0){phase=1; idleLeft=6+rand()%6; ph=PH;} } motion=true; }
      else if(phase==1){ ph=PH; if(idleLeft--<=0){ phase=2; first=true; } else slider = (rand()%2); }
      if(phase==2){ ph += -((rand()%8)-1); if(ph<=0) ph=0; if(rand()%7==0) ph+=3; motion=true; }
      bool extra=(rand()%11)==0;
      if(rand()%25==0) ccCacheValid=false;        // invalidasi cache di tengah sesi
      int now=(int)ph; if(now>PH) now=PH; if(now<0) now=0;
      rpLo=rpHi=-1;
      // ===== ccBgRestore =====
      bool slOK = ccSliderKeep && slider;
      bool restored=false;
      if(!ccBgValid && !slOK){ ccRevPainted=-1; restored=false; }
      else if(!motion && !slOK){ ccBgValid=false; ccRevPainted=-1; restored=false; }
      else {
        int cFrom=0,cTo=H;
        bool forceFull = extra || ccFullLeft>0 || !ccCacheValid; if(ccFullLeft>0) ccFullLeft--;
        if(!slOK && ccRevPainted>=0 && !forceFull){
          int old=min(ccRevPainted,PH); ccRevFrom=min(now,old); cFrom=now; cTo=(now<old)?old+MARG:now;
          int hi=min(H,max(now,old)+MARG); rpLo=ccRevFrom; rpHi=hi;
        } else ccRevPainted=-1;
        cTo=min(cTo,H); if(cTo>cFrom) memcpy(canvas[cFrom],bg[cFrom],(size_t)W*2*(cTo-cFrom)); restored=true;
      }
      if(!restored){ memcpy(canvas,bg,sizeof bg); }                 // gambar dasar penuh
      // ccBgCapture
      if(!motion){ ccBgValid=false; } else if(!ccBgValid){ ccBgValid=true; }   // snapshot = bg bersih (canvas saat ini bersih)
      // ===== drawControlCenter =====
      if(motion){
        if(!ccCacheValid) ccCacheValid=true;     // ccCacheEnsure (rebuild dari canvas yg HARUS bersih)
        if(now>0){ int from=(ccRevPainted<0)?0:ccRevFrom; blitRows(canvas,from,now,now); ccRevPainted=now; }
        else ccRevPainted=0;
      } else { ccCacheValid=false; ccRevPainted=-1; drawLive(canvas); }
      if(extra) drawExtra(canvas);
      // ===== akhir frame =====
      if(extra){ ccFullLeft=2; rpLo=rpHi=-1; }
      if(!motion){ ccRevPainted=-1; rpLo=rpHi=-1; }
      if(ccBgValid && motion) ccSliderKeep=true;
      if(phase==2 && ph<=0 && !motion) ccSliderKeep=false;
      // ===== rujukan =====
      memcpy(ref,bg,sizeof bg); if(motion) blitRows(ref,0,now,now); else drawLive(ref); if(extra) drawExtra(ref);
      if(memcmp(canvas,ref,sizeof ref)){ bad++; if(bad<5) printf("CANVAS beda seed=%d f=%d phase=%d now=%d\n",seed,f,phase,now); }
      // ===== push =====
      int before=0; (void)before;
      push(canvas,shadow,rpLo,rpHi,motion); push(ref,shadowRef,-1,-1,false);
      if(memcmp(shadow,shadowRef,sizeof shadow)){ bad++; if(bad<5) printf("PANEL beda seed=%d f=%d phase=%d now=%d lo=%d hi=%d\n",seed,f,phase,now,rpLo,rpHi); }
      if(rpLo>=0){ hintFrames++; rowsSent += (rpHi-rpLo); } else rowsSent += H;
      frames++; (void)first; first=false;
    }
  }
  printf("frame=%ld  frame dgn hint=%ld  rata2 baris dipindai/frame=%.1f dari %d  galat=%ld\n",frames,hintFrames,(double)rowsSent/frames,(int)H,bad);
  return bad?1:0;
}

// Uji PC: restore parsial + hint dirty-row HARUS menghasilkan gambar panel identik dengan restore penuh,
// untuk urutan posisi panel acak (tarik, lepas, overshoot, sesi baru) dan overlay ekstra acak.
// g++ -O2 -o t tests/test_cc_partial.cpp && ./t
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <algorithm>
static const int W=48, H=32, MARGIN=3;   // skala kecil, logika sama
static uint16_t bg[H][W], A[H][W], B[H][W], shA[H][W], shB[H][W], panelRef[H][W];
struct St { int covPrev=-1, fullLeft=0; };
static void drawPanel(uint16_t c[H][W], int ph){ int b=std::min(ph,H); for(int y=0;y<b;y++) for(int x=4;x<W-4;x++) c[y][x]=(uint16_t)(0x8000+y*7+x); }
static void drawExtra(uint16_t c[H][W]){ for(int y=H-5;y<H-1;y++) for(int x=W-10;x<W-2;x++) c[y][x]=0x1234; }  // di luar panel (thumbnail)
// dirty rows (pure, sama dgn rpFindDirtyRows)
static bool dirty(const uint16_t a[H][W], const uint16_t b[H][W], int rows,int&y0,int&y1){
  int t=0; while(t<rows && !memcmp(a[t],b[t],sizeof a[t])) t++; if(t==rows) return false;
  int u=rows-1; while(u>t && !memcmp(a[u],b[u],sizeof a[u])) u--; y0=t; y1=u; return true; }
int main(){
  srand(7); long frames=0, saved=0, bad=0;
  for(int seed=0; seed<400; seed++){
    srand(seed);
    for(int y=0;y<H;y++) for(int x=0;x<W;x++) bg[y][x]=(uint16_t)(y*3+x);
    St st; bool first=true; int ph=0;
    memcpy(A,bg,sizeof bg);  // canvas A = jalur parsial (persisten), B = rujukan penuh
    memcpy(shA,bg,sizeof bg); memcpy(shB,bg,sizeof bg);   // panel menampilkan latar
    int hint=-1;
    for(int f=0; f<60; f++){
      { static int dir=1; ph+=dir*(2+rand()%4); if(ph>(H*65)/100){dir=-1;} if(ph<=0){ph=0;dir=1;} }
      bool extra = (rand()%9)==0;
      // --- jalur parsial ---
      int rows=H; hint=-1;
      if(!first){
        if(st.fullLeft>0) st.fullLeft--;
        else if(!extra && st.covPrev>=0){ int cov=std::max(st.covPrev,ph); rows=std::min(H,cov+MARGIN); if(rows<H) hint=rows; }
        memcpy(A,bg,sizeof(uint16_t)*W*rows);
      } else { memcpy(A,bg,sizeof bg); }   // frame 1: gambar penuh
      drawPanel(A,ph); if(extra) drawExtra(A);
      if(extra) { st.fullLeft=2; hint=-1; }
      st.covPrev=ph; first=false;
      // --- rujukan: restore penuh ---
      memcpy(B,bg,sizeof bg); drawPanel(B,ph); if(extra) drawExtra(B);
      if(memcmp(A,B,sizeof A)){ bad++; printf("canvas beda seed=%d f=%d\n",seed,f); }
      // --- push: panel menerima baris yg beda (shadow = isi panel) ---
      int y0,y1; int scanA=(hint>0&&hint<H)?hint:H;
      if(dirty(A,shA,scanA,y0,y1)) memcpy(shA[y0],A[y0],sizeof(uint16_t)*W*(y1-y0+1));
      if(dirty(B,shB,H,y0,y1))     memcpy(shB[y0],B[y0],sizeof(uint16_t)*W*(y1-y0+1));
      if(memcmp(shA,shB,sizeof shA)){ bad++; printf("panel beda seed=%d f=%d\n",seed,f); }
      frames++; saved += (H-rows);
    }
  }
  printf("frame=%ld  baris restore dihemat=%.1f%%  galat=%ld\n",frames,100.0*saved/(frames*(double)H),bad);
  return bad?1:0;
}

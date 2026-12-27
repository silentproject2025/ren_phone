#include <stdio.h>
#include <time.h>
#include "aqct.h"
#define W 320
#define H 200
#define PAY 4068
#define REP 50
static int rle_e(const uint8_t* s,int w,uint8_t* o){int n=0;for(int i=0;i<w;){int j=i+1;while(j<w&&j-i<255&&s[j]==s[i])j++;o[n++]=j-i;o[n++]=s[i];i=j;}return n;}
static int rle_d(const uint8_t* p,uint8_t* d,int w){int at=0;for(int k=0;k<w;){if(!p[at]||k+p[at]>w)return -1;memset(d+k,p[at+1],p[at]);k+=p[at];at+=2;}return at;}
static double now(){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static uint8_t a[W*H],b[W*H],hp[W*H],buf[H][W*2];static int L[H],X[H],N[H];
int main(int c,char**v){
  FILE*f=fopen(v[1],"rb"); if(!f||fread(a,1,W*H,f)!=W*H)return 1;
  long by[2]={0},pk[2]={0};double te[2]={0},td[2]={0};int nf=0;
  while(fread(b,1,W*H,f)==W*H){ nf++;
    for(int m=0;m<2;m++){
      double t=now();
      for(int rp=0;rp<REP;rp++){ int used=0; long sum=0,p=0;
        for(int y=0;y<H;y++){ const uint8_t*s=b+y*W,*o=a+y*W; N[y]=0; if(!memcmp(s,o,W))continue;
          int l=0,r=W-1; while(s[l]==o[l])l++; while(s[r]==o[r])r--; l&=~3; r=(r+4)&~3; int w=r-l,fresh=!used;
          int n=m?aqct_enc_row(s+l,fresh?0:s+l-W,o+l,w,buf[y]):rle_e(s+l,w,buf[y]);
          if(used&&used+n>PAY){used=0;fresh=1;if(m)n=aqct_enc_row(s+l,0,o+l,w,buf[y]);}
          if(!used)p++; used+=n;sum+=n; X[y]=fresh?-l-1:l; L[y]=w; N[y]=n; }
        if(!rp){by[m]+=sum;pk[m]+=p;} }
      te[m]+=(now()-t)/REP;
      t=now();
      for(int rp=0;rp<REP;rp++){ memcpy(hp,a,W*H);
        for(int y=0;y<H;y++){ if(!N[y])continue; int fresh=X[y]<0,l=fresh?-X[y]-1:X[y];
          int n=m?aqct_dec_row(buf[y],N[y],hp+y*W+l,fresh?0:hp+(y-1)*W+l,L[y]):rle_d(buf[y],hp+y*W+l,L[y]);
          if(n!=N[y]){puts("GAGAL");return 2;} } }
      td[m]+=(now()-t)/REP;
      if(memcmp(hp,b,W*H)){puts("BEDA");return 2;}
    }
    memcpy(a,b,W*H);
  }
  printf("%d %ld %ld %ld %ld %f %f %f %f\n",nf,by[0],by[1],pk[0],pk[1],te[0],te[1],td[0],td[1]);
}

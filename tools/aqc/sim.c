// Simulasi: frame 480x320 -> paket 4096 byte, tiru jalur vtx_send_hd (kolom berubah saja)
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "aqc.h"
#ifndef W
#define W 480
#define H 320
#endif
#define PAY (4080 - 12)
static int rle_row(const uint8_t* s,int w,uint8_t* o){int n=0;for(int i=0;i<w;){int j=i+1;while(j<w&&j-i<255&&s[j]==s[i])j++;o[n++]=j-i;o[n++]=s[i];i=j;}return n;}
static double now(){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
int main(int argc,char**argv){
  FILE* f=fopen(argv[1],"rb"); static uint8_t a[W*H],b[W*H],hp[W*H],line[W*2];
  if(!f||fread(a,1,W*H,f)!=W*H) return 1;
  long bytes[2]={0},pk[2]={0}; double enc[2]={0}; int nf=0;
  while(fread(b,1,W*H,f)==W*H){
    nf++;
    for(int m=0;m<2;m++){
      memcpy(hp,a,W*H); int used=0; double t=now();
      for(int y=0;y<H;y++){
        const uint8_t *s=b+y*W,*p=a+y*W; if(!memcmp(s,p,W)) continue;
        int l=0,r=W-1; while(s[l]==p[l])l++; while(s[r]==p[r])r--; l&=~1; r=(r+2)&~1; int w=r-l;
        int fresh = !used;
        int n = m ? aqc_enc_row(s+l, fresh?0:s+l-W, p+l, w, line) : rle_row(s+l,w,line);
        if(used && used+n>PAY){ used=0; fresh=1; if(m) n=aqc_enc_row(s+l,0,p+l,w,line); }
        if(!used) pk[m]++;
        used+=n; bytes[m]+=n;
        if(m){ if(aqc_dec_row(line,n,hp+y*W+l, fresh?0:hp+(y-1)*W+l, w)!=n){puts("DEKODE GAGAL");return 2;} }
        // baris yang dilewati memutus ATAS tidak masalah: baris atasnya sudah identik di HP
      }
      enc[m]+=now()-t;
      if(m && memcmp(hp,b,W*H)){puts("HASIL BEDA");return 2;}
    }
    memcpy(a,b,W*H);
  }
  printf("%s %d %ld %ld %ld %ld %.2f %.2f\n",argv[2],nf,bytes[0]/nf,bytes[1]/nf,pk[0],pk[1],enc[0]*1000/nf,enc[1]*1000/nf);
}

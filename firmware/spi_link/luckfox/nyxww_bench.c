/* Ukur biaya nyxww per langkah 80 ms di perangkat. Pakai (di Luckfox): ./nyxww_bench /sdcard-folder/nyxww.bin [detik]
 * Anggaran: rata-rata harus jauh di bawah 80 ms (idealnya < 25 ms) supaya Doom/video di Luckfox tidak terganggu. */
#include "nyxww.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
static double now_ms(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec*1e3+t.tv_nsec/1e6; }
int main(int argc,char**argv){
  if(argc<2){ fprintf(stderr,"pakai: %s nyxww.bin [detik=10]\n",argv[0]); return 2; }
  int sec=argc>2?atoi(argv[2]):10; if(sec<2) sec=2;
  nyxww_t* w=nyxww_open(argv[1]); if(!w){ fprintf(stderr,"gagal buka %s\n",argv[1]); return 1; }
  static int16_t blk[1280]; unsigned x=12345; int steps=sec*1000/80; double sum=0,mx=0; float s;
  for(int i=0;i<steps;i++){
    for(int k=0;k<1280;k++){ x=x*1664525u+1013904223u; blk[k]=(int16_t)((int)(x>>20)-2048); }
    double t0=now_ms(); nyxww_feed(w,blk,1280,&s,1); double d=now_ms()-t0; sum+=d; if(d>mx) mx=d;
  }
  printf("%d langkah: rata-rata %.1f ms, terburuk %.1f ms  (anggaran 80 ms)  ~ %.0f%% satu core\n",steps,sum/steps,mx,100.0*sum/steps/80.0);
  { double pm,pe,ph; long ps; nyxww_prof(w,&pm,&pe,&ph,&ps); if(ps<1) ps=1;   /* NYXWW_FFT_V1 */
    printf("mel %s: %.1f ms | embedding %s: %.1f ms | head %.1f ms (rata-rata per langkah)\n", nyxww_uses_fft(w)?"FFT":"DFT", pm/ps, nyxww_uses_npu(w)?"NPU":"CPU", pe/ps, ph/ps); }
  nyxww_close(w); return 0;
}

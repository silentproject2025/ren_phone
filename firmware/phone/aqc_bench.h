#pragma once
// AQC_BENCH_V1: tes RLE vs AQC vs AQC Turbo di S3. Frame tes di flash, buffer kerja di PSRAM.
#include <stdio.h>
#include "aqc.h"
#include "aqct.h"
#include "aqc_frames.h"
#define AQB_W 320
#define AQB_H 200
struct AqbBuf { uint8_t a[64000], b[64000], hp[64000], enc[200][640]; int16_t l[200], w[200], n[200]; };
static EXT_RAM_BSS_ATTR char aqbLine[16][48];
static int aqbLines = 0;
static int aqbRleE(const uint8_t* s,int w,uint8_t* o){int n=0;for(int i=0;i<w;){int j=i+1;while(j<w&&j-i<255&&s[j]==s[i])j++;o[n++]=j-i;o[n++]=s[i];i=j;}return n;}
static int aqbRleD(const uint8_t* p,int len,uint8_t* d,int w){int at=0;for(int k=0;k<w;){if(at+2>len||!p[at]||k+p[at]>w)return -1;memset(d+k,p[at+1],p[at]);k+=p[at];at+=2;}return at;}
static void aqbRun(){
  aqbLines = 0;
  AqbBuf* B = (AqbBuf*)ps_malloc(sizeof(AqbBuf));
  if(!B){ snprintf(aqbLine[aqbLines++], 48, "PSRAM kurang"); return; }
  const char* sc[4] = {"diam", "noleh pelan", "noleh cepat", "ganti adegan"};
  const char* nm[3] = {"RLE", "AQC", "Turbo"};
  for(int s = 0; s < 4; s++){
    // frame baru dibentuk dari dua frame asli (sama dengan aqcbench di Luckfox)
    memcpy(B->a, aqbA, 64000);
    if(s == 3) memcpy(B->b, aqbB, 64000);
    else if(s == 0){
      memcpy(B->b, aqbA, 64000);
      for(int y = 80; y < 104; y++) for(int x = 0; x < 32; x++) B->b[y*AQB_W + 100 + (x+3)%32] = aqbA[y*AQB_W + 100 + x];
    } else {
      const int d = s == 1 ? 2 : 17;
      for(int y = 0; y < AQB_H; y++) for(int x = 0; x < AQB_W; x++) B->b[y*AQB_W + (x+d)%AQB_W] = aqbA[y*AQB_W + x];
    }
    snprintf(aqbLine[aqbLines++], 48, "== %s", sc[s]);
    for(int m = 0; m < 3; m++){
      long bytes = 0; int reps = 0; int64_t te = 0, td = 0; bool ok = true;
      int64_t t = esp_timer_get_time();
      do{ bytes = 0;
        for(int y = 0; y < AQB_H; y++){
          const uint8_t *n = B->b + y*AQB_W, *o = B->a + y*AQB_W; B->n[y] = 0;
          if(!memcmp(n, o, AQB_W)) continue;
          int l = 0, r = AQB_W-1; while(n[l]==o[l]) l++; while(n[r]==o[r]) r--; l &= ~3; r = (r+4) & ~3; const int w = r-l;
          const uint8_t* up = y ? n+l-AQB_W : nullptr;
          B->n[y] = m==0 ? aqbRleE(n+l, w, B->enc[y]) : m==1 ? aqc_enc_row(n+l, up, o+l, w, B->enc[y]) : aqct_enc_row(n+l, up, o+l, w, B->enc[y]);
          B->l[y] = l; B->w[y] = w; bytes += B->n[y];
        }
        reps++; te = esp_timer_get_time() - t;
      }while(te < 150000);
      te /= reps;
      delay(2);
      int dr = 0;
      do{
        memcpy(B->hp, B->a, 64000);      // pemulihan frame lama tidak ikut diukur
        t = esp_timer_get_time();
        for(int y = 0; y < AQB_H; y++){
          if(!B->n[y]) continue;
          uint8_t* d = B->hp + y*AQB_W + B->l[y]; const uint8_t* up = y ? d-AQB_W : nullptr;
          const int w = B->w[y], len = B->n[y];
          const int got = m==0 ? aqbRleD(B->enc[y], len, d, w) : m==1 ? aqc_dec_row(B->enc[y], len, d, up, w) : aqct_dec_row(B->enc[y], len, d, up, w);
          if(got != len) ok = false;
        }
        td += esp_timer_get_time() - t; dr++;
      }while(td < 150000 && dr < 200);
      td /= dr;
      if(memcmp(B->hp, B->b, 64000)) ok = false;
      snprintf(aqbLine[aqbLines], 48, "%-5s %5ldB e%.2f d%.2f%s", nm[m], bytes, te/1000.0, td/1000.0, ok ? "" : " BEDA!");
      Serial.printf("[aqcbench] %s %s\n", sc[s], aqbLine[aqbLines]);
      aqbLines++;
      delay(2);
    }
  }
  free(B);
}

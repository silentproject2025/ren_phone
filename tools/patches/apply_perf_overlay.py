#!/usr/bin/env python3
"""
apply_perf_overlay.py -- RP_PERF_V1: ukur render vs push langsung di layar (tanpa serial).

Pojok kiri bawah menampilkan, tiap 2 dtk selama ada animasi/scroll (>=4 frame):
    r<ms> p<ms> f<fps>
  r = rata2 waktu render (dari awal renderCurrentFrame sampai push mulai)
  p = rata2 waktu push ke panel (SPI)
  f = frame per detik
Mati: -DRP_PERF_OVERLAY=0   (bawaan di sini 1, hanya utk tes)

Pakai (root repo):  python3 tools/patches/apply_perf_overlay.py [--check]
"""
import sys, os
PATH = os.path.join("firmware", "phone", "phone.ino")
MARK = "RP_PERF_V1"
EDITS = [
 ("push(): statis + ukur",
  "void push(){ if(nyxThFreezeFrame()) return;\n",
  """#ifndef RP_PERF_OVERLAY
#define RP_PERF_OVERLAY 1   // RP_PERF_V1
#endif
static uint32_t rpFrameT0=0;                 // RP_PERF_V1: diisi renderCurrentFrame()
static uint32_t rpPfN=0, rpPfRend=0, rpPfPush=0, rpPfT0=0;
static char rpPfTxt[40]={0};
void push(){ if(nyxThFreezeFrame()) return;
#if RP_PERF_OVERLAY
  if(rpFrameT0){ rpPfRend += (uint32_t)(micros()-rpFrameT0); rpFrameT0=0; }
  if(rpPfTxt[0] && canvas.getBuffer() && canvas.getColorDepth()==16){
    canvas.setFont(&lgfx::fonts::Font0); canvas.setTextSize(1); canvas.setTextColor(0x07E0,0x0000);
    canvas.fillRect(0,canvas.height()-10,132,10,0x0000); canvas.setCursor(2,canvas.height()-9); canvas.print(rpPfTxt);
  }
#endif
"""),
 ("push(): hitung rata2 setelah push",
  "nyxPushLastUs=micros()-t0;   // ST7796_DIFFPUSH_V1 + HW_SCROLL_V1\n",
  """nyxPushLastUs=micros()-t0;   // ST7796_DIFFPUSH_V1 + HW_SCROLL_V1
#if RP_PERF_OVERLAY
  rpPfPush += (uint32_t)nyxPushLastUs; rpPfN++;
  { uint32_t nowM=millis(); if(rpPfT0==0) rpPfT0=nowM;
    if((uint32_t)(nowM-rpPfT0)>=2000){
      if(rpPfN>=4) snprintf(rpPfTxt,sizeof rpPfTxt,"r%lu p%lu f%lu",(unsigned long)(rpPfRend/rpPfN/1000),(unsigned long)(rpPfPush/rpPfN/1000),(unsigned long)(rpPfN*1000UL/(nowM-rpPfT0)));
      else rpPfTxt[0]=0;
      rpPfN=rpPfRend=rpPfPush=0; rpPfT0=nowM; } }
#endif
"""),
 ("renderCurrentFrame(): tandai awal",
  "void renderCurrentFrame(){\n",
  "void renderCurrentFrame(){\n  rpFrameT0=micros();   // RP_PERF_V1\n"),
]
def main():
    check="--check" in sys.argv
    if not os.path.exists(PATH): sys.exit(f"tidak ada {PATH} -- jalankan dari root repo")
    src=open(PATH,encoding="utf-8").read()
    if MARK in src: print("sudah terpasang"); return
    out=src
    for name,old,new in EDITS:
        n=out.count(old)
        if n!=1: sys.exit(f"GAGAL: anchor '{name}' ditemukan {n}x (harus 1x). Tidak ada yang diubah.")
        out=out.replace(old,new)
    if check: print(f"OK: {len(EDITS)} anchor cocok"); return
    open(PATH+".bak_perf","w",encoding="utf-8").write(src); open(PATH,"w",encoding="utf-8").write(out)
    print(f"terpasang {len(EDITS)} perubahan. Cadangan: {PATH}.bak_perf")
if __name__=="__main__": main()

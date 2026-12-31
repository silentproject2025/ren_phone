#!/usr/bin/env python3
"""CC_LUNCUR_V2 -- panel CC turun/naik utuh (bukan terbuka seperti tirai). Jalankan dari root repo."""
import sys
P = 'firmware/phone/lvcc.h'
s = open(P, encoding='utf-8', newline='').read()
def die(m): sys.exit('GAGAL: ' + m + '. Tidak ada file yang diubah.')
if 'CC_LUNCUR_V2' in s: sys.exit('Sudah terpasang.')
a = s.find('void ccGlideTick(){')
b = s.find('bool lvccUse(){', a)
if a < 0 or b < 0: die('apply_cc_luncur.py belum terpasang')
NEW = r'''void ccGlideTick(){   // CC_LUNCUR_V2: panel meluncur utuh dari gambar jadi (tanpa render per frame)
  if(!ccGlideReq) return;
  const bool open=ccGlideReq>0; ccGlideReq=0;
  ccAnimating=false;
  const int W=SCR_W, H=SCR_H;
  uint16_t* pan=nullptr;             // hanya utk tutup: salinan gambar CC
  if(!open){
    controlCenterOpen=true; ccOffset=(float)H;
    renderCurrentFrame();
    pan=(uint16_t*)ps_malloc((size_t)W*H*2);
    if(pan) memcpy(pan,canvas.getBuffer(),(size_t)W*H*2);
    controlCenterOpen=false; ccOffset=0; lvh::ccDrop();
  } else { controlCenterOpen=true; ccOffset=(float)H; }
  renderCurrentFrame();              // canvas = tampilan akhir
  rpAsyncFinish();
  const uint16_t* cv=(const uint16_t*)canvas.getBuffer();
  const uint16_t* img=open?cv:pan;   // gambar panel yang digeser
  if(img){
    int prev=open?0:H; const uint32_t t0=millis();
    for(;;){
      float t=(millis()-t0)/250.0f; if(t>1.0f) t=1.0f;
      float e=1.0f-(1.0f-t)*(1.0f-t)*(1.0f-t);
      int h=(int)(H*(open?e:1.0f-e)+0.5f);   // tinggi panel yang terlihat
      if(h!=prev){
        display.startWrite();
        if(h>0) display.pushImage(0,0,W,h,(lgfx::swap565_t*)(img+(size_t)(H-h)*W));
        if(!open && h<prev) display.pushImage(0,h,W,prev-h,(lgfx::swap565_t*)(cv+(size_t)h*W));   // Home yang muncul lagi
        display.endWrite();
        prev=h;
      } else delay(1);
      if(t>=1.0f) break;
    }
  } else canvas.pushSprite(&display,0,0);   // RAM tidak cukup: langsung ganti
  free(pan);
  rpPushForceFull(); lvhPanelDirty=true; needRedraw=true;
}
'''
open(P, 'w', encoding='utf-8', newline='').write(s[:a] + NEW + s[b:])
print('CC_LUNCUR_V2 terpasang.')

#!/usr/bin/env python3
"""NS_LUNCUR_V1: panel notifikasi meluncur dari gambar jadi (seperti CC_LUNCUR). Jalankan dari akar repo."""
import pathlib, sys

NS = pathlib.Path("firmware/phone/phone_notif_center.ino")
PH = pathlib.Path("firmware/phone/phone.ino")
src = {p: p.read_text(encoding="utf-8") for p in (NS, PH)}
if any("NS_LUNCUR_V1" in s for s in src.values()):
    sys.exit("Sudah terpasang.")

def rep(p, old, new):
    if src[p].count(old) != 1:
        sys.exit(f"Batal, pola tidak cocok di {p}: {old[:60]}")
    src[p] = src[p].replace(old, new)

FUNC = r'''// NS_LUNCUR_V1: buka/tutup dari gambar jadi, tanpa menggambar ulang tiap frame
static bool nsLuncur(){
  const bool open  = nsAnimFromH<=0.0f && nsAnimToH>0.0f;
  const bool close = nsAnimToH<=0.0f && nsAnimFromH>0.0f;
  if((!open && !close) || !ccGlideOn() || panelPullActive || locked || appSwitcherOpen) return false;
  if(!canvas.getBuffer() || canvas.getColorDepth()!=16 || canvas.width()!=SCR_W) return false;
  const int W=SCR_W;
  const int PHt=constrain((int)(open?nsAnimToH:nsAnimFromH),1,SCR_H);   // tinggi panel
  rpAsyncFinish();
  hwsLeave("notif",2);
  uint16_t* pan=nullptr;
  if(close){
    nsOffset=(float)PHt; notifShadeOpen=true;
    renderCurrentFrame();
    pan=(uint16_t*)ps_malloc((size_t)W*PHt*2);
    if(!pan) return false;
    memcpy(pan,canvas.getBuffer(),(size_t)W*PHt*2);
    notifShadeOpen=false; nsOffset=0;
  } else { nsOffset=(float)PHt; }
  nsAnimating=false;
  renderCurrentFrame();              // canvas = tampilan akhir
  rpAsyncFinish();
  const uint16_t* cv=(const uint16_t*)canvas.getBuffer();
  const uint16_t* img=open?cv:pan;
  int prev=open?0:PHt; const uint32_t t0=millis();
  for(;;){
    uiBoostKick();
    float t=(millis()-t0)/220.0f; if(t>1.0f) t=1.0f;
    const float e=1.0f-(1.0f-t)*(1.0f-t)*(1.0f-t);
    const int h=(int)(PHt*(open?e:1.0f-e)+0.5f);
    if(h!=prev){
      display.startWrite();
      if(h>0) display.pushImage(0,0,W,h,(lgfx::swap565_t*)(img+(size_t)(PHt-h)*W));
      if(close && h<prev) display.pushImage(0,h,W,prev-h,(lgfx::swap565_t*)(cv+(size_t)h*W));
      display.endWrite();
      prev=h;
    } else delay(1);
    if(t>=1.0f) break;
  }
  free(pan);
  rpPushForceFull(); needRedraw=true;
  return true;
}

void notifShadeAnimTick(){'''

rep(NS, "void notifShadeAnimTick(){", FUNC)
rep(NS, "  if(!nsAnimating) return;\n  float t=(uiAnimNow()-nsAnimStartMs)/NS_ANIM_MS;",
        "  if(!nsAnimating) return;\n  if(nsLuncur()) return;   // NS_LUNCUR_V1\n  float t=(uiAnimNow()-nsAnimStartMs)/NS_ANIM_MS;")
old = "      if(gStartX>=SCR_W/2 && lvccUse() && ccGlideOn()){   // CC_LUNCUR_V1: tidak ikut jari"
rep(PH, old,
    "      if(gStartX<SCR_W/2 && ccGlideOn()){   // NS_LUNCUR_V1: tidak ikut jari\n"
    "        gGestureDone=true; openNotifShade(); wasTouched=touched; delay(1); return;\n"
    "      }\n" + old)

for p, s in src.items():
    p.write_text(s, encoding="utf-8")
    print("OK", p)

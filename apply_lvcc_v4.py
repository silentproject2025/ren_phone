#!/usr/bin/env python3
"""LVCC_V2: Control Center layar penuh LVGL. Sesudah apply_lvcc_v3.py, dari akar repo."""
import pathlib, sys
LVCC=r'''// lvcc.h -- LVCC_V2: Control Center layar penuh, sepenuhnya LVGL (Accretion v3). Di-include sesudah lvhome.h.
#pragma once
#if defined(RP_BOARD_ACCRETION_V3)
namespace lvh {
static bool ccFail=false, ccWait=false, ccToast=false, ccDirty=false; static int ccW=0,ccH=0,ccY=1;
static uint16_t *ccClean=nullptr,*ccBlur=nullptr; static uint8_t* ccIc=nullptr;
static lv_image_dsc_t dClean,dBlur,dCi[CC_ITEMS];
static lv_obj_t *ccPan,*ccBtn[CC_ITEMS],*ccSub[CC_ITEMS],*ccBr,*ccVo,*ccHd,*ccMt,*ccMp;
static uint32_t ccSig=0,ccSyncMs=0; static int ccAct=0,ccArg=0,ccPx=0,ccPy=0; static bool ccPress=false;
enum { K_TAP=1,K_LONG,K_PLAY,K_NEXT,K_MUSIC,K_BATT,K_CLOSE };
static const int CCI=32;

static void ccEv(lv_event_t* e){
  int v=(int)(intptr_t)lv_event_get_user_data(e);
  ccAct = lv_event_get_code(e)==LV_EVENT_LONG_PRESSED ? K_LONG : (v>>8); ccArg=v&255;
}
static void ccSlide(lv_event_t* e){
  lv_obj_t* o=(lv_obj_t*)lv_event_get_target(e);
  if(lv_event_get_code(e)==LV_EVENT_RELEASED){ if(o==ccVo) ccVolCommit(); return; }
  int v=lv_slider_get_value(o);
  if(o==ccVo) ccVolSet(v); else { brightness=v; display.setBrightness((uint8_t)v); }
}
static void ccBlurBg(){   // kecilkan 1/4, blur kotak 2x, besarkan bilinear, gelapkan
  int qw=W/4,qh=H/4; uint16_t* a=(uint16_t*)ps_malloc(qw*qh*2); uint16_t* b=(uint16_t*)ps_malloc(qw*qh*2);
  if(!a||!b){ free(a); free(b); for(int i=0;i<W*H;i++) ccBlur[i]=mix(ccClean[i],0,160); return; }
  for(int y=0;y<qh;y++) for(int x=0;x<qw;x++) a[y*qw+x]=ccClean[(y*4+1)*W+x*4+1];
  for(int p=0;p<2;p++){ for(int y=0;y<qh;y++) box(a+y*qw,b+y*qw,qw,1,3); for(int x=0;x<qw;x++) box(b+x,a+x,qh,qw,3); }
  for(int y=0;y<H;y++){
    int fy=y*64-96; if(fy<0) fy=0; int iy=min(fy>>8,qh-1), iy2=min(iy+1,qh-1), ty=fy&255;
    for(int x=0;x<W;x++){
      int fx=x*64-96; if(fx<0) fx=0; int ix=min(fx>>8,qw-1), ix2=min(ix+1,qw-1), tx=fx&255;
      ccBlur[y*W+x]=mix(mix(mix(a[iy*qw+ix],a[iy*qw+ix2],tx),mix(a[iy2*qw+ix],a[iy2*qw+ix2],tx),ty),0,100);
    }
  }
  free(a); free(b);
}
static void ccIcons(){   // ikon firmware -> mask A8
  LGFX_Sprite k(&display); k.setPsram(true); k.setColorDepth(16);
  if(!k.createSprite(CCI,CCI)) return;
  for(int i=0;i<CC_ITEMS;i++){
    uint8_t* out=ccIc+i*CCI*CCI;
    k.fillSprite(0x0000); drawCCIcon(k,i,CCI/2,CCI/2,13,false,0xFFFF,0x0000);
    const uint16_t* p=(const uint16_t*)k.getBuffer();
    for(int n=0;n<CCI*CCI;n++) out[n]=((__builtin_bswap16(p[n])>>5)&63)*255/63;
    memset(&dCi[i],0,sizeof(dCi[i]));
    dCi[i].header.magic=LV_IMAGE_HEADER_MAGIC; dCi[i].header.cf=LV_COLOR_FORMAT_A8;
    dCi[i].header.w=CCI; dCi[i].header.h=CCI; dCi[i].header.stride=CCI; dCi[i].data_size=CCI*CCI; dCi[i].data=out;
  }
  k.deleteSprite();
}
static lv_obj_t* ccCard(int x,int y,int w,int h,int r){
  lv_obj_t* o=plainObj(ccPan,x,y,w,h);
  lv_obj_set_style_radius(o,r,0); lv_obj_set_style_bg_color(o,lv_color_white(),0); lv_obj_set_style_bg_opa(o,36,0);
  return o;
}
static lv_obj_t* ccText(lv_obj_t* par,const char* t,int x,int y,int w,lv_text_align_t al){
  lv_obj_t* l=lv_label_create(par); lv_label_set_long_mode(l,LV_LABEL_LONG_DOT);
  lv_obj_set_pos(l,x,y); lv_obj_set_size(l,w,18); lv_obj_set_style_text_align(l,al,0);
  lv_obj_set_style_text_color(l,lv_color_white(),0); lv_label_set_text(l,t); return l;
}
static void ccClick(lv_obj_t* o,int kind,int arg){
  lv_obj_add_flag(o,LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_opa(o,110,LV_STATE_PRESSED);
  lv_obj_add_event_cb(o,ccEv,LV_EVENT_SHORT_CLICKED,(void*)(intptr_t)((kind<<8)|arg));
}
static void ccTile(int i,int cx,int y,int d,int w){   // tombol bulat + label
  lv_obj_t* b=ccCard(cx-d/2,y,d,d,d/2); ccBtn[i]=b; ccClick(b,K_TAP,i);
  lv_obj_set_style_bg_color(b,C(T().accent),LV_STATE_CHECKED); lv_obj_set_style_bg_opa(b,LV_OPA_COVER,LV_STATE_CHECKED);
  lv_obj_add_event_cb(b,ccEv,LV_EVENT_LONG_PRESSED,(void*)(intptr_t)((K_LONG<<8)|i));
  lv_obj_t* im=imgObj(b,&dCi[i],(d-CCI)/2,(d-CCI)/2);
  lv_obj_set_style_image_recolor(im,lv_color_white(),0); lv_obj_set_style_image_recolor_opa(im,255,0);
  ccSub[i]=ccText(ccPan,"",cx-w/2,y+d+2,w,LV_TEXT_ALIGN_CENTER);
}
static lv_obj_t* ccSlider(int x,int y,int w,int h,int lo,int hi,const char* cap){
  lv_obj_t* s=lv_slider_create(ccPan); lv_obj_remove_style_all(s);
  lv_obj_set_pos(s,x,y); lv_obj_set_size(s,w,h); lv_slider_set_range(s,lo,hi);
  lv_obj_set_style_radius(s,20,LV_PART_MAIN); lv_obj_set_style_bg_color(s,lv_color_white(),LV_PART_MAIN); lv_obj_set_style_bg_opa(s,36,LV_PART_MAIN);
  lv_obj_set_style_clip_corner(s,true,LV_PART_MAIN);
  lv_obj_set_style_radius(s,20,LV_PART_INDICATOR); lv_obj_set_style_bg_color(s,C(T().accent),LV_PART_INDICATOR); lv_obj_set_style_bg_opa(s,LV_OPA_COVER,LV_PART_INDICATOR);
  lv_obj_add_event_cb(s,ccSlide,LV_EVENT_VALUE_CHANGED,NULL); lv_obj_add_event_cb(s,ccSlide,LV_EVENT_RELEASED,NULL);
  ccText(s,cap,0,h-28,w,LV_TEXT_ALIGN_CENTER);
  return s;
}
static void ccSync(){
  static const char* const L[CC_ITEMS]={"Wi-Fi","Pesawat","DND","Tema","Rotasi","Goyang","Kunci","LED","Senyap","BT","Tangkap","Hemat"};
  for(int i=0;i<CC_ITEMS;i++){
    bool on=ccActiveState(i);
    if(on!=lv_obj_has_state(ccBtn[i],LV_STATE_CHECKED)){ if(on) lv_obj_add_state(ccBtn[i],LV_STATE_CHECKED); else lv_obj_remove_state(ccBtn[i],LV_STATE_CHECKED); }
    const char* t=RPTR(L[i]); if(i==0&&wifiConnected&&ccSsid()[0]) t=ccSsid(); else if(i==3) t=themes[themeIdx].name;
    if(strncmp(lv_label_get_text(ccSub[i]),t,6)) lv_label_set_text(ccSub[i],t);
  }
  char b[64]; snprintf(b,sizeof(b),LV_SYMBOL_BATTERY_FULL " %d%%",battPercent);
  if(strcmp(lv_label_get_text(ccHd),b)) lv_label_set_text(ccHd,b);
  bool has=homeMusStarted()&&homeMusLoaded();
  if(has) homeMusTitle(b,sizeof(b)); else strlcpy(b,RPTR("Tidak ada lagu"),sizeof(b));
  static char last[64]=""; if(strcmp(last,b)||!lv_label_get_text(ccMt)[0]){ strlcpy(last,b,sizeof(last)); lv_label_set_text(ccMt,b); }
  const char* pl=homeMusPlaying()?LV_SYMBOL_PAUSE:LV_SYMBOL_PLAY;
  if(strcmp(lv_label_get_text(ccMp),pl)) lv_label_set_text(ccMp,pl);
  if(!lv_obj_has_state(ccBr,LV_STATE_PRESSED)) lv_slider_set_value(ccBr,brightness,LV_ANIM_OFF);
  if(!lv_obj_has_state(ccVo,LV_STATE_PRESSED)) lv_slider_set_value(ccVo,ccVolGet(),LV_ANIM_OFF);
}
static uint32_t ccKey(){ return (uint32_t)themeIdx*31+uiLang+SCR_W*101; }
static void ccDrop(){
  if(!ccOn) return;
  lv_screen_load(ccHome); lv_obj_delete(ccScr); ccScr=nullptr;
  free(ccClean); free(ccBlur); free(ccFb); free(ccIc); ccClean=ccBlur=ccFb=nullptr; ccIc=nullptr;
  ccOn=false; hasMiss=false; lv_display_set_resolution(disp,W,H); lvhPanelDirty=true; rpPushForceFull();
}
static void ccEnd(){ if(!controlCenterOpen) ccDrop(); }
static bool ccBuild(LGFX_Sprite& s){
  if(!inited||failed||s.getColorDepth()!=16||!s.getBuffer()||!allocDraw()) return false;
  int w=SCR_W,h=SCR_H; size_t n=(size_t)w*h*2;
  ccClean=(uint16_t*)ps_malloc(n); ccBlur=(uint16_t*)ps_malloc(n); ccFb=(uint16_t*)ps_malloc(n); ccIc=(uint8_t*)ps_malloc(CC_ITEMS*CCI*CCI);
  if(!ccClean||!ccBlur||!ccFb||!ccIc){ free(ccClean); free(ccBlur); free(ccFb); free(ccIc); ccClean=ccBlur=ccFb=nullptr; ccIc=nullptr; return false; }
  const uint16_t* src=(const uint16_t*)s.getBuffer();
  for(size_t i=0;i<(size_t)w*h;i++) ccClean[i]=__builtin_bswap16(src[i]);
  memcpy(ccFb,src,n);
  int hw=W,hh=H; W=w; H=h; ccBlurBg(); ccIcons(); W=hw; H=hh; ccW=w; ccH=h;
  lv_display_set_resolution(disp,w,h);
  setDsc(dClean,ccClean,w,h,LV_COLOR_FORMAT_RGB565); setDsc(dBlur,ccBlur,w,h,LV_COLOR_FORMAT_RGB565);
  ccHome=lv_screen_active(); ccScr=lv_obj_create(NULL); lv_obj_remove_style_all(ccScr); lv_obj_remove_flag(ccScr,LV_OBJ_FLAG_SCROLLABLE);
  imgObj(ccScr,&dClean,0,0);
  ccPan=plainObj(ccScr,0,-h,w,h); imgObj(ccPan,&dBlur,0,0);
  bool land=w>h;
  ccHd=ccText(ccPan,"",14,8,100,LV_TEXT_ALIGN_LEFT); ccClick(ccHd,K_BATT,0); lv_obj_set_ext_click_area(ccHd,8);
  // kartu konektivitas 2x2
  ccCard(8,34,150,152,26);
  const int con[4]={0,1,9,2};
  for(int k=0;k<4;k++) ccTile(con[k],8+39+(k%2)*72,42+(k/2)*72,50,70);
  // slider vertikal: terang & volume
  int sx=166, sw=land?58:69, sh=land?230:152;
  ccBr=ccSlider(sx,34,sw,sh,10,255,"Terang");
  ccVo=ccSlider(sx+sw+8,34,sw,sh,0,127,LV_SYMBOL_VOLUME_MAX);
  // musik
  int my=194, mw=land?150:w-16;
  lv_obj_t* m=ccCard(8,my,mw,70,22); ccClick(m,K_MUSIC,0);
  ccMt=ccText(m,"",14,10,mw-28,LV_TEXT_ALIGN_LEFT);
  lv_obj_t* p=plainObj(m,mw/2-44,34,40,30); ccClick(p,K_PLAY,0); lv_obj_set_style_radius(p,15,0); lv_obj_set_style_bg_color(p,lv_color_white(),0);
  ccMp=ccText(p,LV_SYMBOL_PLAY,0,6,40,LV_TEXT_ALIGN_CENTER);
  lv_obj_t* nx=plainObj(m,mw/2+4,34,40,30); ccClick(nx,K_NEXT,0); lv_obj_set_style_radius(nx,15,0); lv_obj_set_style_bg_color(nx,lv_color_white(),0);
  ccText(nx,LV_SYMBOL_NEXT,0,6,40,LV_TEXT_ALIGN_CENTER);
  // 8 tombol bulat sampai bawah
  const int rest[8]={3,4,5,6,7,8,10,11};
  int cols=land?2:4, gx=land?304:8, gw=(w-gx-8)/cols, gy=land?34:280, rh=land?(h-52)/4:(h-gy-22)/2, d=land?44:56;
  for(int k=0;k<8;k++) ccTile(rest[k],gx+(k%cols)*gw+gw/2,gy+(k/cols)*rh,d,gw);
  lv_obj_t* hd=plainObj(ccPan,w/2-30,h-11,60,5); lv_obj_set_style_radius(hd,3,0); lv_obj_set_style_bg_color(hd,lv_color_white(),0); lv_obj_set_style_bg_opa(hd,180,0);
  ccClick(hd,K_CLOSE,0); lv_obj_set_ext_click_area(hd,12);
  ccOn=true; ccY=1; ccSig=ccKey(); ccWait=true; ccPress=false; ccAct=0; ccToast=false;
  lv_screen_load(ccScr); ccSync();
  return true;
}
static void ccPos(){ int y=(int)ccOffset-ccH; if(y>0) y=0; if(y!=ccY){ ccY=y; lv_obj_set_y(ccPan,y); } }
static void ccRender(bool toPanel){
  direct=toPanel; if(toPanel){ rpAsyncFinish(); display.startWrite(); ccDirty=true; }
  lv_refr_now(disp);
  if(toPanel) display.endWrite();
  direct=false;
}
}  // namespace lvh

bool lvccUse(){ return lvhOn() && lvh::inited && !lvh::failed && !lvh::ccFail; }
void lvccCompose(LGFX_Sprite& s){   // dipanggil drawControlCenter: canvas = latar bersih saat pertama kali
  using namespace lvh;
  if(ccOn && (ccW!=SCR_W || ccSig!=ccKey())) ccDrop();
  if(!ccOn && !ccBuild(s)){ ccFail=true; return; }
  ccPos(); ccRender(false);
  s.pushImage(0,0,ccW,ccH,(lgfx::swap565_t*)ccFb);
}
void lvccLoop(bool touched,int tx,int ty){
  using namespace lvh;
  if(!ccOn || ccW!=SCR_W || ccSig!=ccKey()){ ccDrop(); renderCurrentFrame(); push(); needRedraw=false; return; }
  bool moving=ccAnimating||panelPullActive;
  if(!touched) ccWait=false;
  if(moving && touched) ccWait=true;   // jari bekas tarikan tidak menekan tombol
  tDown=touched&&!moving&&!ccWait; if(tDown){ tX=tx; tY=ty; }
  uint32_t now=millis();
  if(now-ccSyncMs>250){ ccSyncMs=now; ccSync(); }
  ccPos();
  if(tDown){
    if(!ccPress){ ccPress=true; ccPx=tx; ccPy=ty; }
    lv_obj_t* a=lv_indev_get_active_obj();
    bool onSl = ccPx>=166 && ccPx<(SCR_W>SCR_H?290:312) && ccPy>=34 && ccPy<(SCR_W>SCR_H?264:186);
    (void)a;
    if(!onSl && ccPy-ty>=48 && abs(tx-ccPx)<ccPy-ty){ lv_indev_reset(indev,NULL); lv_indev_wait_release(indev); ccWait=true; tDown=false; ccPress=false; vibTap(); closeControlCenter(); }
  } else ccPress=false;
  bool toast=toastVisibleNow();
  if(ccToast && !toast) lv_obj_invalidate(ccScr);
  direct=!toast; changed=false;
  if(direct){ rpAsyncFinish(); display.startWrite(); }
  lv_timer_handler();
  if(moving) lv_refr_now(disp);
  if(direct){ display.endWrite(); if(changed) ccDirty=true; }
  direct=false;
  if(toast && (changed||needRedraw||!ccToast)){ renderCurrentFrame(); push(); }
  ccToast=toast; needRedraw=false;

  int a=ccAct, i=ccArg; ccAct=0;
  switch(a){
    case K_TAP: ccRunTap(i); ccSyncMs=0; break;
    case K_LONG: lv_indev_wait_release(indev); ccLongPress(i); break;
    case K_PLAY: case K_NEXT:
      if(!(homeMusStarted()&&homeMusLoaded())){ ccJump((int)SCR_MUSIC,0); break; }
      vibTap(); if(a==K_PLAY) homeMusToggle(); else homeMusNext(); break;
    case K_MUSIC: ccJump((int)SCR_MUSIC,0); break;
    case K_BATT: ccJump((int)SCR_BATTERY,0); break;
    case K_CLOSE: closeControlCenter(); break;
  }
}
void lvccAfterPush(){ if(lvh::ccDirty){ lvh::ccDirty=false; rpPushForceFull(); } }
#else
bool lvccUse(){ return false; }
void lvccCompose(LGFX_Sprite&){}
void lvccLoop(bool,int,int){}
#endif
'''
H=pathlib.Path("firmware/phone/lvhome.h"); P=pathlib.Path("firmware/phone/phone.ino"); N=pathlib.Path("firmware/phone/lvcc.h")
h=H.read_text(encoding="utf-8"); p=P.read_text(encoding="utf-8")
if N.exists(): sys.exit("Sudah terpasang.")
def rep(s,old,new):
    if s.count(old)!=1: sys.exit("Gagal, tidak cocok: "+old[:60]+" (tidak ada yang diubah)")
    return s.replace(old,new)
def cut(s,a,b,new=""):
    i=s.find(a); j=s.find(b,i)
    if i<0 or j<0: sys.exit("Gagal: blok V1 tidak ditemukan (jalankan apply_lvcc_v3.py dulu)")
    return s[:i]+new+s[j:]
# lvhome.h: buang CC versi 1
h=cut(h,"// ---------------- LVCC_V1:","static void frame(bool touched",
      "static lv_obj_t *ccScr=nullptr,*ccHome=nullptr;\n\n")
h=rep(h,"static bool ccOn=false;   // LVCC_V1\n","static bool ccOn=false; static uint16_t* ccFb=nullptr;   // LVCC_V2\n")
h=rep(h,"  if(!ccOn) for(int y=0;y<h;y++) memcpy(shadow+(a->y1+y)*W+a->x1, px+y*w*2, w*2);   // LVCC_V1\n",
        "  { uint16_t* fb=ccOn?ccFb:shadow; int rw=ccOn?lv_display_get_horizontal_resolution(d):W;\n    for(int y=0;y<h;y++) memcpy(fb+(a->y1+y)*rw+a->x1, px+y*w*2, w*2); }   // LVCC_V2\n")
h=rep(h,"  if(curScreen()==SCR_HOME){ if(!ensure()) return; resync(); lv_refr_now(disp); }",
        "  if(curScreen()==SCR_HOME && !ccOn){ if(!ensure()) return; resync(); lv_refr_now(disp); }")
h=rep(h,"void lvhCcEnd(){ lvh::ccEnd(); }","void lvhCcEnd();")
h=rep(h,"void lvhCcEnd(){}\n","void lvhCcEnd();\n")
# phone.ino
p=cut(p,"// LVCC_V1: true = frame gerak","// v106: gambar & push HANYA pita grid Home")
p=rep(p,"if(!ccLvPresent()){ renderCurrentFrame(); push(); } needRedraw=false; }   // LVCC_V1",
        "if(lvccUse()) lvccLoop(false,0,0); else { renderCurrentFrame(); push(); } needRedraw=false; }   // LVCC_V2")
p=rep(p,"if(!ccLvPresent()){ if(!ccSliderFast()) renderCurrentFrame(); push(); } needRedraw=false; }   // LVCC_V1",
        "if(!ccSliderFast()) renderCurrentFrame(); push(); needRedraw=false; }")
p=rep(p,"  if(controlCenterOpen){\n    ccTick();",
        "  if(controlCenterOpen && lvccUse()){   // LVCC_V2\n    lvccLoop(touched,tx,ty);\n    if(ccAnimFirst){ ccAnimFirst=false; if(ccAnimating) ccAnimStartMs=uiAnimNow(); }\n    wasTouched=touched; delay(1); return;\n  }\n  if(controlCenterOpen){\n    ccTick();")
p=rep(p,"int ccPanelH(){\n","int ccPanelH(){\n  if(lvccUse()) return SCR_H;   // LVCC_V2: layar penuh\n")
p=rep(p,"void drawControlCenter(LGFX_Sprite& s){\n","void drawControlCenter(LGFX_Sprite& s){\n  if(lvccUse()){ lvccCompose(s); if(lvccUse()){ ccNoShadow=true; drawToast(s); ccNoShadow=false; return; } }   // LVCC_V2\n")
p=rep(p,"static void ccBlurBuild(LGFX_Sprite& s){ ","static void ccBlurBuild(LGFX_Sprite& s){ if(lvccUse()) return;   /* LVCC_V2 */ ")
p=rep(p,"  lvhCcEnd();   // LVCC_V1\n","  lvhCcEnd();   // LVCC_V2\n")
p=rep(p,"bool lvhOn(); void lvhCcEnd(); bool lvhPanelDirty=true;","bool lvhOn(); void lvhCcEnd(); bool lvccUse(); void lvccCompose(LGFX_Sprite& s); void lvccLoop(bool,int,int); bool lvhPanelDirty=true;")
p=rep(p,'#include "lvhome.h"   // LVHOME_V1\n','#include "lvhome.h"   // LVHOME_V1\n#include "lvcc.h"     // LVCC_V2\n#if defined(RP_BOARD_ACCRETION_V3)\nvoid lvhCcEnd(){ lvh::ccEnd(); lvccAfterPush(); }\n#else\nvoid lvhCcEnd(){}\n#endif\n')
H.write_text(h,encoding="utf-8"); P.write_text(p,encoding="utf-8"); N.write_text(LVCC,encoding="utf-8")
print("OK: LVCC_V2 terpasang")

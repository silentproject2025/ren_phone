#!/usr/bin/env python3
"""LVCC_V1: Control Center Accretion v3 tetap blur, gerak buka/tutup digambar LVGL (DMA).
Jalankan dari akar repo, SESUDAH apply_lvhome_v2.py."""
import pathlib, sys
H = pathlib.Path("firmware/phone/lvhome.h"); P = pathlib.Path("firmware/phone/phone.ino")
h = H.read_text(encoding="utf-8"); p = P.read_text(encoding="utf-8")
if "LVCC_V1" in h: sys.exit("Sudah terpasang.")
if "LVHOME_V2" not in h: sys.exit("Jalankan apply_lvhome_v2.py dulu.")

def rep(s, old, new):
    if s.count(old) != 1: sys.exit("Gagal, tidak cocok: " + old[:60] + " (tidak ada yang diubah)")
    return s.replace(old, new)

# blur dikembalikan
p = rep(p, "#if defined(RP_BOARD_ACCRETION_V3)\n#define CC_GLASS_V1 0   // LVHOME_V2: panel rata, tanpa blur\n#else\n#define CC_GLASS_V1 1\n#endif\n#endif\n",
           "#define CC_GLASS_V1 1\n#endif\n")

h = rep(h, "static void flush(lv_display_t* d,", "static bool ccOn=false;   // LVCC_V1\nstatic void flush(lv_display_t* d,")
h = rep(h, "  for(int y=0;y<h;y++) memcpy(shadow+(a->y1+y)*W+a->x1, px+y*w*2, w*2);\n",
           "  if(!ccOn) for(int y=0;y<h;y++) memcpy(shadow+(a->y1+y)*W+a->x1, px+y*w*2, w*2);   // LVCC_V1\n")
h = rep(h, "    freeDraw(); lastFrame=0;", "    if(!ccOn) freeDraw(); lastFrame=0;")

CC = r'''// ---------------- LVCC_V1: Control Center bergerak lewat LVGL ----------------
// bg = layar tanpa panel, panel = panel blur yang sudah jadi (warna kunci = tembus). Keduanya RGB565 byte-terbalik.
static lv_obj_t *ccScr=nullptr,*ccHome=nullptr,*ccPanel=nullptr;
static uint16_t *ccBgPx=nullptr; static uint8_t* ccPnPx=nullptr; static lv_image_dsc_t dCcBg,dCcPn;
static void ccEnd(){
  if(!ccOn) return;
  lv_screen_load(ccHome); lv_obj_delete(ccScr); ccScr=ccPanel=nullptr;
  free(ccBgPx); free(ccPnPx); ccBgPx=nullptr; ccPnPx=nullptr;
  ccOn=false; lvhPanelDirty=true; rpPushForceFull();
}
static bool ccBegin(const uint16_t* bg,const uint16_t* panel,int PH,uint16_t key){
  if(!inited||failed||W!=SCR_W||H!=SCR_H||PH<=0||PH>H||!allocDraw()) return false;
  ccBgPx=(uint16_t*)ps_malloc(W*H*2); ccPnPx=(uint8_t*)ps_malloc(W*PH*3);
  if(!ccBgPx||!ccPnPx){ free(ccBgPx); free(ccPnPx); ccBgPx=nullptr; ccPnPx=nullptr; return false; }
  for(int i=0;i<W*H;i++) ccBgPx[i]=__builtin_bswap16(bg[i]);
  uint16_t* c=(uint16_t*)ccPnPx; uint8_t* al=ccPnPx+W*PH*2;
  for(int i=0;i<W*PH;i++){ uint16_t v=__builtin_bswap16(panel[i]); c[i]=v; al[i]=(v==key)?0:255; }
  setDsc(dCcBg,ccBgPx,W,H,LV_COLOR_FORMAT_RGB565);
  setDsc(dCcPn,ccPnPx,W,PH,LV_COLOR_FORMAT_RGB565A8); dCcPn.data_size=(uint32_t)W*PH*3;
  ccHome=lv_screen_active();
  ccScr=lv_obj_create(NULL); lv_obj_remove_style_all(ccScr); lv_obj_remove_flag(ccScr,LV_OBJ_FLAG_SCROLLABLE);
  imgObj(ccScr,&dCcBg,0,0); ccPanel=imgObj(ccScr,&dCcPn,0,-PH);
  ccOn=true; tDown=false; lv_screen_load(ccScr);
  return true;
}
static bool ccShow(const uint16_t* bg,const uint16_t* panel,int PH,uint16_t key,int ph){
  if(!ccOn && !ccBegin(bg,panel,PH,key)) return false;
  lv_obj_set_y(ccPanel, ph<PH ? ph-PH : 0);
  direct=true; display.startWrite(); lv_refr_now(disp); display.endWrite(); direct=false;
  return true;
}

static void frame(bool touched,int tx,int ty,bool plain){
  ccEnd();   // LVCC_V1
'''
h = rep(h, "static void frame(bool touched,int tx,int ty,bool plain){\n", CC)
h = rep(h, "static void compose(LGFX_Sprite& s){\n", "static void compose(LGFX_Sprite& s){\n  ccEnd();   // LVCC_V1\n")

WRAP = '''// LVCC_V1: true = frame gerak Control Center sudah digambar LVGL; false = pakai jalur lama.
static bool ccLvPresent(){
#if defined(RP_BOARD_ACCRETION_V3) && CC_CACHE_V1
  if(controlCenterOpen && ccMotionNow() && lvhOn() && ccBgValid && ccCacheValid && !toastVisibleNow()
     && ccBg.getBuffer() && ccCache.getBuffer() && ccBg.width()==SCR_W && ccCacheW==SCR_W){
    rpAsyncFinish();
    if(lvh::ccShow((const uint16_t*)ccBg.getBuffer(), (const uint16_t*)ccCache.getBuffer(), ccPanelH(), CC_CACHE_KEY, (int)ccOffset)){
      ccRevPainted=-1; return true;
    }
  }
  lvh::ccEnd();
#endif
  return false;
}

// v106: gambar & push HANYA pita grid Home'''
p = rep(p, "// v106: gambar & push HANYA pita grid Home", WRAP)
p = rep(p, "    panelPullHandle(touched,tx,ty);\n    if(needRedraw){ renderCurrentFrame(); push(); needRedraw=false; }",
           "    panelPullHandle(touched,tx,ty);\n    if(needRedraw){ if(!ccLvPresent()){ renderCurrentFrame(); push(); } needRedraw=false; }   // LVCC_V1")
p = rep(p, "    if(needRedraw){ if(!ccSliderFast()) renderCurrentFrame(); push(); needRedraw=false; }",
           "    if(needRedraw){ if(!ccLvPresent()){ if(!ccSliderFast()) renderCurrentFrame(); push(); } needRedraw=false; }   // LVCC_V1\n   ")
# push() biasa selalu mengakhiri mode LVGL (juga saat panel ditutup di atas app selain Home)
p = rep(p, "bool lvhOn(); bool lvhPanelDirty=true;", "bool lvhOn(); void lvhCcEnd(); bool lvhPanelDirty=true;")
p = rep(p, "  lvhPanelDirty=true;   // LVHOME_V1\n", "  lvhCcEnd();   // LVCC_V1\n  lvhPanelDirty=true;   // LVHOME_V1\n")
h = rep(h, "static void lvhCompose(LGFX_Sprite& s){", "void lvhCcEnd(){ lvh::ccEnd(); }\nstatic void lvhCompose(LGFX_Sprite& s){")
h = rep(h, "bool lvhOn(){ return false; }\n", "bool lvhOn(){ return false; }\nvoid lvhCcEnd(){}\n")
H.write_text(h, encoding="utf-8"); P.write_text(p, encoding="utf-8")
print("OK: LVCC_V1 terpasang")

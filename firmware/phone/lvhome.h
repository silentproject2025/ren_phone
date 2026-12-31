// lvhome.h -- LVHOME_V1: layar Home digambar LVGL (khusus Accretion v3).
// Isi Home dipakai ulang dari firmware: urutan/sembunyi/kategori app, drawAppIcon, kartu widget, homeCheck, status bar.
#pragma once
#if defined(RP_BOARD_ACCRETION_V3)

void renderCurrentFrame(); void push(); void navPush(Screen s); uint16_t zoomIconCol(int ai);
Screen homeCheck(int x,int y,float sc);

namespace lvh {
static const int DOTS_H=14, IC=52, CELL_H=82, CHIP_H=40, MAXP=16;
static int8_t on=-1; static bool failed=false, inited=false, direct=false, changed=false, dirtyAll=true, tryCleared=false;
static lv_display_t* disp; static lv_indev_t* indev;
static lv_area_t miss; static bool hasMiss=false;   // area yg digambar tanpa dikirim ke panel
static uint8_t* dbuf[2]; static size_t dbytes;
static uint16_t *shadow,*base,*glass,*wbuf; static int W,H;
EXT_RAM_BSS_ATTR static lv_image_dsc_t dBg,dWid,dSt,dIc[APP_COUNT]; static uint32_t icKey=0,sig=0,bgKey=0;
static lv_obj_t *tv,*stImg,*widImg,*dots,*search,*results,*ta; static int pages=1,page=0;
EXT_RAM_BSS_ATTR static lv_obj_t* cellOf[APP_COUNT]; static int tileOf[APP_COUNT];
static bool tDown=false; static int tX=0,tY=0; static uint32_t lastFrame=0,lastImg=0,lastSig=0,t0=0;
enum Act{ A_NONE,A_APP,A_WIDGET,A_EDIT,A_CAT,A_SEARCH,A_CLOSE,A_OLD };
static Act act=A_NONE; static int actArg=0; static lv_point_t actPt;

static uint32_t tick(){ return millis(); }
static lv_color_t C(uint16_t c){ return lv_color_make((c>>8)&0xF8,(c>>3)&0xFC,(c<<3)&0xF8); }

static bool ccOn=false; static uint16_t* ccFb=nullptr;   // LVCC_V2
static void ccEnd();
static void flush(lv_display_t* d,const lv_area_t* a,uint8_t* px){
  int w=lv_area_get_width(a), h=lv_area_get_height(a);
  lv_draw_sw_rgb565_swap(px,w*h);
  { uint16_t* fb=ccOn?ccFb:shadow; int rw=ccOn?lv_display_get_horizontal_resolution(d):W;
    for(int y=0;y<h;y++) memcpy(fb+(a->y1+y)*rw+a->x1, px+y*w*2, w*2); }   // LVCC_V2
  if(direct){
    display.pushImageDMA(a->x1,a->y1,w,h,(lgfx::swap565_t*)px);
    if(!dbuf[1]) display.waitDMA();
  } else if(!hasMiss){ miss=*a; hasMiss=true; }
  else { miss.x1=min(miss.x1,a->x1); miss.y1=min(miss.y1,a->y1); miss.x2=max(miss.x2,a->x2); miss.y2=max(miss.y2,a->y2); }
  changed=true;
  lv_display_flush_ready(d);
}
static void readTouch(lv_indev_t*,lv_indev_data_t* d){
  d->point.x=tX; d->point.y=tY; d->state=tDown?LV_INDEV_STATE_PRESSED:LV_INDEV_STATE_RELEASED;
}

static void freeDraw(){ for(int i=0;i<2;i++){ if(dbuf[i]){ display.waitDMA(); heap_caps_free(dbuf[i]); dbuf[i]=nullptr; } } }
static bool allocDraw(){
  if(dbuf[0]) return true;
  dbytes=(size_t)W*32*2;
  dbuf[0]=(uint8_t*)heap_caps_malloc(dbytes,MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL);
  if(!dbuf[0]) return false;
  dbuf[1]=(uint8_t*)heap_caps_malloc(dbytes,MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL);
  lv_display_set_buffers(disp,dbuf[0],dbuf[1],dbytes,LV_DISPLAY_RENDER_MODE_PARTIAL);
  return true;
}
static void setDsc(lv_image_dsc_t& d,const void* data,int w,int h,lv_color_format_t cf){
  int bpp=(cf==LV_COLOR_FORMAT_ARGB8888)?4:2;
  memset(&d,0,sizeof(d));
  d.header.magic=LV_IMAGE_HEADER_MAGIC; d.header.cf=cf; d.header.w=w; d.header.h=h; d.header.stride=w*bpp;
  d.data_size=(uint32_t)w*h*bpp; d.data=(const uint8_t*)data;
}

static bool ensure(){
  if(failed) return false;
  if(W!=SCR_W || H!=SCR_H){
    if(shadow){ free(shadow); free(base); free(glass); free(wbuf); }
    W=SCR_W; H=SCR_H;
    shadow=(uint16_t*)ps_calloc(W*H,2); base=(uint16_t*)ps_malloc(W*H*2);
    glass=(uint16_t*)ps_malloc(W*H*2); wbuf=(uint16_t*)ps_calloc(W*H,2);
    if(!shadow||!base||!glass||!wbuf){ failed=true; return false; }
    if(inited) lv_display_set_resolution(disp,W,H);
    sig=0; bgKey=0;
  }
  if(!inited){
    { Preferences p; if(p.begin("lvhome",false)){ p.putUChar("try",p.getUChar("try",0)+1); p.end(); } }
    lv_init(); lv_tick_set_cb(tick);
    disp=lv_display_create(W,H); lv_display_set_flush_cb(disp,flush);
    lv_display_set_theme(disp,lv_theme_default_init(disp,lv_palette_main(LV_PALETTE_BLUE),lv_palette_main(LV_PALETTE_ORANGE),true,&lv_font_montserrat_14));
    indev=lv_indev_create(); lv_indev_set_type(indev,LV_INDEV_TYPE_POINTER); lv_indev_set_read_cb(indev,readTouch);
    lv_timer_set_period(lv_indev_get_read_timer(indev),10);
    t0=millis(); inited=true;
  }
  if(!allocDraw()){ failed=true; return false; }
  return true;
}

// ---------------- latar + KACA ----------------
static uint16_t mix(uint16_t a,uint16_t b,int t){   // t 0..255 -> b
  int r=(a>>11)+((((b>>11)-(a>>11))*t)>>8), g=((a>>5)&63)+(((((b>>5)&63)-((a>>5)&63))*t)>>8), bl=(a&31)+((((b&31)-(a&31))*t)>>8);
  return (uint16_t)((r<<11)|(g<<5)|bl);
}
static void box(uint16_t* src,uint16_t* dst,int n,int step,int rad){   // blur kotak 1 baris/kolom
  for(int i=0;i<n;i++){
    int r=0,g=0,b=0,c=0;
    for(int k=-rad;k<=rad;k++){ int j=i+k; if(j<0||j>=n) continue; uint16_t p=src[j*step]; r+=p>>11; g+=(p>>5)&63; b+=p&31; c++; }
    dst[i*step]=(uint16_t)(((r/c)<<11)|((g/c)<<5)|(b/c));
  }
}
static uint32_t wallKey(){
  uint32_t h=2166136261u^T().bg^((uint32_t)T().accent<<16)^(wallpaperReady?1:0);
  if(wallpaperReady){ const uint16_t* p=(const uint16_t*)wallpaperImg.getBuffer(); if(p) for(int i=0;i<64;i++){ h^=p[(uint32_t)i*(W*H-1)/63]; h*=16777619u; } }
  return h;
}
static void buildBg(){
  if(wallpaperReady && wallpaperImg.getBuffer()){
    const uint16_t* p=(const uint16_t*)wallpaperImg.getBuffer();
    for(int i=0;i<W*H;i++) base[i]=__builtin_bswap16(p[i]);
  } else {
    for(int y=0;y<H;y++){ uint16_t c=mix(T().bg,T().accent,20+y*90/H); for(int x=0;x<W;x++) base[y*W+x]=c; }
  }
  memcpy(glass,base,W*H*2);   // LVHOME_V2: tanpa blur, app langsung di atas wallpaper
}

// ---------------- ikon dari drawAppIcon (tepi halus -> alpha) ----------------
static void buildIcons(){
  LGFX_Sprite k(&display), w(&display);
  k.setPsram(true); w.setPsram(true); k.setColorDepth(16); w.setColorDepth(16);
  if(!k.createSprite(IC,IC) || !w.createSprite(IC,IC)) return;
  for(int i=0;i<APP_COUNT;i++){
    uint8_t* out=(uint8_t*)dIc[i].data; if(!out) out=(uint8_t*)ps_malloc(IC*IC*4);
    if(!out) break;
    k.fillSprite(0x0000); w.fillSprite(0xFFFF);
    drawAppIcon(k,apps[i].sym,IC/2,IC/2,24,apps[i].color);
    drawAppIcon(w,apps[i].sym,IC/2,IC/2,24,apps[i].color);
    const uint16_t *pk=(const uint16_t*)k.getBuffer(), *pw=(const uint16_t*)w.getBuffer();
    for(int n=0;n<IC*IC;n++){
      uint16_t a=__builtin_bswap16(pk[n]), b=__builtin_bswap16(pw[n]);
      int al=255-((int)((b>>5)&63)-(int)((a>>5)&63))*255/63; al=constrain(al,0,255);
      int r=(a>>11)*255/31, g=((a>>5)&63)*255/63, bl=(a&31)*255/31;
      if(al>0){ r=min(255,r*255/al); g=min(255,g*255/al); bl=min(255,bl*255/al); }
      out[n*4]=bl; out[n*4+1]=g; out[n*4+2]=r; out[n*4+3]=al;
    }
    setDsc(dIc[i],out,IC,IC,LV_COLOR_FORMAT_ARGB8888);
  }
  k.deleteSprite(); w.deleteSprite();
}

// ---------------- widget (kartu lama apa adanya) ----------------
static void drawWidgets(){
  if(!widImg) return;
  static LGFX_Sprite* sp=nullptr;
  if(!sp){ sp=new LGFX_Sprite(&display); sp->setPsram(true); sp->setColorDepth(16); }
  if(sp->width()!=W || sp->height()!=H){ sp->deleteSprite(); if(!sp->createSprite(W,H)) return; }
  LGFX_Sprite& s=*sp;
  s.pushImage(0,0,W,H,(lgfx::rgb565_t*)base);
  s.setTextSize(1);
  uiText(s,14,STATUS_H+8,"Accretion",wallpaperReady?(uint16_t)0xFFFF:T().text,wallpaperReady,true);
  HomeRect rc=homeWClock(); if(rc.h>0) drawClockCard(s,rc.x,rc.y,rc.w,rc.h);
  HomeRect rb=homeWBatt();  if(rb.h>0) drawBattWidget(s,rb.x,rb.y,rb.w,rb.h);
  HomeRect rm=homeWMusic(); if(rm.h>0) drawMusicMini(s,rm.x,rm.y,rm.w,rm.h,true);
  HomeRect rw=homeWWeather(); if(rw.h>0) drawWeatherWidget(s,rw.x,rw.y,rw.w,rw.h);
  const uint16_t* p=(const uint16_t*)s.getBuffer();
  int first=-1,last=-1;
  for(int y=STATUS_H;y<H-DOTS_H;y++){
    bool diff=false;
    for(int x=0;x<W;x++){ uint16_t v=__builtin_bswap16(p[y*W+x]); if(wbuf[y*W+x]!=v){ wbuf[y*W+x]=v; diff=true; } }
    if(diff){ if(first<0) first=y; last=y; }
  }
  if(first>=0 && page==0){ lv_area_t a={0,first,W-1,last}; lv_obj_invalidate_area(lv_screen_active(),&a); }
}

// ---------------- UI ----------------
static lv_obj_t* plainObj(lv_obj_t* par,int x,int y,int w,int h){
  lv_obj_t* o=lv_obj_create(par); lv_obj_remove_style_all(o); lv_obj_set_pos(o,x,y); lv_obj_set_size(o,w,h);
  lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE); return o;
}
static lv_obj_t* imgObj(lv_obj_t* par,lv_image_dsc_t* d,int x,int y){
  lv_obj_t* o=lv_image_create(par); lv_image_set_src(o,d); lv_obj_set_pos(o,x,y); return o;
}
static void cellEv(lv_event_t* e){
  act = lv_event_get_code(e)==LV_EVENT_LONG_PRESSED ? A_EDIT : A_APP;
  actArg=(int)(intptr_t)lv_event_get_user_data(e);
}
static void btnEv(lv_event_t* e){ int v=(int)(intptr_t)lv_event_get_user_data(e); act=(Act)(v>>8); actArg=v&255; }
static void widEv(lv_event_t* e){
  lv_indev_get_point(indev,&actPt);
  act = lv_event_get_code(e)==LV_EVENT_LONG_PRESSED ? A_EDIT : A_WIDGET;
}
static void makeCell(lv_obj_t* par,int idx,int x,int y,int w){
  lv_obj_t* c=plainObj(par,x,y,w,CELL_H);
  lv_obj_set_style_radius(c,16,LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(c,lv_color_white(),LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(c,60,LV_STATE_PRESSED);
  lv_obj_add_event_cb(c,cellEv,LV_EVENT_SHORT_CLICKED,(void*)(intptr_t)idx);
  lv_obj_add_event_cb(c,cellEv,LV_EVENT_LONG_PRESSED,(void*)(intptr_t)idx);
  if(dIc[idx].data) imgObj(c,&dIc[idx],(w-IC)/2,3);
  lv_obj_t* l=lv_label_create(c);
  lv_label_set_long_mode(l,LV_LABEL_LONG_DOT);
  lv_obj_set_size(l,w-4,18); lv_obj_set_pos(l,2,CELL_H-22);
  lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_CENTER,0);
  lv_obj_set_style_text_color(l,wallpaperReady?lv_color_white():C(T().text),0);   // LVHOME_V2
  lv_label_set_text(l,RPTR(apps[idx].name));
  if(appNotifCount[idx]>0){
    lv_obj_t* b=lv_label_create(c);
    lv_label_set_text_fmt(b,"%d",min(appNotifCount[idx],99));
    lv_obj_set_style_bg_color(b,C(T().danger),0); lv_obj_set_style_bg_opa(b,LV_OPA_COVER,0);
    lv_obj_set_style_text_color(b,lv_color_white(),0);
    lv_obj_set_style_radius(b,LV_RADIUS_CIRCLE,0); lv_obj_set_style_pad_hor(b,6,0);
    lv_obj_set_pos(b,w/2+12,0);
  }
}
static void chip(lv_obj_t* par,const char* txt,Act a,int arg,bool sel){
  lv_obj_t* b=plainObj(par,0,0,LV_SIZE_CONTENT,28);
  lv_obj_set_style_pad_hor(b,9,0);
  lv_obj_set_style_radius(b,14,0);
  lv_obj_set_style_bg_color(b,sel?C(T().accent):lv_color_white(),0);
  lv_obj_set_style_bg_opa(b,sel?230:45,0);
  lv_obj_set_style_border_width(b,1,0); lv_obj_set_style_border_color(b,lv_color_white(),0); lv_obj_set_style_border_opa(b,80,0);
  lv_obj_add_event_cb(b,btnEv,LV_EVENT_CLICKED,(void*)(intptr_t)((a<<8)|arg));
  lv_obj_t* l=lv_label_create(b); lv_label_set_text(l,txt);
  lv_obj_set_style_text_color(l,sel?C(T().bg):C(T().text),0); lv_obj_center(l);
}
static void drawDots(){
  lv_obj_clean(dots);
  int x0=(W-pages*12)/2;
  for(int i=0;i<pages;i++){
    lv_obj_t* d=plainObj(dots,x0+i*12+(i==page?0:1),i==page?3:4,i==page?8:6,i==page?8:6);
    lv_obj_set_style_radius(d,LV_RADIUS_CIRCLE,0);
    lv_obj_set_style_bg_color(d,lv_color_white(),0); lv_obj_set_style_bg_opa(d,i==page?255:120,0);
  }
}
static void pageEv(lv_event_t*){
  lv_obj_t* t=lv_tileview_get_tile_active(tv); if(!t) return;
  page=lv_obj_get_index(t); drawDots();
}
static void build(){
  lv_obj_t* scr=lv_screen_active();
  lv_obj_clean(scr); search=results=ta=nullptr;
  lv_obj_remove_flag(scr,LV_OBJ_FLAG_SCROLLABLE);
  memset(cellOf,0,sizeof(cellOf));
  setDsc(dBg,glass,W,H,LV_COLOR_FORMAT_RGB565);
  int th=H-STATUS_H-DOTS_H;
  setDsc(dWid,wbuf+STATUS_H*W,W,th,LV_COLOR_FORMAT_RGB565);
  setDsc(dSt,wbuf,W,STATUS_H,LV_COLOR_FORMAT_RGB565);
  imgObj(scr,&dBg,0,0);
  stImg=imgObj(scr,&dSt,0,0);
  tv=lv_tileview_create(scr); lv_obj_set_pos(tv,0,STATUS_H); lv_obj_set_size(tv,W,th);
  lv_obj_set_style_bg_opa(tv,LV_OPA_TRANSP,0);
  lv_obj_set_scrollbar_mode(tv,LV_SCROLLBAR_MODE_OFF);
  lv_obj_remove_flag(tv,LV_OBJ_FLAG_SCROLLABLE);   // SWIPE_MODE_V1: geseran diurus swipe()
  lv_obj_add_event_cb(tv,pageEv,LV_EVENT_VALUE_CHANGED,NULL);
  homeShowRebuild();
  int cols=homeCols(), cw=(W-32)/cols;
  int r1=max(1,(th-CHIP_H-4)/CELL_H), rn=max(1,(th-4)/CELL_H);
  int rest=max(0,homeShowN-r1*cols);
  int appPages=1+(rest+rn*cols-1)/(rn*cols);
  pages=min(MAXP,1+appPages);
  lv_obj_t* t=lv_tileview_add_tile(tv,0,0,LV_DIR_RIGHT);
  widImg=imgObj(t,&dWid,0,0);
  lv_obj_add_flag(widImg,LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(widImg,widEv,LV_EVENT_SHORT_CLICKED,NULL);
  lv_obj_add_event_cb(widImg,widEv,LV_EVENT_LONG_PRESSED,NULL);
  int k=0;
  for(int p=1;p<pages;p++){
    t=lv_tileview_add_tile(tv,p,0,p==pages-1?LV_DIR_LEFT:LV_DIR_HOR);
    lv_obj_remove_flag(t,LV_OBJ_FLAG_SCROLLABLE);
    int top=4, rows=rn;
    if(p==1){
      lv_obj_t* bar=plainObj(t,14,6,W-28,30);
      lv_obj_add_flag(bar,LV_OBJ_FLAG_SCROLLABLE);
      lv_obj_set_scroll_dir(bar,LV_DIR_HOR); lv_obj_set_scrollbar_mode(bar,LV_SCROLLBAR_MODE_OFF);
      lv_obj_set_flex_flow(bar,LV_FLEX_FLOW_ROW); lv_obj_set_style_pad_column(bar,4,0);
      for(int i=0;i<HOME_CAT_N;i++) chip(bar,HOME_CAT_NAME[i],A_CAT,i,homeCat==i);
      chip(bar,LV_SYMBOL_EYE_OPEN " Cari",A_SEARCH,0,false);
      chip(bar,"Lama",A_OLD,0,false);
      top=CHIP_H; rows=r1;
    }
    for(int n=0;n<rows*cols && k<homeShowN;n++,k++){
      int idx=homeShow[k];
      makeCell(t,idx,16+(n%cols)*cw,top+(n/cols)*CELL_H,cw);
      tileOf[idx]=p;
      cellOf[idx]=lv_obj_get_child(t,-1);
    }
  }
  dots=plainObj(scr,0,H-DOTS_H,W,DOTS_H);
  if(page>=pages) page=pages-1;
  lv_tileview_set_tile_by_index(tv,page,0,LV_ANIM_OFF);
  drawDots();
  lv_obj_invalidate(scr);
}

// ---------------- cari ----------------
static void filter(lv_event_t*){
  lv_obj_clean(results);
  const char* q=lv_textarea_get_text(ta);
  int cols=homeCols(), cw=(W-16)/cols, n=0;
  for(int i=0;i<APP_COUNT && n<cols*4;i++){
    if(apps[i].screen==SCR_DEVOPT) continue;
    if(*q && !strcasestr(RPTR(apps[i].name),q) && !strcasestr(apps[i].name,q)) continue;
    makeCell(results,i,(n%cols)*cw,(n/cols)*CELL_H,cw); n++;
  }
}
static void kbEv(lv_event_t*){ act=A_CLOSE; }
static void kbBig(lv_obj_t* kb){   // KB_BESAR_V2: maks 10 tombol per baris
#define K(w) (lv_buttonmatrix_ctrl_t)(LV_BUTTONMATRIX_CTRL_POPOVER|(w))
#pragma push_macro("F")
#undef F
#define F(w) (lv_buttonmatrix_ctrl_t)(LV_BUTTONMATRIX_CTRL_CHECKED|LV_BUTTONMATRIX_CTRL_NO_REPEAT|(w))
#define ROWS(q,w,e,r,t,y,u,i,o,p,a,s,d,f,g,h,j,k,l,z,x,c,v,b,n,m,sw) {q,w,e,r,t,y,u,i,o,p,"\n",a,s,d,f,g,h,j,k,l,"\n",sw,z,x,c,v,b,n,m,LV_SYMBOL_BACKSPACE,"\n",
  static const char* lo[]=ROWS("q","w","e","r","t","y","u","i","o","p","a","s","d","f","g","h","j","k","l","z","x","c","v","b","n","m","ABC") "1#",","," ",".",LV_SYMBOL_NEW_LINE,LV_SYMBOL_OK,""};
  static const char* up[]=ROWS("Q","W","E","R","T","Y","U","I","O","P","A","S","D","F","G","H","J","K","L","Z","X","C","V","B","N","M","abc") "1#",","," ",".",LV_SYMBOL_NEW_LINE,LV_SYMBOL_OK,""};
  static const char* sp[]=ROWS("1","2","3","4","5","6","7","8","9","0","@","#","$","_","&","-","+","(",")","*","\"","'",":",";","!","?","abc") "abc",","," ",".",LV_SYMBOL_NEW_LINE,LV_SYMBOL_OK,""};
  static const lv_buttonmatrix_ctrl_t cm[]={K(2),K(2),K(2),K(2),K(2),K(2),K(2),K(2),K(2),K(2), K(2),K(2),K(2),K(2),K(2),K(2),K(2),K(2),K(2),
    F(4),K(2),K(2),K(2),K(2),K(2),K(2),K(2),F(4), F(3),K(2),(lv_buttonmatrix_ctrl_t)8,K(2),F(2),F(3)};
  lv_keyboard_set_popovers(kb,true);
  lv_keyboard_set_map(kb,LV_KEYBOARD_MODE_TEXT_LOWER,lo,cm);
  lv_keyboard_set_map(kb,LV_KEYBOARD_MODE_TEXT_UPPER,up,cm);
  lv_keyboard_set_map(kb,LV_KEYBOARD_MODE_SPECIAL,sp,cm);
  lv_obj_set_style_pad_all(kb,3,0); lv_obj_set_style_pad_row(kb,4,0); lv_obj_set_style_pad_column(kb,3,0);
  lv_obj_set_style_radius(kb,6,LV_PART_ITEMS);
#if LV_FONT_MONTSERRAT_20
  lv_obj_set_style_text_font(kb,&lv_font_montserrat_20,LV_PART_ITEMS);
#endif
#undef K
#pragma pop_macro("F")
#undef ROWS
}
static int kbBigH(int screenH){ int k=46*kbSizePct/100*4, mx=screenH*62/100; return k<mx?k:mx; }
static void openSearch(){
  search=plainObj(lv_screen_active(),0,STATUS_H,W,H-STATUS_H);
  lv_obj_set_style_bg_color(search,C(T().bg),0); lv_obj_set_style_bg_opa(search,LV_OPA_COVER,0);
  lv_obj_add_flag(search,LV_OBJ_FLAG_CLICKABLE);
  ta=lv_textarea_create(search); lv_textarea_set_one_line(ta,true); lv_textarea_set_placeholder_text(ta,uiLang==LANG_ID?"Cari app...":"Search apps...");
  lv_obj_set_pos(ta,8,4); lv_obj_set_width(ta,W-16);
  int kh=kbBigH(H-STATUS_H);
  results=plainObj(search,8,46,W-16,H-STATUS_H-kh-46);
  lv_obj_add_flag(results,LV_OBJ_FLAG_SCROLLABLE); lv_obj_set_scroll_dir(results,LV_DIR_VER);
  lv_obj_t* kb=lv_keyboard_create(search); lv_obj_set_size(kb,W,kh); lv_keyboard_set_textarea(kb,ta); kbBig(kb);
  lv_obj_add_event_cb(kb,kbEv,LV_EVENT_READY,NULL); lv_obj_add_event_cb(kb,kbEv,LV_EVENT_CANCEL,NULL);
  lv_obj_add_event_cb(ta,filter,LV_EVENT_VALUE_CHANGED,NULL);
  filter(NULL);
}

static uint32_t signature(){
  uint32_t h=2166136261u;
  auto add=[&](uint32_t v){ h^=v; h*=16777619u; };
  homeLayoutEnsure(); homeShowRebuild();
  add(W); add(homeCat); add(T().bg); add(T().text); add(T().accent); add((uint32_t)uiLang); add(iconStyleGet()); add(wallKey());
  for(int i=0;i<homeShowN;i++){ add(homeShow[i]+1); add(appNotifCount[homeShow[i]]); }
  return h;
}
static void resync(){
  if(search) return;
  uint32_t s=signature();
  if(s==sig) return;
  sig=s;
  uint32_t ik=T().bg^((uint32_t)T().text<<16)^(iconStyleGet()<<3)^0x5A5A;
  if(ik!=icKey){ buildIcons(); icKey=ik; }
  uint32_t bk=wallKey()^W;
  if(bk!=bgKey){ buildBg(); memcpy(wbuf,base,W*H*2); bgKey=bk; }
  build(); drawWidgets(); lastImg=0;
}
static bool render(bool toPanel){
  direct=toPanel; changed=false;
  if(toPanel) display.startWrite();
  lv_timer_handler();
  if(toPanel) display.endWrite();
  direct=false;
  return changed;
}
static void statusStrip(){   // status bar + Dynamic Island diambil dari frame komposit
  renderCurrentFrame();
  const uint16_t* p=(const uint16_t*)canvas.getBuffer(); if(!p) return;
  bool diff=false;
  for(int i=0;i<W*STATUS_H;i++){ uint16_t v=__builtin_bswap16(p[i]); if(wbuf[i]!=v){ wbuf[i]=v; diff=true; } }
  if(diff && stImg) lv_obj_invalidate(stImg);
}
}  // namespace lvh


bool lvhOn(){
  if(lvh::on<0){
    Preferences p; lvh::on=1;
    if(p.begin("lvhome",false)){
      lvh::on=p.getUChar("on",1);
      if(p.getUChar("try",0)>=3) lvh::on=0;     // 3x gagal berturut -> balik ke Home lama
      p.end();
    }
  }
  return lvh::on==1 && !lvh::failed;
}
static void lvhSet(bool v){
  Preferences p;
  if(p.begin("lvhome",false)){ p.putUChar("on",v?1:0); p.putUChar("try",0); p.end(); }
  lvh::on=v?1:0; lvh::failed=false; lvh::sig=0; lvh::lastFrame=0; lvhPanelDirty=true; needRedraw=true;
  rpPushForceFull();
}
namespace lvh {
static void compose(LGFX_Sprite& s){
  ccEnd();   // LVCC_V1
  if(curScreen()==SCR_HOME && !ccOn){ if(!ensure()) return; resync(); lv_refr_now(disp); }
  if(!shadow){ s.fillSprite(T().bg); return; }
  s.pushImage(0,0,W,H,(lgfx::swap565_t*)shadow);
  if(base) s.pushImage(0,0,W,STATUS_H,(lgfx::rgb565_t*)base);
  drawStatusBar(s);
}
static bool iconGeom(int idx,int& ox,int& oy,int& ow,int& oh,int& orad){
  if(idx<0||idx>=APP_COUNT||!cellOf[idx]||tileOf[idx]!=page||search) return false;
  lv_area_t a; lv_obj_get_coords(cellOf[idx],&a);
  ox=a.x1+(lv_area_get_width(&a)-48)/2; oy=a.y1+5; ow=48; oh=48; orad=26;
  return true;
}
static void openApp(Screen sc,int idx){
  int x,y,w,h,r;
  if(idx>=0 && iconGeom(idx,x,y,w,h,r)) navZoomArm(x,y,w,h,r,zoomIconCol(idx));
  renderCurrentFrame();   // canvas = Home terkini utk animasi & App Switcher
  navPush(sc);
}
// ---------------- SWIPE_MODE_V1 ----------------
// Mode: 0 = tirai, 1 = geser (kirim beda saja), 2 = instan, 3 = efek (SWIPE_EFEK_V1). shadow = cermin isi panel.
static int8_t swm=-1;
static uint16_t *swpA=nullptr,*swpB=nullptr,*swpP=nullptr,*swpLine=nullptr,*swpBg=nullptr;
static int swpState=0,swpDir=0,swpFrom=0,swpTo=0,swpR=0,swpX=0,swpY=0,swpLX=0,swpLY=0;   // 0 diam, 1 menunggu arah, 2 ikut jari, 3 diabaikan, 4 lepas = ganti
static uint32_t swpT=0;
static int modeGet(){
  if(swm<0){ Preferences p; swm=1; if(p.begin("lvhome",true)){ swm=p.getUChar("swm",1); p.end(); } if(swm<0||swm>3) swm=1; }
  return swm;
}
static bool modeSet(int m){
  Preferences p; if(m<0||m>3||!p.begin("lvhome",false)) return false;
  bool ok=p.putUChar("swm",m)>0; p.end(); if(ok) swm=m; return ok;
}
static void swpFree(){
  swpState=0;
  if(swpA){ free(swpA); free(swpB); free(swpP); swpA=swpB=swpP=nullptr; }
  if(swpLine){ heap_caps_free(swpLine); heap_caps_free(swpBg); swpLine=swpBg=nullptr; }
}
static bool swpAlloc(){
  if(swpA) return true;
  swpA=(uint16_t*)ps_malloc(W*H*2); swpB=(uint16_t*)ps_malloc(W*H*2); swpP=(uint16_t*)ps_malloc(W*H*2);
  swpLine=(uint16_t*)heap_caps_malloc(W*4,MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL);
  swpBg=(uint16_t*)heap_caps_malloc(W*2,MALLOC_CAP_INTERNAL);
  if(swpA&&swpB&&swpP&&swpLine&&swpBg) return true;
  free(swpA); free(swpB); free(swpP); swpA=swpB=swpP=nullptr;
  heap_caps_free(swpLine); heap_caps_free(swpBg); swpLine=swpBg=nullptr;
  return false;
}
// kirim hanya piksel yang beda dari isi panel (celah <= 12 px digabung)
static void swpRow(int y,const uint16_t* n){
  uint16_t* o=shadow+y*W;
  for(int x=0;x<W;){
    while(x<W && o[x]==n[x]) x++;
    if(x>=W) break;
    int a=x,last=x;
    while(x<W && x-last<=12){ if(o[x]!=n[x]) last=x; x++; }
    int len=last-a+1;
    memcpy(swpLine,n+a,len*2);
    display.pushImage(a,y,len,1,(lgfx::swap565_t*)swpLine);
    memcpy(o+a,n+a,len*2);
  }
}
static void swpSend(const uint16_t* img){ display.startWrite(); for(int y=0;y<H;y++) swpRow(y,img+y*W); display.endWrite(); }
// tempel ikon/teks (piksel yang beda dari wallpaper) sejauh off px
static void swpBlit(const uint16_t* s,int off){
  int a=off<0?-off:0, b=off>0?W-off:W;
  for(int x=a;x<b;x++) if(s[x]!=swpBg[x]) swpLine[x+off]=s[x];
}
static void swpApply(int r){
  if(r==swpR) return;
  const int y0=STATUS_H,y1=H-DOTS_H;
  display.startWrite();
  if(swm==0){   // tirai: hanya strip yang baru terbuka / tertutup lagi
    bool open=r>swpR; int lo=open?swpR:r, hi=open?r:swpR;
    int x=swpDir>0?W-hi:lo, w=hi-lo;
    const uint16_t* src=open?swpB:swpA;
    display.setClipRect(x,y0,w,y1-y0);
    display.pushImage(0,0,W,H,(lgfx::swap565_t*)src);
    display.clearClipRect();
    for(int y=y0;y<y1;y++) memcpy(shadow+y*W+x,src+y*W+x,w*2);
  } else {      // geser: wallpaper diam, susun per baris, kirim yang beda
    uint16_t* out=swpLine+W;   // setengah kedua: hasil susunan (swpLine dipakai swpRow utk kirim)
    for(int y=y0;y<y1;y++){
      for(int x=0;x<W;x++) swpBg[x]=__builtin_bswap16(glass[y*W+x]);
      memcpy(swpLine,swpBg,W*2);
      swpBlit(swpA+y*W,-swpDir*r);
      swpBlit(swpB+y*W,swpDir*(W-r));
      memcpy(out,swpLine,W*2);
      swpRow(y,out);
    }
  }
  display.endWrite();
  swpR=r;
}
static void swpSnap(uint16_t* dst){ lv_obj_invalidate(lv_screen_active()); lv_refr_now(disp); memcpy(dst,shadow,(size_t)W*H*2); }
static void swpTile(int p){ lv_tileview_set_tile_by_index(tv,p,0,LV_ANIM_OFF); page=p; drawDots(); }
static void swpStart(){
  memcpy(swpP,shadow,(size_t)W*H*2);
  for(int i=0;i<APP_COUNT;i++) if(cellOf[i]) lv_obj_remove_state(cellOf[i],LV_STATE_PRESSED);
  swpSnap(swpA);
  swpTile(swpTo); swpSnap(swpB);
  page=swpFrom; drawDots();
  memcpy(shadow,swpP,(size_t)W*H*2);
  swpSend(swpA);   // hilangkan sorot tekan
  swpR=0; hasMiss=false;
}
static void swpFinish(bool commit){
  int goal=commit?W:0, r0=swpR; uint32_t t=millis();
  for(;;){
    float k=(millis()-t)/(swm==3?220.0f:160.0f); if(k>=1.0f) break;
    float e=1.0f-(1.0f-k)*(1.0f-k);
    swpApply(r0+(int)((goal-r0)*e));
    delay(1);
  }
  swpApply(goal);
  memcpy(swpP,shadow,(size_t)W*H*2);
  swpTile(commit?swpTo:swpFrom); swpSnap(swpA);
  memcpy(shadow,swpP,(size_t)W*H*2);
  swpSend(swpA);   // titik halaman & sisa beda
  hasMiss=false;
}
static void swpAbort(){
  if(swpState==2 && tv){ swpTile(swpFrom); lv_obj_invalidate(lv_screen_active()); lvhPanelDirty=true; }
  swpState=0;
}
// true = frame ini milik animasi geser (LVGL jangan menggambar)
static bool swipe(bool touched,int tx,int ty,bool plain){
  if(touched){
    if(swpState==0){ swpState=1; swpX=tx; swpY=ty; swpT=millis(); }
    swpLX=tx; swpLY=ty;
  }
  if(swpState==0) return false;
  int dx=swpLX-swpX, dy=swpLY-swpY;
  if(swpState==1 && (abs(dx)>10 || abs(dy)>10)){
    bool chips=page==1 && swpY<STATUS_H+CHIP_H;   // deretan chip punya geseran sendiri
    if(search||!tv||chips||swpY<STATUS_H||abs(dx)<=abs(dy)) swpState=3;
    else {
      lv_indev_reset(indev,NULL); lv_indev_wait_release(indev); act=A_NONE;   // batalkan ketukan
      swpDir=dx<0?1:-1; swpFrom=page; swpTo=constrain(page+swpDir,0,pages-1);
      if(swpTo==swpFrom) swpState=3;
      else if(plain && modeGet()<2 && swpAlloc()){ swpState=2; swpStart(); }
      else swpState=4;
    }
  }
  int r=constrain(-swpDir*dx,0,W);
  if(swpState==2){
    if(!plain){ swpAbort(); return false; }
    if(touched) swpApply(r);
    else { swpFinish(r>W/4 || (r>=36 && millis()-swpT<280)); swpState=0; }
    return true;
  }
  if(!touched){
    if(swpState==4 && r>=36){
      if(plain && modeGet()==3 && swpAlloc()){ swpStart(); swpFinish(true); swpState=0; return true; }   // SWIPE_EFEK_V1
      swpTile(swpTo);
    }
    swpState=0;
  }
  return false;
}
static void idle(Screen cur){   // dipanggil tiap loop
  if(!inited) return;
  if(cur!=SCR_HOME || locked){
    if(search){ lv_obj_delete(search); search=results=ta=nullptr; }
    if(!ccOn && !lvtOpen) freeDraw(); swpFree(); lastFrame=0;                                   // RAM internal dikembalikan
    if(cur==SCR_THEME||cur==SCR_SETTINGS||cur==SCR_HOMEEDIT){ sig=0; icKey=0; bgKey=0; }
  }
}
static lv_obj_t *ccScr=nullptr,*ccHome=nullptr;

static void frame(bool touched,int tx,int ty,bool plain){
  ccEnd();   // LVCC_V1
  if(!ensure()){ needRedraw=true; lvhPanelDirty=true; return; }
  uint32_t now=millis();
  if(!tryCleared && now-t0>4000){ Preferences p; if(p.begin("lvhome",false)){ p.putUChar("try",0); p.end(); } tryCleared=true; }
  bool resumed=now-lastFrame>120;
  if(resumed) swpAbort();
  if(resumed){ lv_indev_reset(indev,NULL); if(touched) lv_indev_wait_release(indev); dirtyAll=true; lastImg=0; }
  if(needRedraw||resumed||now-lastSig>500){ if(!touched){ lastSig=now; resync(); } }
  if(!tv){ resync(); }
  bool busy=touched || lv_anim_count_running()>0;
  if(!busy && (now-lastImg>1000 || (needRedraw && now-lastImg>150))){ lastImg=now; drawWidgets(); statusStrip(); }
  tDown=touched; if(touched){ tX=tx; tY=ty; }
  if(plain && (lvhPanelDirty||dirtyAll)){ lv_obj_invalidate(lv_screen_active()); lvhPanelDirty=false; dirtyAll=false; }
  if(plain && hasMiss){ lv_obj_invalidate_area(lv_screen_active(),&miss); hasMiss=false; }
  if(swipe(touched,tx,ty,plain)){ needRedraw=false; lastFrame=millis(); return; }
  bool ch=render(plain);
  if(!plain && (ch||needRedraw)){ renderCurrentFrame(); push(); }
  needRedraw=false;
  lastFrame=millis();   // LVHOME_V2: dihitung sesudah render

  Act a=act; act=A_NONE;
  switch(a){
    case A_APP: vibTap(); openApp(apps[actArg].screen,actArg); break;
    case A_EDIT: vibTap(); lv_indev_wait_release(indev); openApp(SCR_HOMEEDIT,-1); break;
    case A_WIDGET: {
      if(actPt.y>=homeWidgetsEnd()) break;
      Screen nx=homeCheck(actPt.x,actPt.y,0.0f);
      if(nx!=SCR_HOME){ vibTap(); openApp(nx,-1); } else { lastImg=0; needRedraw=true; }
    } break;
    case A_CAT: homeCatSelect(actArg); homeScrollY=0; page=1; sig=0; needRedraw=true; break;
    case A_SEARCH: openSearch(); break;
    case A_CLOSE: if(search){ lv_obj_delete(search); search=results=ta=nullptr; } break;
    case A_OLD: homeScrollY=0; ::lvhSet(false); showToast("Home lama. Ketuk tulisan Accretion utk kembali",2500); break;
    default: break;
  }
}
}  // namespace lvh
void lvhCcEnd();
static void lvhCompose(LGFX_Sprite& s){ lvtDrop(); lvh::compose(s); }
static bool lvhIconGeom(int i,int& x,int& y,int& w,int& h,int& r){ return lvh::iconGeom(i,x,y,w,h,r); }
static void lvhIdle(Screen c){ lvh::idle(c); }
static void lvhFrame(bool t,int x,int y,bool p){ lvtDrop(); lvh::frame(t,x,y,p); }
int lvhSwipeModeGet(){ return lvh::modeGet(); }
bool lvhSwipeModeSet(int m){ return lvh::modeSet(m); }
#else
bool lvhOn(){ return false; }
void lvhCcEnd();
static void lvhSet(bool){}
static void lvhCompose(LGFX_Sprite&){}
static bool lvhIconGeom(int,int&,int&,int&,int&,int&){ return false; }
#endif

// lvnc.h -- LVNC_V1: Notification Center LVGL (Accretion v3). Di-include di AKHIR phone_notif_center.ino.
// Pakai display LVGL sendiri supaya Home dan Control Center tidak terganggu.
#if defined(RP_BOARD_ACCRETION_V3)
namespace lvnc {
static lv_display_t* disp=nullptr; static lv_indev_t* ind=nullptr;
static uint16_t* fb=nullptr; static uint8_t* dbuf=nullptr;
static lv_obj_t* list=nullptr;
static int W=0,H=0; static bool fail=false, direct=false, changed=false, down=false, wait=true, swiping=false;
static int tx_=0,ty_=0,sx=0,sy=0,pressed=-1,act=0,actArg=0; static uint32_t key=0,dataKey=0,ageMs=0;
enum { A_OPEN=1, A_CLEAR, A_CLOSE };
static void flush(lv_display_t* d,const lv_area_t* a,uint8_t* px){
  int w=lv_area_get_width(a), h=lv_area_get_height(a);
  lv_draw_sw_rgb565_swap(px,w*h);
  for(int y=0;y<h;y++) memcpy(fb+(a->y1+y)*W+a->x1, px+y*w*2, w*2);
  if(direct){ display.pushImageDMA(a->x1,a->y1,w,h,(lgfx::swap565_t*)px); display.waitDMA(); }
  changed=true; lv_display_flush_ready(d);
}
static void read(lv_indev_t*,lv_indev_data_t* d){ d->point.x=tx_; d->point.y=ty_; d->state=down?LV_INDEV_STATE_PRESSED:LV_INDEV_STATE_RELEASED; }
static void ev(lv_event_t* e){
  int v=(int)(intptr_t)lv_event_get_user_data(e);
  if(lv_event_get_code(e)==LV_EVENT_PRESSED) pressed=v&255;
  else { act=v>>8; actArg=v&255; }
}
static lv_obj_t* text(lv_obj_t* par,const char* t,int x,int y,int w,uint16_t col){
  lv_obj_t* l=lv_label_create(par); lv_label_set_long_mode(l,LV_LABEL_LONG_DOT);
  lv_obj_set_pos(l,x,y); lv_obj_set_size(l,w,18); lv_obj_set_style_text_color(l,lvh::C(col),0);
  lv_label_set_text(l,t); return l;
}
static lv_obj_t* button(lv_obj_t* par,const char* t,int x,int y,int w,int h,int kind){
  lv_obj_t* b=lvh::plainObj(par,x,y,w,h); lv_obj_add_flag(b,LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_radius(b,h/2,0); lv_obj_set_style_bg_color(b,lvh::C(T().surface),0); lv_obj_set_style_bg_opa(b,LV_OPA_COVER,0);
  lv_obj_set_style_bg_color(b,lvh::C(T().accent),LV_STATE_PRESSED);
  lv_obj_add_event_cb(b,ev,LV_EVENT_SHORT_CLICKED,(void*)(intptr_t)(kind<<8));
  lv_obj_t* l=text(b,t,0,(h-18)/2,w,T().text); lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_CENTER,0);
  return b;
}
static uint32_t histKey(){ return (uint32_t)notifHistCount*2654435761u ^ (notifHistCount?(uint32_t)notifHist[0].ts:0u); }
static void fill(){
  int32_t keep=lv_obj_get_scroll_y(list);
  lv_obj_clean(list); pressed=-1; swiping=false;
  const int rw=W-16;
  if(!notifHistCount){ lv_obj_t* l=text(list,RPTR("Tidak ada notifikasi"),0,40,rw,T().subtext); lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_CENTER,0); }
  for(int i=0;i<notifHistCount;i++){
    const NotifEntry &n=notifHist[i];
    lv_obj_t* r=lvh::plainObj(list,0,i*62,rw,56); lv_obj_add_flag(r,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(r,16,0); lv_obj_set_style_bg_color(r,lvh::C(T().surface),0); lv_obj_set_style_bg_opa(r,LV_OPA_COVER,0);
    lv_obj_set_style_bg_opa(r,180,LV_STATE_PRESSED);
    lv_obj_add_event_cb(r,ev,LV_EVENT_PRESSED,(void*)(intptr_t)i);
    lv_obj_add_event_cb(r,ev,LV_EVENT_SHORT_CLICKED,(void*)(intptr_t)((A_OPEN<<8)|i));
    lv_obj_t* dot=lvh::plainObj(r,12,23,10,10); lv_obj_set_style_radius(dot,5,0);
    lv_obj_set_style_bg_color(dot,lvh::C(n.color),0); lv_obj_set_style_bg_opa(dot,LV_OPA_COVER,0);
    text(r,n.title.c_str(),32,9,rw-44,T().text);
    char age[32]; nsAgeStr(millis()-n.ts,age,sizeof(age));
    String sub=n.badge.length()? n.badge+"  -  "+age : String(age);
    text(r,sub.c_str(),32,31,rw-44,T().subtext);
  }
  lv_obj_update_layout(list); lv_obj_scroll_to_y(list,keep,LV_ANIM_OFF);
  dataKey=histKey(); ageMs=millis();
}
static void drop(){
  if(ind){ lv_indev_delete(ind); ind=nullptr; }
  if(disp){ display.waitDMA(); lv_display_delete(disp); disp=nullptr; list=nullptr; }
  free(fb); fb=nullptr; if(dbuf){ heap_caps_free(dbuf); dbuf=nullptr; }
}
static bool build(){
  if(!lvh::ensure()) return false;
  W=SCR_W; H=SCR_H;
  fb=(uint16_t*)ps_malloc((size_t)W*H*2);
  dbuf=(uint8_t*)heap_caps_malloc((size_t)W*20*2,MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL);
  if(!fb||!dbuf){ drop(); return false; }
  lv_display_t* lama=lv_display_get_default();
  disp=lv_display_create(W,H); if(!disp){ drop(); return false; }
  lv_display_set_flush_cb(disp,flush);
  lv_display_set_buffers(disp,dbuf,nullptr,(size_t)W*20*2,LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_default(disp);
  lv_obj_t* scr=lv_screen_active(); lv_obj_remove_style_all(scr); lv_obj_remove_flag(scr,LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(scr,lvh::C(T().bg),0); lv_obj_set_style_bg_opa(scr,LV_OPA_COVER,0);
  lv_obj_set_style_text_font(scr,&lv_font_montserrat_14,0);
  text(scr,RPTR("Notifikasi"),14,14,W-150,T().text);
  button(scr,RPTR("Bersihkan Semua"),W-140,7,132,30,A_CLEAR);
  list=lvh::plainObj(scr,8,44,W-16,H-44-24);
  lv_obj_add_flag(list,LV_OBJ_FLAG_SCROLLABLE); lv_obj_set_scroll_dir(list,LV_DIR_VER);
  lv_obj_t* hd=button(scr,"",W/2-30,H-13,60,6,A_CLOSE); lv_obj_set_ext_click_area(hd,12);
  ind=lv_indev_create(); lv_indev_set_type(ind,LV_INDEV_TYPE_POINTER); lv_indev_set_read_cb(ind,read); lv_indev_set_display(ind,disp);
  lv_display_set_default(lama);
  fill(); wait=true; down=false; act=0;
  if(!lvh::tryCleared){ Preferences p; if(p.begin("lvhome",false)){ p.putUChar("try",0); p.end(); } lvh::tryCleared=true; }
  return true;
}
static uint32_t themeKey(){ return (uint32_t)themeIdx*31+uiLang+SCR_W*101; }
static bool ready(){
  if(disp && key!=themeKey()) drop();
  if(!disp){ if(!build()){ fail=true; return false; } key=themeKey(); }
  return true;
}
}  // namespace lvnc

bool lvncUse(){ return !lvh::failed && !lvnc::fail; }
void lvncEnd(){ if(!notifShadeOpen){ lvnc::drop(); lvnc::fail=false; } }
void lvncCompose(LGFX_Sprite& s){   // panel turun dari atas: bagian bawah gambar yang terlihat dulu
  using namespace lvnc;
  if(!ready()) return;
  if(dataKey!=histKey()) fill();
  direct=false; lv_refr_now(disp);
  int ph=constrain((int)nsOffset,0,H);
  s.pushImage(0,ph-H,W,H,(lgfx::swap565_t*)fb);
}
void lvncInput(bool touched,int x,int y){
  using namespace lvnc;
  if(!ready()){ needRedraw=true; return; }
  const bool moving=nsAnimating||panelPullActive;
  if(!touched) wait=false;
  if(moving){ if(touched) wait=true; down=false; return; }   // animasi panel digambar jalur biasa
  const bool was=down;
  down=touched&&!wait; if(down){ tx_=x; ty_=y; if(!was){ sx=x; sy=y; pressed=-1; swiping=false; } }
  lvh::tDown=false;
  if(!down && !was && (dataKey!=histKey() || millis()-ageMs>30000)) fill();

  lv_obj_t* row=(pressed>=0 && pressed<notifHistCount)? lv_obj_get_child(list,pressed) : nullptr;
  if(down && row && !swiping && abs(x-sx)>14 && abs(x-sx)>abs(y-sy)){ swiping=true; lv_indev_reset(ind,NULL); lv_indev_wait_release(ind); }
  if(down && swiping && row) lv_obj_set_x(row,x-sx);
  if(!down && was && swiping){
    if(row && abs(tx_-sx)>W/3){ if(dataKey==histKey()){ vibTap(); notifHistRemove(pressed); } fill(); }
    else if(row) lv_obj_set_x(row,0);
    swiping=false; pressed=-1;
  }
  // tarik ke atas dari bagian bawah layar = tutup
  if(down && !swiping && sy>H-48 && sy-y>40){ lv_indev_reset(ind,NULL); lv_indev_wait_release(ind); wait=true; down=false; closeNotifShade(); return; }

  const bool toast=toastVisibleNow();
  direct=!toast; changed=false;
  if(direct){ rpAsyncFinish(); display.startWrite(); }
  lv_timer_handler();
  if(direct){ display.endWrite(); if(changed) lvh::ccDirty=true; }
  direct=false;
  static bool lastToast=false;
  if(lastToast && !toast) lv_obj_invalidate(lv_display_get_screen_active(disp));
  needRedraw = toast && (changed||needRedraw||!lastToast);
  if(!toast && lastToast) needRedraw=false;
  lastToast=toast;

  const int a=act, i=actArg; act=0;
  if(a==A_OPEN && i<notifHistCount && dataKey==histKey()){
    const bool hl=notifHist[i].hasLink; Screen t=notifHist[i].linkScreen;
    if(hl){ closeNotifShade(); navPush(t); }
  } else if(a==A_CLEAR){ vibTap(); nsClearAll(); fill(); }
  else if(a==A_CLOSE) closeNotifShade();
}
#else
bool lvncUse(){ return false; }
void lvncEnd(){}
void lvncCompose(LGFX_Sprite&){}
void lvncInput(bool,int,int){}
#endif

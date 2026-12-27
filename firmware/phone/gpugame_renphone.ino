// BATU_APP_V1: "Hindari Batu", aplikasi sendiri. Hanya memakai API gpu...() (agpu_s3.h).
// Nama file sengaja sesudah doom_renphone.ino (lfxText/lfxButton didefinisikan di sana).
#if RP_LFX_LINK
#include "agame.h"
static bool batuSS = true, batuReady = false;   // BATU_SS_V1: disimpan di NVS ui/batuss
static int batuBtnY(){ return SCR_H / 2; }
static void batuStart(){
  gpuReset(); agReset(); gpuAA(batuSS);
  batuReady = gpuStart(agPack); needRedraw = true;
}
void batuEnter(){
  { Preferences pr; if(pr.begin("ui", true)){ batuSS = pr.getInt("batuss", 1) != 0; pr.end(); } }
  batuReady = gpuAvailable();
  needRedraw = true;
}
void batuExit(){}
void drawBatu(LGFX_Sprite& s){
  s.fillScreen(T().bg);
  lfxText(s, "Hindari Batu", SCR_W / 2, batuBtnY() - 56, &lgfx::fonts::FreeSans9pt7b, T().accent, true);
  if(!batuReady) lfxText(s, RPTR("Jalankan Update Luckfox dulu"), SCR_W / 2, batuBtnY() - 24, &lgfx::fonts::FreeSans9pt7b, T().subtext, true);
  lfxButton(s, batuBtnY(), 44, RPTR("Mulai"), batuReady ? T().accent : T().surface, batuReady ? T().bg : T().subtext);
  lfxButton(s, batuBtnY() + 56, 44, batuSS ? RPTR("SS: Aktif") : RPTR("SS: Mati"), T().surface, batuSS ? T().accent : T().subtext);
  drawBack(s); drawToast(s);
}
void batuTouch(int x, int y, bool held, bool isNew){
  if(!isNew) return;
  if(isBack(x, y)){ navBack(); return; }
  if(batuReady && y >= batuBtnY() && y < batuBtnY() + 44){ batuStart(); return; }
  if(y >= batuBtnY() + 56 && y < batuBtnY() + 100){
    batuSS = !batuSS; vibTap(); needRedraw = true;
    Preferences pr; if(pr.begin("ui", false)){ pr.putInt("batuss", batuSS ? 1 : 0); pr.end(); }
  }
}
#endif  // RP_LFX_LINK

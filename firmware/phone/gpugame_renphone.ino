// BATU_APP_V1: "Hindari Batu", aplikasi sendiri. Hanya memakai API gpu...() (agpu_s3.h).
// Nama file sengaja sesudah doom_renphone.ino (lfxText/lfxButton didefinisikan di sana).
#if RP_LFX_LINK
#include "agame.h"
static bool batuSS = true, batuReady = false;   // BATU_SS_V1: disimpan di NVS ui/batuss
static void batuStart(){
  gpuReset(); agReset(); gpuAA(batuSS);
  batuReady = gpuStart(agPack); needRedraw = true;
}
// AGPU_V4: grid 2 kolom supaya muat di layar setinggi 240
static int batuTop(){ return STATUS_H + 28; }
static int batuStep(){ return min(46, ((backHidden() ? SCR_H - 6 : backY() - 4) - batuTop()) / 4); }
static void batuSave(){
  Preferences pr; if(!pr.begin("ui", false)) return;
  pr.putInt("batuss", batuSS ? 1 : 0);
  pr.putInt("batudbg", (agTex ? 1 : 0) | (agNear ? 2 : 0) | (agLoad ? 4 : 0) | (agGod ? 8 : 0) | (agShader << 4));
  pr.end();
}
void batuEnter(){
  { Preferences pr; if(pr.begin("ui", true)){
      batuSS = pr.getInt("batuss", 1) != 0;
      const int d = pr.getInt("batudbg", 1);
      agTex = d & 1; agNear = d & 2; agLoad = d & 4; agGod = d & 8; agShader = (d >> 4) % 5;
      pr.end(); } }
  batuReady = gpuAvailable();
  needRedraw = true;
}
void batuExit(){}
static void batuChip(LGFX_Sprite& s, int i, const char* t, bool on){
  const int w = (SCR_W - 40) / 2, h = batuStep() - 6, x = 16 + (i % 2) * (w + 8), y = batuTop() + (1 + i / 2) * batuStep();
  s.fillSmoothRoundRect(x, y, w, h, h / 2, T().surface);
  lfxText(s, t, x + w / 2, y + h / 2, &lgfx::fonts::FreeSans9pt7b, on ? T().accent : T().subtext, true);
}
void drawBatu(LGFX_Sprite& s){
  static const char* const SN[5] = { "Shader: Bawaan", "Shader: Flat", "Shader: Glow", "Shader: Toon", "Shader: Smooth" };
  s.fillScreen(T().bg);
  lfxText(s, batuReady ? "Hindari Batu" : RPTR("Jalankan Update Luckfox dulu"), SCR_W / 2, STATUS_H + 14, &lgfx::fonts::FreeSans9pt7b, T().accent, true);
  for(int i = 0; i < 2; i++){
    const int w = (SCR_W - 40) / 2, h = batuStep() - 6, x = 16 + i * (w + 8);
    s.fillSmoothRoundRect(x, batuTop(), w, h, h / 2, batuReady ? T().accent : T().surface);
    lfxText(s, i ? "Di Luckfox" : "Mulai", x + w / 2, batuTop() + h / 2, &lgfx::fonts::FreeSansBold9pt7b, batuReady ? T().bg : T().subtext, true);
  }
  batuChip(s, 0, batuSS ? "SS: Aktif" : "SS: Mati", batuSS);
  batuChip(s, 1, agTex ? "Tekstur: Aktif" : "Tekstur: Mati", agTex);
  batuChip(s, 2, SN[agShader], agShader != 0);
  batuChip(s, 3, agNear ? "Uji dekat: Aktif" : "Uji dekat: Mati", agNear);
  batuChip(s, 4, agLoad ? "Beban: Aktif" : "Beban: Mati", agLoad);
  batuChip(s, 5, agGod ? "Kebal: Aktif" : "Kebal: Mati", agGod);
  drawBack(s); drawToast(s);
}
void batuTouch(int x, int y, bool held, bool isNew){
  if(!isNew) return;
  if(isBack(x, y)){ navBack(); return; }
  if(y < batuTop()) return;
  const int row = (y - batuTop()) / batuStep();
  if(row == 0){ if(batuReady){ if(x < SCR_W / 2) batuStart(); else { gpuReset(); gpuLaunch(":batu"); } } return; }
  if(row > 3) return;
  switch((row - 1) * 2 + (x >= SCR_W / 2 ? 1 : 0)){
    case 0: batuSS = !batuSS; break;
    case 1: agTex = !agTex; break;
    case 2: agShader = (agShader + 1) % 5; break;
    case 3: agNear = !agNear; break;
    case 4: agLoad = !agLoad; break;
    default: agGod = !agGod; break;
  }
  vibTap(); needRedraw = true; batuSave();
}
#endif  // RP_LFX_LINK

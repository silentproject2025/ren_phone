#!/usr/bin/env python3
# AGPU_V4: menu debug Hindari Batu (tekstur, shader, uji dekat, beban, kebal). Pasang sesudah apply_agpu_v3.py.
import sys
G='firmware/phone/agame.h'; U='firmware/phone/gpugame_renphone.ino'
src={p:open(p,encoding='utf-8',newline='').read() for p in (G,U)}
if 'GPU_TEX(0)' not in src[G]: sys.exit('Jalankan apply_agpu_v3.py dulu.')
if 'AGPU_V4' in src[G]: sys.exit('Patch sudah terpasang.')
def rep(p,old,new,n=1):
    if src[p].count(old)!=n: sys.exit('GAGAL, kode berbeda di %s: %r (tidak ada file yang diubah)'%(p,old[:60]))
    src[p]=src[p].replace(old,new)

rep(G,'#define AG_ROCKS 10','''#define AG_ROCKS 10
// AGPU_V4: opsi debug, diatur dari menu game
static bool agTex = true, agNear = false, agLoad = false, agGod = false;
static uint8_t agShader = 0;   // 0 = bawaan game, 1..4 = paksa FLAT/GLOW/TOON/SMOOTH''')
rep(G,'      agDeadAt = now ? now : 1;','      if(agGod) continue;\n      agDeadAt = now ? now : 1;')
rep(G,'gpuDraw(0, agX, agY, -1.0f, 0, 0, agRoll);','gpuDraw(0, agX, agY, -1.0f, 0, 0, agRoll, 1, agShader ? agShader - 1 : GPU_FLAT);')
rep(G,'1, GPU_TOON | GPU_TEX(0));','1, (agShader ? agShader - 1 : GPU_TOON) | (agTex ? GPU_TEX(0) : 0));')
rep(G,'  gpuNumber(228, 10, 6, agScore);','''  if(agNear) gpuDraw(1, 0.8f, 1.45f, -4.7f, agDist * 0.3f, 0, 0, 2.0f, (agShader ? agShader - 1 : GPU_TOON) | (agTex ? GPU_TEX(0) : 0));   // uji clipping
  if(agLoad) for(int i = 0; i < 100; i++)   // uji beban
    gpuDraw(1, (i % 10 - 4.5f) * 0.6f, (i / 10) * 0.3f - 1.3f, 5.0f, agDist * 0.2f + i, 0, 0, 0.6f, (agShader ? agShader - 1 : GPU_TOON) | (agTex ? GPU_TEX(0) : 0));
  static const char* const SN[5] = { "BAWAAN", "FLAT", "GLOW", "TOON", "SMOOTH" };
  gpuText(8, 300, 3, agTex ? "TEX ON" : "TEX OFF"); gpuText(110, 300, 3, SN[agShader]);
  if(agLoad) gpuText(210, 300, 3, "BEBAN"); if(agNear) gpuText(290, 300, 3, "DEKAT"); if(agGod) gpuText(370, 300, 3, "KEBAL");
  gpuNumber(228, 10, 6, agScore);''')

a=src[U].index('void batuEnter(){'); b=src[U].index('#endif  // RP_LFX_LINK')
src[U]=src[U][:a]+'''// AGPU_V4: grid 2 kolom supaya muat di layar setinggi 240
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
  lfxButton(s, batuTop(), batuStep() - 6, RPTR("Mulai"), batuReady ? T().accent : T().surface, batuReady ? T().bg : T().subtext);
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
  if(row == 0){ if(batuReady) batuStart(); return; }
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
'''+src[U][b:]
rep(U,'static int batuBtnY(){ return SCR_H / 2; }\n','')

a0=src[G].index('  for(int i = 0; i < 1024; i++){ const uint32_t h'); a1=src[G].index('  gpuTexture(0, rockTx);')
src[G]=src[G][:a0]+'''  for(int i = 0; i < 1024; i++){ uint32_t h = (uint32_t)(i/32/2*16 + i%32/2 + 1) * 2654435761u; h ^= h >> 15; h *= 2246822519u; rockTx[i] = (h >> 28) < 5 ? 4 : (h >> 28) < 11 ? 1 : 5; }
'''+src[G][a1:]

for p,s in src.items(): open(p,'w',encoding='utf-8',newline='').write(s)
print('AGPU_V4 terpasang.')

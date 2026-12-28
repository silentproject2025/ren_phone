#!/usr/bin/env python3
# AGPU_V6: game penuh di Luckfox (tombol "Di Luckfox"), supersampling di library, header sendiri. Sesudah v5.
import sys, shutil
D='firmware/spi_link/agpu/'; L='firmware/spi_link/accretion_doom/luckfox/'
F=[D+'app.c',D+'agpu.c',D+'agpu.h',D+'Makefile','firmware/spi_link/luckfox/updater.sh','firmware/phone/gpugame_renphone.ino']
try: src={p:open(p,encoding='utf-8',newline='').read() for p in F}
except FileNotFoundError: sys.exit('Jalankan apply_agpu_v5.py dulu.')
if 'AGPU_V6' in src[D+'app.c']: sys.exit('Patch sudah terpasang.')
def rep(p,a,b):
    if src[p].count(a)!=1: sys.exit('GAGAL, kode berbeda di %s: %r (tidak ada file yang diubah)'%(p,a[:60]))
    src[p]=src[p].replace(a,b)
A,C,H,M,U,G=F

# supersampling di library
rep(C,'static int dirty = 1, buf, alive, held;','static int dirty = 1, buf, alive, held, ssopt, flushed;\nstatic uint32_t hz_ = 40000000; static int gpio_ = 54;\nvoid agpu_link(uint32_t hz, int gpio){ hz_ = hz; gpio_ = gpio; }\nvoid agpu_ss(int on){ ssopt = on; }\nstatic void flush_(void){ if(ss == 2 && !flushed){ const Box all = { 0, 0, W, H, W }; downsample(&all); } flushed = 1; }')
rep(C,'vtx_open("/dev/spidev0.0", 40000000, 54)','vtx_open("/dev/spidev0.0", hz_, gpio_)')
rep(C,'fb = out[buf]; ss = 1; rw = W; rh = H; rb = fb;','fb = out[buf]; ss = ssopt ? 2 : 1; rw = W*ss; rh = H*ss; rb = ss == 2 ? big : fb; flushed = 0;')
rep(C,'memset(fb, 240, (size_t)W*H); memset(dep, 0, (size_t)W*H*sizeof dep[0]);','memset(rb, 240, (size_t)rw*rh); memset(dep, 0, (size_t)rw*rh*sizeof dep[0]);')
rep(C,'if(id < 0 || id >= GM || !mesh[id].nv) return;','if(id < 0 || id >= GM || !mesh[id].nv || flushed) return;')
rep(C,'{ rect2(x*W/480','{ flush_(); rect2(x*W/480')
rep(C,'{ text2(x*W/480','{ flush_(); text2(x*W/480')
rep(C,'void agpu_present(void){\n','void agpu_present(void){\n  flush_();\n')
rep(H,'#include <stdint.h>\n','#include <stdint.h>\n#include "vframe.h"   /* BTN_* */\nvoid agpu_link(uint32_t hz, int gpio_hs);   /* opsional, sebelum agpu_open */\nvoid agpu_ss(int on);                       /* supersampling 2x */\n')

# agpu -obj :batu
rep(A,'int main(int argc, char **argv){\n','int batu_main(uint32_t hz, int gpio);   /* AGPU_V6 */\nint main(int argc, char **argv){\n')
rep(A,'  scan1(".", "");','  if(obj && !strcmp(obj, ":batu")) return batu_main(hz, gpio);\n  scan1(".", "");')
rep(M,'-o $@ app.c $(LDFLAGS)','-o $@ app.c agpu.c batu.c $(LDFLAGS)')
rep(M,'agpu: app.c agpu_core.h','agpu: app.c agpu.c agpu.h batu.c agpu_core.h')
rep(M,'VTX = ../accretion_doom/luckfox','VTX = .')
rep(U,'[ -f "$ROOT/$m" ] || m=   # AGPU_PICK_V1','case "$m" in :*) ;; *) [ -f "$ROOT/$m" ] || m= ;; esac   # AGPU_PICK_V1 | AGPU_V6')

# tombol di HP
rep(G,'lfxButton(s, batuTop(), batuStep() - 6, RPTR("Mulai"), batuReady ? T().accent : T().surface, batuReady ? T().bg : T().subtext);',
'''for(int i = 0; i < 2; i++){
    const int w = (SCR_W - 40) / 2, h = batuStep() - 6, x = 16 + i * (w + 8);
    s.fillSmoothRoundRect(x, batuTop(), w, h, h / 2, batuReady ? T().accent : T().surface);
    lfxText(s, i ? "Di Luckfox" : "Mulai", x + w / 2, batuTop() + h / 2, &lgfx::fonts::FreeSansBold9pt7b, batuReady ? T().bg : T().subtext, true);
  }''')
rep(G,'if(row == 0){ if(batuReady) batuStart(); return; }',
'if(row == 0){ if(batuReady){ if(x < SCR_W / 2) batuStart(); else { gpuReset(); gpuLaunch(":batu"); } } return; }')

game='''/* AGPU_V6: Hindari Batu penuh di Luckfox (logika + gambar). OK = SS, FIRE = tekstur, USE = kebal. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "agpu.h"
#define N_ROCK 24
static struct { float x, y, z, a; } rock[N_ROCK];
static float rnd(float lo, float hi){ return lo + (hi - lo)*(rand() % 1000)/999.0f; }
static void spawn(int i, float z){ rock[i].x = rnd(-1.9f, 1.9f); rock[i].y = rnd(-1.0f, 0.6f); rock[i].z = z; rock[i].a = rnd(0, 6.28f); }
static double now(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec*1e-9; }
int batu_main(uint32_t hz, int gpio){
  static const float shipV[5][3] = {{0,0,.55f},{-.5f,-.05f,-.3f},{.5f,-.05f,-.3f},{0,.2f,-.25f},{0,-.1f,-.25f}};
  static const uint8_t shipT[6][4] = {{0,1,3,0},{0,3,2,3},{0,4,1,0},{0,2,4,0},{1,4,3,0},{3,4,2,0}};
  static const float rockV[6][3] = {{.36f,0,0},{-.33f,0,0},{0,.3f,0},{0,-.28f,0},{0,0,.34f},{0,0,-.31f}};
  static const uint8_t rockT[8][4] = {{0,2,4,1},{4,2,1,1},{1,2,5,1},{5,2,0,1},{4,3,0,1},{1,3,4,1},{5,3,1,1},{0,3,5,1}};
  static uint8_t tx[1024];
  agpu_link(hz, gpio);
  if(agpu_open()) return 1;
  for(int i = 0; i < 1024; i++){ uint32_t h = (uint32_t)(i/32/2*16 + i%32/2 + 1)*2654435761u; h ^= h >> 15; h *= 2246822519u; tx[i] = (h >> 28) < 5 ? 4 : (h >> 28) < 11 ? 1 : 5; }
  agpu_color(0, 255,165,38); agpu_color(1, 158,140,128); agpu_color(3, 128,255,255); agpu_color(4, 100,82,70); agpu_color(5, 205,190,170);
  agpu_mesh(0, shipV, 5, shipT, 6); agpu_mesh(1, rockV, 6, rockT, 8); agpu_texture(1, tx);
  float x = 0, y = -0.3f, roll = 0, spd = 4; double last = now(), dead = 0, rep = last;
  int ss = 0, tex = 1, god = 0, score = 0, frames = 0, fps = 0; uint16_t prev = 0;
  for(int i = 0; i < N_ROCK; i++) spawn(i, 6 + i*0.7f);
  while(agpu_running()){
    const double t = now(); float dt = (float)(t - last); last = t; if(dt > 0.05f) dt = 0.05f;
    const uint16_t b = agpu_buttons(), rise = b & ~prev; prev = b;
    if(rise & BTN_OK) ss = !ss;
    if(rise & BTN_FIRE) tex = !tex;
    if(rise & BTN_USE) god = !god;
    if(dead > 0 && t - dead > 2.5){ dead = 0; score = 0; spd = 4; for(int i = 0; i < N_ROCK; i++) spawn(i, 6 + i*0.7f); }
    if(dead == 0){
      const int h = !!(b & (BTN_RIGHT|BTN_SRIGHT)) - !!(b & (BTN_LEFT|BTN_SLEFT)), v = !!(b & BTN_UP) - !!(b & BTN_DOWN);
      x = fminf(1.8f, fmaxf(-1.8f, x + h*2.8f*dt)); y = fminf(0.6f, fmaxf(-1.0f, y + v*2.0f*dt));
      roll += (-h*0.6f - roll)*fminf(1.0f, 10*dt); spd = fminf(9.0f, spd + 0.12f*dt);
      for(int i = 0; i < N_ROCK; i++){
        rock[i].z -= spd*dt; rock[i].a += 1.5f*dt;
        if(!god && fabsf(rock[i].z + 1) < 0.4f && fabsf(rock[i].x - x) < 0.55f && fabsf(rock[i].y - y) < 0.4f) dead = t;
        if(rock[i].z < -2.2f){ spawn(i, rock[i].z + N_ROCK*0.7f); score++; }
      }
    }
    agpu_ss(ss); agpu_begin();
    AgpuObj ship = { x, y, -1, 0, 0, roll, 1, AGPU_FLAT, 0 };
    if(dead == 0) agpu_draw(0, &ship);
    for(int i = 0; i < N_ROCK; i++){
      AgpuObj o = { rock[i].x, rock[i].y, rock[i].z, rock[i].a, 0, rock[i].a*0.7f, 1, AGPU_TOON, tex };
      agpu_draw(1, &o);
    }
    char s[48];
    snprintf(s, sizeof s, "SKOR %d", score); agpu_text(190, 12, 5, s, AGPU_WHITE);
    snprintf(s, sizeof s, "FPS %d  %s %s %s", fps, tex ? "TEX" : "", ss ? "SS" : "", god ? "KEBAL" : ""); agpu_text(8, 300, 3, s, AGPU_WHITE);
    if(dead > 0){ agpu_rect(120, 130, 240, 60, AGPU_BG); agpu_text(136, 145, 6, "GAME OVER", AGPU_WHITE); }
    agpu_present();
    frames++; if(t - rep >= 1){ fps = (int)(frames/(t - rep) + 0.5); frames = 0; rep = t; }
    if(now() - t < 0.016) usleep(4000);
  }
  agpu_close();
  return 0;
}
'''
for f in ('vtx.h','vframe.h','rec.h','recfmt.h','splink.h'): shutil.copy(L+f, D+f)
open(D+'batu.c','w',encoding='utf-8').write(game)
for p,s in src.items(): open(p,'w',encoding='utf-8',newline='').write(s)
print('AGPU_V6 terpasang.')

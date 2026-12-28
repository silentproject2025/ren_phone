#!/usr/bin/env python3
# AGPU_V5: renderer dipisah ke agpu_core.h + library agpu.h/agpu.c. Pasang sesudah apply_agpu_v4.py.
import sys, os
D='firmware/spi_link/agpu/'; A=D+'app.c'
app=open(A,encoding='utf-8',newline='').read()
if 'AGPU_V5' in app: sys.exit('Patch sudah terpasang.')
if 'AGPU_V3' not in app or 'AGPU_V4' not in open('firmware/phone/agame.h',encoding='utf-8').read(): sys.exit('Pasang v2, v3, v4 dulu.')
core=[]
def at(s):
    i=app.find(s)
    if i<0: sys.exit('GAGAL, kode berbeda: %r (tidak ada file yang diubah)'%s[:60])
    return i
def move(a,b):
    global app
    i=at(a); j=at(b); core.append(app[i:j]); app=app[:i]+app[j:]
def rep(a,b):
    global app
    at(a); app=app.replace(a,b,1)

rep('#include "vtx.h"\n#include "vtx_hd.h"\n','#include "agpu_core.h"   /* AGPU_V5 */\n')
move('static int W = VF_W','#include <stdlib.h>\n#define MV')
move('#define NMAT 11','static float R[MV]')
core.append('static float Kd[NMAT][3];\nstatic char mname[NMAT][64];\nstatic int nmat;\n')
rep('nr, nv, nt, nmat, zup;','nr, nv, nt, zup;')
rep('static char mname[NMAT][64];\n','')
move('static P pv[MS]','static char files')
move('static volatile unsigned tx_us','/* 0..219 warna model')
core.append('static float R_dummy_;\n') if False else None
move('/* 0..219 warna model','/* bahan: newmtl')
move('/* segitiga Gouraud','/* AGPU_API_V1')
# bagian khusus penampil tetap di app.c
i=core[-1].find('/* Satu garis batas'); j=core[-1].find('static void downsample(')
k=core[-1].find('static void draw(unsigned fps){')
if min(i,j,k)<0: sys.exit('GAGAL, kode penampil berbeda')
blk=core[-1]; box=blk[blk.find('typedef struct { int x0, y0, x1, y1, w; } Box;'):blk.find('static void aa_edges(')]
aa=blk[i:blk.find('/* AGPU_BOX_V1')]+blk[blk.find('static void aa_edges('):j]
viewer=aa+blk[k:]
core[-1]=blk[:i]+box+blk[j:k]
rep('/* AGPU_API_V1',viewer+'/* AGPU_API_V1')
move('#define GM 32','#define GD 160')
move('typedef struct { uint8_t nv, nt; float v','static Mesh gmesh')
move('static Mesh gsnap[GM]','static void game_mesh(const uint8_t *d){')
i=at('static void game_mesh(const uint8_t *d){'); j=at('static void glyph(')
gm=app[i:j]; app=app[:i]+app[j:]
a=gm.find('  static float w[128][3];')
if a<0: sys.exit('GAGAL, game_mesh berbeda')
obj=('static void draw_obj(const Mesh *m, float sc, float ya, float pi, float ro, const float *pos, int sh, int ti){\n'
     '  const float cr = cosf(ro), sr = sinf(ro), cp = cosf(pi), sp = sinf(pi), cy = cosf(ya), sy = sinf(ya);\n'+gm[a:])
old='  const int sh = d[11] & 15, ti = (d[11] >> 4) - 1;\n'
if old not in obj: sys.exit('GAGAL, shader berbeda')
core.append(obj.replace(old,''))
move('static void glyph(','static float g_ms')
move('static void rect2(','static void draw_2d(')
i=at('static void draw_2d('); d2=app[i:at('static void draw_game(')]
a=d2.find('  static const uint16_t AZ'); b=d2.find('  const uint8_t *end = p + len;')
x=d2.find('      for(int i = 0; i < nc; i++){'); y=d2.find('      p += 8 + nc;')
if min(a,b,x,y)<0: sys.exit('GAGAL, draw_2d berbeda')
core.append('static void text2(int x, int y, int sz, const uint8_t *s, int nc, int col){\n'+d2[a:b]+
  d2[x:y].replace('p[8+i]','s[i]')+'}\n')
rep(d2, d2[:a]+d2[b:x]+'      text2(x, y, sz, p + 8, nc, col);\n'+d2[y:])
move('static void *tx_thread(','int main(')
rep('static float g_ms','''static void game_mesh(const uint8_t *d){
  if(d[0] >= GM) return;
  float pos[3]; for(int k = 0; k < 3; k++) pos[k] = (int16_t)(d[2+k*2] | (d[3+k*2] << 8))/256.0f;
  draw_obj(&gsnap[d[0]], d[1]/64.0f, (int8_t)d[8]/40.0f, (int8_t)d[9]/40.0f, (int8_t)d[10]/40.0f, pos, d[11] & 15, (d[11] >> 4) - 1);
}
static float g_ms''')

head='''#pragma once
/* AGPU_V5: inti renderer, dipakai app.c (penampil + mode S3) dan agpu.c (library). */
#include <string.h>
#include <math.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdint.h>
#include <stdlib.h>
#include "vtx.h"
#include "vtx_hd.h"
'''
c=''.join(core).replace('#define GM 32','#ifndef GM\n#define GM 32\n#endif')
# variabel yang dipakai inti
c=c.replace('static P pv[MS]; static uint16_t','static uint16_t')
rep('N[MS][3], Kd[NMAT][3];','N[MS][3];')
app=app.replace('static char files','static P pv[MS];\nstatic char files',1)
open(A,'w',encoding='utf-8',newline='').write(app)
open(D+'agpu_core.h','w',encoding='utf-8').write(head+c)

open(D+'agpu.h','w').write('''#pragma once
/* AGPU_V5: API 3D untuk program yang jalan di Luckfox. Kompilasi bersama agpu.c.
 * Urutan tiap frame: agpu_begin, agpu_draw..., lalu agpu_rect/agpu_text, lalu agpu_present.
 * Warna/bahan 0..10, AGPU_WHITE, AGPU_BG. Koordinat 2D = 480x320. */
#include <stdint.h>
enum { AGPU_FLAT, AGPU_GLOW, AGPU_TOON, AGPU_SMOOTH };
#define AGPU_WHITE 11
#define AGPU_BG 12
typedef struct { float x, y, z, yaw, pitch, roll, scale; int shader, texture; } AgpuObj;  /* texture: 0 = tanpa, 1..4 */
int  agpu_open(void);                       /* 0 = berhasil. env AGPU_PPM=file: uji tanpa SPI */
int  agpu_running(void);
uint16_t agpu_buttons(void);
void agpu_color(int bahan, int r, int g, int b);
void agpu_mesh(int id, const float (*titik)[3], int nt, const uint8_t (*segitiga)[4], int ns);  /* id 0..63, maks 128/200 */
void agpu_texture(int slot, const uint8_t px[1024]);   /* slot 1..4 */
void agpu_camera(float pitch, float jarak);
void agpu_begin(void);
void agpu_draw(int id, const AgpuObj *o);
void agpu_rect(int x, int y, int w, int h, int warna);
void agpu_text(int x, int y, int ukuran, const char *s, int warna);
void agpu_present(void);
void agpu_close(void);
''')
open(D+'agpu.c','w').write('''/* AGPU_V5: library. Hidup hanya selama program pemakainya jalan. */
#include <stdio.h>
#define GM 64
#include "agpu_core.h"
#include "agpu.h"
static Mesh mesh[GM];
static float pitch_ = -0.3f;
static int dirty = 1, buf, alive, held;
static const char *sim;
static pthread_t th;
int agpu_open(void){
  sim = getenv("AGPU_PPM");
  def_mat_lib(); camz = 5.5f;
  if(!sim){
    if(vtx_open("/dev/spidev0.0", 40000000, 54) < 0) return -1;
    sem_init(&s_free, 0, 2); sem_init(&s_full, 0, 0);
    if(pthread_create(&th, NULL, tx_thread, NULL)) return -1;
  }
  vtx_hd_rle = 1; t_ok = now_s(); alive = 1; return 0;
}
int agpu_running(void){ return alive && !(vtx_buttons & BTN_QUIT) && (sim || now_s() - t_ok < 8); }
uint16_t agpu_buttons(void){ return vtx_buttons; }
void agpu_color(int m, int r, int g, int b){
  if(m < 0 || m >= NMAT) return;
  Kd[m][0] = r/255.0f; Kd[m][1] = g/255.0f; Kd[m][2] = b/255.0f; dirty = 1;
}
void agpu_mesh(int id, const float (*v)[3], int nv, const uint8_t (*t)[4], int nt){
  if(id < 0 || id >= GM || nv < 1 || nv > 128 || nt < 1 || nt > 200) return;
  for(int i = 0; i < nt; i++) if(t[i][0] >= nv || t[i][1] >= nv || t[i][2] >= nv || t[i][3] >= NMAT) return;
  mesh[id].nv = nv; mesh[id].nt = nt;
  memcpy(mesh[id].v, v, (size_t)nv*12); memcpy(mesh[id].t, t, (size_t)nt*4);
}
void agpu_texture(int slot, const uint8_t px[1024]){
  if(slot < 1 || slot > 4) return;
  for(int i = 0; i < 1024; i++) tsnap[slot-1][i] = px[i] < NMAT ? px[i] : 0;
}
void agpu_camera(float pitch, float jarak){ pitch_ = pitch; camz = jarak; }
void agpu_begin(void){
  if(!sim){
    sem_wait(&s_free); held = 1;
    const int hd = (vtx_caps & VTX_CAP_HD) != 0;
    if(dirty || hd != (W == VFH_W)){
      sem_wait(&s_free);              /* pengirim diam dulu */
      W = hd ? VFH_W : VF_W; H = hd ? VFH_H : VF_H;
      if(dirty) pal_init();
      sem_post(&s_free); dirty = 0; t_ok = now_s();
    }
  } else if(dirty){ W = VFH_W; H = VFH_H; pal_init(); dirty = 0; }
  fb = out[buf]; ss = 1; rw = W; rh = H; rb = fb;
  cyw = 1; syw = 0; cpt = cosf(pitch_); spt = sinf(pitch_);
  memset(fb, 240, (size_t)W*H); memset(dep, 0, (size_t)W*H*sizeof dep[0]);
}
void agpu_draw(int id, const AgpuObj *o){
  if(id < 0 || id >= GM || !mesh[id].nv) return;
  const float pos[3] = { o->x, o->y, o->z };
  draw_obj(&mesh[id], o->scale, o->yaw, o->pitch, o->roll, pos, o->shader, o->texture - 1);
}
static int col_(int w){ return w >= 0 && w < NMAT ? w*20 + 19 : w == AGPU_BG ? 240 : 241; }
void agpu_rect(int x, int y, int w, int h, int c){ rect2(x*W/480, y*H/320, w*W/480, h*H/320, (uint8_t)col_(c)); }
void agpu_text(int x, int y, int sz, const char *s, int c){ text2(x*W/480, y*H/320, sz, (const uint8_t *)s, (int)strlen(s), col_(c)); }
void agpu_present(void){
  if(sim){
    FILE *o = fopen(sim, "wb"); alive = 0; if(!o) return;
    fprintf(o, "P6 %d %d 255\\n", W, H);
    for(int i = 0; i < W*H; i++){ const uint16_t c = pal[fb[i]]; const unsigned char p[3] = { (unsigned char)((c>>11)*255/31), (unsigned char)(((c>>5)&63)*255/63), (unsigned char)((c&31)*255/31) }; fwrite(p, 1, 3, o); }
    fclose(o); return;
  }
  sem_post(&s_full); held = 0; buf ^= 1;
}
void agpu_close(void){
  alive = 0;
  if(sim) return;
  if(held) sem_post(&s_free);
  sem_wait(&s_free); sem_wait(&s_free);   /* frame terakhir selesai terkirim */
  pthread_cancel(th); pthread_join(th, NULL);
}
'''.replace('def_mat_lib(); camz','for(int m = 0; m < NMAT; m++){ Kd[m][0] = 1; Kd[m][1] = 0.63f; Kd[m][2] = 0.2f; }\n  camz'))
open(D+'contoh.c','w').write('''/* Contoh: satu benda berputar. make contoh */
#include <unistd.h>
#include "agpu.h"
int main(void){
  static const float v[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
  static const uint8_t t[8][4] = {{0,2,4,0},{4,2,1,0},{1,2,5,0},{5,2,0,0},{4,3,0,0},{1,3,4,0},{5,3,1,0},{0,3,5,0}};
  static uint8_t tx[1024];
  for(int i = 0; i < 1024; i++) tx[i] = ((i/32/8) + (i%32/8)) & 1;
  if(agpu_open()) return 1;
  agpu_color(0, 230, 170, 90); agpu_color(1, 110, 70, 50);
  agpu_mesh(0, v, 6, t, 8); agpu_texture(1, tx);
  AgpuObj o = { 0, 0, 0, 0.6f, 0, 0, 1.3f, AGPU_FLAT, 1 };
  while(agpu_running()){
    agpu_begin();
    agpu_draw(0, &o);
    agpu_text(120, 290, 4, "LIBRARY AGPU", AGPU_WHITE);
    agpu_present();
    o.yaw += 0.04f; usleep(16000);
  }
  agpu_close();
  return 0;
}
''')
M=D+'Makefile'; m=open(M).read()
m=m.replace('agpu: app.c vtx_hd.h','agpu: app.c agpu_core.h vtx_hd.h')
m+='contoh: contoh.c agpu.c agpu.h agpu_core.h\n\t$(CC) $(NEON) -O3 -ffast-math -fno-strict-aliasing -I$(VTX) -I.. -o $@ contoh.c agpu.c $(LDFLAGS) -lm -lpthread\n'
open(M,'w').write(m)
print('AGPU_V5 terpasang.')

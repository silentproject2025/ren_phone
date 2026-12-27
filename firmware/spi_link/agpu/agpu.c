/* AGPU_V5: library. Hidup hanya selama program pemakainya jalan. */
#include <stdio.h>
#define GM 64
#include "agpu_core.h"
#include "agpu.h"
static Mesh mesh[GM];
static float pitch_ = -0.3f;
static int dirty = 1, buf, alive, held, ssopt, flushed;
static uint32_t hz_ = 40000000; static int gpio_ = 54;
void agpu_link(uint32_t hz, int gpio){ hz_ = hz; gpio_ = gpio; }
void agpu_ss(int on){ ssopt = on; }
static void flush_(void){ if(ss == 2 && !flushed){ const Box all = { 0, 0, W, H, W }; downsample(&all); } flushed = 1; }
static const char *sim;
static pthread_t th;
int agpu_open(void){
  sim = getenv("AGPU_PPM");
  for(int m = 0; m < NMAT; m++){ Kd[m][0] = 1; Kd[m][1] = 0.63f; Kd[m][2] = 0.2f; }
  camz = 5.5f;
  if(!sim){
    if(vtx_open("/dev/spidev0.0", hz_, gpio_) < 0) return -1;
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
  fb = out[buf]; ss = ssopt ? 2 : 1; rw = W*ss; rh = H*ss; rb = ss == 2 ? big : fb; flushed = 0;
  cyw = 1; syw = 0; cpt = cosf(pitch_); spt = sinf(pitch_);
  memset(rb, 240, (size_t)rw*rh); memset(dep, 0, (size_t)rw*rh*sizeof dep[0]);
}
void agpu_draw(int id, const AgpuObj *o){
  if(id < 0 || id >= GM || !mesh[id].nv || flushed) return;
  const float pos[3] = { o->x, o->y, o->z };
  draw_obj(&mesh[id], o->scale, o->yaw, o->pitch, o->roll, pos, o->shader, o->texture - 1);
}
static int col_(int w){ return w >= 0 && w < NMAT ? w*20 + 19 : w == AGPU_BG ? 240 : 241; }
void agpu_rect(int x, int y, int w, int h, int c){ flush_(); rect2(x*W/480, y*H/320, w*W/480, h*H/320, (uint8_t)col_(c)); }
void agpu_text(int x, int y, int sz, const char *s, int c){ flush_(); text2(x*W/480, y*H/320, sz, (const uint8_t *)s, (int)strlen(s), col_(c)); }
void agpu_present(void){
  flush_();
  if(sim){
    FILE *o = fopen(sim, "wb"); alive = 0; if(!o) return;
    fprintf(o, "P6 %d %d 255\n", W, H);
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

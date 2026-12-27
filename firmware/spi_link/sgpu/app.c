/* sgpu: penampil model .obj (cahaya halus + kabut) di Luckfox. Model: berkas .obj di folder .sgpu.
 * HAN/TAR = ganti model, stik = putar/zoom, geser = putar. -hs N, -spihz N, -ppm FILE, -obj FILE. */
#include <string.h>
#include <math.h>
#include <dirent.h>
#include <pthread.h>
#include <semaphore.h>
#include "vtx.h"
#define W VF_W
#define H VF_H
#define MV 20000
#define MT 40000
typedef struct { float x, y, iz, l, z; } P;
static float V[MV][3], N[MV][3]; static int T[MT][3], nv, nt;
static P pv[MV]; static uint16_t dep[W*H], pal[256]; static uint8_t out[2][W*H], *fb;
static char files[32][272]; static int nfile, cur;
static sem_t s_free, s_full; static volatile unsigned sent; static volatile double t_ok;

static void pal_init(void){
  static const float C[2][3] = {{255,160,50},{70,150,220}}, BG[3] = {14,20,40};
  for(int m = 0; m < 2; m++) for(int f = 0; f < 6; f++) for(int l = 0; l < 20; l++){
    float c[3];
    for(int k = 0; k < 3; k++){ c[k] = C[m][k]*(0.18f + 0.82f*l/19.0f); c[k] += (BG[k]-c[k])*f/7.0f; }
    pal[m*120 + f*20 + l] = (uint16_t)((((int)c[0] >> 3) << 11) | (((int)c[1] >> 2) << 5) | ((int)c[2] >> 3));
  }
  pal[240] = (uint16_t)(((14 >> 3) << 11) | ((20 >> 2) << 5) | (40 >> 3)); pal[241] = 0xFFFF;
}
/* normal per titik + pusatkan dan skala ke radius 1.5 */
static void finish(void){
  float lo[3] = {1e30f,1e30f,1e30f}, hi[3] = {-1e30f,-1e30f,-1e30f}, r = 1e-9f;
  for(int i = 0; i < nv; i++) for(int k = 0; k < 3; k++){ if(V[i][k] < lo[k]) lo[k] = V[i][k]; if(V[i][k] > hi[k]) hi[k] = V[i][k]; }
  for(int i = 0; i < nv; i++){
    for(int k = 0; k < 3; k++) V[i][k] -= (lo[k]+hi[k])*0.5f;
    const float d = sqrtf(V[i][0]*V[i][0] + V[i][1]*V[i][1] + V[i][2]*V[i][2]); if(d > r) r = d;
  }
  memset(N, 0, sizeof N);
  for(int i = 0; i < nv; i++) for(int k = 0; k < 3; k++) V[i][k] *= 1.5f/r;
  for(int t = 0; t < nt; t++){
    const float *a = V[T[t][0]], *b = V[T[t][1]], *c = V[T[t][2]];
    const float e[3] = {b[0]-a[0],b[1]-a[1],b[2]-a[2]}, g[3] = {c[0]-a[0],c[1]-a[1],c[2]-a[2]};
    const float n[3] = { e[1]*g[2]-e[2]*g[1], e[2]*g[0]-e[0]*g[2], e[0]*g[1]-e[1]*g[0] };
    for(int j = 0; j < 3; j++) for(int k = 0; k < 3; k++) N[T[t][j]][k] += n[k];
  }
  for(int i = 0; i < nv; i++){
    const float d = sqrtf(N[i][0]*N[i][0] + N[i][1]*N[i][1] + N[i][2]*N[i][2]) + 1e-12f;
    for(int k = 0; k < 3; k++) N[i][k] /= d;
  }
}
/* OBJ: tangan kanan -> z dibalik; urutan muka tetap (a,b,c) menghadap keluar */
static int load(const char *path){
  FILE *f = fopen(path, "r"); if(!f) return -1;
  char line[1024]; nv = nt = 0;
  while(fgets(line, sizeof line, f)){
    if(line[0] == 'v' && line[1] == ' ' && nv < MV){
      if(sscanf(line+2, "%f %f %f", &V[nv][0], &V[nv][1], &V[nv][2]) == 3){ V[nv][2] = -V[nv][2]; nv++; }
    } else if(line[0] == 'f' && line[1] == ' '){
      int id[64], n = 0; char *save = NULL;
      for(char *p = strtok_r(line+2, " \t\r\n", &save); p && n < 64; p = strtok_r(NULL, " \t\r\n", &save)){
        int i = atoi(p); i = i < 0 ? nv + i : i - 1; if(i >= 0 && i < nv) id[n++] = i;
      }
      for(int i = 2; i < n && nt < MT; i++){ T[nt][0] = id[0]; T[nt][1] = id[i]; T[nt][2] = id[i-1]; nt++; }
    }
  }
  fclose(f);
  if(!nt) return -1;
  finish(); printf("model %s: %d titik, %d segitiga\n", path, nv, nt); return 0;
}
static void donut(void){
  nv = nt = 0;
  for(int i = 0; i < 48; i++) for(int j = 0; j < 24; j++){
    const float a = i*6.2831853f/48, b = j*6.2831853f/24, r = 1.0f + 0.42f*cosf(b);
    V[nv][0] = r*cosf(a); V[nv][1] = 0.42f*sinf(b); V[nv][2] = r*sinf(a); nv++;
    const int p = i*24+j, q = i*24+(j+1)%24, s = ((i+1)%48)*24+(j+1)%24, u = ((i+1)%48)*24+j;
    T[nt][0] = p; T[nt][1] = q; T[nt][2] = s; nt++;
    T[nt][0] = p; T[nt][1] = s; T[nt][2] = u; nt++;
  }
  finish();
}
static void next_model(int d){
  for(int k = 0; k < nfile; k++){ cur = (cur + d + nfile) % nfile; if(!load(files[cur])) return; printf("gagal: %s\n", files[cur]); }
  donut();
}
static void scan(void){
  DIR *d = opendir(".sgpu"); if(!d) return;
  struct dirent *e;
  while((e = readdir(d)) && nfile < 32){ const size_t n = strlen(e->d_name); if(n > 4 && !strcasecmp(e->d_name+n-4, ".obj")) snprintf(files[nfile++], sizeof files[0], ".sgpu/%s", e->d_name); }
  closedir(d);
}
/* segitiga Gouraud: depan = searah jarum jam di layar */
static void tri(const P *a, const P *b, const P *c, int mat){
  if(a->z < 0.2f || b->z < 0.2f || c->z < 0.2f) return;
  const float area = (b->x-a->x)*(c->y-a->y) - (c->x-a->x)*(b->y-a->y);
  if(area <= 0.01f) return;
  int fog = (int)(((a->z+b->z+c->z)/3 - 4.5f)*1.3f); fog = fog < 0 ? 0 : fog > 5 ? 5 : fog;
  const int base = mat*120 + fog*20;
  const float ia = 1/area;
  const float zx = ((b->iz-a->iz)*(c->y-a->y) - (c->iz-a->iz)*(b->y-a->y))*ia, zy = ((c->iz-a->iz)*(b->x-a->x) - (b->iz-a->iz)*(c->x-a->x))*ia;
  const float lx = ((b->l-a->l)*(c->y-a->y) - (c->l-a->l)*(b->y-a->y))*ia, ly = ((c->l-a->l)*(b->x-a->x) - (b->l-a->l)*(c->x-a->x))*ia;
  const P *p = a, *q = b, *r = c, *s;
  if(q->y < p->y){ s = p; p = q; q = s; }
  if(r->y < p->y){ s = p; p = r; r = s; }
  if(r->y < q->y){ s = q; q = r; r = s; }
  int y0 = (int)ceilf(p->y-0.5f), y1 = (int)ceilf(r->y-0.5f);
  if(y0 < 0) y0 = 0;
  if(y1 > H) y1 = H;
  for(int y = y0; y < y1; y++){
    const float cy = y+0.5f;
    float l = p->x + (r->x-p->x)*(cy-p->y)/(r->y-p->y);
    float m = cy < q->y ? p->x + (q->x-p->x)*(cy-p->y)/(q->y-p->y) : q->x + (r->x-q->x)*(cy-q->y)/(r->y-q->y);
    if(l > m){ const float k = l; l = m; m = k; }
    int x = (int)ceilf(l-0.5f), xe = (int)ceilf(m-0.5f);
    if(x < 0) x = 0;
    if(xe > W) xe = W;
    if(x >= xe) continue;
    const float dx = x+0.5f-a->x, dy = cy-a->y;
    int32_t z = (int32_t)((a->iz + zx*dx + zy*dy)*12000*65536), li = (int32_t)((a->l + lx*dx + ly*dy)*65536);
    const int32_t dz = (int32_t)(zx*12000*65536), dl = (int32_t)(lx*65536);
    uint16_t *d = dep + y*W; uint8_t *o = fb + y*W;
    for(; x < xe; x++, z += dz, li += dl){
      const uint16_t z16 = (uint16_t)(z >> 16);
      if(z16 > d[x]){ int v = li >> 16; v = v < 0 ? 0 : v > 19 ? 19 : v; d[x] = z16; o[x] = (uint8_t)(base+v); }
    }
  }
}
static float cyw = 1, syw, cpt = 1, spt, camz = 5.5f;
static P proj(float X, float Y, float Z, float light){
  const float x = X*cyw + Z*syw, z0 = -X*syw + Z*cyw, y = Y*cpt - z0*spt, z = Y*spt + z0*cpt + camz;
  const float iz = 1/(z < 0.05f ? 0.05f : z);
  const P p = { W*0.5f + x*260*iz, H*0.5f - y*260*iz, iz, light, z };
  return p;
}
static void draw(unsigned fps){
  memset(fb, 240, W*H); memset(dep, 0, sizeof dep);
  for(int i = 0; i < nv; i++){
    const float *n = N[i];
    const float x = n[0]*cyw + n[2]*syw, z0 = -n[0]*syw + n[2]*cyw, y = n[1]*cpt - z0*spt, z = n[1]*spt + z0*cpt;
    float d = -0.4f*x + 0.6f*y - 0.69f*z; if(d < 0) d = 0;
    pv[i] = proj(V[i][0], V[i][1], V[i][2], 3 + 16*d);
  }
  for(int t = 0; t < nt; t++) tri(&pv[T[t][0]], &pv[T[t][1]], &pv[T[t][2]], 0);
  for(int z = -3; z < 3; z++) for(int x = -3; x < 3; x++){
    const float a = x*0.8f, b = z*0.8f, l = ((x+z)&1) ? 14 : 6;
    const P q[4] = { proj(a,-1.6f,b+0.8f,l), proj(a+0.8f,-1.6f,b+0.8f,l), proj(a+0.8f,-1.6f,b,l), proj(a,-1.6f,b,l) };
    tri(&q[0], &q[1], &q[2], 1); tri(&q[0], &q[2], &q[3], 1);
  }
  static const uint16_t F[10] = { 0x7B6F,0x2C97,0x73E7,0x73CF,0x5BC9,0x79CF,0x79EF,0x7249,0x7BEF,0x7BCF };
  char s[12]; snprintf(s, sizeof s, "%u", fps);
  for(int k = 0; s[k]; k++) for(int i = 0; i < 15; i++) if(F[s[k]-'0'] & (0x4000 >> i))
    for(int y = 0; y < 3; y++) memset(fb + (4 + i/3*3 + y)*W + 4 + k*12 + i%3*3, 241, 3);
}
static void *tx_thread(void *a){
  (void)a;
  for(int s = 0;; s ^= 1){ sem_wait(&s_full); if(!vtx_send(out[s], pal)){ sent++; t_ok = now_s(); } else usleep(20000); sem_post(&s_free); }
  return NULL;
}
int main(int argc, char **argv){
  uint32_t hz = 40000000; int gpio = 54; const char *ppm = NULL, *obj = NULL;
  for(int i = 1; i+1 < argc; i++){
    if(!strcmp(argv[i], "-hs")) gpio = atoi(argv[i+1]);
    else if(!strcmp(argv[i], "-spihz")) hz = (uint32_t)strtoul(argv[i+1], NULL, 0);
    else if(!strcmp(argv[i], "-ppm")) ppm = argv[i+1];
    else if(!strcmp(argv[i], "-obj")) obj = argv[i+1];
  }
  pal_init(); scan();
  if(!obj || load(obj)){ cur = -1; if(nfile) next_model(1); else donut(); }
  float yaw = 0.3f, pitch = -0.45f; fb = out[0];
  cyw = cosf(yaw); syw = sinf(yaw); cpt = cosf(pitch); spt = sinf(pitch);
  if(ppm){
    const double a = now_s(); for(int i = 0; i < 100; i++) draw(30);
    printf("%.2f ms\n", (now_s()-a)*10);
    FILE *o = fopen(ppm, "wb"); if(!o) return 1;
    fprintf(o, "P6 %d %d 255\n", W, H);
    for(int i = 0; i < W*H; i++){ const uint16_t c = pal[fb[i]]; const unsigned char p[3] = { (unsigned char)((c>>11)*255/31), (unsigned char)(((c>>5)&63)*255/63), (unsigned char)((c&31)*255/31) }; fwrite(p, 1, 3, o); }
    fclose(o); return 0;
  }
  if(vtx_open("/dev/spidev0.0", hz, gpio) < 0) return 1;
  sem_init(&s_free, 0, 2); sem_init(&s_full, 0, 0);
  pthread_t th; if(pthread_create(&th, NULL, tx_thread, NULL)) return 1;
  double last = now_s(), rep = last; t_ok = last; unsigned sent0 = 0, fps = 0; uint16_t prev = 0;
  for(int s = 0;; s ^= 1){
    sem_wait(&s_free);
    const double now = now_s(); float dt = (float)(now-last); last = now; if(dt > 0.1f) dt = 0.1f;
    const uint16_t b = vtx_buttons, rise = b & ~prev; prev = b;
    if(b & BTN_QUIT) return 0;
    if(now - t_ok > 8) return 1;
    if(nfile > 1 && (rise & BTN_FIRE)) next_model(1);
    if(nfile > 1 && (rise & BTN_USE)) next_model(-1);
    yaw += __atomic_exchange_n(&vtx_mouse_acc, 0, __ATOMIC_RELAXED)*0.008f + 0.3f*dt;
    pitch += __atomic_exchange_n(&vtx_mouse_y_acc, 0, __ATOMIC_RELAXED)*0.006f;
    if(b & (BTN_LEFT|BTN_SLEFT)) yaw -= 1.8f*dt;
    if(b & (BTN_RIGHT|BTN_SRIGHT)) yaw += 1.8f*dt;
    if(b & BTN_UP) camz -= 3*dt;
    if(b & BTN_DOWN) camz += 3*dt;
    camz = camz < 4 ? 4 : camz > 10 ? 10 : camz;
    pitch = pitch < -1.1f ? -1.1f : pitch > 0.2f ? 0.2f : pitch;
    cyw = cosf(yaw); syw = sinf(yaw); cpt = cosf(pitch); spt = sinf(pitch);
    fb = out[s]; draw(fps);
    sem_post(&s_full);
    if(now - rep >= 2){ const unsigned n = sent; fps = (unsigned)((n-sent0)/(now-rep) + 0.5); sent0 = n; rep = now; printf("sgpu: %u fps, %d segitiga\n", fps, nt); fflush(stdout); }
  }
}

#pragma once
// AGPU_API_V1: GPU untuk S3. Luckfox (program agpu) tidak tahu apa-apa soal game; semua dikirim dari sini.
//   gpuColor(bahan, r,g,b)                       bahan 0..10
//   gpuMesh(id, titik, nTitik, segitiga, nSeg)    id 0..15, maks 128 titik / 200 segitiga. Titik int16 = satuan * 256. Segitiga = {a,b,c,bahan}
//   tiap frame: gpuBegin(); gpuDraw(...); gpuNumber(...); gpuSubmit(payload);
// Data mesh dikirim bergiliran (satu per paket) terus-menerus, jadi paket hilang atau agpu restart pulih sendiri.
#include <math.h>
#include <string.h>
#include "vframe.h"
#define GPU_MESHES 32      // AGPU_V2
#define GPU_DRAWS  160
#define GPU_2D     384     // byte untuk kotak + teks
#define GPU_TEXTS  8
struct GpuMesh { const int16_t* v; const uint8_t* t; uint8_t nv, nt; };
static EXT_RAM_BSS_ATTR GpuMesh gpuM[GPU_MESHES];
static EXT_RAM_BSS_ATTR uint8_t gpuCol[11][3], gpuD[GPU_DRAWS * 12], gpuT[GPU_TEXTS * 7];
static int gpuND, gpuNT, gpuNext;
static EXT_RAM_BSS_ATTR uint8_t gpu2[GPU_2D]; static int gpu2Len, gpu2N;
enum { GPU_FLAT = 0, GPU_GLOW = 1, GPU_TOON = 2, GPU_SMOOTH = 3 };   // shader per objek
#define GPU_WHITE 11
#define GPU_BG    12
#define GPU_TEXS  4                          // AGPU_V3
#define GPU_TEX(n) (((n) + 1) << 4)          // gabungkan dengan shader: GPU_TOON | GPU_TEX(0)
static const uint8_t* gpuTx[GPU_TEXS]; static int gpuTxNext; static uint8_t gpuTick;
// px = 32x32 = 1024 byte, tiap byte nomor bahan 0..10. Array harus tetap hidup selama game jalan.
static void gpuTexture(int id, const uint8_t* px){ if(id >= 0 && id < GPU_TEXS) gpuTx[id] = px; }
static bool gpuSS = false;
static uint8_t gpuFlags; static float gpuPitch = -0.3f, gpuDist = 5.5f;

// Game yang sedang jalan: isi gpuFrameFn. Dipanggil tiap paket INPUT, harus mengembalikan gpuSubmit(payload).
typedef uint16_t (*GpuFrameFn)(uint8_t* payload, uint16_t buttons);
static GpuFrameFn gpuFrameFn = nullptr;
// Panggil sebelum mendaftarkan aset game baru, supaya sisa game lama tidak terbawa.
static void gpuReset(){
  memset(gpuM, 0, sizeof gpuM); memset(gpuCol, 0, sizeof gpuCol);
  gpuND = 0; gpuNT = 0; gpuNext = 0; gpu2Len = 0; gpu2N = 0; gpuFlags = 0; memset(gpuTx, 0, sizeof gpuTx); gpuTxNext = 0; gpuTick = 0; gpuPitch = -0.3f; gpuDist = 5.5f; gpuFrameFn = nullptr; gpuSS = false;
}
// Supersampling 2x: tepi lebih halus, render lebih berat.
static void gpuAA(bool on){ gpuSS = on; }
// API independen: app mana pun cukup gpuReset(), daftar mesh/warna, lalu gpuStart(frame).
bool gpuAvailable();      // Luckfox hidup dan agpu terpasang
bool gpuHostStart();      // dipakai gpuStart
void gpuStop();           // keluar dari layar GPU
static inline bool gpuStart(GpuFrameFn fn){ gpuFrameFn = fn; return gpuHostStart(); }
static void gpuColor(int m, uint8_t r, uint8_t g, uint8_t b){ if(m >= 0 && m < 11){ gpuCol[m][0] = r; gpuCol[m][1] = g; gpuCol[m][2] = b; } }
static void gpuMesh(int id, const int16_t* v, int nv, const uint8_t* t, int nt){
  if(id >= 0 && id < GPU_MESHES && nv > 0 && nv <= 128 && t && v && nt > 0 && nt <= 200) gpuM[id] = { v, t, (uint8_t)nv, (uint8_t)nt };
}
static void gpuCamera(float pitch, float dist){ gpuPitch = pitch; gpuDist = dist; }
static void gpuBegin(){ gpuND = 0; gpuNT = 0; gpuFlags = 0; gpu2Len = 0; gpu2N = 0; }
static uint8_t gpuAng(float a){ return (uint8_t)(int8_t)lroundf(remainderf(a, 6.2831853f) * 40); }
static void gpuDraw(int id, float x, float y, float z, float yaw = 0, float pitch = 0, float roll = 0, float scale = 1, int shader = GPU_FLAT){
  if(gpuND >= GPU_DRAWS) return;
  uint8_t* p = gpuD + gpuND++ * 12;
  p[0] = (uint8_t)id; p[1] = (uint8_t)fminf(255, scale * 64);
  sl_put16(p + 2, (uint16_t)(int16_t)(x * 256)); sl_put16(p + 4, (uint16_t)(int16_t)(y * 256)); sl_put16(p + 6, (uint16_t)(int16_t)(z * 256));
  p[8] = gpuAng(yaw); p[9] = gpuAng(pitch); p[10] = gpuAng(roll); p[11] = (uint8_t)shader;
}
static void gpuNumber(int x, int y, int size, uint16_t value){
  if(gpuNT >= GPU_TEXTS) return;
  uint8_t* p = gpuT + gpuNT++ * 7;
  sl_put16(p, (uint16_t)x); sl_put16(p + 2, (uint16_t)y); p[4] = (uint8_t)size; sl_put16(p + 5, value);
}
static void gpuBorder(){ gpuFlags |= 1; }
// 2D di atas 3D, koordinat 480x320. warna = bahan 0..10, GPU_WHITE, atau GPU_BG.
static void gpuRect(int x, int y, int w, int h, int warna){
  if(gpu2Len + 10 > GPU_2D || gpu2N >= 255) return;
  uint8_t* p = gpu2 + gpu2Len; p[0] = 0; p[1] = (uint8_t)warna;
  sl_put16(p + 2, (uint16_t)x); sl_put16(p + 4, (uint16_t)y); sl_put16(p + 6, (uint16_t)w); sl_put16(p + 8, (uint16_t)h);
  gpu2Len += 10; gpu2N++;
}
static void gpuText(int x, int y, int size, const char* s, int warna = GPU_WHITE){   // A-Z, 0-9, spasi
  const int n = (int)strnlen(s, 40);
  if(gpu2Len + 8 + n > GPU_2D || gpu2N >= 255) return;
  uint8_t* p = gpu2 + gpu2Len; p[0] = 1; p[1] = (uint8_t)warna;
  sl_put16(p + 2, (uint16_t)x); sl_put16(p + 4, (uint16_t)y); p[6] = (uint8_t)size; p[7] = (uint8_t)n;
  memcpy(p + 8, s, n); gpu2Len += 8 + n; gpu2N++;
}
// Tulis perintah mulai byte 26 paket INPUT. Mengembalikan panjang payload total.
static uint16_t gpuSubmit(uint8_t* payload){
  uint8_t* p = payload + 26;
  p[0] = 'A'; p[1] = 'G'; p[2] = (uint8_t)gpuND; p[3] = (uint8_t)gpuNT; p[4] = gpuFlags | (gpuSS ? 2 : 0);
  p[5] = gpuAng(gpuPitch); p[6] = (uint8_t)(gpuDist * 16); p[7] = 0xFF;
  memcpy(p + 8, gpuCol, sizeof gpuCol);
  uint8_t* o = p + 8 + sizeof gpuCol;
  int tx = -1;   // tiap paket ke-4 membawa satu tekstur, bukan mesh
  if(++gpuTick % 4 == 0) for(int k = 0; k < GPU_TEXS; k++){ const int i = (gpuTxNext + k) % GPU_TEXS; if(gpuTx[i]){ tx = i; gpuTxNext = i + 1; break; } }
  for(int k = 0; k < GPU_MESHES && tx < 0; k++){
    const int id = (gpuNext + k) % GPU_MESHES;
    const GpuMesh& m = gpuM[id];
    if(!m.nv) continue;
    p[7] = (uint8_t)id; *o++ = m.nv; *o++ = m.nt;
    for(int i = 0; i < m.nv * 3; i++, o += 2) sl_put16(o, (uint16_t)m.v[i]);
    memcpy(o, m.t, m.nt * 4); o += m.nt * 4;
    gpuNext = id + 1; break;
  }
  memcpy(o, gpuD, gpuND * 12); o += gpuND * 12;
  memcpy(o, gpuT, gpuNT * 7); o += gpuNT * 7;
  if(tx >= 0){ *o++ = 'T'; *o++ = (uint8_t)tx; for(int i = 0; i < 1024; i += 2) *o++ = (uint8_t)((gpuTx[tx][i] & 15) | (gpuTx[tx][i+1] << 4)); }
  *o++ = 'X'; *o++ = (uint8_t)gpu2N; memcpy(o, gpu2, gpu2Len); o += gpu2Len;
  return (uint16_t)(o - payload);
}

#pragma once
// AGPU_API_V1: GPU untuk S3. Luckfox (program agpu) tidak tahu apa-apa soal game; semua dikirim dari sini.
//   gpuColor(bahan, r,g,b)                       bahan 0..10
//   gpuMesh(id, titik, nTitik, segitiga, nSeg)    id 0..15, maks 128 titik / 200 segitiga. Titik int16 = satuan * 256. Segitiga = {a,b,c,bahan}
//   tiap frame: gpuBegin(); gpuDraw(...); gpuNumber(...); gpuSubmit(payload);
// Data mesh dikirim bergiliran (satu per paket) terus-menerus, jadi paket hilang atau agpu restart pulih sendiri.
#include <math.h>
#include <string.h>
#include "vframe.h"
#define GPU_MESHES 16
#define GPU_DRAWS  96
#define GPU_TEXTS  8
struct GpuMesh { const int16_t* v; const uint8_t* t; uint8_t nv, nt; };
static GpuMesh gpuM[GPU_MESHES];
static uint8_t gpuCol[11][3], gpuD[GPU_DRAWS * 12], gpuT[GPU_TEXTS * 7];
static int gpuND, gpuNT, gpuNext;
static bool gpuSS = false;
static uint8_t gpuFlags; static float gpuPitch = -0.3f, gpuDist = 5.5f;

// Game yang sedang jalan: isi gpuFrameFn. Dipanggil tiap paket INPUT, harus mengembalikan gpuSubmit(payload).
typedef uint16_t (*GpuFrameFn)(uint8_t* payload, uint16_t buttons);
static GpuFrameFn gpuFrameFn = nullptr;
// Panggil sebelum mendaftarkan aset game baru, supaya sisa game lama tidak terbawa.
static void gpuReset(){
  memset(gpuM, 0, sizeof gpuM); memset(gpuCol, 0, sizeof gpuCol);
  gpuND = 0; gpuNT = 0; gpuNext = 0; gpuFlags = 0; gpuPitch = -0.3f; gpuDist = 5.5f; gpuFrameFn = nullptr; gpuSS = false;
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
  if(id >= 0 && id < GPU_MESHES && nv > 0 && nv <= 128 && nt > 0 && nt <= 200) gpuM[id] = { v, t, (uint8_t)nv, (uint8_t)nt };
}
static void gpuCamera(float pitch, float dist){ gpuPitch = pitch; gpuDist = dist; }
static void gpuBegin(){ gpuND = 0; gpuNT = 0; gpuFlags = 0; }
static uint8_t gpuAng(float a){ return (uint8_t)(int8_t)lroundf(remainderf(a, 6.2831853f) * 40); }
static void gpuDraw(int id, float x, float y, float z, float yaw = 0, float pitch = 0, float roll = 0, float scale = 1){
  if(gpuND >= GPU_DRAWS) return;
  uint8_t* p = gpuD + gpuND++ * 12;
  p[0] = (uint8_t)id; p[1] = (uint8_t)fminf(255, scale * 64);
  sl_put16(p + 2, (uint16_t)(int16_t)(x * 256)); sl_put16(p + 4, (uint16_t)(int16_t)(y * 256)); sl_put16(p + 6, (uint16_t)(int16_t)(z * 256));
  p[8] = gpuAng(yaw); p[9] = gpuAng(pitch); p[10] = gpuAng(roll); p[11] = 0;
}
static void gpuNumber(int x, int y, int size, uint16_t value){
  if(gpuNT >= GPU_TEXTS) return;
  uint8_t* p = gpuT + gpuNT++ * 7;
  sl_put16(p, (uint16_t)x); sl_put16(p + 2, (uint16_t)y); p[4] = (uint8_t)size; sl_put16(p + 5, value);
}
static void gpuBorder(){ gpuFlags |= 1; }
// Tulis perintah mulai byte 26 paket INPUT. Mengembalikan panjang payload total.
static uint16_t gpuSubmit(uint8_t* payload){
  uint8_t* p = payload + 26;
  p[0] = 'A'; p[1] = 'G'; p[2] = (uint8_t)gpuND; p[3] = (uint8_t)gpuNT; p[4] = gpuFlags | (gpuSS ? 2 : 0);
  p[5] = gpuAng(gpuPitch); p[6] = (uint8_t)(gpuDist * 16); p[7] = 0xFF;
  memcpy(p + 8, gpuCol, sizeof gpuCol);
  uint8_t* o = p + 8 + sizeof gpuCol;
  for(int k = 0; k < GPU_MESHES; k++){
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
  return (uint16_t)(o - payload);
}

#pragma once
// AGPU_GAME_V1: logika game "Hindari Batu" jalan di S3; Luckfox (agpu) cuma menggambar.
// Menggambar lewat API agpu_s3.h; bentuk dan warna semuanya didefinisikan di sini.
#include <math.h>
#include "agpu_s3.h"
#define AG_ROCKS 10
static struct { float x, y, z, a; } agRock[AG_ROCKS];
static float agX, agY, agRoll, agSpd, agDist;
static uint16_t agScore, agBest;
static uint32_t agLast, agDeadAt;

static void agAssets();
static float agRnd(float lo, float hi){ return lo + (hi - lo) * (esp_random() % 1000) / 999.0f; }
static void agSpawn(int i, float z){ agRock[i].x = agRnd(-1.9f, 1.9f); agRock[i].y = agRnd(-1.0f, 0.6f); agRock[i].z = z; agRock[i].a = agRnd(0, 6.28f); }
static void agReset(){
  agAssets();
  agX = 0; agY = -0.3f; agRoll = 0; agSpd = 4.0f; agDist = 0; agScore = 0; agDeadAt = 0; agLast = millis();
  for(int i = 0; i < AG_ROCKS; i++) agSpawn(i, 6.0f + i * 1.4f);
}
static void agStep(uint16_t btn){
  const uint32_t now = millis();
  float dt = (now - agLast) / 1000.0f;
  if(dt <= 0) return;
  agLast = now; if(dt > 0.05f) dt = 0.05f;
  if(agDeadAt){ if(now - agDeadAt > 2500) agReset(); return; }
  const int h = ((btn & (BTN_RIGHT | BTN_SRIGHT)) ? 1 : 0) - ((btn & (BTN_LEFT | BTN_SLEFT)) ? 1 : 0);
  const int v = ((btn & BTN_UP) ? 1 : 0) - ((btn & BTN_DOWN) ? 1 : 0);
  agX = constrain(agX + h * 2.8f * dt, -1.8f, 1.8f);
  agY = constrain(agY + v * 2.0f * dt, -1.0f, 0.6f);
  agRoll += (-h * 0.6f - agRoll) * fminf(1.0f, 10 * dt);
  agSpd = fminf(9.0f, agSpd + 0.12f * dt);
  agDist += agSpd * dt;
  for(int i = 0; i < AG_ROCKS; i++){
    agRock[i].z -= agSpd * dt; agRock[i].a += 1.5f * dt;
    if(fabsf(agRock[i].z + 1.0f) < 0.4f && fabsf(agRock[i].x - agX) < 0.55f && fabsf(agRock[i].y - agY) < 0.4f){
      agDeadAt = now ? now : 1; if(agScore > agBest) agBest = agScore; return;
    }
    if(agRock[i].z < -2.2f){ agSpawn(i, agRock[i].z + AG_ROCKS * 1.4f); agScore++; }
  }
}
#define AG_U(f) (int16_t)((f) * 256)
static void agAssets(){
  static const int16_t shipV[] = { AG_U(0),AG_U(0),AG_U(0.55), AG_U(-0.5),AG_U(-0.05),AG_U(-0.3), AG_U(0.5),AG_U(-0.05),AG_U(-0.3), AG_U(0),AG_U(0.2),AG_U(-0.25), AG_U(0),AG_U(-0.1),AG_U(-0.25) };
  static const uint8_t shipT[] = { 0,1,3,0, 0,3,2,3, 0,4,1,0, 0,2,4,0, 1,4,3,0, 3,4,2,0 };
  static const int16_t rockV[] = { AG_U(0.36),0,0, AG_U(-0.33),0,0, 0,AG_U(0.3),0, 0,AG_U(-0.28),0, 0,0,AG_U(0.34), 0,0,AG_U(-0.31) };
  static const uint8_t rockT[] = { 0,2,4,1, 4,2,1,1, 1,2,5,1, 5,2,0,1, 4,3,0,1, 1,3,4,1, 5,3,1,1, 0,3,5,1 };
  static const int16_t lineV[] = { AG_U(-0.06),0,AG_U(0.6), AG_U(0.06),0,AG_U(0.6), AG_U(0.06),0,AG_U(-0.6), AG_U(-0.06),0,AG_U(-0.6) };
  static const uint8_t lineT[] = { 0,1,2,2, 0,2,3,2 };
  gpuMesh(0, shipV, 5, shipT, 6); gpuMesh(1, rockV, 6, rockT, 8); gpuMesh(2, lineV, 4, lineT, 2);
  static uint8_t rockTx[1024];
  for(int i = 0; i < 1024; i++){ const uint32_t h = (uint32_t)(i/32/4*7919 + i%32/4*104729) * 2654435761u; rockTx[i] = (h >> 28) < 5 ? 4 : (h >> 28) < 13 ? 1 : 5; }
  gpuTexture(0, rockTx); gpuColor(4, 100,82,70); gpuColor(5, 205,190,170);
  gpuColor(0, 255,165,38); gpuColor(1, 158,140,128); gpuColor(2, 64,153,255); gpuColor(3, 128,255,255);
}
// Mengembalikan panjang payload total (mulai dari byte 0 paket INPUT).
#undef AG_U
static uint16_t agPack(uint8_t* payload, uint16_t btn){
  agStep(btn);
  gpuBegin();
  if(!agDeadAt) gpuDraw(0, agX, agY, -1.0f, 0, 0, agRoll); else gpuBorder();
  for(int i = 0; i < AG_ROCKS; i++) gpuDraw(1, agRock[i].x, agRock[i].y, agRock[i].z, agRock[i].a, 0, agRock[i].a * 0.7f, 1, GPU_TOON | GPU_TEX(0));
  for(int i = 0; i < 4; i++) gpuDraw(2, 0, -1.6f, 12.0f - fmodf(agDist + i * 3.5f, 14.0f), 0, 0, 0, 1, GPU_GLOW);
  gpuNumber(228, 10, 6, agScore); gpuNumber(234, 46, 3, agBest);
  if(agDeadAt){ gpuRect(120, 130, 240, 60, GPU_BG); gpuText(136, 145, 6, "GAME OVER"); }
  return gpuSubmit(payload);
}

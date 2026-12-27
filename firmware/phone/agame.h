#pragma once
// AGPU_GAME_V1: logika game "Hindari Batu" jalan di S3; Luckfox (agpu) cuma menggambar.
// Scene ditempel di paket INPUT mulai byte 26: 'A' '3' n flags skor(u16) terbaik(u16) + n x {tipe,yaw,roll,pitch, x,y,z (i16, /256)}
#include <math.h>
#include "vframe.h"
#define AG_ROCKS 10
static bool sgGame = false;
static struct { float x, y, z, a; } agRock[AG_ROCKS];
static float agX, agY, agRoll, agSpd, agDist;
static uint16_t agScore, agBest;
static uint32_t agLast, agDeadAt;

static float agRnd(float lo, float hi){ return lo + (hi - lo) * (esp_random() % 1000) / 999.0f; }
static void agSpawn(int i, float z){ agRock[i].x = agRnd(-1.9f, 1.9f); agRock[i].y = agRnd(-1.0f, 0.6f); agRock[i].z = z; agRock[i].a = agRnd(0, 6.28f); }
static void agReset(){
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
static void agObj(uint8_t* p, uint8_t type, float yaw, float roll, float pitch, float x, float y, float z){
  p[0] = type;
  p[1] = (uint8_t)(int8_t)lroundf(remainderf(yaw, 6.2831853f) * 40);
  p[2] = (uint8_t)(int8_t)lroundf(remainderf(roll, 6.2831853f) * 40);
  p[3] = (uint8_t)(int8_t)lroundf(remainderf(pitch, 6.2831853f) * 40);
  sl_put16(p + 4, (uint16_t)(int16_t)(x * 256)); sl_put16(p + 6, (uint16_t)(int16_t)(y * 256)); sl_put16(p + 8, (uint16_t)(int16_t)(z * 256));
}
// Mengembalikan panjang payload total (mulai dari byte 0 paket INPUT).
static uint16_t agPack(uint8_t* payload, uint16_t btn){
  agStep(btn);
  uint8_t* p = payload + 26;
  int n = 0; uint8_t* o = p + 8;
  if(!agDeadAt){ agObj(o, 0, 0, agRoll, 0, agX, agY, -1.0f); o += 10; n++; }
  for(int i = 0; i < AG_ROCKS; i++){ agObj(o, 1, agRock[i].a, agRock[i].a * 0.7f, 0, agRock[i].x, agRock[i].y, agRock[i].z); o += 10; n++; }
  for(int i = 0; i < 4; i++){ float z = 12.0f - fmodf(agDist + i * 3.5f, 14.0f); agObj(o, 2, 0, 0, 0, 0, -1.6f, z); o += 10; n++; }   // garis lantai
  p[0] = 'A'; p[1] = '3'; p[2] = (uint8_t)n; p[3] = agDeadAt ? 1 : 0; sl_put16(p + 4, agScore); sl_put16(p + 6, agBest);
  return (uint16_t)(26 + 8 + n * 10);
}

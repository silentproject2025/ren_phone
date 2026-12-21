// g++ -std=c++17 -Wall -I../../firmware/phone test_smooth.cpp -o t && ./t
#include <cassert>
#include <cmath>
#include <cstdio>
#include "smooth_core.h"
int main() {
  RpVelHist h;
  // gerak rata 1 px/ms, loop 2 ms
  h.reset(1000);
  uint32_t t = 1000;
  for (int i = 0; i < 100; i++) { t += 2; h.add(t, 2.0f); }
  assert(std::fabs(h.velocity(t) - 1.0f) < 0.01f);
  // sentuhan hanya berubah tiap 10 ms: tetap ~1 px/ms
  h.reset(1000); t = 1000;
  for (int i = 1; i <= 200; i++) { t += 1; h.add(t, (i % 10 == 0) ? 10.0f : 0.0f); }
  assert(std::fabs(h.velocity(t) - 1.0f) < 0.2f);
  // jari diam 120 ms sebelum lepas -> 0
  for (int i = 0; i < 60; i++) { t += 2; h.add(t, 0.0f); }
  assert(std::fabs(h.velocity(t)) < 0.01f);
  // belum ada sampel
  h.reset(5); assert(h.velocity(5) == 0.0f);
  // millis() melewati batas 32 bit
  h.reset(0xFFFFFFF0u); t = 0xFFFFFFF0u;
  for (int i = 0; i < 40; i++) { t += 4; h.add(t, -4.0f); }
  assert(std::fabs(h.velocity(t) + 1.0f) < 0.01f);

  RpPacer p;
  assert(p.feed(10000) == 16000);
  assert(p.feed(45000) == 16000);          // satu lonjakan diabaikan
  assert(p.feed(10000) == 16000);
  p.feed(28000); assert(p.feed(28000) == 33000);
  for (int i = 0; i < 39; i++) assert(p.feed(12000) == 33000);
  assert(p.feed(12000) == 25000);
  p.reset(); p.feed(90000); assert(p.feed(90000) == 50000);
  puts("OK");
}

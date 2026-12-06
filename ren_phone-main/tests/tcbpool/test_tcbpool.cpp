// Tes PC tcbpool.h (TCB_DYN_V1): alokasi, pakai ulang, pelepasan setelah jeda, gagal-alokasi. Jalankan ./run.sh
#include <assert.h>
#include <stdio.h>
static unsigned long g_ms = 1000;
static unsigned long millis() { return g_ms; }
int g_createCalls = 0, g_failAlloc = 0;
#include "tcbpool.h"
#define CHECK(c) do { if(!(c)) { printf("GAGAL baris %d: %s\n", __LINE__, #c); return 1; } } while(0)
static StaticTask_t* tA = nullptr; static StaticTask_t* tB = nullptr;
static void fn(void*) {}
static void tick(unsigned long ms) { g_ms += ms; rpTcbReap(); }
int main() {
  StackType_t stk[8];
  // 1. alokasi lewat wrapper; handle == alamat TCB; sejajar 8 B
  TaskHandle_t h = rpCreateStaticPinned(fn, "a", 8, nullptr, 1, stk, &tA, 1);
  CHECK(h && tA && h == (TaskHandle_t)tA && ((uintptr_t)tA % 8) == 0);
  // 2. task hidup tidak boleh dilepas
  for (int i = 0; i < 10; i++) tick(1000);
  CHECK(tA != nullptr && rpTcbFreeN == 0);
  // 3. task selesai: belum boleh dilepas sebelum jeda; setelah jeda dilepas & slot di-nol-kan
  *(char*)tA = 2;
  tick(1000);                        // terlihat mati pertama kali -> mulai jeda
  CHECK(tA != nullptr);
  tick(1000);                        // jeda >= 500 ms terlewati
  CHECK(tA == nullptr && rpTcbFreeN == 1 && rpTcbHead == nullptr);
  // 4. buat ulang setelah dilepas -> alokasi baru
  h = rpCreateStaticPinned(fn, "a", 8, nullptr, 1, stk, &tA, 1);
  CHECK(h && tA && rpTcbAllocN == 2);
  // 5. pakai ulang saat sedang masa jeda: tidak boleh dilepas
  *(char*)tA = 2; tick(1000);        // tandai mati
  StaticTask_t* before = tA;
  h = rpCreateStaticPinned(fn, "a", 8, nullptr, 1, stk, &tA, 1);   // dibuat ulang sebelum jeda habis
  CHECK(tA == before && rpTcbAllocN == 2);
  for (int i = 0; i < 5; i++) tick(1000);
  CHECK(tA == before && rpTcbFreeN == 1);                          // hidup lagi -> aman
  // 6. dua slot independen
  h = rpCreateStaticPinned(fn, "b", 8, nullptr, 1, stk, &tB, 0);
  CHECK(h && tB && tB != tA);
  *(char*)tA = 2; tick(1000); tick(1000);
  CHECK(tA == nullptr && tB != nullptr && rpTcbFreeN == 2);
  // 7. TCB yg dialokasi tapi task tak pernah dibuat (mis. stack gagal) -> terlepas juga
  StaticTask_t* tC = nullptr; StaticTask_t* got = rpTcbGet(&tC);
  CHECK(got && tC);
  tick(1000); tick(1000);
  CHECK(tC == nullptr);
  // 8. RAM internal habis -> NULL, tanpa crash, tanpa menyentuh slot
  g_failAlloc = 1; StaticTask_t* tD = nullptr;
  int before_calls = g_createCalls;
  CHECK(rpCreateStaticPinned(fn, "d", 8, nullptr, 1, stk, &tD, 0) == NULL && tD == nullptr && g_createCalls == before_calls);
  g_failAlloc = 0;
  // 9. wrap millis (deadSince tidak boleh 0)
  g_ms = 0xFFFFFFF0u; *(char*)tB = 2; rpTcbReap();
  g_ms += 2000; rpTcbReap(); g_ms += 2000; rpTcbReap();
  CHECK(tB == nullptr);
  CHECK(rpTcbHead == nullptr);
  printf("SEMUA LULUS (alloc=%u free=%u)\n", rpTcbAllocN, rpTcbFreeN);
  return 0;
}

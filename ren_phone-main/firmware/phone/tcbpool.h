// tcbpool.h -- TCB_DYN_V1: TCB task (StaticTask_t, 352 B) dialokasi saat task dibuat, bukan static permanen.
// Dulu tiap `static StaticTask_t xxxTCB;` memakan 352 B RAM internal SELAMANYA walau task-nya jarang jalan
// (31 buah ~ 10,9 KB). Sekarang: `&xxxTCB` -> RP_TCB(xxxTCB) dan slot-nya cuma pointer 4 B.
// TCB WAJIB di RAM internal (stack boleh PSRAM, TCB tidak).
//
// Alur: RP_TCB(slot) -> kalau slot kosong, alokasi blok internal (header 16 B + TCB) dan catat di daftar.
//       Handle task statis == alamat TCB-nya, jadi rpTcbReap() cukup cek eTaskGetState(tcb) == eDeleted.
// Pelepasan: rpTcbReap() (dipanggil dari loop()) membebaskan blok yg SUDAH eDeleted >= RP_TCB_GRACE_MS.
//   Jeda itu perlu: idle task masih menyentuh TCB sebentar setelah vTaskDelete (TLS cleanup callback).
// Aman bila task dibuat ulang: slot yg masih ada dipakai ulang (xTaskCreateStatic menge-nol TCB sendiri).
// Task yg berjalan terus-menerus (mis. wakeword) tidak dilepas -> hemat 0 B tapi juga tidak rugi (+4 B slot, 16 B header).
#pragma once
#include <stdint.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"

#ifndef RP_TCB_GRACE_MS
#define RP_TCB_GRACE_MS 500
#endif

struct RpTcbBlk {                  // 16 B di ESP32 (pointer 32-bit); kelipatan 4/8 -> TCB tetap sejajar
  RpTcbBlk*       next;
  StaticTask_t**  slot;            // pemilik: diisi nullptr saat blok dilepas
  uint32_t        deadSince;       // millis() saat pertama kali terlihat eDeleted (0 = belum)
  uint32_t        pad;
};
static_assert(sizeof(RpTcbBlk) % 4 == 0, "header RpTcbBlk harus kelipatan 4 B supaya TCB sejajar");
static RpTcbBlk*  rpTcbHead = nullptr;
static portMUX_TYPE rpTcbMux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t   rpTcbAllocN = 0, rpTcbFreeN = 0;

static inline StaticTask_t* rpTcbGet(StaticTask_t** slot) {
  taskENTER_CRITICAL(&rpTcbMux);
  if (*slot) {                                         // dipakai ulang: batalkan penandaan "mati"
    RpTcbBlk* b = (RpTcbBlk*)((uint8_t*)*slot - sizeof(RpTcbBlk));
    b->deadSince = 0;
    StaticTask_t* t = *slot;
    taskEXIT_CRITICAL(&rpTcbMux);
    return t;
  }
  taskEXIT_CRITICAL(&rpTcbMux);
  RpTcbBlk* b = (RpTcbBlk*)heap_caps_malloc(sizeof(RpTcbBlk) + sizeof(StaticTask_t),
                                            MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!b) return nullptr;                              // RAM internal habis: pemanggil harus siap gagal
  memset(b, 0, sizeof(RpTcbBlk) + sizeof(StaticTask_t));
  b->slot = slot;
  taskENTER_CRITICAL(&rpTcbMux);
  if (*slot) {                                         // task lain keburu mengisi slot yg sama: pakai miliknya
    StaticTask_t* t = *slot;
    ((RpTcbBlk*)((uint8_t*)t - sizeof(RpTcbBlk)))->deadSince = 0;
    taskEXIT_CRITICAL(&rpTcbMux);
    heap_caps_free(b);
    return t;
  }
  *slot = (StaticTask_t*)((uint8_t*)b + sizeof(RpTcbBlk));
  b->next = rpTcbHead; rpTcbHead = b; rpTcbAllocN++;
  StaticTask_t* t = *slot;
  taskEXIT_CRITICAL(&rpTcbMux);
  return t;
}
#define RP_TCB(slot) rpTcbGet(&(slot))

// Panggil berkala (loop()). Murah: hanya menelusuri daftar blok yg hidup.
static inline void rpTcbReap() {
  static uint32_t lastMs = 0;
  uint32_t now = millis();
  if ((uint32_t)(now - lastMs) < 1000) return;
  lastMs = now;
  RpTcbBlk* dead = nullptr;
  taskENTER_CRITICAL(&rpTcbMux);
  RpTcbBlk** pp = &rpTcbHead;
  while (*pp) {
    RpTcbBlk* b = *pp;
    StaticTask_t* t = (StaticTask_t*)((uint8_t*)b + sizeof(RpTcbBlk));
    bool gone = (eTaskGetState((TaskHandle_t)t) == eDeleted);
    if (!gone) { b->deadSince = 0; pp = &b->next; continue; }
    if (b->deadSince == 0) { b->deadSince = now ? now : 1; pp = &b->next; continue; }
    if ((uint32_t)(now - b->deadSince) < RP_TCB_GRACE_MS) { pp = &b->next; continue; }
    *pp = b->next;                                     // lepas dari daftar
    if (b->slot) *b->slot = nullptr;                   // kosongkan slot di dalam critical section (serial dgn rpTcbGet)
    b->next = dead; dead = b;
  }
  taskEXIT_CRITICAL(&rpTcbMux);
  while (dead) {                                       // free di LUAR critical section
    RpTcbBlk* b = dead; dead = dead->next;
    heap_caps_free(b); rpTcbFreeN++;
  }
}

// Pengganti xTaskCreateStaticPinnedToCore: argumen TCB berupa SLOT (StaticTask_t**), mis. &fooTCB.
// RAM internal habis -> NULL (bukan assert/abort di dalam FreeRTOS).
static inline TaskHandle_t rpCreateStaticPinned(TaskFunction_t fn, const char* name, uint32_t stackBytes, void* param,
                                                UBaseType_t prio, StackType_t* stack, StaticTask_t** slot, BaseType_t core) {
  StaticTask_t* t = rpTcbGet(slot);
  if (!t) return NULL;
  return xTaskCreateStaticPinnedToCore(fn, name, stackBytes, param, prio, stack, t, core);
}

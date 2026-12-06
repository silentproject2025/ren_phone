#pragma once
#include "FreeRTOS.h"
// Model: byte pertama TCB = 0 -> "tak pernah dibuat" (eDeleted, sama dgn pxContainer==NULL di FreeRTOS);
//        1 = hidup; 2 = sudah dihapus (eDeleted).
inline eTaskState eTaskGetState(TaskHandle_t h) { char c = *(char*)h; return c == 1 ? eReady : eDeleted; }
extern int g_createCalls;
inline TaskHandle_t xTaskCreateStaticPinnedToCore(TaskFunction_t, const char*, uint32_t, void*, UBaseType_t, StackType_t*, StaticTask_t* t, BaseType_t) {
  g_createCalls++; *(char*)t = 1; return (TaskHandle_t)t; }

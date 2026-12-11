// Stub minimal Arduino/FreeRTOS untuk menguji es8311_codec.h di PC.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#define HIGH 1
#define LOW 0
#define OUTPUT 1
#define pdMS_TO_TICKS(x) (x)
#define pdTRUE 1
typedef void* SemaphoreHandle_t;
struct StubSerial { void printf(const char* f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); } void println(const char* s) { puts(s); } };
extern StubSerial Serial;
extern int  g_gpio[64];
extern int  g_mtxCreated, g_mtxLocked;
inline void pinMode(int, int) {}
inline void digitalWrite(int p, int v) { g_gpio[p] = v; }
inline void delay(uint32_t) {}
inline SemaphoreHandle_t xSemaphoreCreateMutex() { g_mtxCreated++; return (SemaphoreHandle_t)&g_mtxLocked; }
inline int xSemaphoreTake(SemaphoreHandle_t, uint32_t) { if (g_mtxLocked) return 0; g_mtxLocked = 1; return pdTRUE; }
inline int xSemaphoreGive(SemaphoreHandle_t) { g_mtxLocked = 0; return pdTRUE; }

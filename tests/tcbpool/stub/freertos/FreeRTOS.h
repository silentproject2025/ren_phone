#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
typedef int BaseType_t; typedef unsigned UBaseType_t; typedef void* TaskHandle_t; typedef uint8_t StackType_t;
typedef void (*TaskFunction_t)(void*);
struct StaticTask_t { char x[352]; };
typedef struct { int x; } portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED {0}
inline void taskENTER_CRITICAL(portMUX_TYPE*) {}
inline void taskEXIT_CRITICAL(portMUX_TYPE*) {}
enum eTaskState { eRunning, eReady, eBlocked, eSuspended, eDeleted, eInvalid };

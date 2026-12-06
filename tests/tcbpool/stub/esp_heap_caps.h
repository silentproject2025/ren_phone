#pragma once
#include <stdlib.h>
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_8BIT 2
extern int g_failAlloc;
inline void* heap_caps_malloc(size_t n, unsigned) { return g_failAlloc ? nullptr : malloc(n); }
inline void heap_caps_free(void* p) { free(p); }

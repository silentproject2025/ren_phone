// KB_PHONE_V1: kotak satu tuts. Di header supaya prototipe otomatis Arduino sudah mengenal tipenya.
#pragma once
#include <stdint.h>
struct KbKey { int16_t x,y,w,h; int16_t code; };   // code: baris*10+kolom, atau 100..107

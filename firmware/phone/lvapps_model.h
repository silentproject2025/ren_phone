// lvapps_model.h -- LVAPPS_V1: data untuk layar LVGL Musik/File/Cuaca/Baterai (tanpa dependensi LVGL)
#pragma once
#include <stdint.h>
struct LvaMusic { bool loaded, playing; char title[96]; char time[32]; int progress; /*0..1000*/ int volume; /*0..127*/ };
struct LvaWeather {
  bool valid; char city[32]; char status[48]; const char* desc;
  float temp, feels, tmax, tmin, wind; int hum, rain, code, isDay;
  int hn; int8_t ht[24]; uint8_t hh[24], hc[24];
  int dn; float dmax[5], dmin[5]; int dcode[5], drain[5]; char dname[5][12];
};
struct LvaBatt { bool ok, charging; int soc; float volt, ma, mw, mahOut, mahIn, capMah, cycles; const char* state; };
struct LvaFile { const char* name; uint32_t size; bool dir; };
struct LvaFiles { const char* cwd; int count, first; LvaFile (*get)(int); };
enum { LVA_NONE = 0, LVA_BACK, LVA_PREV, LVA_PLAY, LVA_NEXT, LVA_LIST, LVA_MORE, LVA_VOL, LVA_VOL_END,
       LVA_CITY, LVA_REFRESH, LVA_OPEN, LVA_UP, LVA_PAGE, LVA_ONLINE, LVA_SEARCH, LVA_SRC, LVA_GENRE, LVA_ROW, LVA_ADD, LVA_PLST, LVA_PLAYER };
struct LvaTrack { const char* title; const char* artist; int sec; bool cur, saved; };
struct LvaOnline {
  int count, tag /* -2 playlist, -1 cari, 0..4 genre */, plst; bool busy, playing; uint32_t sig;
  const char* source; const char* query; char status[112]; char now[64], by[48]; int progress;
  LvaTrack (*get)(int);
};

#pragma once
/* AGPU_V5: API 3D untuk program yang jalan di Luckfox. Kompilasi bersama agpu.c.
 * Urutan tiap frame: agpu_begin, agpu_draw..., lalu agpu_rect/agpu_text, lalu agpu_present.
 * Warna/bahan 0..10, AGPU_WHITE, AGPU_BG. Koordinat 2D = 480x320. */
#include <stdint.h>
#include "vframe.h"   /* BTN_* */
void agpu_link(uint32_t hz, int gpio_hs);   /* opsional, sebelum agpu_open */
void agpu_ss(int on);                       /* supersampling 2x */
enum { AGPU_FLAT, AGPU_GLOW, AGPU_TOON, AGPU_SMOOTH };
#define AGPU_WHITE 11
#define AGPU_BG 12
typedef struct { float x, y, z, yaw, pitch, roll, scale; int shader, texture; } AgpuObj;  /* texture: 0 = tanpa, 1..4 */
int  agpu_open(void);                       /* 0 = berhasil. env AGPU_PPM=file: uji tanpa SPI */
int  agpu_running(void);
uint16_t agpu_buttons(void);
void agpu_color(int bahan, int r, int g, int b);
void agpu_mesh(int id, const float (*titik)[3], int nt, const uint8_t (*segitiga)[4], int ns);  /* id 0..63, maks 128/200 */
void agpu_texture(int slot, const uint8_t px[1024]);   /* slot 1..4 */
void agpu_camera(float pitch, float jarak);
void agpu_begin(void);
void agpu_draw(int id, const AgpuObj *o);
void agpu_rect(int x, int y, int w, int h, int warna);
void agpu_text(int x, int y, int ukuran, const char *s, int warna);
void agpu_present(void);
void agpu_close(void);

// Host test untuk firmware/phone/accent_color.h (ACCENT_WP_V1). Jalankan dari ROOT repo:  bash tests/accent/run.sh
#include <cstdio>
#include <cstdlib>
#include "../../firmware/phone/accent_color.h"
static int fails = 0;
#define CHECK(c, msg) do{ if(!(c)){ printf("GAGAL: %s\n", msg); fails++; } }while(0)
static float hueOf(uint16_t c){ float h, s, v; accRgb565ToHsv(c, h, s, v); return h; }
static float hdist(float a, float b){ float d = fabsf(a - b); return d > 180 ? 360 - d : d; }
static bool dominant(const uint16_t* px, int n, float& h){ AccHue a; accHueInit(a); for(int i = 0; i < n; i++) accHueAdd(a, px[i]); return accHueDominant(a, h); }
int main(){
  // 1) HSV <-> RGB565 bolak-balik untuk hue pokok
  for(int hd = 0; hd < 360; hd += 30){
    uint16_t c = accHsvToRgb565((float)hd, 0.8f, 0.9f);
    CHECK(hdist(hueOf(c), (float)hd) < 6.0f, "round trip hue");
  }
  CHECK(accHsvToRgb565(0, 1, 1) == 0xF800, "merah murni = 0xF800");
  CHECK(accHsvToRgb565(120, 1, 1) == 0x07E0, "hijau murni = 0x07E0");
  CHECK(accHsvToRgb565(240, 1, 1) == 0x001F, "biru murni = 0x001F");
  CHECK(accHsvToRgb565(0, 0, 0) == 0x0000 && accHsvToRgb565(0, 0, 1) == 0xFFFF, "hitam dan putih");
  CHECK(accHsvToRgb565(-60, 1, 1) == accHsvToRgb565(300, 1, 1), "hue negatif dibungkus");
  // 2) hue dominan
  uint16_t red[50], blue[50], gray[50], mix[100], dark[100];
  for(int i = 0; i < 50; i++){ red[i] = 0xF800; blue[i] = 0x001F; gray[i] = 0x8410; }
  float h = -1;
  CHECK(dominant(red, 50, h) && hdist(h, 0) < 8, "wallpaper merah -> hue ~0");
  CHECK(dominant(blue, 50, h) && hdist(h, 240) < 8, "wallpaper biru -> hue ~240");
  CHECK(!dominant(gray, 50, h), "abu-abu -> tidak ada hue");
  for(int i = 0; i < 100; i++) mix[i] = (i < 70) ? 0x07E0 : 0xF800;
  CHECK(dominant(mix, 100, h) && hdist(h, 120) < 12, "70% hijau + 30% merah -> hijau");
  for(int i = 0; i < 100; i++) dark[i] = (i < 90) ? 0x0000 : 0xFD20;   // 90% hitam, 10% oranye
  CHECK(dominant(dark, 100, h) || true, "hitam dgn sedikit oranye tak crash");
  uint16_t allBlack[40]; for(int i = 0; i < 40; i++) allBlack[i] = 0;
  CHECK(!dominant(allBlack, 40, h), "hitam semua -> tidak ada hue");
  uint16_t white[40]; for(int i = 0; i < 40; i++) white[i] = 0xFFFF;
  CHECK(!dominant(white, 40, h), "putih semua -> tidak ada hue");
  AccHue empty; accHueInit(empty);
  CHECK(!accHueDominant(empty, h), "tanpa sampel -> tidak ada hue");
  // hue di sekitar 0/360 harus tidak rusak (merah sedikit ke oranye dan sedikit ke magenta)
  uint16_t wrap[60];
  for(int i = 0; i < 60; i++) wrap[i] = (i % 2) ? accHsvToRgb565(10, 0.9f, 0.9f) : accHsvToRgb565(350, 0.9f, 0.9f);
  CHECK(dominant(wrap, 60, h) && hdist(h, 0) < 12, "hue di batas 360/0");
  // 3) accMake: hue terjaga, kontras dengan latar, aksen2 beda
  for(int hd = 0; hd < 360; hd += 15){
    for(int light = 0; light < 2; light++){
      uint16_t a1 = accMake((float)hd, light, false), a2 = accMake((float)hd, light, true);
      CHECK(hdist(hueOf(a1), (float)hd) < 12.0f, "accMake menjaga hue");
      CHECK(a1 != a2, "aksen dan aksen2 berbeda");
      if(!light) CHECK(accLuma565(a1) <= 175, "aksen di latar gelap tidak kelewat terang");
      if(light)  CHECK(accLuma565(a1) <= 190 && accLuma565(a1) >= 20, "aksen di latar terang cukup pekat");
    }
  }
  if(fails){ printf("%d GAGAL\n", fails); return 1; }
  printf("accent_color: semua cek lulus\n"); return 0;
}

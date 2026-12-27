/* Contoh: satu benda berputar. make contoh */
#include <unistd.h>
#include "agpu.h"
int main(void){
  static const float v[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
  static const uint8_t t[8][4] = {{0,2,4,0},{4,2,1,0},{1,2,5,0},{5,2,0,0},{4,3,0,0},{1,3,4,0},{5,3,1,0},{0,3,5,0}};
  static uint8_t tx[1024];
  for(int i = 0; i < 1024; i++) tx[i] = ((i/32/8) + (i%32/8)) & 1;
  if(agpu_open()) return 1;
  agpu_color(0, 230, 170, 90); agpu_color(1, 110, 70, 50);
  agpu_mesh(0, v, 6, t, 8); agpu_texture(1, tx);
  AgpuObj o = { 0, 0, 0, 0.6f, 0, 0, 1.3f, AGPU_FLAT, 1 };
  while(agpu_running()){
    agpu_begin();
    agpu_draw(0, &o);
    agpu_text(120, 290, 4, "LIBRARY AGPU", AGPU_WHITE);
    agpu_present();
    o.yaw += 0.04f; usleep(16000);
  }
  agpu_close();
  return 0;
}

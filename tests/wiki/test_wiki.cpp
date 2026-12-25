#include <assert.h>
#include <stdio.h>
#include "../../firmware/phone/wiki_core.h"
int main() {
  char o[64];
  const char* js = "{\"title\":\"Caf\\u00e9 \\\"A\\\" \xe2\x80\x93 b\"}";
  long p = wkFind(js, "title", 0); assert(p > 0);
  wkJsonStr(js, strlen(js), p, o, sizeof o, true); assert(!strcmp(o, "Cafe \"A\" - b"));
  wkJsonStr("x \"y\"", 5, 0, o, sizeof o, true, false); assert(!strcmp(o, "x \"y\""));
  wkUrlEnc("a b&c", o, sizeof o); assert(!strcmp(o, "a%20b%26c"));
  uint32_t off[16]; uint8_t len[16];
  int n = wkWrap("satu dua tiga empat\nlima", 10, off, len, 16);
  assert(n == 3 && len[0] == 8 && off[1] == 9);
  assert(wkImgOk("https://u.org/a/500px-X.JPG", false));
  assert(wkImgOk("https://u.org/a/500px-X.jpeg?x=1", false));
  assert(!wkImgOk("https://u.org/a/X.svg/500px-X.svg.png", false));
  assert(wkImgOk("https://u.org/a/X.svg/500px-X.svg.png", true));
  assert(!wkImgOk("https://u.org/a/X.ogg", false));
  puts("wiki_core OK");
}

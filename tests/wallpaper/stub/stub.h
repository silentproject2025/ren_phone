// Tipe tiruan minimal supaya theme_renphone.ino bisa diperiksa sintaks/tipenya di komputer (g++ -fsyntax-only).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <algorithm>
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
using std::min;
class String { public: String(){} String(const char*){} String(const String&){} int length() const {return 0;} char charAt(int) const {return 0;}
  int indexOf(char) const {return -1;} const char* c_str() const {return "";} String& operator=(const char*){return *this;} String& operator=(const String&){return *this;} };
class Stream { public: virtual ~Stream(){} virtual size_t write(uint8_t)=0; virtual size_t write(const uint8_t*,size_t)=0;
  virtual int available()=0; virtual int read()=0; virtual int peek()=0; virtual void flush()=0; };
struct WiFiClient { int available(){return 0;} bool connected(){return false;} int readBytes(uint8_t*,size_t){return 0;} void stop(){} }; struct WiFiClientSecure : WiFiClient { void setInsecure(){} void setTimeout(int){} };
#define HTTP_CODE_OK 200
enum { HTTPC_STRICT_FOLLOW_REDIRECTS=1 };
struct HTTPClient { WiFiClient* getStreamPtr(){return nullptr;} bool begin(WiFiClient&,const String&){return true;} void setTimeout(int){} void setConnectTimeout(int){}
  void setFollowRedirects(int){} int GET(){return 200;} int getSize(){return 0;} int writeToStream(Stream*){return 0;} void end(){} };
struct { int status(){return 3;} } WiFi; enum { WL_CONNECTED=3 };
struct File { operator bool() const {return true;} bool available(){return false;} String readStringUntil(char){return String();}
  void close(){} size_t print(const char*){return 0;} size_t print(const String&){return 0;} size_t write(const uint8_t*,size_t n){return n;} };
struct FS_ { File open(const char*,int=0){return File();} bool exists(const char*){return true;} bool remove(const char*){return true;} bool rename(const char*,const char*){return true;} };
static FS_ SD_MMC, LittleFS; enum { FILE_READ=0, FILE_WRITE=1 };
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define MALLOC_CAP_INTERNAL 4
static inline size_t heap_caps_get_largest_free_block(int){return 100000;}
#define portMAX_DELAY 0xFFFFFFFFu
#define pdTRUE 1
#define pdMS_TO_TICKS(x) (x)
static inline void vTaskDelay(int){} static inline uint32_t ulTaskNotifyTake(int,uint32_t){return 1;} static inline int xTaskNotifyGive(void*){return 1;}
static inline void* heap_caps_malloc(size_t n,int){return malloc(n);} static inline void* heap_caps_calloc(size_t a,size_t b,int){return calloc(a,b);}
static inline void heap_caps_free(void*p){free(p);} static inline uint32_t esp_random(){return 1;} static inline unsigned long millis(){return 0;}
typedef void* TaskHandle_t; typedef uint8_t StackType_t; struct StaticTask_t{}; typedef int BaseType_t; typedef void(*TaskFunction_t)(void*);
#define pdPASS 1
static inline void vTaskDelete(void*){}
namespace lgfx { struct swap565_t{}; struct LovyanGFX{}; namespace fonts { struct F{}; static F Font0; } }
struct JPEGDRAW { int x,y,iWidth,iHeight; uint16_t* pPixels; };
enum { JPEG_SCALE_HALF=2, JPEG_SCALE_QUARTER=4, JPEG_SCALE_EIGHTH=8, RGB565_BIG_ENDIAN=1 };
typedef int (*JPEG_DRAW_CB)(JPEGDRAW*);
struct JPEGDEC { int openRAM(uint8_t*,int,JPEG_DRAW_CB){return 1;} int getWidth(){return 0;} int getHeight(){return 0;}
  void setPixelType(int){} int decode(int,int,int){return 1;} void close(){} };
struct PsramJpeg { JPEGDEC j; JPEGDEC* operator->(){return &j;} };
struct LGFX_Sprite { LGFX_Sprite(lgfx::LovyanGFX*){} void deleteSprite(){} void setPsram(bool){} bool createSprite(int,int){return true;}
  int getColorDepth(){return 16;} void* getBuffer(){return nullptr;} void fillSprite(uint16_t){} int width(){return 0;} int height(){return 0;}
  void pushImage(int,int,int,int,lgfx::swap565_t*){} void pushSprite(LGFX_Sprite*,int,int){} void unloadFont(){}
  void setFont(lgfx::fonts::F*){} void setTextSize(int){} void setTextColor(uint16_t){} void setCursor(int,int){} int textWidth(const char*){return 0;}
  void print(const char*){} void fillRect(int,int,int,int,uint16_t){} };
static lgfx::LovyanGFX display;
struct Theme { uint16_t bg,surface,surface2,accent,accent2,text,subtext,divider,good,danger; };
static Theme& T(){ static Theme t; return t; }
static int SCR_W=480, SCR_H=320; static const int BACK_H=34;
enum Screen { SCR_HOME, SCR_THEME };
static Screen curScreen(){return SCR_THEME;}
static uint16_t blend565(uint16_t,uint16_t,uint8_t){return 0;}
static void nyxAaRR(LGFX_Sprite&,int,int,int,int,int,uint16_t){} static void drawGlassCard(LGFX_Sprite&,int,int,int,int,int,uint16_t,uint8_t){}
static void drawGlassPanel(LGFX_Sprite&,int,int,int,int,int,uint16_t,uint8_t){} static void iosTitle(LGFX_Sprite&,int,int,const char*){}
static void iosBackdrop(LGFX_Sprite&){} static void drawStatusBar(LGFX_Sprite&){} static void drawBack(LGFX_Sprite&){} static void drawToast(LGFX_Sprite&){}
static void drawKb(LGFX_Sprite&){} static void kbTouch(int,int){} static int kbY(){return 0;} static bool kbVisible=false; static String* kbTarget=nullptr;
enum { KB_LOWER=0 }; static int kbMode=0; static bool isBack(int,int){return false;} static void navBack(){} static void vibTap(){} static void vibError(){}
static void showToast(const char*,int=1400){} static bool needRedraw=false; static bool wallpaperReady=false; static LGFX_Sprite wallpaperImg(&display);
static bool loadWallpaper(){return true;} static const char* WALLPAPER_FILE_L="a"; static const char* WALLPAPER_FILE_P="b";
static bool sdReady=true, ffatReady=false; static String sanitizeKeyLine(String s){return s;} static int keyDecode(const String&,String&){return 0;}
static String keyEncode(const String& s){return s;} static int rpHttpGetRetry(HTTPClient&,WiFiClient&,const String&,uint32_t,bool){return 200;}
static bool nasaHeapReadyForTask(size_t=12000){return true;}
static BaseType_t createTaskPsramStack(TaskFunction_t,const char*,uint32_t,void*,StackType_t**,StaticTask_t**,TaskHandle_t*,BaseType_t){return 1;}

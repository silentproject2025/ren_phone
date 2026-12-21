// LFX_SCORE_V1 -- tes PC: kode Luckfox Score sisi HP (diambil dari about_renphone.ino oleh run.sh) <-> server splfsd asli lewat link tiruan.
#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string>
#include <time.h>
#include <unistd.h>
#include "splfs_server.h"
#include "splfs_client.h"
#define RP_SD_REMOTE 1
#define EXT_RAM_BSS_ATTR   // atribut PSRAM: tidak ada di PC
#define NSC_BUDGET_US 280000UL
#define NLF_PHASES 6
#define ABOUT_VAL_LEN 44
#define NLF_RGA_CMD "sh ./fake_rga.sh 2>&1"
static uint32_t micros() { timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (uint32_t)(t.tv_sec*1000000ull + t.tv_nsec/1000); }
static unsigned long millis() { return micros()/1000; }
static void* ps_malloc(size_t n) { return malloc(n); }
struct { void printf(const char* f, ...) { va_list a; va_start(a,f); vprintf(f,a); va_end(a);} } Serial;
struct Preferences { static uint8_t store[256]; static size_t len;
  bool begin(const char*, bool) { return true; } void end() {}
  size_t getBytes(const char*, void* d, size_t n) { if (len != n) return 0; memcpy(d, store, n); return n; }
  void putBytes(const char*, const void* d, size_t n) { memcpy(store, d, n); len = n; } };
uint8_t Preferences::store[256]; size_t Preferences::len = 0;
static int rows = 0; static std::string lastRows;
static void aboutHead(const char* k) { lastRows += std::string("## ") + k + "\n"; rows++; }
static void aboutAdd(const char* k, const char* v) { assert(strlen(v) < ABOUT_VAL_LEN); lastRows += std::string(k) + " = " + v + "\n"; rows++; }
static bool nscRunning = false, needRedraw = false;
static void showToast(const char* m, int) { printf("TOAST: %s\n", m); }
static void aboutRefresh() {} static void aboutClampScroll() {}

// ---- link tiruan ke server (sama dgn tests/splink/test_splfs.cpp) + kelas lfxSD mini ----
struct Link { const char* root; fs_cache_t cache; uint16_t pend; };
static Link L; static fs_client_t cli; static uint8_t ctx_tx[SL_FRAME], ctx_rx[SL_FRAME];
static int fakeXfer(void*, const uint8_t* tx, uint8_t* rx) {
  if (L.pend) { memcpy(rx + SL_HDR, L.cache.rsp, L.pend); sl_seal(rx, SL_T_RSP, 0, 0, 0, L.pend); } else sl_seal(rx, SL_T_NOP, 0, 0, 0, 0);
  L.pend = 0; uint8_t in[SL_FRAME]; memcpy(in, tx, SL_FRAME); sl_hdr_t h;
  if (sl_open(in, &h) == SL_OK && h.type == SL_T_REQ) L.pend = fs_serve_cached(&L.cache, L.root, in + SL_HDR, h.len);
  return 0;
}
static int op(uint8_t o, const char* path, uint32_t off, uint32_t arg, const void* data, uint16_t dlen, uint32_t* ro, uint32_t* ra, uint8_t* out, size_t cap, uint16_t* on) {
  fs_msg_t q, r; memset(&q,0,sizeof q); memset(&r,0,sizeof r); q.op=o; q.off=off; q.arg=arg;
  q.path=(const uint8_t*)path; q.plen=path?strlen(path):0; q.data=(const uint8_t*)data; q.dlen=dlen;
  int s = fs_call(&cli, &q, &r);
  if (s == FS_OK) { if (ro) *ro=r.off; if (ra) *ra=r.arg; if (out) { size_t n=r.dlen<cap?r.dlen:cap; memcpy(out,r.data,n); if(on)*on=(uint16_t)n; } }
  return s;
}
struct Lfx {
  bool ping() { return op(FS_PING,nullptr,0,0,nullptr,0,nullptr,nullptr,nullptr,0,nullptr)==FS_OK; }
  int bench(uint32_t mode, uint32_t param, const void* data, uint16_t dlen, uint32_t* ra, uint32_t* rb, uint8_t* out=nullptr, size_t cap=0, uint16_t* n=nullptr) { return op(FS_BENCH,nullptr,param,mode,data,dlen,ra,rb,out,cap,n); }
  int termStart(const char* c) { return op(FS_EXEC,nullptr,0,1,c,(uint16_t)strlen(c),nullptr,nullptr,nullptr,0,nullptr); }
  int termRead(uint32_t off, uint8_t* out, size_t cap, uint16_t* n, uint32_t* running, uint32_t* code) { *n=0; return op(FS_EXEC,nullptr,off,0,nullptr,0,running,code,out,cap,n); }
  void termStop() { op(FS_EXEC,nullptr,0,2,nullptr,0,nullptr,nullptr,nullptr,0,nullptr); }
  uint32_t linkRetries() { return cli.retries; }
} lfxSD;

#include "blk.inc"
#include "fin.inc"

int main(int argc, char**) {
  char root[] = "/tmp/lfxscXXXXXX"; assert(mkdtemp(root));
  memset(&L,0,sizeof L); L.root = root; cli.xfer = fakeXfer; cli.tx = ctx_tx; cli.rx = ctx_rx;
  const bool withRga = argc > 1;
  FILE* f = fopen("fake_rga.sh","w");
  if (withRga) fprintf(f, "echo '1. mulai'; echo 'RGA : 4.00 ms'; echo 'CPU : 40.00 ms'; echo 'Selisih 0.1'\n");
  else fprintf(f, "echo 'sh: ./nothing: not found'\n");
  fclose(f);
  nlfBegin(); assert(!nlfDead);
  nscRunning = true;
  uint8_t ph = 0; int guard = 0;
  while (ph < NLF_PHASES) { if (nlfStep(ph)) ph++; assert(++guard < 5000); usleep(20000); }
  nlfFinish();
  printf("%s", lastRows.c_str());
  for (int i = 0; i < NLF_PHASES; i++) printf("fase %d note=%u raw=%u sc=%u aux=%u\n", i, nlfNote[i], nlfRaw[i], nlfSc[i], nlfAux[i]);
  assert(nlfNote[NLF_LINK]==0 && nlfNote[NLF_PING]==0 && nlfNote[NLF_CPU]==0 && nlfNote[NLF_RAM]==0 && nlfNote[NLF_DISK]==0);
  if (withRga) assert(nlfNote[NLF_RGA]==0 && nlfRaw[NLF_RGA]==25000 && nlfAux[NLF_RGA]==400); else assert(nlfNote[NLF_RGA]==4);
  // NVS bolak-balik
  uint32_t tot = nlfTotal, sc4 = nlfSc[4]; uint8_t n5 = nlfNote[5];
  memset(nlfSc,0,sizeof nlfSc); memset(nlfNote,0xF,sizeof nlfNote); nlfTotal = 0; nlfHave = false;
  nlfLoad(); assert(nlfHave && nlfTotal==tot && nlfSc[4]==sc4 && nlfNote[5]==n5);
  assert(nscRunning == false);
  puts("OK harness");
}

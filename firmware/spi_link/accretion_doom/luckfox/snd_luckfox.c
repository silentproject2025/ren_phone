// snd_luckfox.c -- LFX_SND_V1: efek suara DOOM di Luckfox. Mixer 8 kanal, mono 16-bit 11025 Hz.
// Sampel dibuat mengikuti jam nyata (bukan jumlah frame), masuk ke ring kecil, lalu thread pengirim (dg_luckfox.c)
// mengirimnya ke HP lewat paket 'A' (PCM). Musik tidak ada. Aktif hanya kalau HP menyatakan siap (lfx_snd_on).
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include "doomtype.h"
#include "i_sound.h"
#include "w_wad.h"
#include "z_zone.h"

#define SND_RATE 11025
#define SND_CH   16
#define RING     16384            // sampel, harus pangkat dua (~1,5 dtk)
#define MAX_CHUNK 1024

volatile int lfx_snd_on;          // diisi dg_luckfox.c: HP siap menerima PCM

typedef struct { const uint8_t* d; uint32_t n, pos, step; int vol, on; } chan_t;
static chan_t ch[SND_CH];
static int16_t ring[RING];
static volatile unsigned rhead, rtail;      // produsen = thread utama, konsumen = thread pengirim
static double t0; static uint64_t made;

static double mono_s(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec / 1e9; }

static doom_boolean snd_Init(doom_boolean use_sfx_prefix) { (void)use_sfx_prefix; t0 = 0; made = 0; return true; }
static void snd_Shutdown(void) { }
static int snd_GetSfxLumpNum(sfxinfo_t* s) { char nb[24]; snprintf(nb, sizeof nb, "ds%s", s->name); return W_CheckNumForName(nb); }

static void snd_Update(void) {
  if (!lfx_snd_on) { for (int i = 0; i < SND_CH; i++) ch[i].on = 0; t0 = 0; return; }
  const double now = mono_s();
  if (t0 == 0) { t0 = now; made = 0; }
  uint64_t target = (uint64_t)((now - t0) * SND_RATE);
  if (target > made + 2048) made = target - 2048;               // telat lama: lompat, jangan menumpuk
  unsigned n = (unsigned)(target - made);
  const unsigned head = rhead, tail = __atomic_load_n(&rtail, __ATOMIC_ACQUIRE);
  const unsigned space = RING - (head - tail);
  if (n > space) n = space;
  for (unsigned k = 0; k < n; k++) {
    int32_t acc = 0;
    for (int c = 0; c < SND_CH; c++) {
      chan_t* h = &ch[c];
      if (!h->on) continue;
      const uint32_t i = h->pos >> 16;
      if (i >= h->n) { h->on = 0; continue; }
      acc += ((int)h->d[i] - 128) * h->vol;
      h->pos += h->step;
    }
    acc *= 2;
    ring[(head + k) & (RING - 1)] = (int16_t)(acc > 32767 ? 32767 : acc < -32768 ? -32768 : acc);
  }
  __atomic_store_n(&rhead, head + n, __ATOMIC_RELEASE);
  made += n;
}

static void snd_UpdateParams(int c, int vol, int sep) { (void)sep; if (c >= 0 && c < SND_CH) ch[c].vol = vol; }

static int snd_Start(sfxinfo_t* s, int c, int vol, int sep) {
  (void)sep;
  if (c < 0 || c >= SND_CH || s->lumpnum < 0) return -1;
  const int len = W_LumpLength(s->lumpnum);
  const uint8_t* b = (const uint8_t*)W_CacheLumpNum(s->lumpnum, PU_STATIC);
  if (len < 8 + 32 || b[0] != 3 || b[1] != 0) return -1;      // format DMX: 0x0003, laju, jumlah (+32 byte pad)
  const uint32_t rate = b[2] | (b[3] << 8);
  uint32_t n = b[4] | (b[5] << 8) | ((uint32_t)b[6] << 16) | ((uint32_t)b[7] << 24);
  if (n > (uint32_t)len - 8) n = (uint32_t)len - 8;
  if (n <= 32 || rate < 4000 || rate > 48000) return -1;
  ch[c].d = b + 8 + 16; ch[c].n = n - 32; ch[c].pos = 0;
  ch[c].step = (uint32_t)(((uint64_t)rate << 16) / SND_RATE);
  ch[c].vol = vol; ch[c].on = 1;
  return c;
}
static void snd_Stop(int c) { if (c >= 0 && c < SND_CH) ch[c].on = 0; }
static doom_boolean snd_IsPlaying(int c) { return c >= 0 && c < SND_CH && ch[c].on; }
static void snd_Cache(sfxinfo_t* s, int n) { (void)s; (void)n; }

static snddevice_t snd_devs[] = { SNDDEVICE_SB, SNDDEVICE_PAS, SNDDEVICE_GUS, SNDDEVICE_WAVEBLASTER, SNDDEVICE_SOUNDCANVAS, SNDDEVICE_AWE32 };
sound_module_t DG_sound_module = {
  snd_devs, sizeof snd_devs / sizeof snd_devs[0], snd_Init, snd_Shutdown, snd_GetSfxLumpNum, snd_Update,
  snd_UpdateParams, snd_Start, snd_Stop, snd_IsPlaying, snd_Cache };

// Dipanggil thread pengirim: ambil sampel kalau sudah >= minn. Mengembalikan jumlah sampel (0 = belum cukup).
int lfx_snd_pull(int16_t* out, int maxn, int minn) {
  const unsigned head = __atomic_load_n(&rhead, __ATOMIC_ACQUIRE), tail = rtail;
  int n = (int)(head - tail);
  if (n < minn) return 0;
  if (n > maxn) n = maxn;
  for (int k = 0; k < n; k++) out[k] = ring[(tail + k) & (RING - 1)];
  __atomic_store_n(&rtail, tail + n, __ATOMIC_RELEASE);
  return n;
}

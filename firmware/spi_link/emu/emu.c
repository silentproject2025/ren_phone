// emu.c -- frontend libretro kecil untuk Luckfox: GBA (gpSP) / NES (QuickNES), layar di ESP32-S3 lewat SPI.   // EMU_LFX_V1
//   ./emugba -rom /path/game.gba [-hs 54] [-spihz 40000000]      ./emunes -rom /path/game.nes
// Tombol datang dari HP (vframe.h). Suara: PCM mono 22050 Hz ke HP lewat paket 'A' format 2 (EMU_SND_V1), hanya kalau HP siap. Save baterai = <rom>.sav, save state (QS/QL) = <rom>.state.
#define _GNU_SOURCE
#include <string.h>
#include <stdarg.h>
#include <signal.h>
#include <pthread.h>
#include "vtx.h"
#include "libretro.h"

#ifdef EMU_PS1
#define SRC_W 1024
#else
#define SRC_W 320
#endif
static uint16_t frame[SRC_W * 512];          // salinan frame terakhir dari core (RGB565)
static unsigned fw, fh;
static uint8_t  out_pix[VF_W * VF_H];
static uint16_t pal[256];
static volatile sig_atomic_t stop;
static char dir[512];

// ---- palet: warna asli dikumpulkan satu per satu; kalau lebih dari 255 dua kali berdekatan, pakai kubus 6x7x6 + dither ----
static int16_t lut[65536];
static int npal, cube, frames, last_over = -100000;
static void pal_reset(void) { memset(lut, 0xFF, sizeof lut); memset(pal, 0, sizeof pal); npal = 1; lut[0] = 0; }
static void pal_cube(void) {
  cube = 1; memset(pal, 0, sizeof pal);
  for (int r = 0; r < 6; r++) for (int g = 0; g < 7; g++) for (int b = 0; b < 6; b++)
    pal[r * 42 + g * 6 + b] = (uint16_t)((r * 31 / 5) << 11 | (g * 63 / 6) << 5 | (b * 31 / 5));
}
static const uint8_t bayer[4][4] = { {0,8,2,10}, {12,4,14,6}, {3,11,1,9}, {15,7,13,5} };
static uint8_t cube_px(uint16_t c, int x, int y) {
  const int d = bayer[y & 3][x & 3];
  const int r = ((c >> 11) * 5 * 16 / 31 + d) >> 4, g = (((c >> 5) & 63) * 6 * 16 / 63 + d) >> 4, b = ((c & 31) * 5 * 16 / 31 + d) >> 4;
  return (uint8_t)(r * 42 + g * 6 + b);
}

// ---- skala ke 320x200: GBA 240x160 -> 300x200, NES 256x(224) -> 267x200 ----
static void convert(void) {
  if (!fw || !fh) return;
  unsigned sy0 = 0, sh = fh;
#ifdef EMU_J2ME
  int dh = VF_H, dw = (int)(fw * VF_H / fh);                   // jaga rasio: 240x320 -> 150x200, 176x208 -> 169x200
  if (dw > VF_W) { dw = VF_W; dh = (int)(fh * VF_W / fw); }
#else
#ifndef EMU_PS1
  if (fh >= 240) { sy0 = 8; sh = fh - 16; }                    // buang overscan NES
#endif
  const int dh = VF_H;
  int dw = (fw == 240) ? 300 : 267;                            // PS1: 4:3 = 267x200
#endif
  const int ox = (VF_W - dw) / 2, oy = (VF_H - dh) / 2;
  memset(out_pix, 0, sizeof out_pix);                          // indeks 0 = hitam di kedua mode
  for (int again = 0; again < 2; again++) {
    int over = 0;
    for (int y = 0; y < dh && !over; y++) {
      const uint16_t* s = frame + (sy0 + y * sh / dh) * SRC_W;
      uint8_t* d = out_pix + (oy + y) * VF_W + ox;
      for (int x = 0; x < dw; x++) {
        const uint16_t c = s[x * fw / dw];
        if (cube) { d[x] = cube_px(c, x, y); continue; }
        if (lut[c] < 0) {
          if (npal >= 256) { over = 1; break; }
          pal[npal] = c; lut[c] = (int16_t)npal++;
        }
        d[x] = (uint8_t)lut[c];
      }
    }
    if (!over) return;
    if (frames - last_over < 600) pal_cube(); else pal_reset();
    last_over = frames;
  }
}

// ---- EMU_SND_V1: suara GBA/NES -> HP ----
// Core memberi stereo s16 (GBA/gpSP 32768 Hz, NES/QuickNES 44100 Hz). Dijadikan mono, di-resample ke EMU_SND_RATE dengan
// box filter (rata-rata berbobot, jadi tidak ada aliasing kasar), masuk ring, dan dikirim thread pengirim (snd_pump) sebagai
// paket 'A' format 2 sesudah tiap frame video. Aktif hanya kalau HP menyatakan siap (vtx_aud_out == 3, sama dgn suara Doom).
#define EMU_SND_RATE 22050           // HARUS sama dgn EMU_PCM_RATE di firmware/phone/doom_renphone.ino
#define SND_RING 16384               // sampel, pangkat dua (~0,74 dtk)
#define SND_KEEP 4096                // antrean > ini (~186 ms): lompati yang lama supaya suara tidak makin telat
#define SND_MIN  384                 // kirim paket kalau sudah >= segini (~17 ms)
static int16_t snd_ring[SND_RING];
static volatile unsigned snd_head, snd_tail;   // produsen = thread emulasi (head), konsumen = thread pengirim (tail)
static double snd_step = 32768.0 / EMU_SND_RATE, snd_rem = 32768.0 / EMU_SND_RATE, snd_acc;

static void snd_set_rate(double r) {
  if (r < 8000.0 || r > 96000.0) r = 32768.0;
  snd_step = r / EMU_SND_RATE; snd_rem = snd_step; snd_acc = 0;
}
static void snd_push(double v) {                                  // v = rata-rata box filter
  const unsigned h = snd_head;
  if (h - __atomic_load_n(&snd_tail, __ATOMIC_ACQUIRE) >= SND_RING) return;   // penuh: buang yang baru
  if (v > 32767.0) v = 32767.0; else if (v < -32768.0) v = -32768.0;
  snd_ring[h & (SND_RING - 1)] = (int16_t)(v >= 0 ? v + 0.5 : v - 0.5);
  __atomic_store_n(&snd_head, h + 1, __ATOMIC_RELEASE);
}
static void snd_feed(int16_t l, int16_t r) {
  const double x = ((double)l + (double)r) * 0.5;
  double avail = 1.0;                                             // satu sampel input = 1 satuan waktu input
  while (avail >= snd_rem) {
    snd_acc += x * snd_rem;
    snd_push(snd_acc / snd_step);
    avail -= snd_rem; snd_rem = snd_step; snd_acc = 0;
  }
  snd_acc += x * avail; snd_rem -= avail;
}
// Dipanggil thread pengirim sesudah vtx_send berhasil.
static void snd_pump(void) {
  const unsigned head = __atomic_load_n(&snd_head, __ATOMIC_ACQUIRE);
  unsigned tail = snd_tail;
  if (vtx_aud_out != 3) { __atomic_store_n(&snd_tail, head, __ATOMIC_RELEASE); return; }   // HP belum siap: buang
  if (head - tail > SND_KEEP) tail = head - SND_KEEP;
  for (int k = 0; k < 2; k++) {                                   // paling banyak 2 paket per frame
    int n = (int)(head - tail);
    if (n < SND_MIN) break;
    if (n > 1024) n = 1024;
    int16_t pb[1024];
    for (int i = 0; i < n; i++) pb[i] = snd_ring[(tail + (unsigned)i) & (SND_RING - 1)];
    if (vtx_send_pcm_fmt(pb, n, 2) != 0) break;                   // gagal: coba lagi lain kali
    tail += (unsigned)n;
  }
  __atomic_store_n(&snd_tail, tail, __ATOMIC_RELEASE);
}
// ---- /EMU_SND_V1 ----

// ---- pengirim SPI di thread sendiri (frame lama ditimpa kalau masih sibuk) ----
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static uint8_t  q_pix[VF_W * VF_H], s_pix[VF_W * VF_H];
static uint16_t q_pal[256], s_pal[256];
static int pending;
static volatile double t_ok; static volatile int ever_ok;
static volatile unsigned sent;
static void* tx_thread(void* a) {
  (void)a;
  for (;;) {
    pthread_mutex_lock(&mu);
    while (!pending) pthread_cond_wait(&cv, &mu);
    pending = 0; memcpy(s_pix, q_pix, sizeof s_pix); memcpy(s_pal, q_pal, sizeof s_pal);
    pthread_mutex_unlock(&mu);
    if (vtx_send(s_pix, s_pal) == 0) { t_ok = now_s(); ever_ok = 1; sent++; snd_pump(); }   // EMU_SND_V1
  }
  return NULL;
}

// ---- J2ME_LFX_V1: core nano_j2me butuh opsi core, callback keyboard (keypad HP), dan SHUTDOWN ----
#ifdef EMU_J2ME
#include <malloc.h>
// arena nano_j2me wajib kelipatan 16; malloc uClibc ARM32 cuma 8. Ditaut dengan -Wl,--wrap=malloc.
// memalign uClibc memanggil malloc lagi, jadi panggilan dari dalamnya harus diteruskan ke malloc asli (tanpa penjaga: rekursi tak habis).
void* __real_malloc(size_t n);
void* __wrap_malloc(size_t n) {
  static __thread volatile int inside;   // volatile: gcc menganggap memalign tak membaca flag lalu membuang penulisannya
  if (inside) return __real_malloc(n);
  inside = 1; void* p = memalign(16, n); inside = 0;
  return p;
}
static retro_keyboard_event_t kb_cb;
static const char* j2me_screen = "240x320";
static const char* j2me_opt(const char* k) {
  static const struct { const char *k, *v; } o[] = {
    {"nano_j2me_heap", "16"}, {"nano_j2me_fps", "30"}, {"nano_j2me_pointer", "disabled"},
    {"nano_j2me_btn_a", "FIRE"}, {"nano_j2me_btn_b", "CLEAR"}, {"nano_j2me_btn_l", "SOFT_LEFT"}, {"nano_j2me_btn_r", "SOFT_RIGHT"},
    {"nano_j2me_btn_start", "GAME_A"}, {"nano_j2me_btn_select", "GAME_B"},
  };
  if (!strcmp(k, "nano_j2me_screen")) return j2me_screen;
  for (size_t i = 0; i < sizeof o / sizeof o[0]; i++) if (!strcmp(k, o[i].k)) return o[i].v;
  return NULL;
}
// Keypad dari HP: byte yang sama dengan slot hotbar Minecraft (vtx_slot). 1..9 = angka, 10 = *, 11 = 0, 12 = #.
static void j2me_keypad(void) {
  static const unsigned kc[13] = { 0, RETROK_1, RETROK_2, RETROK_3, RETROK_4, RETROK_5, RETROK_6, RETROK_7, RETROK_8, RETROK_9,
                                   RETROK_ASTERISK, RETROK_0, RETROK_HASH };
  static unsigned prev;
  const unsigned cur = vtx_slot <= 12 ? vtx_slot : 0;
  if (cur == prev || !kb_cb) return;
  if (prev) kb_cb(false, kc[prev], 0, 0);
  if (cur) kb_cb(true, kc[cur], 0, 0);
  prev = cur;
}
#endif

#ifdef EMU_PS1
// PS1_LFX_V1: 1 core -> semua thread core dimatikan, gambar 1 dari 2 frame.
static const char* ps1_opt(const char* k) {
  static const struct { const char *k, *v; } o[] = {
    {"pcsx_rearmed_drc_thread", "disabled"}, {"pcsx_rearmed_spu_thread", "disabled"},
    {"pcsx_rearmed_gpu_thread_rendering", "disabled"}, {"pcsx_rearmed_neon_enhancement_enable", "disabled"},
    {"pcsx_rearmed_frameskip_type", "fixed_interval"}, {"pcsx_rearmed_frameskip_interval", "1"},
    {"pcsx_rearmed_memcard1", "libretro"},   // tanpa ini memory card tidak tersimpan ke <game>.sav
  };
  for (size_t i = 0; i < sizeof o / sizeof o[0]; i++) if (!strcmp(k, o[i].k)) return o[i].v;
  return NULL;
}
#endif

// ---- callback libretro ----
static void cb_log(enum retro_log_level lv, const char* fmt, ...) {
  if (lv < RETRO_LOG_WARN) return;
  va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap);
}
static bool cb_env(unsigned cmd, void* data) {
  switch (cmd) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return *(const enum retro_pixel_format*)data == RETRO_PIXEL_FORMAT_RGB565;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool*)data = true; return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char**)data = dir; return true;
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback*)data)->log = cb_log; return true;
#ifdef EMU_J2ME
    case RETRO_ENVIRONMENT_GET_VARIABLE: { struct retro_variable* v = (struct retro_variable*)data; v->value = j2me_opt(v->key); return v->value != NULL; }
    case RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK: kb_cb = ((const struct retro_keyboard_callback*)data)->callback; return true;
    case RETRO_ENVIRONMENT_SHUTDOWN: stop = 1; return true;   // MIDlet keluar sendiri
#endif
#ifdef EMU_PS1
    case RETRO_ENVIRONMENT_GET_VARIABLE: { struct retro_variable* v = (struct retro_variable*)data; v->value = ps1_opt(v->key); return v->value != NULL; }
#endif
    default: return false;
  }
}
static void cb_video(const void* data, unsigned w, unsigned h, size_t pitch) {
  if (!data) return;
  fw = w > SRC_W ? SRC_W : w; fh = h > 512 ? 512 : h;
  for (unsigned y = 0; y < fh; y++) memcpy(frame + y * SRC_W, (const uint8_t*)data + y * pitch, fw * 2);
}
static void cb_audio(int16_t l, int16_t r) { if (vtx_aud_out == 3) snd_feed(l, r); }   // EMU_SND_V1
static size_t cb_audio_batch(const int16_t* d, size_t n) {
  if (vtx_aud_out == 3) for (size_t i = 0; i < n; i++) snd_feed(d[2 * i], d[2 * i + 1]);
  return n;
}
static void cb_poll(void) {}
static int16_t cb_input(unsigned port, unsigned dev, unsigned idx, unsigned id) {
  (void)idx;
  if (port != 0 || dev != RETRO_DEVICE_JOYPAD) return 0;
  const uint16_t b = vtx_buttons;
  switch (id) {
    case RETRO_DEVICE_ID_JOYPAD_UP:     return !!(b & BTN_UP);
    case RETRO_DEVICE_ID_JOYPAD_DOWN:   return !!(b & BTN_DOWN);
    case RETRO_DEVICE_ID_JOYPAD_LEFT:   return !!(b & BTN_LEFT);
    case RETRO_DEVICE_ID_JOYPAD_RIGHT:  return !!(b & BTN_RIGHT);
    case RETRO_DEVICE_ID_JOYPAD_A:      return !!(b & BTN_FIRE);
    case RETRO_DEVICE_ID_JOYPAD_B:      return !!(b & BTN_USE);
    case RETRO_DEVICE_ID_JOYPAD_START:  return !!(b & BTN_OK);
    case RETRO_DEVICE_ID_JOYPAD_SELECT: return !!(b & BTN_MENU);
    case RETRO_DEVICE_ID_JOYPAD_L:      return !!(b & BTN_SLEFT);
    case RETRO_DEVICE_ID_JOYPAD_R:      return !!(b & BTN_SRIGHT);
#ifdef EMU_PS1
    case RETRO_DEVICE_ID_JOYPAD_X:      return !!(b & BTN_RUN);    // segitiga
    case RETRO_DEVICE_ID_JOYPAD_Y:      return !!(b & BTN_MAP);    // kotak
#endif
    default: return 0;
  }
}

// ---- file save ----
static int write_all(const char* path, const void* p, size_t n) {
  char tmp[600]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
  FILE* f = fopen(tmp, "wb");
  if (!f) return -1;
  const int ok = fwrite(p, 1, n, f) == n;
  if (fclose(f) != 0 || !ok) { remove(tmp); return -1; }
  return rename(tmp, path);
}
static size_t read_into(const char* path, void* p, size_t n) {
  FILE* f = fopen(path, "rb");
  if (!f) return 0;
  const size_t r = fread(p, 1, n, f); fclose(f);
  return r;
}
static uint8_t* sram_last;
static void sram_flush(const char* path) {
  const size_t n = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
  uint8_t* p = (uint8_t*)retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
  if (!n || !p) return;
  if (!sram_last) { sram_last = malloc(n); if (sram_last) memcpy(sram_last, p, n); return; }
  if (memcmp(sram_last, p, n) != 0 && write_all(path, p, n) == 0) memcpy(sram_last, p, n);
}
static void state_save(const char* path) {
  const size_t n = retro_serialize_size(); void* p = malloc(n);
  if (p && retro_serialize(p, n)) printf("state %s\n", write_all(path, p, n) == 0 ? "disimpan" : "gagal disimpan");
  free(p);
}
static void state_load(const char* path) {
  const size_t n = retro_serialize_size(); void* p = malloc(n);
  if (p && read_into(path, p, n) == n) retro_unserialize(p, n);
  free(p);
}
static void on_signal(int s) { (void)s; stop = 1; }

int main(int argc, char** argv) {
  const char *rom = NULL, *dev = "/dev/spidev0.0", *dump = NULL;
  uint32_t hz = 40000000; int hs = 54, limit = 0;
  for (int i = 1; i + 1 < argc; i += 2) {
    if (!strcmp(argv[i], "-rom")) rom = argv[i + 1];
    else if (!strcmp(argv[i], "-hs")) hs = atoi(argv[i + 1]);
    else if (!strcmp(argv[i], "-spihz")) hz = (uint32_t)strtoul(argv[i + 1], NULL, 0);
    else if (!strcmp(argv[i], "-spidev")) dev = argv[i + 1];
    else if (!strcmp(argv[i], "-dump")) { dump = argv[i + 1]; limit = 600; }   // tes tanpa SPI
  }
  if (!rom) { fprintf(stderr, "pakai: %s -rom FILE\n", argv[0]); return 1; }
  snprintf(dir, sizeof dir, "%s", rom);
  { char* s = strrchr(dir, '/'); if (s) *s = 0; else snprintf(dir, sizeof dir, "."); }
  char sav[560], st[560];
  snprintf(sav, sizeof sav, "%s.sav", rom); snprintf(st, sizeof st, "%s.state", rom);
#ifdef EMU_J2ME
  { static const char* const sz[] = { "240x320", "176x208", "128x160", "320x240" };   // ambil ukuran dari nama file bila ada
    for (int i = 0; i < 4; i++) if (strstr(rom, sz[i])) j2me_screen = sz[i]; }
#endif

  retro_set_environment(cb_env);
  retro_init();
  retro_set_video_refresh(cb_video); retro_set_audio_sample(cb_audio); retro_set_audio_sample_batch(cb_audio_batch);
  retro_set_input_poll(cb_poll); retro_set_input_state(cb_input);

  struct retro_system_info si; retro_get_system_info(&si);
  struct retro_game_info gi; memset(&gi, 0, sizeof gi); gi.path = rom;
  if (!si.need_fullpath) {
    FILE* f = fopen(rom, "rb");
    if (!f) { perror(rom); return 1; }
    fseek(f, 0, SEEK_END); const long n = ftell(f); rewind(f);
    void* p = n > 0 ? malloc((size_t)n) : NULL;
    if (!p || fread(p, 1, (size_t)n, f) != (size_t)n) { fprintf(stderr, "gagal baca ROM\n"); return 1; }
    fclose(f); gi.data = p; gi.size = (size_t)n;
  }
  if (!retro_load_game(&gi)) { fprintf(stderr, "ROM ditolak core\n"); return 1; }
  { const size_t n = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM); void* p = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    if (n && p) read_into(sav, p, n); }
  sram_flush(sav);                                   // catat isi awal

  struct retro_system_av_info av; retro_get_system_av_info(&av);
  const double step = 1.0 / (av.timing.fps > 1 ? av.timing.fps : 60.0);
  snd_set_rate(av.timing.sample_rate);                 // EMU_SND_V1

  signal(SIGTERM, on_signal); signal(SIGINT, on_signal);
  pal_reset();
#ifdef EMU_PS1
  pal_cube();                                        // warna 3D terlalu banyak untuk palet adaptif
#endif
  pthread_t th;
  if (!dump) {
    if (vtx_open(dev, hz, hs) < 0) { fprintf(stderr, "link SPI gagal dibuka\n"); return 1; }
    pthread_create(&th, NULL, tx_thread, NULL);
  }

  double next = now_s(), tlog = next, tsram = next;
  t_ok = next;
  unsigned prevq = 0, f0 = 0, s0 = 0;
  while (!stop) {
#ifdef EMU_J2ME
    j2me_keypad();
#endif
    retro_run();
    frames++;
    const double t = now_s();
    next += step;
    const int late = t > next + step;                 // ketinggalan: lewati konversi layar, emulasi tetap jalan
    if (!late || (frames & 3) == 0) {
      convert();
      if (!dump) {
        pthread_mutex_lock(&mu);
        memcpy(q_pix, out_pix, sizeof q_pix); memcpy(q_pal, pal, sizeof q_pal); pending = 1;
        pthread_cond_signal(&cv);
        pthread_mutex_unlock(&mu);
      }
    }
    if (dump) { if (frames >= limit) break; continue; }

    const unsigned q = vtx_buttons & (BTN_QSAVE | BTN_QLOAD), rise = q & ~prevq;
    prevq = q;
    if (rise & BTN_QSAVE) state_save(st); else if (rise & BTN_QLOAD) state_load(st);
    if (vtx_buttons & BTN_QUIT) break;
    if (t - t_ok > (ever_ok ? 4.0 : 25.0)) { printf("link ke S3 putus\n"); break; }
    if (t - tsram > 5.0) { sram_flush(sav); tsram = t; }
    if (t - tlog >= 5.0) {
      printf("emu=%.1f fps  kirim=%.1f fps\n", (frames - f0) / (t - tlog), (sent - s0) / (t - tlog)); fflush(stdout);
      f0 = frames; s0 = sent; tlog = t;
    }
    if (next > t) usleep((useconds_t)((next - t) * 1e6));
    else if (t - next > 0.25) next = t;
  }
  sram_flush(sav);
  if (dump) {                                         // tes: tulis frame terakhir sebagai PPM
    FILE* f = fopen(dump, "wb");
    if (f) {
      fprintf(f, "P6\n%d %d\n255\n", VF_W, VF_H);
      for (int i = 0; i < VF_W * VF_H; i++) { const uint16_t c = pal[out_pix[i]];
        const uint8_t rgb[3] = { (uint8_t)((c >> 11) * 255 / 31), (uint8_t)(((c >> 5) & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31) };
        fwrite(rgb, 1, 3, f); }
      fclose(f);
    }
    printf("frames=%d palet=%d kubus=%d\n", frames, npal, cube);
  }
  return 0;
}

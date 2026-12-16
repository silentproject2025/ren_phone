// emu.c -- frontend libretro kecil untuk Luckfox: GBA (gpSP) / NES (QuickNES), layar di ESP32-S3 lewat SPI.   // EMU_LFX_V1
//   ./emugba -rom /path/game.gba [-hs 54] [-spihz 40000000]      ./emunes -rom /path/game.nes
// Tombol datang dari HP (vframe.h). Tanpa suara. Save baterai = <rom>.sav, save state (QS/QL) = <rom>.state.
#define _GNU_SOURCE
#include <string.h>
#include <stdarg.h>
#include <signal.h>
#include <pthread.h>
#include "vtx.h"
#include "libretro.h"

static uint16_t frame[320 * 512];          // salinan frame terakhir dari core (RGB565)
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
  if (fh >= 240) { sy0 = 8; sh = fh - 16; }                    // buang overscan NES
  const int dh = VF_H;
  int dw = (fw == 240) ? 300 : 267;
  const int ox = (VF_W - dw) / 2;
  memset(out_pix, 0, sizeof out_pix);                          // indeks 0 = hitam di kedua mode
  for (int again = 0; again < 2; again++) {
    int over = 0;
    for (int y = 0; y < dh && !over; y++) {
      const uint16_t* s = frame + (sy0 + y * sh / dh) * 320;
      uint8_t* d = out_pix + y * VF_W + ox;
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
    if (vtx_send(s_pix, s_pal) == 0) { t_ok = now_s(); ever_ok = 1; sent++; }
  }
  return NULL;
}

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
    default: return false;
  }
}
static void cb_video(const void* data, unsigned w, unsigned h, size_t pitch) {
  if (!data) return;
  fw = w > 320 ? 320 : w; fh = h > 512 ? 512 : h;
  for (unsigned y = 0; y < fh; y++) memcpy(frame + y * 320, (const uint8_t*)data + y * pitch, fw * 2);
}
static void cb_audio(int16_t l, int16_t r) { (void)l; (void)r; }
static size_t cb_audio_batch(const int16_t* d, size_t n) { (void)d; return n; }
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

  signal(SIGTERM, on_signal); signal(SIGINT, on_signal);
  pal_reset();
  pthread_t th;
  if (!dump) {
    if (vtx_open(dev, hz, hs) < 0) { fprintf(stderr, "link SPI gagal dibuka\n"); return 1; }
    pthread_create(&th, NULL, tx_thread, NULL);
  }

  double next = now_s(), tlog = next, tsram = next;
  t_ok = next;
  unsigned prevq = 0, f0 = 0, s0 = 0;
  while (!stop) {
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

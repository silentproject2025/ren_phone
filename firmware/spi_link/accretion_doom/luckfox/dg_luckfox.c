// dg_luckfox.c -- platform doomgeneric: gambar dikirim ke ESP32-S3 lewat SPI, tombol diterima balik.
//   ./doom -iwad doom1.wad [-hs 54] [-spihz 40000000] [-spidev /dev/spidev0.0] [-mouse 8] [-nosparse]
#define _GNU_SOURCE
#include <string.h>
#include "vtx.h"
#include "doomkeys.h"
#include "doomgeneric.h"
#include "doomstat.h"      // DOOM_QSAVE_V1: gamestate, usergame, players
#include "d_loop.h"        // gametic
#include "g_game.h"        // G_SaveGame, G_LoadGame
#include "p_saveg.h"       // P_SaveGameFile

extern uint16_t DG_PalWire[256];           // RGB565 byte-swap (dari i_video.c)
extern const unsigned char* DG_FrameSrc;   // frame 320x200 indeks palet
extern char* savegamedir;                  // DOOM_QSAVE_V1 (d_main.c): "<cwd>/.savegame/", cwd = folder "SD" Luckfox
extern char* iwadfile;
int DG_FileExists(const char* path);       // port_files.c

static const char* opt_dev = "/dev/spidev0.0";
static uint32_t opt_hz = 40000000;
static int opt_gpio = 54;
static int opt_mouse = 8;   // pengali geser-lihat: piksel jari x N (g_game.c: angleturn -= mousex*8; 8192 = 1 putaran penuh)

#include <pthread.h>

// ---------------------------------------------------------------------------------------------------------------------
// DOOM_QSAVE_V1 -- simpan cepat, muat cepat, simpan otomatis saat keluar.
// Slot 4 = simpan cepat, slot 5 = simpan otomatis (dua slot terakhir menu Save DOOM; slot 0-3 aman untuk simpanan manual).
// File ada di <folder SD>/.savegame/ (doomsav4.dsg, doomsav5.dsg) + doomlast.txt = "slot nama-wad" simpanan terbaru.
// Muat cepat memuat simpanan terbaru (bisa dari simpan otomatis sesi lalu = "lanjut main"), tidak memuat kalau WAD-nya beda.
// ---------------------------------------------------------------------------------------------------------------------
#define QS_SLOT 4
#define AS_SLOT 5

static void say(const char* m) { players[consoleplayer].message = (char*)m; }

static const char* wad_base(void) {
  const char* s = iwadfile ? strrchr(iwadfile, '/') : NULL;
  return s ? s + 1 : (iwadfile ? iwadfile : "");
}
static void last_path(char* out, size_t n) { snprintf(out, n, "%sdoomlast.txt", savegamedir ? savegamedir : ""); }
static void last_write(int slot) {
  char p[256]; last_path(p, sizeof p);
  FILE* f = fopen(p, "w");
  if (f) { fprintf(f, "%d %s\n", slot, wad_base()); fclose(f); }
}
// slot terakhir, -1 = tidak ada catatan, -2 = catatan dari WAD lain
static int last_read(void) {
  char p[256], w[128] = ""; int s = -1;
  last_path(p, sizeof p);
  FILE* f = fopen(p, "r");
  if (!f) return -1;
  if (fscanf(f, "%d %127s", &s, w) < 1) s = -1;
  fclose(f);
  if (s < 0 || s > 5) return -1;
  if (w[0] && strcmp(w, wad_base()) != 0) return -2;
  return s;
}
static int slot_exists(int s) { return DG_FileExists(P_SaveGameFile(s)); }

static int can_save(void) {
  return gamestate == GS_LEVEL && usergame && !netgame && !demoplayback && players[consoleplayer].playerstate != PST_DEAD;
}

static void quick_save(void) {
  if (menuactive || !can_save()) { say("CAN'T QUICKSAVE"); return; }
  G_SaveGame(QS_SLOT, "QUICKSAVE");     // diproses engine dalam 1-2 tic; DOOM sendiri menampilkan "game saved."
  last_write(QS_SLOT);
}

static void quick_load(void) {
  if (netgame || menuactive) return;
  const int last = last_read();
  if (last == -2) { say("SAVE IS FROM ANOTHER WAD"); return; }
  const int order[3] = { last, QS_SLOT, AS_SLOT };
  for (int i = 0; i < 3; i++) {
    const int s = order[i];
    if (s < 0 || !slot_exists(s)) continue;
    char name[256];
    snprintf(name, sizeof name, "%s", P_SaveGameFile(s));
    G_LoadGame(name);
    return;
  }
  say("NO QUICKSAVE YET");
}

// Keluar: simpan otomatis dulu (kalau sedang di dalam level), baru berhenti. Dipanggil berulang tiap tic; aman.
static int quit_state;      // 0 = belum, 1 = menunggu simpanan selesai
static int quit_tic0;
static double quit_t0;
static void quit_request(const char* why) {
  if (quit_state) return;
  printf("%s\n", why); fflush(stdout);
  if (!can_save()) exit(0);
  G_SaveGame(AS_SLOT, "AUTOSAVE");
  last_write(AS_SLOT);
  quit_state = 1; quit_tic0 = gametic; quit_t0 = now_s();
}
static void quit_poll(void) {   // dipanggil tiap frame: G_DoSaveGame jalan dalam 1-2 tic setelah permintaan
  if (quit_state && (gametic - quit_tic0 >= 6 || now_s() - quit_t0 > 2.5)) { printf("simpan otomatis selesai\n"); fflush(stdout); exit(0); }
}

extern volatile int lfx_snd_on;                      // LFX_SND_V1: snd_luckfox.c
#ifndef LFX_SND_GATE                                 // LFX_SND_GATE_V1: 1 = potongan PCM yang semuanya nol tidak dikirim
#define LFX_SND_GATE 1
#endif
#ifndef LFX_SND_MIN                                  // LFX_SND_BATCH_V1: sampel minimum per paket PCM (11025 Hz). 640 = ~58 ms
#define LFX_SND_MIN 640
#endif
int lfx_snd_pull(int16_t* out, int maxn, int minn);
static pthread_t tx_thr;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static uint8_t  slot_pix[2][VF_W * VF_H];
static uint16_t slot_pal[2][256];
static int ready = -1, sending = -1;                 // indeks slot, -1 = tidak ada
static volatile unsigned sent, fail;
static volatile double t_ok; static volatile int ever_ok;

static void* tx_thread(void* a) {
  (void)a;
  for (;;) {
    pthread_mutex_lock(&mu);
    while (ready < 0) pthread_cond_wait(&cv, &mu);
    sending = ready; ready = -1;
    int s = sending;
    pthread_mutex_unlock(&mu);

    if (vtx_send(slot_pix[s], slot_pal[s]) == 0) {
      sent++; t_ok = now_s(); ever_ok = 1;
      lfx_snd_on = (vtx_aud_out == 3);                         // LFX_SND_V1: HP membuka speaker untuk PCM
      for (int k = 0; k < 2 && lfx_snd_on; k++) {              // paling banyak 2 paket per frame; tunggu >= 256 sampel (~23 ms)
        int16_t pb[1024]; const int n = lfx_snd_pull(pb, 1024, LFX_SND_MIN);
        if (n <= 0) break;
#if LFX_SND_GATE
        { int z = 1; for (int i = 0; i < n; i++) if (pb[i]) { z = 0; break; } if (z) continue; }   // hening: HP mengisi hening sendiri
#endif
        if (vtx_send_pcm(pb, n) != 0) break;
      }
    } else fail++;

    pthread_mutex_lock(&mu);
    sending = -1;
    pthread_mutex_unlock(&mu);
  }
  return NULL;
}

void DG_Init(void) {
  if (vtx_open(opt_dev, opt_hz, opt_gpio) < 0) { fprintf(stderr, "link SPI gagal dibuka\n"); exit(1); }
  pthread_create(&tx_thr, NULL, tx_thread, NULL);
}

// Doom hanya menyalin frame ke slot kosong, lalu lanjut render. Pengiriman SPI jalan di thread sendiri,
// jadi waktu per frame = max(render, kirim), bukan jumlahnya. Kalau pengirim masih sibuk, frame lama ditimpa.
void DG_DrawFrame(void) {
  static double tp; static unsigned sent0, pk0, fr0;
  quit_poll();                                                    // DOOM_QSAVE_V1
  if (!DG_FrameSrc) return;
  double t = now_s();

  pthread_mutex_lock(&mu);
  int w = (sending == 0) ? 1 : 0;      // slot yang tidak sedang dikirim
  ready = -1;                          // klaim slot w (frame pending lama dibuang)
  pthread_mutex_unlock(&mu);

  memcpy(slot_pix[w], DG_FrameSrc, VF_W * VF_H);
  for (int i = 0; i < 256; i++) slot_pal[w][i] = (uint16_t)((DG_PalWire[i] >> 8) | (DG_PalWire[i] << 8));

  pthread_mutex_lock(&mu);
  ready = w;
  pthread_cond_signal(&cv);
  pthread_mutex_unlock(&mu);

  // DOOM_PLAY_V1: layar ESP32 hilang -> berhenti sendiri supaya daemon file bisa kembali.
  if (!t_ok) t_ok = t;
  if (t - t_ok > (ever_ok ? 4.0 : 25.0)) quit_request("link ke S3 putus, doom berhenti");   // DOOM_QSAVE_V1: simpan otomatis dulu
  if (t - tp >= 2.0) {
    unsigned s = sent, pk = vtx_pkts, fr = vtx_frames;
    printf("kirim=%.1f fps  S3 tampil=%u fps  drop=%u  gagal=%u  paket/frame=%.1f%s%s\n", (s - sent0) / (t - tp), vtx_s3_fps, vtx_s3_drop, fail,
           fr != fr0 ? (double)(pk - pk0) / (fr - fr0) : 0.0, (vtx_caps & VTX_CAP_SPARSE) && vtx_use_sparse ? " [jarang]" : "", (vtx_caps & VTX_CAP_MOUSE) ? " [mouse]" : "");
    if (lfx_snd_on) printf("suara aktif (PCM ke speaker HP)\n");
    { char pl[300]; if (vtx_prof_line(pl, sizeof pl)) printf("%s\n", pl); }   // LFX_PROF_V1
    fflush(stdout); sent0 = s; pk0 = pk; fr0 = fr; tp = t;
  }
}

// Geser-lihat dari layar HP (hook di i_input.c). Dipanggil dari thread utama; angka diisi thread pengirim.
int DG_MouseTake(void) {
  int dx = __atomic_exchange_n(&vtx_mouse_acc, 0, __ATOMIC_RELAXED);
  if (dx > 4000) dx = 4000; else if (dx < -4000) dx = -4000;     // jaga2: satu lonjakan tidak boleh memutar berkali-kali
  return dx * opt_mouse;
}

uint32_t DG_GetTicksMs(void) { return (uint32_t)(uint64_t)(now_s() * 1000.0); }
void DG_SleepMs(uint32_t ms) { usleep(ms * 1000); }
void DG_SetWindowTitle(const char* t) { (void)t; }

int DG_GetKey(int* pressed, unsigned char* key) {
  // Satu tombol bisa jadi dua tombol DOOM (FIRE juga ENTER supaya bisa memilih di menu).
  static const struct { uint16_t btn; unsigned char k; } map[] = {
    { BTN_UP, KEY_UPARROW }, { BTN_DOWN, KEY_DOWNARROW }, { BTN_LEFT, KEY_LEFTARROW }, { BTN_RIGHT, KEY_RIGHTARROW },
    { BTN_FIRE, KEY_FIRE }, { BTN_FIRE, KEY_ENTER }, { BTN_USE, KEY_USE }, { BTN_MENU, KEY_ESCAPE },
    { BTN_OK, KEY_ENTER }, { BTN_SLEFT, KEY_STRAFE_L }, { BTN_SRIGHT, KEY_STRAFE_R }, { BTN_RUN, KEY_RSHIFT }, { BTN_MAP, KEY_TAB } };
  static unsigned down;                    // bit ke-i = map[i] sedang ditekan
  if (vtx_buttons & BTN_QUIT) quit_request("S3 minta keluar");   // DOOM_PLAY_V1 + DOOM_QSAVE_V1 (simpan otomatis lalu keluar)
  {                                                               // DOOM_QSAVE_V1: satu aksi per penekanan (tepi naik)
    static unsigned prevq;
    const unsigned q = vtx_buttons & (BTN_QSAVE | BTN_QLOAD), rise = q & ~prevq;
    prevq = q;
    if (!quit_state) { if (rise & BTN_QSAVE) quick_save(); else if (rise & BTN_QLOAD) quick_load(); }
  }
  {                                                               // WPN_BTN_V1: satu langkah senjata per ketukan (tepi naik)
    static unsigned prevw;
    const unsigned w = vtx_wpn & 3, rise = w & ~prevw;
    prevw = w;
    if (!quit_state && gamestate == GS_LEVEL) { if (rise & 1) G_StepWeapon(-1); else if (rise & 2) G_StepWeapon(1); }
  }
  for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++) {
    int now = (vtx_buttons & map[i].btn) != 0, was = (down >> i) & 1;
    if (now != was) { down ^= 1u << i; *pressed = now; *key = map[i].k; return 1; }
  }
  return 0;
}

int main(int argc, char** argv) {
  for (int i = 1; i + 1 < argc; i++) {
    if (!strcmp(argv[i], "-hs")) opt_gpio = atoi(argv[i + 1]);
    else if (!strcmp(argv[i], "-spihz")) opt_hz = (uint32_t)strtoul(argv[i + 1], NULL, 0);
    else if (!strcmp(argv[i], "-spidev")) opt_dev = argv[i + 1];
    else if (!strcmp(argv[i], "-mouse")) opt_mouse = atoi(argv[i + 1]);
  }
  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "-nosparse")) vtx_use_sparse = 0;
  doomgeneric_Create(argc, argv);
  for (;;) doomgeneric_Tick();
}

#!/usr/bin/env python3
"""EMU_SND_V1: suara emulator GBA / NES (Luckfox) ke speaker atau TWS HP.

Sebelum: frontend emulator di Luckfox (firmware/spi_link/emu/emu.c, core gpSP dan QuickNES) membuang semua audio
(cb_audio kosong), jadi GBA dan NES di app Emulator selalu bisu.

Sesudah:
  Luckfox (emu.c): sampel stereo dari core (GBA 32768 Hz, NES 44100 Hz) dijadikan mono lalu di-resample dengan box filter
    ke 22050 Hz, masuk ring kecil, dan dikirim ke HP oleh thread pengirim sesudah tiap frame video: paket 'A' format 2
    (PCM s16 mono 22050 Hz). Hanya aktif kalau HP menyatakan siap (byte [17] paket INPUT = 3, sama seperti suara Doom).
    Kalau antrean > ~186 ms, sampel lama dilompati supaya suara tidak makin telat.
  Luckfox (vtx.h): vtx_send_pcm_fmt(pcm, n, fmt); vtx_send_pcm() tetap ada (fmt 1) jadi Doom tidak berubah.
  HP (doom_renphone.ino): emuSys 1/2 ikut membuka jalur PCM (doomPcmOpen(22050)) dan menerima paket 'A' format 2.
    Jalur keluar = yang sama dengan Doom: speaker, atau TWS lewat CAM kalau Output = Bluetooth dan DOOM_TWS_V1 terpasang.
  Format 1 (Doom, 11025 Hz) dan 2 (emulator, 22050 Hz) tidak saling nyasar: HP hanya menerima format yang cocok dengan
  sistem yang sedang jalan. HP lama mengabaikan format 2; Luckfox lama tetap bisu. Video AVI (emuSys 3) tidak berubah.

Berkas yang diubah (semuanya SUDAH ada, tidak ada berkas baru; semuanya sudah ikut dibuild/disalin workflow):
  firmware/spi_link/emu/emu.c, firmware/spi_link/accretion_doom/luckfox/vtx.h  (dibuild release-luckfox.yml)
  firmware/phone/doom_renphone.ino                                              (disalin build-firmware.yml)
  CHANGELOG-accretion-v3.md
Firmware CAM TIDAK berubah.

SETELAH PUSH: jalankan workflow "release-luckfox" (emu.c ikut dibuild ulang karena paths-nya memuat firmware/spi_link/emu/**),
lalu tekan Update Luckfox di HP supaya emugba/emunes baru terpasang. Tanpa itu HP baru tetap diam (Luckfox lama masih bisu).
Latensi: GBA/NES lewat TWS (A2DP) terlambat ~150-250 ms plus prefill dari gambar; lewat speaker jauh lebih kecil.
BETA: belum dikompilasi di Luckfox dan belum dites di perangkat.

Pakai dari root repo:
  python3 apply_emu_audio.py --check
  python3 apply_emu_audio.py
Idempoten. Kalau satu anchor tidak cocok persis 1x, TIDAK ADA berkas yang diubah.
"""
import sys, pathlib

CHECK = "--check" in sys.argv
MARK = "EMU_SND_V1"
EMU = pathlib.Path("firmware/spi_link/emu/emu.c")
VTX = pathlib.Path("firmware/spi_link/accretion_doom/luckfox/vtx.h")
DOOM = pathlib.Path("firmware/phone/doom_renphone.ino")
MUS = pathlib.Path("firmware/phone/musicbt_renphone.ino")
LOG = pathlib.Path("CHANGELOG-accretion-v3.md")
WF_LFX = pathlib.Path(".github/workflows/release-luckfox.yml")
WF_FW = pathlib.Path(".github/workflows/build-firmware.yml")

for p in (EMU, VTX, DOOM, LOG):
    if not p.exists():
        sys.exit(f"GAGAL: {p} tidak ada (jalankan dari root repo)")

rd = lambda p: p.read_text(encoding="utf-8", errors="surrogateescape")
wr = lambda p, t: p.write_text(t, encoding="utf-8", errors="surrogateescape")
emu, vtx, doom, cl = rd(EMU), rd(VTX), rd(DOOM), rd(LOG)

if MARK in emu or MARK in doom:
    sys.exit("sudah terpasang (EMU_SND_V1)")


def sub(text, old, new, name):
    n = text.count(old)
    if n != 1:
        sys.exit(f"GAGAL: anchor '{name}' cocok {n}x (harus 1x). Tidak ada berkas diubah.")
    return text.replace(old, new, 1)


# ---- pengaman build: semua berkas yang disentuh harus sudah ikut dibuild/disalin workflow (tidak ada berkas baru) ----
if WF_LFX.exists():
    w = rd(WF_LFX)
    if "firmware/spi_link/emu" not in w or "firmware/spi_link/accretion_doom/luckfox" not in w:
        sys.exit(f"GAGAL: {WF_LFX} tidak membuild emu / accretion_doom/luckfox. Periksa workflow dulu.")
if WF_FW.exists() and "firmware/phone/doom_renphone.ino" not in rd(WF_FW):
    sys.exit(f"GAGAL: doom_renphone.ino tidak terlihat disalin oleh {WF_FW}. Periksa workflow dulu.")
if not (pathlib.Path("firmware/spi_link/emu/Makefile").exists()):
    sys.exit("GAGAL: firmware/spi_link/emu/Makefile tidak ada")

tws_ok = MUS.exists() and "DOOM_TWS_V1" in rd(MUS)

# ---------------------------------------------------------------------------------------------------------------
# 1. vtx.h: vtx_send_pcm_fmt(); vtx_send_pcm() jadi pembungkus fmt 1 (Doom tidak berubah)
# ---------------------------------------------------------------------------------------------------------------
vtx = sub(vtx,
 "// LFX_SND_V1: satu paket audio PCM (mono s16 11025 Hz) ke HP. Hanya dari thread pengirim, sesudah vtx_send (satu jalur SPI).\n"
 "static int vtx_send_pcm(const int16_t* pcm, int n) {\n",
 "// LFX_SND_V1: satu paket audio PCM mono s16 ke HP. Hanya dari thread pengirim, sesudah vtx_send (satu jalur SPI).\n"
 "// EMU_SND_V1: fmt 1 = 11025 Hz (Doom), fmt 2 = 22050 Hz (emulator GBA/NES).\n"
 "static int vtx_send_pcm_fmt(const int16_t* pcm, int n, uint8_t fmt) {\n",
 "vtx_send_pcm header")
vtx = sub(vtx,
 "  tx[SL_HDR] = 0; tx[SL_HDR + 1] = 1;                          // [0] bit0 jeda, [1] 1 = PCM s16 mono\n",
 "  tx[SL_HDR] = 0; tx[SL_HDR + 1] = fmt;                        // [0] bit0 jeda, [1] 1 = PCM s16 mono 11025 Hz, 2 = 22050 Hz\n",
 "vtx_send_pcm fmt byte")
vtx = sub(vtx,
 "    vtx_aud_out = rx[SL_HDR + 17]; vtx_wpn = rx[SL_HDR + 18];\n  }\n  return 0;\n}\n\n// LFX_PROF_V1: satu baris rata-rata",
 "    vtx_aud_out = rx[SL_HDR + 17]; vtx_wpn = rx[SL_HDR + 18];\n  }\n  return 0;\n}\n"
 "static int vtx_send_pcm(const int16_t* pcm, int n) { return vtx_send_pcm_fmt(pcm, n, 1); }   // Doom: 11025 Hz\n\n"
 "// LFX_PROF_V1: satu baris rata-rata",
 "vtx_send_pcm end")

# ---------------------------------------------------------------------------------------------------------------
# 2. emu.c: tangkap audio core -> mono 22050 Hz -> ring -> paket 'A' format 2
# ---------------------------------------------------------------------------------------------------------------
emu = sub(emu,
 "// Tombol datang dari HP (vframe.h). Tanpa suara. Save baterai",
 "// Tombol datang dari HP (vframe.h). Suara: PCM mono 22050 Hz ke HP lewat paket 'A' format 2 (EMU_SND_V1), hanya kalau HP siap. Save baterai",
 "emu.c komentar")

SND_BLOCK = r'''// ---- EMU_SND_V1: suara GBA/NES -> HP ----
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

'''
emu = sub(emu,
 "// ---- pengirim SPI di thread sendiri (frame lama ditimpa kalau masih sibuk) ----\n",
 SND_BLOCK + "// ---- pengirim SPI di thread sendiri (frame lama ditimpa kalau masih sibuk) ----\n",
 "emu.c blok suara")
emu = sub(emu,
 "    if (vtx_send(s_pix, s_pal) == 0) { t_ok = now_s(); ever_ok = 1; sent++; }\n",
 "    if (vtx_send(s_pix, s_pal) == 0) { t_ok = now_s(); ever_ok = 1; sent++; snd_pump(); }   // EMU_SND_V1\n",
 "emu.c tx_thread")
emu = sub(emu,
 "static void cb_audio(int16_t l, int16_t r) { (void)l; (void)r; }\n"
 "static size_t cb_audio_batch(const int16_t* d, size_t n) { (void)d; return n; }\n",
 "static void cb_audio(int16_t l, int16_t r) { if (vtx_aud_out == 3) snd_feed(l, r); }   // EMU_SND_V1\n"
 "static size_t cb_audio_batch(const int16_t* d, size_t n) {\n"
 "  if (vtx_aud_out == 3) for (size_t i = 0; i < n; i++) snd_feed(d[2 * i], d[2 * i + 1]);\n"
 "  return n;\n"
 "}\n",
 "emu.c cb_audio")
emu = sub(emu,
 "  const double step = 1.0 / (av.timing.fps > 1 ? av.timing.fps : 60.0);\n",
 "  const double step = 1.0 / (av.timing.fps > 1 ? av.timing.fps : 60.0);\n"
 "  snd_set_rate(av.timing.sample_rate);                 // EMU_SND_V1\n",
 "emu.c laju sampel")

# ---------------------------------------------------------------------------------------------------------------
# 3. doom_renphone.ino (HP): emuSys 1/2 ikut membuka jalur PCM dan menerima paket format 2
# ---------------------------------------------------------------------------------------------------------------
doom = sub(doom,
 "static bool doomPcmOn = false;   // LFX_SND_V1: speaker terbuka untuk PCM dari doom di Luckfox\n",
 "static bool doomPcmOn = false;   // LFX_SND_V1: speaker terbuka untuk PCM dari doom di Luckfox\n"
 "#define EMU_PCM_RATE 22050      // EMU_SND_V1: suara GBA/NES; HARUS sama dgn EMU_SND_RATE di firmware/spi_link/emu/emu.c (paket 'A' format 2)\n",
 "doom define")
doom = sub(doom,
 "if(ropen == SL_OK && !emuSys && doomPcmOn && h.type == 'A' && h.len > 2 && rxf[SL_HDR + 1] == 1){   // LFX_SND_V1: PCM s16 mono 11025 Hz",
 "if(ropen == SL_OK && emuSys != 3 && doomPcmOn && h.type == 'A' && h.len > 2 && rxf[SL_HDR + 1] == (emuSys ? 2 : 1)){   // LFX_SND_V1 + EMU_SND_V1: format 1 = Doom PCM s16 mono 11025 Hz, 2 = GBA/NES 22050 Hz",
 "doom terima PCM")
doom = sub(doom,
 "else if(emuSys == 0) doomPcmOn = doomPcmOpen(11025);",
 "else if(emuSys <= 2) doomPcmOn = doomPcmOpen(emuSys ? EMU_PCM_RATE : 11025);   /* EMU_SND_V1: GBA/NES ikut */",
 "doom buka PCM")

# ---------------------------------------------------------------------------------------------------------------
# 4. CHANGELOG-accretion-v3.md
# ---------------------------------------------------------------------------------------------------------------
ENTRY = ("- New: sound for the Luckfox GBA and NES emulators (EMU_SND_V1). Until now `emugba` / `emunes` threw the core's audio away. "
         "The emulator frontend now turns the core's stereo output (GBA 32768 Hz, NES 44100 Hz) into mono 22050 Hz with a box filter and sends it in "
         "`A` packets (format 2) after each video frame, only when the phone says it is ready; if more than about 186 ms piles up, the oldest audio "
         "is skipped. The phone plays it through the same path as Doom's sound: the speaker, or the earbuds when *Output* in the Music app is Bluetooth "
         "(needs `DOOM_TWS_V1`). Doom (format 1, 11025 Hz) and video audio are unchanged, and an old phone ignores format 2. "
         "After pushing, run the *release-luckfox* workflow and press *Update Luckfox* on the phone; without a new `emugba` / `emunes` the emulators stay silent. "
         "Through earbuds the sound lags the picture by roughly 150-250 ms. Not yet compiled on the Luckfox or tested on a device. Script: `apply_emu_audio.py`\n")
cl = sub(cl, "## Unreleased\n", "## Unreleased\n" + ENTRY, "CHANGELOG v3 Unreleased")

if CHECK:
    print("OK (--check): semua anchor cocok 1x, tidak ada berkas diubah")
    if not tws_ok:
        print("CATATAN: DOOM_TWS_V1 belum terpasang di musicbt_renphone.ino. Suara emulator hanya lewat speaker sampai apply_doom_tws.py dijalankan.")
    sys.exit(0)

wr(EMU, emu)
wr(VTX, vtx)
wr(DOOM, doom)
wr(LOG, cl)
print("Terpasang EMU_SND_V1:", EMU, VTX, DOOM, LOG)
if not tws_ok:
    print("CATATAN: DOOM_TWS_V1 belum terpasang di musicbt_renphone.ino. Suara emulator hanya lewat speaker sampai apply_doom_tws.py dijalankan.")
print("Berikutnya: push, jalankan workflow release-luckfox, lalu Update Luckfox di HP.")

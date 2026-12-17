#!/usr/bin/env python3
"""DOOM_TWS_V1: suara Doom (Luckfox) lewat TWS, bukan cuma speaker.

Sebelum: PCM Doom (s16 mono 11025 Hz, datang dari Luckfox lewat SPI link, LFX_SND_V1) selalu masuk ke speaker I2S
lewat doomPcmPush() -> spkLiveWrite(). Output = Bluetooth di app Musik tidak berpengaruh ke Doom.

Sesudah: kalau Output = Bluetooth dan TWS tersambung, doomPcmOpen() membuka jalur yang SAMA dengan telepon
(call_renphone.ino): musExtBegin() -> RP_PREFILL kecil -> header WAV 11025 Hz mono ke ring musExt. CAM mengenali header
"RIFF/WAVE", melewati Helix, meresample ke 44,1 kHz stereo, lalu A2DP ke TWS. doomPcmPush() menulis PCM ke ring itu
dan membuang paket baru kalau antrean di CAM > 300 ms (turun lagi di bawah 150 ms), supaya suara tidak makin telat.
Kalau TWS tidak tersambung / Output = Speaker / link CAM gagal: jalur speaker lama persis (tidak ada perubahan).
doomPcmClose() menutup stream (RP_STOP) dan mengembalikan prefill CAM ke bawaan.

Latensi A2DP (SBC) tetap ~150-250 ms ditambah prefill (bawaan 16 KB PCM CAM ~ 93 ms). Suara akan telat dari gambar.
Ubah dengan -DDOOM_TWS_PREFILL=8192 (lebih kecil = lebih cepat tapi gampang putus-putus), -DDOOM_TWS_BACKLOG_HI/LO,
atau matikan total dengan -DDOOM_TWS=0.

Berkas yang diubah (semuanya SUDAH ada dan SUDAH disalin oleh .github/workflows/build-firmware.yml, tidak ada berkas baru):
  firmware/phone/musicbt_renphone.ino, firmware/phone/doom_renphone.ino (komentar saja), CHANGELOG.md
Firmware CAM (cam_bt_coprocessor) TIDAK berubah: mode WAV dan RP_PREFILL sudah ada.
BETA: belum dikompilasi / dites di perangkat.

Pakai dari root repo:
  python3 apply_doom_tws.py --check
  python3 apply_doom_tws.py
Idempoten. Kalau satu anchor tidak cocok persis 1x, TIDAK ADA berkas yang diubah.
"""
import sys, pathlib

CHECK = "--check" in sys.argv
MARK = "DOOM_TWS_V1"
MUS = pathlib.Path("firmware/phone/musicbt_renphone.ino")
DOOM = pathlib.Path("firmware/phone/doom_renphone.ino")
LOG = pathlib.Path("CHANGELOG.md")
WF = pathlib.Path(".github/workflows/build-firmware.yml")

for p in (MUS, DOOM, LOG):
    if not p.exists():
        sys.exit(f"GAGAL: {p} tidak ada (jalankan dari root repo)")

rd = lambda p: p.read_text(encoding="utf-8", errors="surrogateescape")
wr = lambda p, t: p.write_text(t, encoding="utf-8", errors="surrogateescape")
mus, doom, cl = rd(MUS), rd(DOOM), rd(LOG)

if MARK in mus:
    sys.exit("sudah terpasang (DOOM_TWS_V1)")


def sub(text, old, new, name):
    n = text.count(old)
    if n != 1:
        sys.exit(f"GAGAL: anchor '{name}' cocok {n}x (harus 1x). Tidak ada berkas diubah.")
    return text.replace(old, new, 1)


# ---- pengaman build: berkas yang disentuh harus ikut disalin workflow (pelajaran dari build yang gagal karena berkas baru) ----
if WF.exists():
    wf = rd(WF)
    for f in ("musicbt_renphone.ino", "doom_renphone.ino"):
        if f"firmware/phone/{f}" not in wf and "firmware/phone/*.ino" not in wf:
            sys.exit(f"GAGAL: {f} tidak terlihat disalin oleh {WF}. Periksa workflow dulu.")
    # doom_renphone.ino mungkin disalin lewat loop/glob; yang penting patch ini tidak membuat berkas baru di firmware/phone/.

# ---------------------------------------------------------------------------------------------------------------
# 1. musicbt_renphone.ino: helper + doomPcmOpen / doomPcmPush / doomPcmClose
# ---------------------------------------------------------------------------------------------------------------
OPEN_OLD = "bool doomPcmOpen(uint32_t sr) {\n  if (dpcmRun) return true;\n"
OPEN_NEW = r'''// DOOM_TWS_V1: suara Doom ke TWS lewat CAM (jalur yang sama dgn telepon: header WAV -> CAM resample 44,1 kHz stereo -> A2DP).
#ifndef DOOM_TWS
#define DOOM_TWS 1
#endif
#ifndef DOOM_TWS_PREFILL
#define DOOM_TWS_PREFILL 16384     // byte PCM 44,1 kHz stereo di CAM sebelum mulai diputar (~93 ms). Kecil = cepat, tapi gampang putus
#endif
#ifndef DOOM_TWS_BACKLOG_HI
#define DOOM_TWS_BACKLOG_HI 300    // ms: antrean di CAM lebih dari ini -> buang paket baru
#endif
#ifndef DOOM_TWS_BACKLOG_LO
#define DOOM_TWS_BACKLOG_LO 150    // ms: di bawah ini -> terima lagi
#endif
#ifndef RP_PREFILL
#define RP_PREFILL 'Y'
#endif
void musExtEnd();                  // didefinisikan di bawah
static bool dpcmBt = false, dpcmBtDrop = false;
static uint32_t dpcmBtSent = 0, dpcmBtRate = 11025;   // dpcmBtSent = sampel yang SUDAH masuk ring musExt
static void dpcmWavHdr(uint8_t* h, uint32_t sr) {     // 44 byte, PCM16 mono; CAM mengabaikan panjang data
  static const uint8_t T[44] = { 'R','I','F','F', 0xF0,0xFF,0xFF,0x7F, 'W','A','V','E', 'f','m','t',' ', 16,0,0,0, 1,0, 1,0,
                                 0,0,0,0, 0,0,0,0, 2,0, 16,0, 'd','a','t','a', 0xD0,0xFF,0xFF,0x7F };
  memcpy(h, T, 44);
  const uint32_t br = sr * 2u;
  for (int i = 0; i < 4; i++) { h[24 + i] = (uint8_t)(sr >> (8 * i)); h[28 + i] = (uint8_t)(br >> (8 * i)); }
}
bool doomPcmOpen(uint32_t sr) {
  if (dpcmRun || dpcmBt) return true;
#if DOOM_TWS
  if (!musOutSpk && musBtOn && !musExt) {          // Output = Bluetooth: coba TWS dulu; gagal -> jatuh ke speaker di bawah
    btCcEnabled(); musBegin();
    const int rc = musExtBegin();                  // tunggu link CAM + TWS (maks ~2,5 dtk, sama spt video)
    if (rc == 0) {
      uint8_t pf[2] = { (uint8_t)(DOOM_TWS_PREFILL & 0xFF), (uint8_t)(DOOM_TWS_PREFILL >> 8) };
      rpSend(Serial1, RP_PREFILL, pf, 2);          // CAM lama mengabaikan ini (prefill bawaan 32 KB)
      uint8_t hdr[44];
      dpcmWavHdr(hdr, sr);
      musExtWrite(hdr, 44);
      dpcmBtSent = 0; dpcmBtDrop = false; dpcmBtRate = sr ? sr : 11025; dpcmBt = true;
      return true;
    }
    if (rc == 2) musExtEnd();                      // 'E' sempat terkirim tapi CAM tidak menjawab: bersihkan
  }
#endif
'''
mus = sub(mus, OPEN_OLD, OPEN_NEW, "doomPcmOpen")

PUSH_OLD = "void doomPcmPush(const int16_t* p, int n) {\n  if (!dpcmRun || !dpcmRing || n <= 0) return;\n"
PUSH_NEW = r'''void doomPcmPush(const int16_t* p, int n) {
#if DOOM_TWS
  if (dpcmBt) {                                    // DOOM_TWS_V1: TWS lewat CAM
    if (n <= 0) return;
    if (!musExtActive()) { dpcmBt = false; return; }   // CAM restart / TWS putus: Doom lanjut tanpa suara (sama spt telepon)
    const uint32_t played = musExtClockMs();       // ms yang sudah diputar CAM; 0 = belum mulai
    if (played) {
      const int backlog = (int)((uint64_t)dpcmBtSent * 1000u / dpcmBtRate) - (int)played;
      if (backlog > DOOM_TWS_BACKLOG_HI) dpcmBtDrop = true;
      else if (backlog < DOOM_TWS_BACKLOG_LO) dpcmBtDrop = false;
    }
    if (dpcmBtDrop) return;
    dpcmBtSent += musExtWrite((const uint8_t*)p, (uint32_t)n * 2u) / 2u;   // ring penuh: yang kelebihan dibuang
    return;
  }
#endif
  if (!dpcmRun || !dpcmRing || n <= 0) return;
'''
mus = sub(mus, PUSH_OLD, PUSH_NEW, "doomPcmPush")

CLOSE_OLD = "void doomPcmClose() {\n  if (!dpcmRun) return;\n"
CLOSE_NEW = r'''void doomPcmClose() {
#if DOOM_TWS
  if (dpcmBt) {                                    // DOOM_TWS_V1
    dpcmBt = false;
    musExtEnd();
    uint8_t pf[2] = { 0, 0 };                      // 0 = kembali ke prefill bawaan CAM
    rpSend(Serial1, RP_PREFILL, pf, 2);
    return;
  }
#endif
  if (!dpcmRun) return;
'''
mus = sub(mus, CLOSE_OLD, CLOSE_NEW, "doomPcmClose")

# ---------------------------------------------------------------------------------------------------------------
# 2. doom_renphone.ino: komentar yang sudah basi (suara Doom sekarang lewat Luckfox + speaker/TWS)
# ---------------------------------------------------------------------------------------------------------------
doom = sub(doom,
 "// 4. NON-AUDIO (permintaan user) -- DOOM_NO_AUDIO di hw_conf.h, DG_PCM\n//    dibiarkan nullptr (default dari DoomSound.cpp bawaan library),\n//    tidak ada satupun include DoomSound.h di sini.\n",
 "// 4. AUDIO: engine lokal tetap tanpa suara (DOOM_NO_AUDIO di hw_conf.h, DG_PCM nullptr, tidak ada include DoomSound.h).\n//    Suara hanya ada saat Doom jalan di Luckfox: PCM s16 mono 11025 Hz datang lewat SPI link (LFX_SND_V1) ->\n//    doomPcmPush() di musicbt_renphone.ino -> speaker, atau TWS lewat CAM kalau Output = Bluetooth (DOOM_TWS_V1).\n",
 "komentar audio")
doom = sub(doom,
 "doomPcmOn = doomPcmOpen(11025);   // LFX_SND_V1: suara Doom lewat speaker; gagal = Doom tetap jalan tanpa suara",
 "doomPcmOn = doomPcmOpen(11025);   // LFX_SND_V1: suara Doom lewat speaker, atau TWS kalau Output = Bluetooth (DOOM_TWS_V1); gagal = Doom tetap jalan tanpa suara",
 "doomPcmOpen call")

# ---------------------------------------------------------------------------------------------------------------
# 3. CHANGELOG
# ---------------------------------------------------------------------------------------------------------------
ENTRY = ("- New: Doom sound can play through the TWS earbuds (DOOM_TWS_V1). When *Output* in the Music app is Bluetooth and the earbuds are "
         "connected, the PCM that Doom on the Luckfox sends over the SPI link (11025 Hz mono) now goes the same way as phone-call audio: a WAV "
         "header and a small prefill to the ESP32-CAM, which resamples it to 44.1 kHz stereo and sends it over A2DP. If the queue in the CAM grows "
         "past 300 ms, new audio is dropped until it is under 150 ms, so the sound does not fall further behind. With Output = Speaker, or when "
         "the earbuds are not connected, Doom uses the speaker exactly as before. Bluetooth (SBC) adds roughly 150-250 ms plus the prefill, so "
         "sound lags the picture; tune with `-DDOOM_TWS_PREFILL=...` or turn off with `-DDOOM_TWS=0`. The CAM firmware is unchanged. "
         "Not yet compiled or tested on a device. Script: `apply_doom_tws.py`\n")
cl = sub(cl, "## Unreleased\n\n", "## Unreleased\n\n" + ENTRY, "CHANGELOG Unreleased")

if CHECK:
    print("OK (--check): semua anchor cocok 1x, tidak ada berkas diubah")
    sys.exit(0)

wr(MUS, mus)
wr(DOOM, doom)
wr(LOG, cl)
print("Terpasang DOOM_TWS_V1:", MUS, DOOM, LOG)

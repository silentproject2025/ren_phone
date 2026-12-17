#!/usr/bin/env python3
"""DOOM_AUDIO_V1: suara (efek) untuk engine Doom LOKAL di ESP32 (semua varian selain Accretion v3).

Sebelum: hw_conf.h memasang DOOM_NO_AUDIO dan DG_PCM tidak pernah diisi, jadi mixer DoomSound.cpp (8 kanal SFX, sudah ikut
  di-build oleh CI) diam. Accretion v3 sudah punya suara lewat Luckfox (LFX_SND_V1); varian lain bisu.
Sesudah:
  doom_renphone.ino: kelas RenPhoneDoomPCM (IDoomPCMOutput) membungkus doomPcmOpen/Push/Close dari musicbt_renphone.ino,
    jalur yang SAMA dengan Doom-di-Luckfox: speaker, atau earbuds kalau Output di app Musik = Bluetooth (DOOM_TWS_V1).
    DG_PCM diisi di doomTaskFunc() sebelum DoomGlue_Begin(). write() memaku laju ke jam nyata (doomPcmPush tidak memblokir,
    tanpa ini MixerTask berputar sekencang-kencangnya di core 0). Gagal membuka speaker -> Doom tetap jalan tanpa suara.
  hw_conf.h: RP_DOOM_AUDIO (bawaan 1; 0 = bisu seperti dulu) dan RP_DOOM_MUSIC (bawaan 0; 1 = DOOM_MUSIC_SYNTH, musik chiptune
    dari mus_synth.cpp, lebih berat di CPU/RAM, BELUM diuji).
Berkas diubah: firmware/phone/hw_conf.h, firmware/phone/doom_renphone.ino, docs, changelog. Tidak ada berkas baru yang perlu dibuild.
Tidak berpengaruh ke Accretion v3 (RP_DOOM_LOCAL=0, blok ini tidak dikompilasi).
BETA: belum dikompilasi di CI dan belum dites di perangkat.

  python3 apply_doom_audio.py --check
  python3 apply_doom_audio.py
Idempoten. Kalau satu anchor tidak cocok persis 1x, TIDAK ADA berkas yang diubah.
"""
import sys, pathlib
CHECK = "--check" in sys.argv
MARK = "DOOM_AUDIO_V1"
HW = pathlib.Path("firmware/phone/hw_conf.h")
INO = pathlib.Path("firmware/phone/doom_renphone.ino")
CL = pathlib.Path("CHANGELOG.md")
GM = pathlib.Path("docs/features/games.md")
LO = pathlib.Path("docs/doom-lfx-only.md")
RD = pathlib.Path("firmware/spi_link/accretion_doom/README.md")
for p in (HW, INO, CL, GM, LO, RD):
    if not p.exists(): sys.exit(f"GAGAL: {p} tidak ada (jalankan dari root repo)")
rd = lambda p: p.read_text(encoding="utf-8", errors="surrogateescape")
wr = lambda p, t: p.write_text(t, encoding="utf-8", errors="surrogateescape")
hw, ino, cl, gm, lo, rm = (rd(p) for p in (HW, INO, CL, GM, LO, RD))
if MARK in hw or MARK in ino: sys.exit("sudah terpasang (DOOM_AUDIO_V1)")

def sub(t, old, new, name):
    n = t.count(old)
    if n != 1: sys.exit(f"GAGAL: anchor '{name}' cocok {n}x (harus 1x). Tidak ada berkas diubah.")
    return t.replace(old, new, 1)

# ---- hw_conf.h ----
hw = sub(hw,
"// - Audio TIDAK dipakai (permintaan user, project non-audio) -- lihat\n//   DOOM_NO_AUDIO di bawah. DoomSound.cpp/DoomSound.h dari library boleh\n//   tetap ikut ke-copy di folder src/, tapi tidak akan pernah dipanggil.\n",
"// - Audio (DOOM_AUDIO_V1): efek suara lewat speaker/earbuds HP, lihat RP_DOOM_AUDIO di bawah\n//   dan RenPhoneDoomPCM di doom_renphone.ino.\n", "hw_conf komentar")
hw = sub(hw,
"// --- Audio: DIMATIKAN (permintaan user, project non-audio) ------------\n#define DOOM_NO_AUDIO\n",
"""// --- Audio (DOOM_AUDIO_V1) ---------------------------------------------
// RP_DOOM_AUDIO 1 = efek suara hidup (bawaan). 0 = bisu seperti dulu (DOOM_NO_AUDIO, DG_PCM tidak diisi).
// RP_DOOM_MUSIC 1 = ditambah musik (DOOM_MUSIC_SYNTH, mus_synth.cpp): lebih berat di CPU/RAM, belum diuji.
#ifndef RP_DOOM_AUDIO
#define RP_DOOM_AUDIO 1
#endif
#ifndef RP_DOOM_MUSIC
#define RP_DOOM_MUSIC 0
#endif
#if !RP_DOOM_AUDIO
#define DOOM_NO_AUDIO
#endif
#if RP_DOOM_AUDIO && RP_DOOM_MUSIC
#define DOOM_MUSIC_SYNTH
#endif
""", "hw_conf DOOM_NO_AUDIO")

# ---- doom_renphone.ino ----
ino = sub(ino,
"// 4. AUDIO: engine lokal tetap tanpa suara (DOOM_NO_AUDIO di hw_conf.h, DG_PCM nullptr, tidak ada include DoomSound.h).\n//    Suara hanya ada saat Doom jalan di Luckfox:",
"// 4. AUDIO (DOOM_AUDIO_V1): engine lokal punya efek suara: RenPhoneDoomPCM (IDoomPCMOutput) -> doomPcmPush() -> speaker/TWS.\n//    Matikan dgn -DRP_DOOM_AUDIO=0. Di Luckfox:", "ino header")
ino = sub(ino,
"#include <DoomGlue.h>\nextern \"C\" {\n#include <doomgeneric_fs.h>\n}\n",
"#include <DoomGlue.h>\n#if RP_DOOM_AUDIO   // DOOM_AUDIO_V1\n#include <DoomSound.h>\n#include <esp_timer.h>\n#endif\nextern \"C\" {\n#include <doomgeneric_fs.h>\n}\n", "ino include")
CLASS = r'''#if RP_DOOM_LOCAL && RP_DOOM_AUDIO   // DOOM_AUDIO_V1
// Keluaran PCM untuk mixer DoomSound.cpp (mono s16 11025 Hz). Jalur keluar = doomPcmOpen/Push/Close (musicbt_renphone.ino):
// speaker, atau TWS kalau Output = Bluetooth. doomPcmPush() tidak memblokir, sedangkan MixerTask menulis tanpa henti, jadi
// write() menahan laju ke jam nyata (produsen maju maksimal ~40 ms dari yang sudah terdengar).
class RenPhoneDoomPCM : public IDoomPCMOutput {
public:
  bool begin(uint32_t sr) override {
    if(on) return true;
    rate = sr ? sr : 11025;
    if(!doomPcmOpen(rate)) return false;   // gagal: DoomSound menandai suara mati, Doom tetap jalan
    written = 0; t0 = esp_timer_get_time(); on = true;
    return true;
  }
  void write(const int16_t* s, size_t n) override {
    if(!on || !n) return;
    doomPcmPush(s, (int)n);
    written += n;
    const int64_t due = t0 + (int64_t)(written * 1000000ULL / rate), now = esp_timer_get_time();
    if(now > due + 150000){ t0 = now - (due - t0); return; }   // tertinggal jauh (SD/WiFi menahan): mulai ulang jam, jangan ngebut mengejar
    const int64_t lead = due - now - 40000;
    if(lead > 1000) vTaskDelay(pdMS_TO_TICKS((lead + 500) / 1000));
  }
  void end() override { if(on){ on = false; doomPcmClose(); } }
private:
  bool on = false; uint32_t rate = 11025; uint64_t written = 0; int64_t t0 = 0;
};
static RenPhoneDoomPCM doomPcmOut;
#endif   // RP_DOOM_AUDIO

'''
ino = sub(ino, "  bool txOpen = false;\n};\n#endif   // RP_DOOM_LOCAL\n",
          "  bool txOpen = false;\n};\n#endif   // RP_DOOM_LOCAL\n\n" + CLASS, "ino class")
ino = sub(ino, "  DG_Input   = &doomInput;\n",
          "  DG_Input   = &doomInput;\n#if RP_DOOM_AUDIO\n  DG_PCM     = &doomPcmOut;   // DOOM_AUDIO_V1: harus terisi sebelum DoomGlue_Begin() (I_InitSound)\n#endif\n", "ino DG_PCM")

# ---- docs ----
cl = sub(cl, "## Unreleased\n\n",
"## Unreleased\n\n- New: sound effects for the local Doom engine on every variant except Accretion v3 (DOOM_AUDIO_V1). The 8-channel mixer in `DoomSound.cpp` was already built but silent (`DOOM_NO_AUDIO`, `DG_PCM` never set). It now writes through `RenPhoneDoomPCM` to the same output Doom-on-Luckfox uses: the speaker, or the earbuds when *Output* in the Music app is Bluetooth (needs `DOOM_TWS_V1`). The writer paces itself to real time so the mixer task does not spin. If the speaker cannot be opened, Doom runs silent as before. `-DRP_DOOM_AUDIO=0` restores the old silent build. Music is not included; `-DRP_DOOM_MUSIC=1` switches on the chiptune synth (`mus_synth.cpp`), which is untested and heavier. Not yet compiled in CI or tested on a device. Script: `apply_doom_audio.py`\n", "changelog")
gm = sub(gm, "Based on doomgeneric, without sound (the build has `DOOM_NO_AUDIO` set; the game does not use the optional speaker module either, see [Known limitations](../limitations.md)).",
 "Based on doomgeneric. Sound effects play through the phone speaker, or the earbuds when *Output* in Music is Bluetooth (`RP_DOOM_AUDIO`, default on; no music unless built with `RP_DOOM_MUSIC=1`). On Accretion v3 the sound comes from Doom running on the Luckfox.", "games.md")
lo = sub(lo, "* Suara belum ada di jalur Luckfox (lihat `accretion_doom/README.md`).",
 "* Suara efek di jalur Luckfox: `snd_luckfox.c` (LFX_SND_V1) lewat paket PCM ke HP. Musik belum ada. Varian lain: lihat DOOM_AUDIO_V1.", "doom-lfx-only")
rm = sub(rm, "Layar 320x200 di tengah, SPI link 40 MHz, tanpa suara.",
 "Layar 320x200 di tengah, SPI link 40 MHz. Efek suara dikirim ke HP sebagai PCM (`snd_luckfox.c`, hanya saat HP siap, lihat LFX_SND_V1); musik tidak ada. Sketsa `s3_doom/` mandiri tetap bisu.", "accretion_doom README")

if CHECK: print("OK: semua anchor cocok 1x"); sys.exit(0)
for p, t in ((HW, hw), (INO, ino), (CL, cl), (GM, gm), (LO, lo), (RD, rm)): wr(p, t)
print("terpasang: DOOM_AUDIO_V1")

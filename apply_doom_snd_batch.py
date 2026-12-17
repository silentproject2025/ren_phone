#!/usr/bin/env python3
"""LFX_SND_BATCH_V1: paket suara Doom (Luckfox) dikirim lebih jarang supaya FPS tidak turun.

Sebelum: thread pengirim mengirim paket PCM begitu >= 256 sampel (~23 ms) siap. Pada 35 fps itu ~1 paket audio per frame.
  Tiap paket = 1 frame SPI penuh 4096 byte (~1,83 ms, link maks ~545 paket/dtk) -> ~35 paket/dtk x 1,83 ms = ~6% waktu link,
  cocok dengan turunnya FPS dari 35 ke ~33 saat suara hidup.
Sesudah: minimum sampel per paket = LFX_SND_MIN (bawaan 640, ~58 ms) -> ~17 paket/dtk, ~3% waktu link. Isi paket maks 1024.
  Latensi suara naik ~35 ms. Ubah lewat -DLFX_SND_MIN=... di Makefile (256 = perilaku lama, 1024 = paling hemat link).
Berkas: firmware/spi_link/accretion_doom/luckfox/dg_luckfox.c. Firmware HP TIDAK berubah.
Setelah push: jalankan workflow release-luckfox, lalu Update Luckfox di HP.
  python3 apply_doom_snd_batch.py
"""
import sys, pathlib
P = pathlib.Path("firmware/spi_link/accretion_doom/luckfox/dg_luckfox.c")
t = P.read_text(encoding="utf-8", errors="surrogateescape")
if "LFX_SND_MIN" in t: sys.exit("sudah terpasang (LFX_SND_BATCH_V1)")
def sub(t, old, new):
    if t.count(old) != 1: sys.exit(f"GAGAL: anchor cocok {t.count(old)}x. Tidak ada berkas diubah.")
    return t.replace(old, new, 1)
t = sub(t, "extern volatile int lfx_snd_on;                      // LFX_SND_V1: snd_luckfox.c\n",
 "extern volatile int lfx_snd_on;                      // LFX_SND_V1: snd_luckfox.c\n"
 "#ifndef LFX_SND_MIN                                  // LFX_SND_BATCH_V1: sampel minimum per paket PCM (11025 Hz). 640 = ~58 ms\n#define LFX_SND_MIN 640\n#endif\n")
t = sub(t, "const int n = lfx_snd_pull(pb, 1024, 256);", "const int n = lfx_snd_pull(pb, 1024, LFX_SND_MIN);")
P.write_text(t, encoding="utf-8", errors="surrogateescape")
print("terpasang: LFX_SND_BATCH_V1")

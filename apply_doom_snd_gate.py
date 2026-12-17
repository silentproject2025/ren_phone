#!/usr/bin/env python3
"""LFX_SND_GATE_V1: Doom (Luckfox) tidak mengirim paket suara yang isinya hening.

Mixer snd_luckfox.c menghasilkan sampel terus-menerus mengikuti jam, termasuk nol saat tidak ada efek yang main, dan semuanya
dikirim sebagai paket SPI penuh (4096 byte, ~1,83 ms). Sekarang potongan yang seluruhnya nol dibuang di Luckfox. HP sudah
menulis hening sendiri kalau antrean kosong (dpcmTask, 'sepi: tulis hening'), jadi speaker tetap bersih. Saat tidak ada
tembakan/pintu/dll, biaya suara untuk link = 0. Firmware HP TIDAK berubah.
Matikan dengan -DLFX_SND_GATE=0 (Makefile). Catatan: jalur earbuds (TWS) belum diuji dengan ini; kalau earbuds
berderak/putus-putus, matikan.
Jalankan SETELAH apply_doom_snd_batch.py (tidak wajib, anchor-nya terpisah).
  python3 apply_doom_snd_gate.py
"""
import sys, pathlib
P = pathlib.Path("firmware/spi_link/accretion_doom/luckfox/dg_luckfox.c")
t = P.read_text(encoding="utf-8", errors="surrogateescape")
if "LFX_SND_GATE" in t: sys.exit("sudah terpasang (LFX_SND_GATE_V1)")
def sub(t, old, new):
    if t.count(old) != 1: sys.exit(f"GAGAL: anchor cocok {t.count(old)}x. Tidak ada berkas diubah.")
    return t.replace(old, new, 1)
t = sub(t, "extern volatile int lfx_snd_on;                      // LFX_SND_V1: snd_luckfox.c\n",
 "extern volatile int lfx_snd_on;                      // LFX_SND_V1: snd_luckfox.c\n"
 "#ifndef LFX_SND_GATE                                 // LFX_SND_GATE_V1: 1 = potongan PCM yang semuanya nol tidak dikirim\n#define LFX_SND_GATE 1\n#endif\n")
t = sub(t, "        if (n <= 0 || vtx_send_pcm(pb, n) != 0) break;\n",
 "        if (n <= 0) break;\n"
 "#if LFX_SND_GATE\n"
 "        { int z = 1; for (int i = 0; i < n; i++) if (pb[i]) { z = 0; break; } if (z) continue; }   // hening: HP mengisi hening sendiri\n"
 "#endif\n"
 "        if (vtx_send_pcm(pb, n) != 0) break;\n")
P.write_text(t, encoding="utf-8", errors="surrogateescape")
print("terpasang: LFX_SND_GATE_V1")

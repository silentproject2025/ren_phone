#!/usr/bin/env python3
# apply_mc_lookfix.py (MC_LOOK_SMOOTH_V1): geser-lihat tidak lagi diterapkan mentah dalam satu frame.
# Penyebab patah-mulus: delta sentuh dikuras per paket SPI / per iterasi game, jadi frame bergantian kebagian 2x delta lalu 0.
# Perbaikan: delta masuk ke "sisa" (lyaw/lpitch) lalu dikeluarkan eksponensial (tau 35 ms), total putaran tetap sama,
# hanya diratakan antar frame. Walau paket tidak rata, kamera tetap mulus. Jalan tidak terpengaruh.
# Jalankan dari root repo:  python3 apply_mc_lookfix.py   (mengubah firmware/spi_link/accretion_mc/mc_core.h; lalu Update > Luckfox)
import sys, os
P = "firmware/spi_link/accretion_mc/mc_core.h"
if not os.path.isfile(P):
    sys.exit("file tidak ada: %s (jalankan dari root repo)" % P)
s = open(P, encoding="utf-8").read()
if "MC_LOOK_SMOOTH_V1" in s:
    print("lewati (sudah dipatch)"); sys.exit(0)
OLD = "  p->lyaw = p->lpitch = 0;\n  p->yaw += in->look_dx; p->pitch += in->look_dy;\n"
NEW = """  // MC_LOOK_SMOOTH_V1: ratakan geser-lihat antar frame (tau 35 ms); total putaran tetap, tanpa tambahan lag berarti
  {
    p->lyaw += in->look_dx; p->lpitch += in->look_dy;
    const float k = 1.0f - expf(-dt / 0.035f);
    float sy = p->lyaw * k, sp = p->lpitch * k;
    if (fabsf(p->lyaw) < 0.0003f) sy = p->lyaw;       // sisa kecil langsung habis (supaya deteksi diam di mc.c bisa jalan)
    if (fabsf(p->lpitch) < 0.0003f) sp = p->lpitch;
    p->yaw += sy; p->lyaw -= sy;
    p->pitch += sp; p->lpitch -= sp;
    if (p->pitch >= 1.45f || p->pitch <= -1.45f) p->lpitch = 0;   // sudah mentok: buang sisa
  }
"""
if s.count(OLD) != 1:
    sys.exit("gagal: titik tidak ditemukan tepat satu kali (%d); file tidak diubah" % s.count(OLD))
open(P, "w", encoding="utf-8").write(s.replace(OLD, NEW))
print("selesai: MC_LOOK_SMOOTH_V1 diterapkan ke", P)

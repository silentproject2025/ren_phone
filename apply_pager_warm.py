#!/usr/bin/env python3
"""HP_WARM_FAST_V1: geser landscape (mode cepat) tidak lag di awal.

Penyebab: gambar halaman Home dibangun malas. Halaman jauh baru dipanaskan setelah Home diam >= 250 ms,
urutannya dari halaman 0 ke atas (bukan dari yang terdekat), dan satu per loop. Kalau user langsung
menggeser berturut-turut, halaman tujuan belum ada -> dirender (renderCurrentFrame + memcpy 300 KB)
di tengah gerakan = lag. Setelah semua halaman pernah dibangun (sampai ujung lalu balik), tidak lag lagi.

Perubahan (firmware/phone/pager_renphone.ino saja):
  1. Mode cepat sudah aktif -> jeda diam sebelum memanaskan halaman jauh 250 ms -> 60 ms.
  2. Halaman jauh dipanaskan dari yang TERDEKAT dengan halaman sekarang (kanan lalu kiri), bukan dari 0.

Pakai dari root repo:
  python3 apply_pager_warm.py --check
  python3 apply_pager_warm.py
Idempoten. Kalau anchor tidak cocok persis 1x, TIDAK ADA berkas yang diubah.
"""
import sys, pathlib
CHECK = "--check" in sys.argv
MARK = "HP_WARM_FAST_V1"
p = pathlib.Path("firmware/phone/pager_renphone.ino")
if not p.exists(): sys.exit(f"GAGAL: {p} tidak ada (jalankan dari root repo)")
t = p.read_text(encoding="utf-8", errors="surrogateescape")
if MARK in t: sys.exit("sudah terpasang (HP_WARM_FAST_V1)")

OLD1 = "  if(now - hpIdleSince < 250UL) return;                          // Home sudah diam >= 250 ms\n"
NEW1 = "  if(now - hpIdleSince < (hpEng.active ? 60UL : 250UL)) return;   // HP_WARM_FAST_V1: mode cepat sudah aktif (tinggal memanaskan halaman jauh) -> cukup diam 60 ms; masuk mode tetap 250 ms\n"

OLD2 = ("      for(int q = 0; q < hpN; q++){\n"
        "        if(hpImgGet(q, false)) continue;\n"
        "        if(!hpImgGet(q, true)){ hpFarBlock = now + 30000UL; Serial.printf(\"[hp] slot halaman %d gagal (PSRAM kurang?), coba lagi 30 dtk\\n\", q); }   // jangan coba terus-menerus\n"
        "        return;\n"
        "      }\n")
NEW2 = ("      for(int dd = 2; dd < hpN; dd++){   // HP_WARM_FAST_V1: terdekat dulu (kanan lalu kiri), bukan dari halaman 0\n"
        "        for(int sg = 0; sg < 2; sg++){\n"
        "          const int q = sg ? cur - dd : cur + dd;\n"
        "          if(q < 0 || q >= hpN || hpImgGet(q, false)) continue;\n"
        "          if(!hpImgGet(q, true)){ hpFarBlock = now + 30000UL; Serial.printf(\"[hp] slot halaman %d gagal (PSRAM kurang?), coba lagi 30 dtk\\n\", q); }   // jangan coba terus-menerus\n"
        "          return;\n"
        "        }\n"
        "      }\n")
for name, old in (("1", OLD1), ("2", OLD2)):
    n = t.count(old)
    if n != 1: sys.exit(f"GAGAL: anchor {name} cocok {n}x (harus 1x). Tidak ada berkas diubah.")
if CHECK: print("OK: semua anchor cocok"); sys.exit(0)
t = t.replace(OLD1, NEW1).replace(OLD2, NEW2)
p.write_text(t, encoding="utf-8", errors="surrogateescape")
print("terpasang HP_WARM_FAST_V1 di", p)

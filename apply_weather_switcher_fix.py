#!/usr/bin/env python3
# apply_weather_switcher_fix.py -- WX_FIT_V1 + SW_BGCACHE_V2
# Jalankan dari root repo:  python3 apply_weather_switcher_fix.py   (--check = cek anchor saja)
# Butuh apply_perf_smooth.py (SW_BGCACHE_V1) sudah terpasang lebih dulu.
#  1) WX_FIT_V1     (features_renphone.ino): teks kartu cuaca tidak lagi keluar dari kartu di portrait --
#                   teks detail diringkas bertahap (RH -> "Hujan" -> tinggal suhu), dan deskripsi cuaca dipotong kalau kepanjangan.
#  2) SW_BGCACHE_V2 (phone.ino): wallpaper ber-dim untuk App Switcher disiapkan saat switcher mulai dibuka (jari masih ditahan diam)
#                   dan dipakai SEPANJANG animasi buka/tutup. Latar jadi statis -> tiap frame animasi tidak perlu salin wallpaper +
#                   alpha-blend layar penuh, dan push-diff ke LCD cuma mengirim baris kartu yg bergerak (bukan seluruh layar).
#                   Efek samping: latar langsung gelap penuh sejak frame pertama (tidak ada fade-dim lagi).
import os, sys
CHECK = "--check" in sys.argv
F = os.path.join("firmware", "phone", "features_renphone.ino")
P = os.path.join("firmware", "phone", "phone.ino")
def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)
for p in (F, P):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
f, p = rd(F), rd(P)
if "WX_FIT_V1" in f or "SW_BGCACHE_V2" in p: print("sudah terpasang"); sys.exit(0)
if "SW_BGCACHE_V1" not in p: sys.exit("GAGAL: pasang apply_perf_smooth.py dulu (SW_BGCACHE_V1 belum ada di phone.ino).")

# ---- 1) kartu cuaca
f = sub(f,
"  uiText(s, dx, cy - 11, wxDesc(wxCode), T().text, false, true);   // UI-POLISH-V2: deskripsi tebal\n",
"""  char ds[28]; strncpy(ds, wxDesc(wxCode), sizeof(ds) - 1); ds[sizeof(ds) - 1] = 0;   // WX_FIT_V1: deskripsi dipotong bila melebihi kartu
  { const int aw = x + w - 8 - dx; while (strlen(ds) > 3 && s.textWidth(ds) + 1 > aw) ds[strlen(ds) - 1] = 0; }
  uiText(s, dx, cy - 11, ds, T().text, false, true);   // UI-POLISH-V2: deskripsi tebal
""", "wx desc")
f = sub(f,
"""  if (dx + s.textWidth(dl) > x + w - 8) {                 // layar sempit (portrait): ringkas
    snprintf(dl, sizeof(dl), "%d/%d C  Hujan %d%%", (int)lroundf(wxMax), (int)lroundf(wxMin), wxRain);
  }
  s.print(dl);""",
"""  const int availW = x + w - 8 - dx;                       // WX_FIT_V1: ringkas bertahap sampai muat di dalam kartu
  if (s.textWidth(dl) > availW) snprintf(dl, sizeof(dl), "%d/%d C  Hujan %d%%", (int)lroundf(wxMax), (int)lroundf(wxMin), wxRain);
  if (s.textWidth(dl) > availW) snprintf(dl, sizeof(dl), "%d/%d C  %d%%", (int)lroundf(wxMax), (int)lroundf(wxMin), wxRain);
  if (s.textWidth(dl) > availW) snprintf(dl, sizeof(dl), "%d/%d C", (int)lroundf(wxMax), (int)lroundf(wxMin));
  s.print(dl);""", "wx detail")

# ---- 2) switcher: cache dipakai sepanjang animasi
p = sub(p,
"    if(dimA>=120 && swBgDimGet()) swBgDim.pushSprite(&s,0,0);   // SW_BGCACHE_V1: 1 salinan, tanpa alpha-blend layar penuh",
"    if(swBgDimGet()) swBgDim.pushSprite(&s,0,0);   // SW_BGCACHE_V2: latar ber-dim statis sepanjang animasi (1 salinan, tanpa alpha-blend)",
"switcher draw")
p = sub(p,
"  swPos=0.0f; swTarget=0; swHDrag=false; swMode=0; swDragPos0=0.0f;   // SW_UX_V3: mulai dari app terbaru\n  needRedraw=true;\n}\nvoid closeAppSwitcherNow(){",
"  swPos=0.0f; swTarget=0; swHDrag=false; swMode=0; swDragPos0=0.0f;   // SW_UX_V3: mulai dari app terbaru\n  swBgDimGet();   // SW_BGCACHE_V2: siapkan latar ber-dim SEKARANG (jari masih ditahan diam), bukan di tengah animasi\n  needRedraw=true;\n}\nvoid closeAppSwitcherNow(){",
"open prebuild")

if CHECK: print("OK: semua anchor ketemu (belum ditulis)."); sys.exit(0)
wr(F, f); wr(P, p)
print("terpasang WX_FIT_V1 -> %s ; SW_BGCACHE_V2 -> %s" % (F, P))

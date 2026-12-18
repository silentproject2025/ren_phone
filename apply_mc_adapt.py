#!/usr/bin/env python3
# apply_mc_adapt.py (MC_ADAPT_V1): render adaptif + cache frame untuk Minecraft di Luckfox (tanpa TinyGL).
# Jalankan dari root repo:  python3 apply_mc_adapt.py     (hanya mengubah accretion_mc/luckfox/mc.c dan README-nya)
#
# Cara kerja (bawaan nyala; matikan dengan  mc -noadapt):
#   - bergerak / ada input / state pemain berubah -> render seperti biasa dengan -scale pilihan (frame penuh tiap loop)
#   - diam >= 0,3 detik -> render TAJAM (scale 1) dan hanya tiap 0,5 detik; di antaranya frame lama dipakai ulang
#     dan TIDAK dikirim lagi lewat SPI (CPU Luckfox dan link nyaris menganggur; air dan awan tetap bergerak pelan)
import sys, os

TAG = "MC_ADAPT_V1"
MC = "firmware/spi_link/accretion_mc/luckfox/mc.c"
RD = "firmware/spi_link/accretion_mc/README.md"
for f in (MC, RD):
    if not os.path.exists(f):
        sys.exit("berkas tidak ada: %s (jalankan dari root repo)" % f)

def patch(path, pairs):
    s = open(path, encoding="utf-8").read()
    if TAG in s:
        print("lewati (sudah dipatch):", path); return
    for old, new in pairs:
        n = s.count(old)
        if n != 1:
            sys.exit("GAGAL %s: potongan ditemukan %d kali (harus 1):\n%s" % (path, n, old[:200]))
        s = s.replace(old, new)
    open(path, "w", encoding="utf-8").write(s)
    print("ok:", path)

DECIDE = r'''    // MC_ADAPT_V1: bergerak = render biasa; diam >= 0,3 dtk = render tajam tiap 0,5 dtk, frame lama dipakai ulang di antaranya
    int do_render = 1, rs = opt_scale;
    if (opt_adapt) {
      const float cur[9] = { P.x, P.y, P.z, P.yaw, P.pitch, P.camoff, P.lyaw, P.lpitch, P.vy };
      int moved = !have_st || P.sel != last_sel || P.swim != last_swim;
      for (int k = 0; k < 9 && !moved; k++)
        if (fabsf(cur[k] - last_v[k]) > ((k < 3 || k == 5 || k == 8) ? 0.002f : 0.0005f)) moved = 1;
      if (moved) { memcpy(last_v, cur, sizeof cur); last_sel = P.sel; last_swim = P.swim; have_st = 1; }
      if (moved || b || dx || dyy) t_idle0 = t0;
      if (t0 - t_idle0 >= 0.3) { rs = 1; do_render = (t0 - t_rend >= 0.5); }
    }
    if (do_render) {
    t_rend = t0;
    const double r0 = now_s();
    mc_render(&W, &G, &P, fb, rs, has ? hit[0] : 0, has ? hit[1] : -1, has ? hit[2] : 0);
    render_acc += now_s() - r0; render_n++;
'''

patch(MC, [
  ('static const char* SAVE_PATH = ".savegame/mcworld.dat";\n',
   'static const char* SAVE_PATH = ".savegame/mcworld.dat";\n'
   'static int opt_adapt = 1;                            // MC_ADAPT_V1: -noadapt mematikan render adaptif + cache frame\n'),
  ('  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "-nosparse")) vtx_use_sparse = 0;\n',
   '  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "-nosparse")) vtx_use_sparse = 0;\n'
   '  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "-noadapt")) opt_adapt = 0;   // MC_ADAPT_V1\n'),
  ('  uint16_t prev_btn = 0; uint8_t prev_wpn = 0;\n',
   '  uint16_t prev_btn = 0; uint8_t prev_wpn = 0;\n'
   '  double t_idle0 = now_s(), t_rend = 0; float last_v[9] = { 0 }; int last_sel = 0, last_swim = 0, have_st = 0;   // MC_ADAPT_V1\n'),
  ('    const double r0 = now_s();\n'
   '    mc_render(&W, &G, &P, fb, opt_scale, has ? hit[0] : 0, has ? hit[1] : -1, has ? hit[2] : 0);\n'
   '    render_acc += now_s() - r0; render_n++;\n',
   DECIDE),
  ('    pthread_mutex_lock(&mu); ready = w; pthread_cond_signal(&cv); pthread_mutex_unlock(&mu);\n',
   '    pthread_mutex_lock(&mu); ready = w; pthread_cond_signal(&cv); pthread_mutex_unlock(&mu);\n'
   '    }   // MC_ADAPT_V1: akhir blok render (frame yang dilewati tidak dikirim ulang)\n'),
])

s = open(RD, encoding="utf-8").read()
if TAG not in s:
    a = s.index("## Belum ada")
    s = s[:a] + ("## Render adaptif + cache frame (MC_ADAPT_V1)\n"
      "Bawaan nyala, matikan dengan `-noadapt`. Selagi bergerak atau ada input, `mc` merender tiap loop dengan `-scale` pilihan. Kalau pemain diam >= 0,3 detik,\n"
      "`mc` merender tajam (scale 1) tiap 0,5 detik saja; frame di antaranya dipakai ulang dan tidak dikirim lewat SPI. Air dan awan tetap bergerak pelan (2x/detik).\n"
      "Log `render=` hanya menghitung frame yang benar-benar dirender, `kirim=` turun jadi sekitar 2 fps saat diam.\n\n") + s[a:]
    open(RD, "w", encoding="utf-8").write(s); print("ok:", RD)
print("selesai")

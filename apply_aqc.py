#!/usr/bin/env python3
# AQC_CEPAT: encoder AQC versi cepat (keluaran sama persis) + jalur HD agpu pindah dari Turbo ke AQC.
# Jalankan dari akar repo: python3 apply_aqc.py   (semua dicek dulu; kalau ada yang tidak cocok, tidak ada file yang ditulis)
import sys, pathlib
F = {}
def get(p):
    if p not in F: F[p] = pathlib.Path(p).read_text()
    return F[p]
def rep(p, old, new, n=1):
    s = get(p)
    if s.count(old) != n: sys.exit(f'GAGAL: {p}: "{old[:60]}" ketemu {s.count(old)}x (harus {n}). Tidak ada yang diubah.')
    F[p] = s.replace(old, new)

FAST = r'''static inline uint32_t aqc_g4(const uint8_t* p){ uint32_t v; memcpy(&v, p, 4); return v; }
// panjang awalan yang sama, maksimal m (banding 4 byte sekaligus; little-endian)
static inline int aqc_sama(const uint8_t* a, const uint8_t* b, int m){
  int n = 0;
  while(n + 4 <= m){ uint32_t x = aqc_g4(a + n) ^ aqc_g4(b + n); if(x) return n + (__builtin_ctz(x) >> 3); n += 4; }
  while(n < m && a[n] == b[n]) n++;
  return n;
}
// up / old boleh NULL (baris pertama paket / refresh). out minimal w + w/64 + 8 byte.
static int aqc_enc_row(const uint8_t* s, const uint8_t* up, const uint8_t* old, int w, uint8_t* out){
  int o = 0, i = 0, lit = 0;
  while(i < w){
    if(i + 2 < w){   // lewati cepat posisi yang pasti jadi ASLI
      const int eq_old = old && s[i] == old[i] && s[i+1] == old[i+1];
      const int eq_up  = up  && s[i] == up[i]  && s[i+1] == up[i+1];
      if(!eq_old && !eq_up && !(s[i] == s[i+1] && s[i] == s[i+2])){ i++; continue; }
    }
    int m = w - i; if(m > 319) m = 319;
    const int d = old ? aqc_sama(s + i, old + i, m) : 0;
    const int a = up ? aqc_sama(s + i, up + i, m) : 0;
    const int r = 1 + aqc_sama(s + i + 1, s + i, m - 1);
    int op = -1, n = 0;
'''
for p in ('firmware/phone/aqc.h', 'tools/aqc/aqc.h'):
    s = get(p)
    a = s.index('// up / old boleh NULL'); b = s.index('    if(d >= 2 && d >= a && d >= r)')
    F[p] = s[:a] + FAST + s[b:]
F['firmware/spi_link/agpu/aqc.h'] = F['firmware/phone/aqc.h']

H = 'firmware/spi_link/agpu/vtx_hd.h'
rep(H, '#include "aqct.h"   // AGPU_AQC_V1', '#include "aqc.h"   // AGPU_AQC_V2')
rep(H, 'x0 = lo[y] & ~3; int x1 = (hi[y] + 4) & ~3;', 'x0 = lo[y]; int x1 = hi[y] + 1;')
rep(H, 'if ((lo[y + k] & ~3) < x0) x0 = lo[y + k] & ~3; if (((hi[y + k] + 4) & ~3) > x1) x1 = (hi[y + k] + 4) & ~3;',
       'if (lo[y + k] < x0) x0 = lo[y + k]; if (hi[y + k] + 1 > x1) x1 = hi[y + k] + 1;')
rep(H, 'aqct_enc_row(', 'aqc_enc_row(')
rep('firmware/spi_link/agpu/Makefile', 'aqct.h', 'aqc.h')

M = 'firmware/phone/mc_touch.h'
rep(M, '#include "aqct.h"   // AGPU_AQC_V1', '#include "aqc.h"   // AGPU_AQC_V2')
rep(M, ' || (aqc && ((x | w) & 3))', '')
rep(M, 'aqct_dec_row(', 'aqc_dec_row(')

# kode paket + bit kemampuan baru: versi lama dan baru tidak saling salah baca (jatuh ke RLE)
for p in ('firmware/phone/vframe.h', 'firmware/spi_link/agpu/vframe.h',
          'firmware/spi_link/accretion_doom/luckfox/vframe.h', 'firmware/spi_link/accretion_doom/s3_doom/vframe.h'):
    rep(p, "AQC Turbo (aqct.h); x dan w kelipatan 4.", "AQC (aqc.h).")
    rep(p, "#define SL_T_VIDEOAQ  'Q'", "#define SL_T_VIDEOAQ  'R'")
    rep(p, '#define VTX_CAP_HDAQC 256', '#define VTX_CAP_HDAQC 512')

for p, s in F.items(): pathlib.Path(p).write_text(s)
print('OK:', len(F), 'file diubah')

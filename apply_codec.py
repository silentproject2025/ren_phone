#!/usr/bin/env python3
# CODEC_PILIH: agpu bisa ganti AQC / AQC Turbo / RLE saat jalan, plus laporan tiap 3 detik.
# Jalankan SESUDAH apply_aqc.py, dari akar repo: python3 apply_codec.py
import sys, pathlib
F = {}
def rep(p, old, new, n=1):
    if p not in F: F[p] = pathlib.Path(p).read_text()
    if F[p].count(old) != n: sys.exit(f'GAGAL: {p}: "{old[:60]}" ketemu {F[p].count(old)}x (harus {n}). Tidak ada yang diubah.')
    F[p] = F[p].replace(old, new)

for p in ('firmware/phone/vframe.h', 'firmware/spi_link/agpu/vframe.h',
          'firmware/spi_link/accretion_doom/luckfox/vframe.h', 'firmware/spi_link/accretion_doom/s3_doom/vframe.h'):
    rep(p, '#define VTX_CAP_HDAQC 512\n', '#define VTX_CAP_HDAQC 512\n// CODEC_PILIH: AQC Turbo (aqct.h), untuk perbandingan\n#define SL_T_VIDEOTQ  \'Q\'\n#define VTX_CAP_HDTQ 256\n')

H = 'firmware/spi_link/agpu/vtx_hd.h'
rep(H, '#include "aqc.h"   // AGPU_AQC_V2\n', '#include "aqc.h"   // AGPU_AQC_V2\n#include "aqct.h"  // CODEC_PILIH\n')
rep(H, '  const int use_aqc = (vtx_caps & VTX_CAP_HDAQC) && access("/tmp/aqc_off", F_OK) != 0;\n',
'''  // CODEC_PILIH: /tmp/codec_turbo = AQC Turbo, /tmp/aqc_off = RLE, tanpa berkas = AQC
  const int off = access("/tmp/aqc_off", F_OK) == 0;
  const int turbo = !off && (vtx_caps & VTX_CAP_HDTQ) && access("/tmp/codec_turbo", F_OK) == 0;
  const int use_aqc = turbo || (!off && (vtx_caps & VTX_CAP_HDAQC));
  static double st_t, st_enc; static unsigned st_f, st_p; static unsigned long st_b; static int st_m = -1;
  const int mode = turbo ? 2 : use_aqc ? 1 : 0;
  if (mode != st_m) { st_m = mode; st_t = now_s(); st_enc = 0; st_f = st_p = 0; st_b = 0; }
''')
rep(H, 'x0 = lo[y]; int x1 = hi[y] + 1;', 'const int am = turbo ? 3 : 0;   // Turbo: x dan w kelipatan 4\n      x0 = lo[y] & ~am; int x1 = (hi[y] + 1 + am) & ~am;')
rep(H, 'if (lo[y + k] < x0) x0 = lo[y + k]; if (hi[y + k] + 1 > x1) x1 = hi[y + k] + 1;',
       'if ((lo[y + k] & ~am) < x0) x0 = lo[y + k] & ~am; if (((hi[y + k] + 1 + am) & ~am) > x1) x1 = (hi[y + k] + 1 + am) & ~am;')
rep(H, '        const int m = aqc_enc_row(pix + at, k ? pix + at - VFH_W : 0, old, w, line);\n',
'''        const double e0 = now_s();
        const int m = turbo ? aqct_enc_row(pix + at, k ? pix + at - VFH_W : 0, old, w, line)
                            : aqc_enc_row(pix + at, k ? pix + at - VFH_W : 0, old, w, line);
        st_enc += now_s() - e0;
''')
rep(H, 'if (vtx_hd_xfer(tx, SL_T_VIDEOAQ, (uint16_t)used))', 'st_p++; st_b += (unsigned long)used;\n      if (vtx_hd_xfer(tx, turbo ? SL_T_VIDEOTQ : SL_T_VIDEOAQ, (uint16_t)used))')
rep(H, 'if (vtx_hd_xfer(tx, SL_T_VIDEORL, (uint16_t)used))', 'st_p++; st_b += (unsigned long)used;\n      if (vtx_hd_xfer(tx, SL_T_VIDEORL, (uint16_t)used))')
rep(H, '  uint8_t* p = tx + SL_HDR;\n  for (int y = 0; y < VFH_H;) {\n',
'''  st_f++;
  if (now_s() - st_t >= 3.0) {   // CODEC_PILIH: laporan (paket = paket gambar, tanpa palet)
    fprintf(stderr, "[codec %s] paket/frame %.2f  KB/frame %.1f  encode %.2f ms  kirim %.1f fps  HP %u fps\\n",
            st_m == 2 ? "TURBO" : st_m == 1 ? "AQC" : "RLE", (double)st_p / st_f, st_b / 1000.0 / st_f,
            st_enc * 1000 / st_f, st_f / (now_s() - st_t), (unsigned)vtx_s3_fps);
    st_t = now_s(); st_enc = 0; st_f = st_p = 0; st_b = 0;
  }
  uint8_t* p = tx + SL_HDR;
  for (int y = 0; y < VFH_H;) {
''')
rep('firmware/spi_link/agpu/Makefile', 'aqc.h ', 'aqc.h aqct.h ')

M = 'firmware/phone/mc_touch.h'
rep(M, '#include "aqc.h"   // AGPU_AQC_V2\n', '#include "aqc.h"   // AGPU_AQC_V2\n#include "aqct.h"  // CODEC_PILIH\n')
rep(M, 'bool aqc, uint16_t* pal,', 'bool aqc, bool turbo, uint16_t* pal,')
rep(M, '(!rle && !aqc && len', '(!rle && !aqc && !turbo && len')
rep(M, ' || y + n > VFH_H || (!rle', ' || y + n > VFH_H || (turbo && ((x | w) & 3)) || (!rle')
rep(M, '      if(aqc){', '      if(aqc || turbo){')
rep(M, 'const int used = aqc_dec_row(p + at, len - at, line, row ? old - VFH_W : nullptr, w);',
       'const int used = turbo ? aqct_dec_row(p + at, len - at, line, row ? old - VFH_W : nullptr, w)\n                               : aqc_dec_row(p + at, len - at, line, row ? old - VFH_W : nullptr, w);')

D = 'firmware/phone/doom_renphone.ino'
rep(D, '|| h.type == SL_T_VIDEOAQ)){', '|| h.type == SL_T_VIDEOAQ || h.type == SL_T_VIDEOTQ)){')
rep(D, 'h.type == SL_T_VIDEOAQ, pal,', 'h.type == SL_T_VIDEOAQ, h.type == SL_T_VIDEOTQ, pal,')
rep(D, '| VTX_CAP_HDAQC : 0)', '| VTX_CAP_HDAQC | VTX_CAP_HDTQ : 0)')

for p, s in F.items(): pathlib.Path(p).write_text(s)
print('OK:', len(F), 'file diubah')

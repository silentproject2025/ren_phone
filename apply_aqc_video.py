#!/usr/bin/env python3
# AGPU_AQC_V1: frame HD AGPU memakai AQC Turbo; RLE tetap jadi cadangan.
import os, sys
SL = 'firmware/spi_link/'
PH = 'firmware/phone/'
VF = [PH+'vframe.h', SL+'agpu/vframe.h', SL+'accretion_doom/luckfox/vframe.h', SL+'accretion_doom/s3_doom/vframe.h']
HD, MT, DR, MK = SL+'agpu/vtx_hd.h', PH+'mc_touch.h', PH+'doom_renphone.ino', SL+'agpu/Makefile'
if not os.path.exists(PH+'aqct.h'): sys.exit('aqct.h belum ada: jalankan apply_aqc_bench.py dulu, dari folder utama repo.')
files = {p: open(p, encoding='utf-8', newline='').read() for p in VF + [HD, MT, DR, MK]}
if 'AGPU_AQC_V1' in files[HD]: sys.exit('Sudah terpasang.')
def sub(p, old, new):
    if files[p].count(old) != 1: sys.exit('Patch batal, teks tidak cocok di %s: %s' % (p, old[:60]))
    files[p] = files[p].replace(old, new)

for p in VF:
    sub(p, '#define VTX_CAP_HDRLE 128\n', '#define VTX_CAP_HDRLE 128\n// AGPU_AQC_V1: seperti \'L\', tetapi baris dipadatkan AQC Turbo (aqct.h); x dan w kelipatan 4.\n#define SL_T_VIDEOAQ  \'Q\'                             // Luckfox -> S3\n#define VTX_CAP_HDAQC 256\n')

# --- Luckfox ---
sub(HD, 'static int vtx_send_hd(', '#include <unistd.h>\n#include "aqct.h"   // AGPU_AQC_V1\nstatic int vtx_send_hd(')
sub(HD, '    if (vtx_hd_rle && rect && (vtx_caps & VTX_CAP_HDRLE)) {', '''    if (vtx_hd_rle && rect && use_aqc) {   // AGPU_AQC_V1
      static uint8_t line[VFH_W * 2];
      if (hi[y] < 0) { y++; continue; }
      x0 = lo[y] & ~3; int x1 = (hi[y] + 4) & ~3;
      for (n = VFH_H - y; hi[y + n - 1] < 0; n--) {}
      for (int k = 1; k < n; k++) if (hi[y + k] >= 0) { if ((lo[y + k] & ~3) < x0) x0 = lo[y + k] & ~3; if (((hi[y + k] + 4) & ~3) > x1) x1 = (hi[y + k] + 4) & ~3; }
      w = x1 - x0;
      int used = VFR_HDR, k = 0;
      for (; k < n; k++) {
        const size_t at = (size_t)(y + k) * VFH_W + x0;
        // baris penyegaran / frame penuh tidak boleh bergantung pada isi lama di S3 (pemulihan paket hilang)
        const uint8_t* old = (full || (y + k) / VFH_LINES == band) ? 0 : prev + at;
        const int m = aqct_enc_row(pix + at, k ? pix + at - VFH_W : 0, old, w, line);
        if (used + m > SL_PAYLOAD) break;
        memcpy(p + used, line, (size_t)m); used += m;
      }
      n = k;
      sl_put16(p, vtx_no); p[2] = (uint8_t)(y / VFH_LINES); p[3] = VFH_PKTS; sl_put16(p + 4, (uint16_t)y); sl_put16(p + 6, (uint16_t)n);
      sl_put16(p + 8, (uint16_t)x0); sl_put16(p + 10, (uint16_t)w);
      if (vtx_hd_xfer(tx, SL_T_VIDEOAQ, (uint16_t)used)) { have_prev = 0; return -1; }
      for (k = 0; k < n; k++) memcpy(prev + (size_t)(y + k) * VFH_W + x0, pix + (size_t)(y + k) * VFH_W + x0, (size_t)w);
      y += n; continue;
    }
    if (vtx_hd_rle && rect && (vtx_caps & VTX_CAP_HDRLE)) {''')
sub(HD, '  vtx_no++;\n', '  vtx_no++;\n  // AGPU_AQC_V1: buat /tmp/aqc_off untuk kembali ke RLE (buat membandingkan)\n  const int use_aqc = (vtx_caps & VTX_CAP_HDAQC) && access("/tmp/aqc_off", F_OK) != 0;\n')
sub(MK, 'vtx_hd.h $(VTX)/vframe.h', 'vtx_hd.h aqct.h $(VTX)/vframe.h')

# --- S3 ---
sub(DR, ' | VTX_CAP_HDRLE : 0)', ' | VTX_CAP_HDRLE | VTX_CAP_HDAQC : 0)')
sub(DR, '|| h.type == SL_T_VIDEORL)){', '|| h.type == SL_T_VIDEORL || h.type == SL_T_VIDEOAQ)){')
sub(DR, 'h.type == SL_T_VIDEORL, pal, palx,', 'h.type == SL_T_VIDEORL, h.type == SL_T_VIDEOAQ, pal, palx,')
sub(MT, 'static bool sgHdPacket(', '#include "aqct.h"   // AGPU_AQC_V1\nstatic bool sgHdPacket(')
sub(MT, 'bool rect, bool rle, uint16_t* pal', 'bool rect, bool rle, bool aqc, uint16_t* pal')
sub(MT, '(!rle && len != VFR_HDR + n * w)', '(!rle && !aqc && len != VFR_HDR + n * w) || (aqc && ((x | w) & 3))')
sub(MT, '      if(rle){\n', '''      if(aqc){   // AGPU_AQC_V1: DIAM = isi lama, ATAS = baris sebelumnya di paket ini
        const uint8_t* old = sgHdFb + (size_t)(y + row) * VFH_W + x;
        memcpy(line, old, w);
        const int used = aqct_dec_row(p + at, len - at, line, row ? old - VFH_W : nullptr, w);
        if(used < 0) return false;   // paket rusak: buang
        at += used; a = line;
      } else if(rle){
''')

files[SL+'agpu/aqct.h'] = open(PH+'aqct.h', encoding='utf-8', newline='').read()
for p, t in files.items(): open(p, 'w', encoding='utf-8', newline='').write(t)
print('Selesai: AQC Turbo terpasang di jalur HD AGPU.')

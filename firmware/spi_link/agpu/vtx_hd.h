#pragma once
// AGPU_HD_V1: pengirim frame 480x320. Include sesudah vtx.h. Hanya dipakai agpu (DOOM/Minecraft tidak berubah).
// Hanya blok 8 baris yang berubah yang dikirim; palet dikirim di akhir tiap frame.
static void vtx_hd_reply(const uint8_t* rx) {
  sl_hdr_t h;
  if (sl_open(rx, &h) != SL_OK) { vtx_rx_bad++; return; }
  if (h.type != SL_T_INPUT || h.len < 22) return;
  const uint8_t* p = rx + SL_HDR;
  vtx_buttons = sl_get16(p); vtx_s3_fps = sl_get16(p + 2); vtx_s3_drop = sl_get32(p + 4);
  __atomic_fetch_add(&vtx_mouse_acc, (int32_t)(int16_t)sl_get16(p + 8), __ATOMIC_RELAXED);
  vtx_caps = sl_get16(p + 10);
  __atomic_fetch_add(&vtx_mouse_y_acc, (int32_t)(int16_t)sl_get16(p + 20), __ATOMIC_RELAXED);
  rec_ctl(p[18]);
#ifdef VTX_RX_HOOK   // AGPU_GAME_V1
  VTX_RX_HOOK(p, h.len);
#endif
}

static int vtx_hd_xfer(uint8_t* tx, uint8_t type, uint16_t len) {
  static uint8_t rx[SL_FRAME];
  const double t0 = now_s();                                   // AGPU_PROF_V1
  sl_seal(tx, type, VTX_FLAG_MOUSE | rec_flags(), ++vtx_seq, 0, len);
  const double t1 = now_s();
  if (hs_wait(500) != 0) return -1;
  const double t2 = now_s();
  struct spi_ioc_transfer tr; memset(&tr, 0, sizeof tr);
  tr.tx_buf = (unsigned long)tx; tr.rx_buf = (unsigned long)rx;
  tr.len = SL_FRAME; tr.speed_hz = vtx_hz; tr.bits_per_word = 8;
  if (ioctl(vtx_fd, SPI_IOC_MESSAGE(1), &tr) != SL_FRAME) return -1;
  const double t3 = now_s();
  vtx_pkts++;
  vtx_hd_reply(rx);
  const unsigned ioc = (unsigned)((t3 - t2) * 1e6);
  vtx_p_pack += (unsigned)((t1 - t0) * 1e6); vtx_p_hs += (unsigned)((t2 - t1) * 1e6);
  vtx_p_ioc += ioc; vtx_p_post += (unsigned)((now_s() - t3) * 1e6);
  if (t2 - t1 < 50e-6) vtx_p_ready++;
  if (ioc > vtx_p_iocmax) vtx_p_iocmax = ioc;
  vtx_p_n++;
  return 0;
}

static int vtx_hd_rle;   /* AGPU_RLE_V1: 1 = padatkan (mode game) */
static int rle_row(const uint8_t* s, int w, uint8_t* out){
  int n = 0;
  for(int i = 0; i < w;){
    int j = i + 1; while(j < w && j - i < 255 && s[j] == s[i]) j++;
    out[n++] = (uint8_t)(j - i); out[n++] = s[i]; i = j;
  }
  return n;
}
#include <unistd.h>
#include "aqc.h"   // AGPU_AQC_V2
#include "aqct.h"  // CODEC_PILIH
static int vtx_send_hd(const uint8_t* pix, const uint16_t* pal) {
  static uint8_t tx[SL_FRAME], prev[VFH_W * VFH_H];
  static int have_prev, since_full, band;
  const int rect = (vtx_caps & VTX_CAP_HDRECT) != 0;          // AGPU_RECT_V1
  int full = !have_prev || !(vtx_caps & VTX_CAP_SPARSE) || (!rect && ++since_full >= VTX_REFRESH_FRAMES);
  if (full) since_full = 0;
  // mode kotak: pulihkan paket hilang dengan 8 baris bergilir per frame (tanpa lonjakan kiriman penuh berkala)
  band = (band + 1) % (VFH_H / VFH_LINES);
  static int16_t lo[VFH_H], hi[VFH_H];                        // rentang kolom berubah per baris, lo > hi = sama
  for (int y = 0; y < VFH_H; y++) {
    const uint8_t *a = pix + (size_t)y * VFH_W, *b = prev + (size_t)y * VFH_W;
    int l = 0, r = VFH_W - 1;
    if (!full && !(rect && y / VFH_LINES == band)) {
      if (memcmp(a, b, VFH_W) == 0) { lo[y] = VFH_W; hi[y] = -1; continue; }
      while (a[l] == b[l]) l++;
      while (a[r] == b[r]) r--;
    }
    lo[y] = (int16_t)l; hi[y] = (int16_t)r;
  }
  vtx_no++;
  // AGPU_AQC_V1: buat /tmp/aqc_off untuk kembali ke RLE (buat membandingkan)
  // CODEC_PILIH: /tmp/codec_turbo = AQC Turbo, /tmp/aqc_off = RLE, tanpa berkas = AQC
  const int off = access("/tmp/aqc_off", F_OK) == 0;
  const int turbo = !off && (vtx_caps & VTX_CAP_HDTQ) && access("/tmp/codec_turbo", F_OK) == 0;
  const int use_aqc = turbo || (!off && (vtx_caps & VTX_CAP_HDAQC));
  static double st_t, st_enc; static unsigned st_f, st_p; static unsigned long st_b; static int st_m = -1;
  const int mode = turbo ? 2 : use_aqc ? 1 : 0;
  if (mode != st_m) { st_m = mode; st_t = now_s(); st_enc = 0; st_f = st_p = 0; st_b = 0; }
  st_f++;
  if (now_s() - st_t >= 3.0) {   // CODEC_PILIH: laporan (paket = paket gambar, tanpa palet)
    fprintf(stderr, "[codec %s] paket/frame %.2f  KB/frame %.1f  encode %.2f ms  kirim %.1f fps  HP %u fps\n",
            st_m == 2 ? "TURBO" : st_m == 1 ? "AQC" : "RLE", (double)st_p / st_f, st_b / 1000.0 / st_f,
            st_enc * 1000 / st_f, st_f / (now_s() - st_t), (unsigned)vtx_s3_fps);
    st_t = now_s(); st_enc = 0; st_f = st_p = 0; st_b = 0;
  }
  uint8_t* p = tx + SL_HDR;
  for (int y = 0; y < VFH_H;) {
    int n, x0, w;
    if (vtx_hd_rle && rect && use_aqc) {   // AGPU_AQC_V1
      static uint8_t line[VFH_W * 2];
      if (hi[y] < 0) { y++; continue; }
      const int am = turbo ? 3 : 0;   // Turbo: x dan w kelipatan 4
      x0 = lo[y] & ~am; int x1 = (hi[y] + 1 + am) & ~am;
      for (n = VFH_H - y; hi[y + n - 1] < 0; n--) {}
      for (int k = 1; k < n; k++) if (hi[y + k] >= 0) { if ((lo[y + k] & ~am) < x0) x0 = lo[y + k] & ~am; if (((hi[y + k] + 1 + am) & ~am) > x1) x1 = (hi[y + k] + 1 + am) & ~am; }
      w = x1 - x0;
      int used = VFR_HDR, k = 0;
      for (; k < n; k++) {
        const size_t at = (size_t)(y + k) * VFH_W + x0;
        // baris penyegaran / frame penuh tidak boleh bergantung pada isi lama di S3 (pemulihan paket hilang)
        const uint8_t* old = (full || (y + k) / VFH_LINES == band) ? 0 : prev + at;
        const double e0 = now_s();
        const int m = turbo ? aqct_enc_row(pix + at, k ? pix + at - VFH_W : 0, old, w, line)
                            : aqc_enc_row(pix + at, k ? pix + at - VFH_W : 0, old, w, line);
        st_enc += now_s() - e0;
        if (used + m > SL_PAYLOAD) break;
        memcpy(p + used, line, (size_t)m); used += m;
      }
      n = k;
      sl_put16(p, vtx_no); p[2] = (uint8_t)(y / VFH_LINES); p[3] = VFH_PKTS; sl_put16(p + 4, (uint16_t)y); sl_put16(p + 6, (uint16_t)n);
      sl_put16(p + 8, (uint16_t)x0); sl_put16(p + 10, (uint16_t)w);
      st_p++; st_b += (unsigned long)used;
      if (vtx_hd_xfer(tx, turbo ? SL_T_VIDEOTQ : SL_T_VIDEOAQ, (uint16_t)used)) { have_prev = 0; return -1; }
      for (k = 0; k < n; k++) memcpy(prev + (size_t)(y + k) * VFH_W + x0, pix + (size_t)(y + k) * VFH_W + x0, (size_t)w);
      y += n; continue;
    }
    if (vtx_hd_rle && rect && (vtx_caps & VTX_CAP_HDRLE)) {   // AGPU_RLE_V1: baris sebanyak yang muat sesudah dipadatkan
      static uint8_t line[VFH_W * 2];
      if (hi[y] < 0) { y++; continue; }
      x0 = lo[y] & ~1; int x1 = (hi[y] + 2) & ~1;
      for (n = VFH_H - y; hi[y + n - 1] < 0; n--) {}   // baris diam di tengah ikut (murah), ekor yang diam dibuang
      // lebar = gabungan seluruh baris berubah yang berurutan; latar yang ikut terbawa hampir gratis sesudah dipadatkan
      for (int k = 1; k < n; k++) if (hi[y + k] >= 0) { if ((lo[y + k] & ~1) < x0) x0 = lo[y + k] & ~1; if (((hi[y + k] + 2) & ~1) > x1) x1 = (hi[y + k] + 2) & ~1; }
      w = x1 - x0;
      int used = VFR_HDR, k = 0;
      for (; k < n; k++) {
        const int m = rle_row(pix + (size_t)(y + k) * VFH_W + x0, w, line);
        if (used + m > SL_PAYLOAD) break;
        memcpy(p + used, line, (size_t)m); used += m;
      }
      n = k;
      sl_put16(p, vtx_no); p[2] = (uint8_t)(y / VFH_LINES); p[3] = VFH_PKTS; sl_put16(p + 4, (uint16_t)y); sl_put16(p + 6, (uint16_t)n);
      sl_put16(p + 8, (uint16_t)x0); sl_put16(p + 10, (uint16_t)w);
      st_p++; st_b += (unsigned long)used;
      if (vtx_hd_xfer(tx, SL_T_VIDEORL, (uint16_t)used)) { have_prev = 0; return -1; }
      for (k = 0; k < n; k++) memcpy(prev + (size_t)(y + k) * VFH_W + x0, pix + (size_t)(y + k) * VFH_W + x0, (size_t)w);
      y += n; continue;
    }
    if (rect) {                                               // gabung baris berurutan selama muat satu paket
      if (hi[y] < 0) { y++; continue; }
      x0 = lo[y] & ~1; int x1 = (hi[y] + 2) & ~1;
      for (n = 1; y + n < VFH_H && hi[y + n] >= 0; n++) {
        const int a = (lo[y + n] & ~1) < x0 ? lo[y + n] & ~1 : x0, b = ((hi[y + n] + 2) & ~1) > x1 ? (hi[y + n] + 2) & ~1 : x1;
        if ((n + 1) * (b - a) > SL_PAYLOAD - VFR_HDR) break;
        x0 = a; x1 = b;
      }
      w = x1 - x0;
    } else {                                                  // HP lama: blok 8 baris selebar layar
      n = VFH_LINES; x0 = 0; w = VFH_W;
      int any = 0; for (int k = 0; k < n; k++) any |= hi[y + k] >= 0;
      if (!any) { y += n; continue; }
    }
    sl_put16(p, vtx_no); p[2] = (uint8_t)(y / VFH_LINES); p[3] = VFH_PKTS; sl_put16(p + 4, (uint16_t)y); sl_put16(p + 6, (uint16_t)n);
    const int hdr = rect ? VFR_HDR : VF_HDR;
    if (rect) { sl_put16(p + 8, (uint16_t)x0); sl_put16(p + 10, (uint16_t)w); }
    for (int k = 0; k < n; k++) memcpy(p + hdr + (size_t)k * w, pix + (size_t)(y + k) * VFH_W + x0, (size_t)w);
    if (vtx_hd_xfer(tx, rect ? SL_T_VIDEORC : SL_T_VIDEOHD, (uint16_t)(hdr + n * w))) { have_prev = 0; return -1; }
    for (int k = 0; k < n; k++) memcpy(prev + (size_t)(y + k) * VFH_W + x0, pix + (size_t)(y + k) * VFH_W + x0, (size_t)w);
    y += n;
  }
  sl_put16(p, vtx_no); p[2] = VFH_PKTS - 1; p[3] = VFH_PKTS; sl_put16(p + 4, VFH_H); sl_put16(p + 6, 0);
  for (int c = 0; c < 256; c++) sl_put16(p + VF_HDR + c * 2, pal[c]);
  if (vtx_hd_xfer(tx, SL_T_VIDEOHD, VF_HDR + 512)) { have_prev = 0; return -1; }
  have_prev = 1; vtx_frames++;
  if (rec_th_up) {                                            // REC/FOTO tetap 320x200: perkecil dulu
    static uint8_t small[VF_W * VF_H];
    for (int y = 0; y < VF_H; y++) {
      const uint8_t* s = pix + (size_t)(y * VFH_H / VF_H) * VFH_W;
      for (int x = 0; x < VF_W; x++) small[y * VF_W + x] = s[x * VFH_W / VF_W];
    }
    rec_frame(small, pal);
  }
  return 0;
}

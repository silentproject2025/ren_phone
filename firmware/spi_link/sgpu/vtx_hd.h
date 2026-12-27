#pragma once
// SGPU_HD_V1: pengirim frame 480x320. Include sesudah vtx.h. Hanya dipakai sgpu (DOOM/Minecraft tidak berubah).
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
}

static int vtx_hd_xfer(uint8_t* tx, uint16_t len) {
  static uint8_t rx[SL_FRAME];
  sl_seal(tx, SL_T_VIDEOHD, VTX_FLAG_MOUSE | rec_flags(), ++vtx_seq, 0, len);
  if (hs_wait(500) != 0) return -1;
  struct spi_ioc_transfer tr; memset(&tr, 0, sizeof tr);
  tr.tx_buf = (unsigned long)tx; tr.rx_buf = (unsigned long)rx;
  tr.len = SL_FRAME; tr.speed_hz = vtx_hz; tr.bits_per_word = 8;
  if (ioctl(vtx_fd, SPI_IOC_MESSAGE(1), &tr) != SL_FRAME) return -1;
  vtx_pkts++;
  vtx_hd_reply(rx);
  return 0;
}

static int vtx_send_hd(const uint8_t* pix, const uint16_t* pal) {
  static uint8_t tx[SL_FRAME], prev[VFH_W * VFH_H];
  static int have_prev, since_full;
  int full = !have_prev || !(vtx_caps & VTX_CAP_SPARSE) || ++since_full >= VTX_REFRESH_FRAMES;
  if (full) since_full = 0;
  vtx_no++;
  uint8_t* p = tx + SL_HDR;
  for (int i = 0; i < VFH_PKTS; i++) {
    const int pl = (i == VFH_PKTS - 1);                       // paket palet
    const int y = i * VFH_LINES, n = pl ? 0 : VFH_LINES;
    const size_t off = (size_t)y * VFH_W, bytes = (size_t)n * VFH_W;
    if (!pl && !full && memcmp(pix + off, prev + off, bytes) == 0) continue;
    sl_put16(p, vtx_no); p[2] = (uint8_t)i; p[3] = VFH_PKTS; sl_put16(p + 4, (uint16_t)y); sl_put16(p + 6, (uint16_t)n);
    if (pl) for (int c = 0; c < 256; c++) sl_put16(p + VF_HDR + c * 2, pal[c]);
    else memcpy(p + VF_HDR, pix + off, bytes);
    if (vtx_hd_xfer(tx, (uint16_t)(VF_HDR + (pl ? 512 : bytes)))) { have_prev = 0; return -1; }
    if (!pl) memcpy(prev + off, pix + off, bytes);
  }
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

#!/usr/bin/env python3
# LFX_PROF_V1 + LFX_PIPE_V1: instrumentasi waktu link SPI S3 <-> Luckfox (DOOM) + pipeline double-buffer opsional.
# Jalankan dari root repo ren_phone:  python3 apply_lfx_prof.py
# Semua edit diperiksa dulu di memori (tiap kecocokan harus tepat 1); kalau ada yang tidak cocok, tidak ada file yang diubah.
import sys, os
if not os.path.isdir("firmware/phone"):
    sys.exit("Jalankan dari root repo ren_phone.")
D  = "firmware/phone/doom_renphone.ino"
V  = "firmware/spi_link/accretion_doom/luckfox/vtx.h"
G  = "firmware/spi_link/accretion_doom/luckfox/dg_luckfox.c"
T  = "tests/vtx_sparse/sim.c"
C  = "CHANGELOG.md"
src = {f: open(f, encoding="utf-8", newline="").read() for f in (D, V, G, T, C)}
if "LFX_PROF_V1" in src[D]:
    sys.exit("Patch sudah terpasang.")

def rep(f, old, new):
    nl = "\r\n" if "\r\n" in src[f] else "\n"
    old, new = old.replace("\n", nl), new.replace("\n", nl)
    if src[f].count(old) != 1:
        sys.exit("Tidak cocok di %s (ditemukan %d kali):\n%s" % (f, src[f].count(old), old[:200]))
    src[f] = src[f].replace(old, new)

# ================= S3: doom_renphone.ino =================
rep(D, '''#define DOOM_LFX_QUIT_MS    5000   // maks tunggu doom berhenti kalau HP keluar sebelum doom sempat mulai
''', '''#define DOOM_LFX_QUIT_MS    5000   // maks tunggu doom berhenti kalau HP keluar sebelum doom sempat mulai

// LFX_PROF_V1: ukur ke mana ~1 ms per paket pergi (link mentok ~545 paket/dtk padahal kabel 0,82 ms/paket).
// Tahap yang diukur (mikrodetik, rata-rata per paket, HUD kiri-atas + Serial tiap 5 dtk):
//   gap  = celah tanpa transaksi terpasang (dari transaksi lama selesai sampai yang baru dipasang). HS baru naik setelah dipasang,
//          jadi gap panjang = Luckfox menunggu S3.   wait = S3 menunggu Luckfox sampai paket selesai (termasuk 0,82 ms kabel).
//   dma  = display.waitDMA() (menunggu kiriman layar sebelumnya)   drw = konversi palet + pushImageDMA   unp = sl_open (CRC) + vf_unpack.
// Matikan HUD/ukuran dengan -DDOOM_LFX_PROF=0.
#ifndef DOOM_LFX_PROF
#define DOOM_LFX_PROF 1
#endif
#if DOOM_LFX_PROF
#define DLP_T(x) x
struct DoomLfxProf { uint32_t n, gap, gapMax, xfer, open, unp, dma, draw; };
static DoomLfxProf dlp;
static uint32_t dlpReap = 0, dlpT0 = 0;   // dlpReap = saat transaksi terakhir selesai (micros)
static bool dlpGapOn = false;
#else
#define DLP_T(x)
#endif
// LFX_PIPE_V1: buffer terima kedua untuk pipeline. Aktif bila file `.update/pipe` ada di folder data Luckfox (bawaan: mati).
static uint8_t* lfxDrx2 = nullptr;
''')

rep(D, '''static bool doomLfxXfer(uint16_t buttons, uint16_t fps, uint32_t ms){
  static spi_slave_transaction_t t;
  static uint16_t seq = 0;
  if(!lfxArmed){
''', '''// LFX_PIPE_V1: memasang satu transaksi (rx = buffer terima). Dipisah dari doomLfxXfer supaya transaksi berikutnya bisa dipasang
// SEBELUM paket sekarang diproses (pipeline).
static bool doomLfxArm(uint16_t buttons, uint16_t fps, uint8_t* rx){
  static spi_slave_transaction_t t;
  static uint16_t seq = 0;
  {
''')

rep(D, '''    t.length = SL_FRAME * 8; t.tx_buffer = lfxDtx; t.rx_buffer = lfxDrx;
    if(spi_slave_queue_trans(SPI3_HOST, &t, 0) != ESP_OK) return false;
    lfxArmed = true;
  }
  return lfxReap(ms);
}
''', '''    t.length = SL_FRAME * 8; t.tx_buffer = lfxDtx; t.rx_buffer = rx;
    if(spi_slave_queue_trans(SPI3_HOST, &t, 0) != ESP_OK) return false;
    lfxArmed = true;
#if DOOM_LFX_PROF
    if(dlpGapOn){ const uint32_t g = micros() - dlpReap; dlp.gap += g; if(g > dlp.gapMax) dlp.gapMax = g; dlpGapOn = false; }
#endif
  }
  return true;
}
static bool doomLfxXfer(uint16_t buttons, uint16_t fps, uint32_t ms){
  if(!lfxArmed && !doomLfxArm(buttons, fps, lfxDrx)) return false;
  DLP_T(const uint32_t w0 = micros();)
  const bool ok = lfxReap(ms);
#if DOOM_LFX_PROF
  if(ok){ dlpReap = micros(); dlpGapOn = true; dlp.xfer += dlpReap - w0; }
#endif
  return ok;
}
''')

rep(D, '''  doomRbDirty = false; doomLfxMode = true;
''', '''  doomRbDirty = false; doomLfxMode = true;
  // LFX_PIPE_V1: pipeline hanya bila file .update/pipe ada (dibaca SEBELUM perintah main ditulis, splfsd masih hidup).
  bool pipeOn = false; uint8_t* rxb[2] = { lfxDrx, nullptr }; int rcur = 0;
  if(lfxSD.exists("/.update/pipe")){
    if(!lfxDrx2) lfxDrx2 = (uint8_t*)heap_caps_calloc(1, SL_FRAME, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if(lfxDrx2){ rxb[1] = lfxDrx2; pipeOn = true; }
  }
  DLP_T(memset(&dlp, 0, sizeof dlp); dlpT0 = micros(); dlpGapOn = false;)
''')

rep(D, '''      if(!doomLfxXfer(btn, shown, 100)){
        const uint32_t now = millis();
''', '''      const uint8_t* rxf = lfxDrx;              // paket yang akan diproses
      bool got;
      if(pipeOn){                               // LFX_PIPE_V1: pasang transaksi berikutnya SEBELUM memproses paket ini
        if(!lfxArmed && !doomLfxArm(btn, shown, rxb[rcur])) got = false;
        else {
          DLP_T(const uint32_t w0 = micros();)
          got = lfxReap(100);
          if(got){
            DLP_T(dlpReap = micros(); dlpGapOn = true; dlp.xfer += dlpReap - w0;)
            rxf = rxb[rcur]; rcur ^= 1;
            doomLfxArm(btn, shown, rxb[rcur]);  // gagal pun tidak apa: lfxArmed false -> dipasang lagi di putaran berikutnya
          }
        }
      } else got = doomLfxXfer(btn, shown, 100);
      if(!got){
        const uint32_t now = millis();
''')

rep(D, '''      sl_hdr_t h;
      if(sl_open(lfxDrx, &h) != SL_OK || h.type != SL_T_VIDEO || h.len < VF_HDR) continue;   // NOP / sisa frame RPC / rusak
''', '''      sl_hdr_t h;
      DLP_T(uint32_t tq = micros();)
      const int ropen = sl_open(rxf, &h);
      DLP_T(dlp.open += micros() - tq;)
      if(ropen != SL_OK || h.type != SL_T_VIDEO || h.len < VF_HDR) continue;   // NOP / sisa frame RPC / rusak
''')

rep(D, '''      const uint8_t* p = lfxDrx + SL_HDR;
''', '''      const uint8_t* p = rxf + SL_HDR;
''')

rep(D, '''      vf_unpack(&rx, p, h.len, fb, pal);        // isi fb (+ palet di paket terakhir)
      if(last){
        havePal = true;
        for(int k = 0; k < 256; k++){
          uint16_t v = pal[k];
          if(doomLfxSwapRB) v = (uint16_t)(((v & 0x1F) << 11) | (v & 0x07E0) | (v >> 11));   // DOOM_LFX_RB_TOGGLE_V1 (runtime)
          palx[k] = __builtin_bswap16(v);
        }
      }
''', '''      DLP_T(tq = micros();)
      vf_unpack(&rx, p, h.len, fb, pal);        // isi fb (+ palet di paket terakhir)
      if(last){
        havePal = true;
        for(int k = 0; k < 256; k++){
          uint16_t v = pal[k];
          if(doomLfxSwapRB) v = (uint16_t)(((v & 0x1F) << 11) | (v & 0x07E0) | (v >> 11));   // DOOM_LFX_RB_TOGGLE_V1 (runtime)
          palx[k] = __builtin_bswap16(v);
        }
      }
      DLP_T(dlp.unp += micros() - tq;)
''')

rep(D, '''      display.waitDMA();
      uint16_t* d = dmab[c];
      const uint8_t* src = fb + (size_t)y * VF_W;
      for(int i = 0; i < n * VF_W; i++) d[i] = palx[src[i]];
      display.pushImageDMA(GX, GY + y, VF_W, n, (const lgfx::swap565_t*)d);
      c ^= 1;
''', '''      DLP_T(tq = micros();)
      display.waitDMA();
      DLP_T(const uint32_t tw = micros(); dlp.dma += tw - tq;)
      uint16_t* d = dmab[c];
      const uint8_t* src = fb + (size_t)y * VF_W;
      for(int i = 0; i < n * VF_W; i++) d[i] = palx[src[i]];
      display.pushImageDMA(GX, GY + y, VF_W, n, (const lgfx::swap565_t*)d);
      c ^= 1;
      DLP_T(dlp.draw += micros() - tw; dlp.n++;)
''')

rep(D, '''            display.setCursor(6, 6); display.print(fb2); }
#endif
        }
        if(now - tLog >= 5000){ Serial.printf("[doom-lfx] %u fps\\n", (unsigned)shown); tLog = now; }
''', '''            display.setCursor(6, 6); display.print(fb2); }
#endif
#if DOOM_LFX_PROF   // LFX_PROF_V1: rata-rata per paket (mikrodetik) selama ~1 dtk terakhir
        if(dlp.n){
          const uint32_t pn = dlp.n, us = micros() - dlpT0;
          const uint32_t pps = (uint32_t)((uint64_t)pn * 1000000ULL / (us ? us : 1));
          char hb[6][16];
          snprintf(hb[0], 16, "%c %u pps", pipeOn ? 'P' : 'S', (unsigned)pps);
          snprintf(hb[1], 16, "gap %u", (unsigned)(dlp.gap / pn));
          snprintf(hb[2], 16, "wait %u", (unsigned)(dlp.xfer / pn));
          snprintf(hb[3], 16, "dma %u", (unsigned)(dlp.dma / pn));
          snprintf(hb[4], 16, "drw %u", (unsigned)(dlp.draw / pn));
          snprintf(hb[5], 16, "unp %u", (unsigned)((dlp.open + dlp.unp) / pn));
          display.fillRect(4, 18, 64, 62, TFT_BLACK);
          display.setTextSize(1); display.setTextColor(TFT_CYAN);
          for(int i = 0; i < 6; i++){ display.setCursor(6, 20 + i * 10); display.print(hb[i]); }
          if(now - tLog >= 5000)
            Serial.printf("[doom-lfx-prof] %c pps=%u gap=%u(max %u) wait=%u dma=%u drw=%u unp=%u us/paket\\n", pipeOn ? 'P' : 'S', (unsigned)pps,
                          (unsigned)(dlp.gap / pn), (unsigned)dlp.gapMax, (unsigned)(dlp.xfer / pn), (unsigned)(dlp.dma / pn),
                          (unsigned)(dlp.draw / pn), (unsigned)((dlp.open + dlp.unp) / pn));
        }
        memset(&dlp, 0, sizeof dlp); dlpT0 = micros();
#endif
        }
        if(now - tLog >= 5000){ Serial.printf("[doom-lfx] %u fps\\n", (unsigned)shown); tLog = now; }
''')

rep(D, '''    display.waitDMA();
    const uint32_t q0 = millis();
''', '''    if(pipeOn && lfxArmed) lfxReap(150);        // LFX_PIPE_V1: buang transaksi terpasang (tombol lama) supaya BTN_QUIT tidak telat satu paket
    display.waitDMA();
    const uint32_t q0 = millis();
''')

rep(D, '''  if(dmab[1]) heap_caps_free(dmab[1]);
  return played;
''', '''  if(dmab[1]) heap_caps_free(dmab[1]);
  if(lfxDrx2 && !lfxArmed){ heap_caps_free(lfxDrx2); lfxDrx2 = nullptr; }   // LFX_PIPE_V1: kalau masih terpasang, dibiarkan (DMA masih menunjuk ke sini)
  return played;
''')

# ================= Luckfox: vtx.h =================
rep(V, '''static unsigned vtx_pkts, vtx_frames;   // statistik: paket terkirim / frame selesai
''', '''static unsigned vtx_pkts, vtx_frames;   // statistik: paket terkirim / frame selesai

// LFX_PROF_V1: jumlah mikrodetik per tahap (akumulasi; dibaca vtx_prof_line sebagai selisih). Hanya thread pengirim yang menulis.
//  susun = vf_pack + sl_seal (CRC) + memcmp blok   tunggu-HS = hs_wait (sysfs + poll)   ioctl = transaksi spidev (kabel + driver)
//  sisa = memcpy prev + sl_open balasan.   HS-sudah-siap = persen paket yang HS-nya sudah tinggi saat kita tiba (<50 us tunggu):
//  tinggi -> S3 yang menunggu Luckfox; rendah -> Luckfox yang menunggu S3.
static unsigned vtx_p_n, vtx_p_pack, vtx_p_hs, vtx_p_ioc, vtx_p_post, vtx_p_ready, vtx_p_iocmax;
''')

rep(V, '''    uint16_t len = vf_pack(tx + SL_HDR, vtx_no, i, pix, pal);
    sl_seal(tx, SL_T_VIDEO, VTX_FLAG_MOUSE, ++vtx_seq, 0, len);
    if (hs_wait(500) != 0) return -1;
    struct spi_ioc_transfer tr;
    memset(&tr, 0, sizeof tr);
    tr.tx_buf = (unsigned long)tx; tr.rx_buf = (unsigned long)rx;
    tr.len = SL_FRAME; tr.speed_hz = vtx_hz; tr.bits_per_word = 8;
    if (ioctl(vtx_fd, SPI_IOC_MESSAGE(1), &tr) != SL_FRAME) return -1;

    memcpy(prev + y * VF_W, pix + y * VF_W, (size_t)n * VF_W);   // blok ini sudah terkirim
''', '''    const double tp0 = now_s();                                   // LFX_PROF_V1
    uint16_t len = vf_pack(tx + SL_HDR, vtx_no, i, pix, pal);
    sl_seal(tx, SL_T_VIDEO, VTX_FLAG_MOUSE, ++vtx_seq, 0, len);
    const double tp1 = now_s();
    if (hs_wait(500) != 0) return -1;
    const double tp2 = now_s();
    struct spi_ioc_transfer tr;
    memset(&tr, 0, sizeof tr);
    tr.tx_buf = (unsigned long)tx; tr.rx_buf = (unsigned long)rx;
    tr.len = SL_FRAME; tr.speed_hz = vtx_hz; tr.bits_per_word = 8;
    if (ioctl(vtx_fd, SPI_IOC_MESSAGE(1), &tr) != SL_FRAME) return -1;
    const double tp3 = now_s();

    memcpy(prev + y * VF_W, pix + y * VF_W, (size_t)n * VF_W);   // blok ini sudah terkirim
''')

rep(V, '''      } else vtx_caps = 0;                                         // S3 lama: selalu frame penuh, tanpa mouse
    }
  }
  vtx_frames++;
''', '''      } else vtx_caps = 0;                                         // S3 lama: selalu frame penuh, tanpa mouse
    }
    {                                                              // LFX_PROF_V1
      const double tp4 = now_s();
      const unsigned ioc = (unsigned)((tp3 - tp2) * 1e6);
      vtx_p_pack += (unsigned)((tp1 - tp0) * 1e6); vtx_p_hs += (unsigned)((tp2 - tp1) * 1e6);
      vtx_p_ioc += ioc; vtx_p_post += (unsigned)((tp4 - tp3) * 1e6);
      if ((tp2 - tp1) < 50e-6) vtx_p_ready++;
      if (ioc > vtx_p_iocmax) vtx_p_iocmax = ioc;
      vtx_p_n++;
    }
  }
  vtx_frames++;
''')

src[V] = src[V].rstrip("\r\n") + ("\r\n" if "\r\n" in src[V] else "\n")
nl = "\r\n" if "\r\n" in src[V] else "\n"
src[V] += nl.join(['',
'// LFX_PROF_V1: satu baris rata-rata per paket sejak panggilan terakhir. 0 = belum ada paket baru (b tidak diisi).',
'static int vtx_prof_line(char* b, size_t cap) {',
'  static unsigned on, opack, ohs, oioc, opost, oready;',
'  const unsigned n = vtx_p_n - on;',
'  if (!n) return 0;',
'  const unsigned wire = (unsigned)(SL_FRAME * 8.0 / (vtx_hz ? vtx_hz : 1) * 1e6);   // waktu murni di kabel',
'  snprintf(b, cap, "prof/paket (us): susun=%u tunggu-HS=%u ioctl=%u (kabel %u, maks %u) sisa=%u  HS-sudah-siap=%u%%",',
'           (vtx_p_pack - opack) / n, (vtx_p_hs - ohs) / n, (vtx_p_ioc - oioc) / n, wire, vtx_p_iocmax,',
'           (vtx_p_post - opost) / n, (unsigned)((unsigned long long)(vtx_p_ready - oready) * 100 / n));',
'  on = vtx_p_n; opack = vtx_p_pack; ohs = vtx_p_hs; oioc = vtx_p_ioc; opost = vtx_p_post; oready = vtx_p_ready; vtx_p_iocmax = 0;',
'  return 1;',
'}', ''])

# ================= Luckfox: dg_luckfox.c =================
rep(G, '''    fflush(stdout); sent0 = s; pk0 = pk; fr0 = fr; tp = t;
''', '''    { char pl[300]; if (vtx_prof_line(pl, sizeof pl)) printf("%s\\n", pl); }   // LFX_PROF_V1
    fflush(stdout); sent0 = s; pk0 = pk; fr0 = fr; tp = t;
''')

# ================= tes PC: sim.c (tes 6) =================
rep(T, '''  printf("%s\\n", (t1||t2||t3||t4||t5) ? "GAGAL" : "SEMUA LOLOS");
  return (t1||t2||t3||t4||t5);
''', '''  // ===== Tes 6 (LFX_PROF_V1): baris profil terisi, lalu kosong kalau tak ada paket baru =====
  char pl[300]; vtx_hz = 40000000;
  int r1 = vtx_prof_line(pl, sizeof pl), r2 = vtx_prof_line(pl + 0, sizeof pl);
  int t6 = !(r1 == 1 && r2 == 0 && strstr(pl, "prof/paket") && strstr(pl, "kabel 819"));
  printf("TES6 (profil): baris=%d kedua=%d -> %s\\n", r1, r2, t6 ? "SALAH" : "ok");

  printf("%s\\n", (t1||t2||t3||t4||t5||t6) ? "GAGAL" : "SEMUA LOLOS");
  return (t1||t2||t3||t4||t5||t6);
''')

# ================= CHANGELOG =================
rep(C, '''## Unreleased
''', '''## Unreleased
- New: **timing of the S3 <-> Luckfox SPI link while DOOM runs on the Luckfox, plus an optional pipeline** (LFX_PROF_V1, LFX_PIPE_V1). The link tops out near 545 packets/s (1.83 ms per packet) although the wire only needs 0.82 ms. The phone now measures where the other ~1 ms goes and shows it as six cyan lines under the FPS counter (mode `S`erial / `P`ipeline with packets per second, then the average microseconds per packet for: `gap` = time with no SPI transaction armed, `wait` = waiting for the Luckfox, `dma` = waiting for the previous screen push, `drw` = palette conversion + push, `unp` = CRC check + unpack) and in the Serial log every 5 s; `doom` writes a matching `prof/paket` line to `/tmp/splfsd.log` (pack, HS wait, spidev `ioctl` vs the 819 us wire time, the share of packets that found HS already high). Pipeline: creating an empty file `.update/pipe` in the Luckfox data folder makes the phone arm the next transaction *before* it unpacks and draws the current packet (two receive buffers), so drawing overlaps with the wire; remove the file to go back. Default off, same protocol (`vframe.h` / `splink.h` untouched). `-DDOOM_LFX_PROF=0` removes the HUD and the counters. Extra PC test in `tests/vtx_sparse` (test 6). Not yet tested on a device.
''')

for f in src:
    open(f, "w", encoding="utf-8", newline="").write(src[f])
print("OK: LFX_PROF_V1 + LFX_PIPE_V1 terpasang.")
print("Lalu: sh tests/vtx_sparse/run.sh  &&  git add -A && git commit -m 'LFX_PROF_V1: ukur waktu link SPI + pipeline opsional' && git push origin main")

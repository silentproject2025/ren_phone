#!/usr/bin/env python3
# apply_mc_touchmenu.py -- Minecraft v3 (Luckfox): ketuk langsung di menu inventaris / crafting / pengaturan (MC_TOUCHMENU_V1)
# Jalankan dari akar repo:  python3 apply_mc_touchmenu.py   (aman dijalankan sekali; menolak kalau sudah terpasang)
# Mengubah:
#   firmware/spi_link/accretion_doom/luckfox/vtx.h        (baca koordinat ketukan dari paket INPUT, len >= 26)
#   firmware/spi_link/accretion_mc/mc3_core.h              (mc_menu_tap: koordinat -> tab / baris / sel)
#   firmware/spi_link/accretion_mc/luckfox/mc.c            (pakai ketukan di menu, USE dari ketukan yang sama diabaikan)
#   firmware/spi_link/accretion_mc/test/mc3_pc.c           (tes PC)
#   firmware/spi_link/accretion_mc/README.md, CHANGELOG-accretion-v3.md
#   firmware/phone/mc_touch.h, firmware/phone/doom_renphone.ino   (HP: kirim koordinat ketukan terakhir)
import os, sys

ROOT = sys.argv[1] if len(sys.argv) > 1 else "."
FW = os.path.join(ROOT, "firmware")
MC = os.path.join(FW, "spi_link/accretion_mc")

def rd(p):
    with open(p, encoding="utf-8") as f: return f.read()
def wr(p, s):
    with open(p, "w", encoding="utf-8", newline="\n") as f: f.write(s)
def rep(s, old, new, what):
    n = s.count(old)
    if n != 1: sys.exit("GAGAL (%s): teks lama ditemukan %d kali, harus tepat 1" % (what, n))
    return s.replace(old, new)

core_path = os.path.join(MC, "mc3_core.h")
if "MC_TOUCHMENU_V1" in rd(core_path): sys.exit("mc3_core.h sudah memuat MC_TOUCHMENU_V1: tidak ada yang diubah")

# ---------------------------------------------------------------- vtx.h (Luckfox: baca ketukan)
p = os.path.join(FW, "spi_link/accretion_doom/luckfox/vtx.h"); s = rd(p)
s = rep(s, "static volatile uint8_t  vtx_slot;                   // MC_TOUCH_V1: slot hotbar 1..6 (0 = tidak ada)\n",
r'''static volatile uint8_t  vtx_slot;                   // MC_TOUCH_V1: slot hotbar 1..6 (0 = tidak ada)
// MC_TOUCHMENU_V1: ketukan terakhir di layar HP (480x320). Paket INPUT len >= 26: [22..23] x, [24..25] = y (bit 0..9) | seq << 10.
// seq 1..63 naik tiap ketukan baru (0 = belum pernah). Pembaca membandingkan seq dengan nilai sebelumnya.
static volatile uint16_t vtx_tapx, vtx_tapy;
static volatile uint8_t  vtx_tapseq, vtx_tapcap;     // vtx_tapcap = 1 kalau HP mengirim len >= 26 (HP baru)
''', "vtx.h statics")
s = rep(s, "      if (h.len >= 20) { vtx_aud_clock = sl_get32(rx + SL_HDR + 12);",
r'''      if (h.len >= 26) { vtx_tapx = sl_get16(rx + SL_HDR + 22); const uint16_t tv = sl_get16(rx + SL_HDR + 24); vtx_tapy = tv & 0x3FF; vtx_tapcap = 1; __atomic_store_n(&vtx_tapseq, (uint8_t)(tv >> 10), __ATOMIC_RELEASE); }   // MC_TOUCHMENU_V1
      if (h.len >= 20) { vtx_aud_clock = sl_get32(rx + SL_HDR + 12);''', "vtx.h parse")
wr(p, s)

# ---------------------------------------------------------------- mc3_core.h (koordinat -> aksi menu)
s = rd(core_path)
s = rep(s, "// ---------- grafis: palet + tekstur 16x16 ----------\n",
r'''// MC_TOUCHMENU_V1: ketukan langsung di menu. (fx, fy) = koordinat frame 320x200. Tata letak HARUS sama dengan mc_draw_menu:
// panel 8..312 x 8..166, tab di y 10..25 (batas x 91 / 160 / 240; kanan = label mode, diabaikan), inventaris 9 kolom (sel 30x23, jarak 32x24),
// resep 6 baris (jarak 21, mulai y 26), pengaturan MC_NSET baris (jarak 18, mulai y 27). Ketuk di luar panel = tutup. Mengembalikan 1 kalau menu terbuka.
static int mc_menu_tap(mc_game_t* g, int fx, int fy) {
  if (!g->menu) return 0;
  if (fx < 8 || fx >= 312 || fy < 8 || fy >= 166) { mc_menu_event(g, MC_EV_CLOSE); return 1; }
  if (fy < 26) {
    const int t = fx < 91 ? 0 : (fx < 160 ? 1 : (fx < 240 ? 2 : -1));
    if (t >= 0) while (g->mtab != t) mc_menu_event(g, MC_EV_TAB);
    return 1;
  }
  int i = -1;
  if (g->mtab == 0) {
    const int col = (fx - 14) / 32, row = (fy - 27) / 24;
    if (fx >= 14 && fy >= 27 && (fx - 14) % 32 < 30 && (fy - 27) % 24 < 23 && col < 9 && row * 9 + col < MC_NITEM) i = row * 9 + col;
  } else if (g->mtab == 1) {
    const int top = g->mcur >= 6 ? g->mcur - 5 : 0, n = (fy - 26) / 21;
    if (n < 6 && top + n < MC_NREC) i = top + n;
  } else {
    const int n = (fy - 27) / 18;
    if ((fy - 27) % 18 < 14 && n < MC_NSET) i = n;
  }
  if (i >= 0) { g->mcur = i; mc_menu_event(g, MC_EV_OK); }
  return 1;
}

// ---------- grafis: palet + tekstur 16x16 ----------
''', "mc3_core.h mc_menu_tap")
wr(core_path, s)

# ---------------------------------------------------------------- mc.c (Luckfox: pakai ketukan)
p = os.path.join(MC, "luckfox/mc.c"); s = rd(p)
s = rep(s, "nx_r = 0; int fire_lock = 0;\n",
        "nx_r = 0; int fire_lock = 0;\n  uint8_t tap_last = 255; double use_pend = -1, use_lock = 0, tap_t = -9;   // MC_TOUCHMENU_V1\n", "mc.c variabel")
s = rep(s, "    mc_input_t in; memset(&in, 0, sizeof in);",
r'''    {   // MC_TOUCHMENU_V1: ketukan baru dari HP (layar 480x320 -> frame 320x200). Di luar menu ketukan tetap = taruh blok lewat BTN_USE.
      const uint8_t ts = __atomic_load_n(&vtx_tapseq, __ATOMIC_ACQUIRE);
      if (tap_last == 255) tap_last = ts;                                          // sinkron sekali: ketukan lama dari sesi sebelumnya tidak dijalankan
      else if (ts != tap_last) {
        tap_last = ts;
        if (ts && G.menu) {
          mc_menu_tap(&G, (int)vtx_tapx * 2 / 3, (int)vtx_tapy * 5 / 8);
          tap_t = t0; if (!G.menu) use_lock = t0 + 0.4;                            // menu baru ditutup oleh ketukan: jangan taruh blok dari pulsa USE yang sama
        }
      }
    }
    mc_input_t in; memset(&in, 0, sizeof in);''', "mc.c proses ketukan")
s = rep(s, "      if (rise & BTN_USE) mc_menu_event(&G, MC_EV_OK);\n",
r'''      if (rise & BTN_USE) { if (vtx_tapcap) use_pend = t0; else mc_menu_event(&G, MC_EV_OK); }   // MC_TOUCHMENU_V1: HP baru: USE dari ketukan layar ditunda 0,1 dtk dan dibuang kalau koordinatnya ikut datang
      if (use_pend >= 0 && t0 - use_pend >= 0.1) { if (tap_t < use_pend - 0.3) mc_menu_event(&G, MC_EV_OK); use_pend = -1; }
''', "mc.c USE di menu")
s = rep(s, "in.place = (b & BTN_USE) != 0; in.sprint", "in.place = (b & BTN_USE) != 0 && t0 >= use_lock; in.sprint", "mc.c place lock")
wr(p, s)

# ---------------------------------------------------------------- tes PC
p = os.path.join(MC, "test/mc3_pc.c"); s = rd(p)
anchor = r'''  { mc_game_new(&G, 1, 0); G.inv[B_COBBLE] = 8; G.menu = 1; G.mtab = 1; G.mcur = 6; mc_menu_event(&G, MC_EV_OK); CHECK(G.inv[B_FURNACE] == 1 && G.inv[B_COBBLE] == 0, "tungku = 8 batu bulat"); G.menu = 0; }
'''
s = rep(s, anchor, anchor + r'''  { // MC_TOUCHMENU_V1: ketuk langsung di menu (koordinat frame 320x200)
    mc_game_new(&G, 1, 0); CHECK(mc_menu_tap(&G, 100, 100) == 0, "ketukan menu diabaikan saat menu tertutup");
    G.menu = 1; G.mtab = 0; G.mcur = 0;
    mc_menu_tap(&G, 120, 14); CHECK(G.mtab == 1, "ketuk tab CRAFTING");
    mc_menu_tap(&G, 200, 14); CHECK(G.mtab == 2, "ketuk tab PENGATURAN");
    mc_menu_tap(&G, 40, 14); CHECK(G.mtab == 0, "ketuk tab INVENTARIS");
    G.p.sel = 4; mc_menu_tap(&G, 14 + 3 * 32 + 5, 27 + 24 + 5); CHECK(G.mcur == 12 && G.hot[4] == mc_items[12], "inventaris: ketuk sel langsung memasang blok ke slot aktif");
    mc_menu_tap(&G, 14 + 30, 27 + 5); CHECK(G.mcur == 12, "inventaris: celah antar sel tidak memilih apa pun");
    mc_menu_tap(&G, 14 + 8 * 32 + 5, 27 + 3 * 24 + 5); CHECK(G.mcur == 35, "inventaris: sel terakhir (kolom 9, baris 4)");
    G.mtab = 1; G.mcur = 0; G.inv[B_LOG] = 3;
    mc_menu_tap(&G, 150, 28 + 5); CHECK(G.inv[B_PLANKS] == 4 && G.inv[B_LOG] == 2, "crafting: ketuk baris papan langsung membuat");
    mc_menu_tap(&G, 150, 28 + 3 * 21 + 5); CHECK(G.mcur == 3 && G.inv[B_BRICK] == 0, "crafting: bahan kurang -> pilih saja, tak ada barang");
    G.mcur = 10; mc_menu_tap(&G, 150, 28 + 5); CHECK(G.mcur == 5, "crafting: daftar bergulir, baris teratas = resep ke-6");
    G.mcur = 2; mc_menu_tap(&G, 150, 160); CHECK(G.mcur == 2, "crafting: teks bawah tidak memilih apa pun");
    G.mtab = 2; G.mode = 0; mc_menu_tap(&G, 100, 30 + 3); CHECK(G.mode == 1, "pengaturan: ketuk baris mode menukar Survival/Kreatif");
    mc_menu_tap(&G, 100, 30 + 5 * 18 + 3); CHECK(G.req == MC_REQ_SAVE, "pengaturan: ketuk SIMPAN SEKARANG"); G.req = 0;
    mc_menu_tap(&G, 100, 27 + 6 * 18); CHECK(G.req == 0, "pengaturan: di bawah baris terakhir tidak memilih apa pun");
    mc_menu_tap(&G, 4, 100); CHECK(G.menu == 0, "ketuk di luar panel menutup menu"); }
''', "mc3_pc.c tes")
wr(p, s)

# ---------------------------------------------------------------- HP: kirim koordinat ketukan terakhir
p = os.path.join(FW, "phone/mc_touch.h"); s = rd(p)
s = rep(s, "static int32_t mcLookY = 0;\n",
r'''static int32_t mcLookY = 0;
static volatile uint16_t mcTapX = 0, mcTapY = 0; static volatile uint8_t mcTapSeq = 0;   // MC_TOUCHMENU_V1: ketukan terakhir (layar 480x320), seq 1..63
''', "mc_touch.h statics")
s = rep(s, "    if(f.role == 2 && !f.moved && !f.breaking && millis() - f.t0 < 300) mcPlaceUntil = millis() + 120;\n",
r'''    if(f.role == 2 && !f.moved && !f.breaking && millis() - f.t0 < 300){
      mcPlaceUntil = millis() + 120;
      mcTapX = (uint16_t)constrain(f.x, 0, 511); mcTapY = (uint16_t)constrain(f.y, 0, 1023);   // MC_TOUCHMENU_V1: Luckfox memakai ini hanya kalau menu terbuka
      __atomic_store_n(&mcTapSeq, (uint8_t)(mcTapSeq >= 63 ? 1 : mcTapSeq + 1), __ATOMIC_RELEASE);
    }
''', "mc_touch.h ketukan")
wr(p, s)

p = os.path.join(FW, "phone/doom_renphone.ino"); s = rd(p)
s = rep(s, "    uint16_t wl = 0;   // WEB_S3_V1",
r'''    {   // MC_TOUCHMENU_V1: ketukan layar terakhir di byte 22..25 (x, y | seq << 10). Harus sebelum potongan web di bawah, yang memakai byte 22.. dan len-nya sendiri.
      const uint8_t ts = __atomic_load_n(&mcTapSeq, __ATOMIC_ACQUIRE);
      sl_put16(lfxDtx + SL_HDR + 22, mcTapX); sl_put16(lfxDtx + SL_HDR + 24, (uint16_t)((mcTapY & 0x3FF) | ((uint16_t)ts << 10)));
    }
    uint16_t wl = 0;   // WEB_S3_V1''', "ino ketukan")
s = rep(s, "sl_seal(lfxDtx, SL_T_INPUT, 0, ++seq, 0, wl ? wl : 22);", "sl_seal(lfxDtx, SL_T_INPUT, 0, ++seq, 0, wl ? wl : 26);   // MC_TOUCHMENU_V1: 26 (dulu 22); Luckfox lama hanya membaca 22 byte pertama", "ino len")
wr(p, s)

# ---------------------------------------------------------------- docs
p = os.path.join(MC, "README.md"); s = rd(p)
s = rep(s, "### Batas yang diketahui\n",
r'''### Menu sentuh langsung (MC_TOUCHMENU_V1)
Selain stik dan geser jari, menu sekarang bisa dipakai hanya dengan mengetuk:

| Ketuk | Hasil |
|---|---|
| Judul tab (INVENTARIS / CRAFTING / PENGATURAN) | pindah ke tab itu |
| Sel di tab Inventaris | pasang blok itu ke slot hotbar aktif |
| Baris di tab Crafting | langsung buat barang (bahan kurang = hanya terpilih, ada pesan) |
| Baris di tab Pengaturan | jalankan: tukar mode, pindah dunia, dunia baru (ketuk dua kali), simpan |
| Di luar panel | tutup menu |

Geser jari (pindah kursor / ganti tab) dan tahan layar (tutup) tetap jalan. Cara kerjanya: HP mengirim koordinat ketukan terakhir di
byte 22..25 paket INPUT (panjang paket 26, dulu 22; x, lalu y | nomor urut << 10). Luckfox hanya memakainya kalau menu terbuka dan
mencocokkannya dengan tata letak `mc_draw_menu` di `mc_menu_tap` (`mc3_core.h`): kalau tata letak menu diubah, ubah juga fungsi itu
dan tes `MC_TOUCHMENU_V1` di `test/mc3_pc.c`. Pulsa USE dari ketukan yang sama dibuang supaya tidak jadi dua aksi. Bagian kiri atas
judul INVENTARIS (x < 56, y < 44 di layar HP) adalah tombol keluar app, jadi ketuk bagian kanannya.
Butuh firmware HP baru DAN `mc` baru. HP baru + `mc` lama jalan seperti dulu; HP lama + `mc` baru juga (tanpa ketuk langsung).

### Batas yang diketahui
''', "README")
wr(p, s)

p = os.path.join(ROOT, "CHANGELOG-accretion-v3.md"); s = rd(p)
s = rep(s, "## Unreleased\n",
r'''## Unreleased
- New: **tap straight on the Minecraft v3 menu** (MC_TOUCHMENU_V1; `mc3_core.h` `mc_menu_tap`, `mc.c`, `vtx.h`, phone `mc_touch.h` + `doom_renphone.ino`). Tap a tab title to switch tab, a cell in *Inventaris* to put that block in the active hotbar slot, a row in *Crafting* to craft it at once, a row in *Pengaturan* to run it, and outside the panel to close the menu. Dragging and the stick still work. The phone now sends the last tap (screen x, y and a 1..63 sequence number) in bytes 22..25 of the INPUT packet, whose length is 26 instead of 22 (the web-page chunk, which starts at byte 22 and is 36+ bytes long, is unaffected; old Luckfox programs read only the first 22 bytes). The Luckfox acts on a tap only while the menu is open; the USE pulse of the same tap is dropped so one tap never means two actions. Needs the new phone firmware and a new `mc` (*Update > Luckfox*); old firmware or old `mc` keep the old behaviour. 15 new PC checks in `test/mc3_pc.c` for the tap-to-row mapping; the packet path and the hit areas on the real 480x320 screen are NOT yet tried on a device. Script: `apply_mc_touchmenu.py`
''', "CHANGELOG")
wr(p, s)

print("MC_TOUCHMENU_V1 terpasang. Jalankan: sh firmware/spi_link/accretion_mc/test/run.sh")

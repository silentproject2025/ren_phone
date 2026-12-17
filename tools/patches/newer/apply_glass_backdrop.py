#!/usr/bin/env python3
# GLASS_BACKDROP_V1: latar papan PIN/pola di lock screen = wallpaper buram ASLI (salinan wpbBuf) + redup,
# bukan lagi kabut warna dari drawGlassPanel. Jalankan dari root repo ren_phone:  python3 apply_glass_backdrop.py
# Semua edit diperiksa dulu di memori; kalau ada yang tidak cocok, tidak ada file yang diubah.
import sys, os
if not os.path.isdir("firmware/phone"):
    sys.exit("Jalankan dari root repo ren_phone.")
P = "firmware/phone/phone.ino"
L = "firmware/phone/lockcred_renphone.ino"
C = "CHANGELOG.md"
src = {f: open(f, encoding="utf-8", newline="").read() for f in (P, L, C)}
if "GLASS_BACKDROP_V1" in src[P]:
    sys.exit("Patch sudah terpasang.")

def rep(f, old, new):
    nl = "\r\n" if "\r\n" in src[f] else "\n"
    old, new = old.replace("\n", nl), new.replace("\n", nl)
    if src[f].count(old) != 1:
        sys.exit("Tidak cocok di %s (ditemukan %d kali):\n%s" % (f, src[f].count(old), old[:160]))
    src[f] = src[f].replace(old, new)

rep(P, "// Teks dgn bayangan 1px (biar kebaca di wallpaper apapun)", r'''// GLASS_BACKDROP_V1: latar layar penuh = wallpaper buram ASLI (salinan wpbBuf, sama dgn kaca widget Home) + redup hitam.
// Dipakai papan PIN/pola di lock screen, yg dulu hanya kabut warna dari drawGlassPanel (sampel titik). Hanya benar bila
// yg ada di belakang memang wallpaper -- jangan dipakai di atas app lain. dim: 0..255 (255 = hitam penuh).
// true = tergambar; false = salinan buram belum siap (PSRAM tipis, mode flat, dll) -> pemanggil memakai jalur lama.
#ifndef GLASS_BACKDROP_DIM
#define GLASS_BACKDROP_DIM 130
#endif
bool drawBlurBackdrop(LGFX_Sprite& s, uint8_t dim){
#if WP_BLUR_CARD
  if(!wpbReady || SCR_W>WPB_MAX_W || s.width()!=SCR_W || s.height()!=SCR_H || hwsFlatBgNow()) return false;
  static uint16_t rowBE[WPB_MAX_W] EXT_RAM_BSS_ATTR;
  const uint32_t a5=((uint32_t)dim*32u+127u)/255u;
  for(int y=0;y<SCR_H;y++){
    wpbComposeSpan(wpbBuf,wpbBw,wpbBh,0,y,SCR_W,0,a5,rowBE);   // cp=0 -> dicampur ke hitam
    s.pushImage(0,y,SCR_W,1,(const lgfx::swap565_t*)rowBE);
  }
  return true;
#else
  (void)s; (void)dim; return false;
#endif
}

// Teks dgn bayangan 1px (biar kebaca di wallpaper apapun)''')

rep(L, "    if (wp) drawGlassPanel(s, 0, 0, SCR_W, SCR_H, 0, 0x0000, 170);",
       "    if (wp && !drawBlurBackdrop(s, GLASS_BACKDROP_DIM)) drawGlassPanel(s, 0, 0, SCR_W, SCR_H, 0, 0x0000, 170);   // GLASS_BACKDROP_V1: wallpaper buram asli; gagal -> kabut lama")

rep(C, "## Unreleased\n", "## Unreleased\n- Improved: the PIN / pattern screen on the lock screen now shows the real blurred wallpaper behind the keypad instead of a flat colour haze (GLASS_BACKDROP_V1). It reuses the blurred copy already made for the Home widgets, so it costs no extra PSRAM; if that copy is not ready it falls back to the old look. Strength: `-DGLASS_BACKDROP_DIM=130` (0-255). Not yet tested on a device.\n")

for f, t in src.items():
    open(f, "w", encoding="utf-8", newline="").write(t)
print("OK: drawBlurBackdrop() di phone.ino, dipakai di lockcred_renphone.ino, entri CHANGELOG.")

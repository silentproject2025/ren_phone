#!/usr/bin/env python3
# GLASS_APPS_V1: glassmorphism di Telepon, Galeri, About Phone, Chat, dan Buku. Jalankan dari root repo ren_phone.
# Matikan lewat flag -DRP_GLASS_APPS=0.
import sys
F = 'firmware/phone/'
E = []
def rep(f, old, new, n=1): E.append((F + f if '/' not in f and f.endswith('.ino') else f, old, new, n))

rep('phone.ino', 'uint16_t battColor(){ return', '''// GLASS_APPS_V1: latar wallpaper buram + kartu kaca utk app. Kalau salinan buram belum siap (tanpa wallpaper, mode
// flat hardware scroll, PSRAM tipis) semuanya kembali ke tampilan lama.
#ifndef RP_GLASS_APPS
#define RP_GLASS_APPS 1
#endif
#ifndef RP_GLASS_APPS_DIM
#define RP_GLASS_APPS_DIM 120
#endif
bool uiGlassOn = false;
void glassBackdrop(LGFX_Sprite& s){
  uiGlassOn = RP_GLASS_APPS && drawBlurBackdrop(s, RP_GLASS_APPS_DIM);
  if(!uiGlassOn) iosBackdrop(s);
}
void glassRR(LGFX_Sprite& s,int x,int y,int w,int h,int r,uint16_t c){
  if(uiGlassOn) drawFrostCard(s,x,y,w,h,r,c,224);
  else iosRR(s,x,y,w,h,r,c);
}

uint16_t battColor(){ return''')

c = 'call_renphone.ino'
rep(c, 'iosBackdrop(s); drawStatusBar(s);', 'glassBackdrop(s); drawStatusBar(s);', 2)
rep(c, '  iosRR(s, x, y, w, h, 12, T().surface);\n  int r = h / 2 - 5;', '  glassRR(s, x, y, w, h, 12, T().surface);\n  int r = h / 2 - 5;')
rep(c, 'iosRR(s, lx, CALL_FIELD_Y, lw, 32, 10, T().surface);', 'glassRR(s, lx, CALL_FIELD_Y, lw, 32, 10, T().surface);')
rep(c, 'nyxAaRR(s, lx, CALL_SEG_Y, lw, 22, 11, T().surface2);', 'if (uiGlassOn) drawFrostCard(s, lx, CALL_SEG_Y, lw, 22, 11, T().surface2, 224);\n  else nyxAaRR(s, lx, CALL_SEG_Y, lw, 22, 11, T().surface2);')
rep(c, 'iosRR(s, rx, ry, rw, cardH, 12, T().surface2);', 'glassRR(s, rx, ry, rw, cardH, 12, T().surface2);')
rep(c, '  nyxAaRR(s, x, y, w, h, 18, T().surface2);\n', '  drawFrostCard(s, x, y, w, h, 18, T().surface2, 224);        // GLASS_APPS_V1\n')

g = 'gallery_renphone.ino'
rep(g, '  iosBackdrop(s); drawStatusBar(s);\n  s.setTextSize(1);\n  galGeom();', '  glassBackdrop(s); drawStatusBar(s);\n  s.setTextSize(1);\n  galGeom();')
rep(g, 'iosRR(s, SCR_W - 60, 23, 52, 16, 6, armed', 'glassRR(s, SCR_W - 60, 23, 52, 16, 6, armed')
rep(g, 's.fillRect(x, y + GAL_THUMB - 14, GAL_THUMB, 14, 0x1082);', 's.fillRectAlpha(x, y + GAL_THUMB - 14, GAL_THUMB, 14, 150, 0x1082);')
# penampil foto: kaca yang mengambil warna dari FOTO di belakangnya, bukan dari wallpaper
rep(g, 's.fillRect(0, 0, SCR_W, 18, 0x0841);', 's.fillRectAlpha(0, 0, SCR_W, 18, 130, 0x0841);')
rep(g, 'iosRR(s, SCR_W - 64, backY(), 60, BACK_H, 8, armed ? T().danger : 0x4208);', 'drawGlassPanel(s, SCR_W - 64, backY(), 60, BACK_H, 8, armed ? T().danger : 0x4208, 150);')
rep(g, 'iosRR(s, SCR_W - 128, backY(), 60, BACK_H, 8, 0x4208);', 'drawGlassPanel(s, SCR_W - 128, backY(), 60, BACK_H, 8, 0x4208, 150);')

a = 'about_renphone.ino'
rep(a, '  iosBackdrop(s);\n  drawStatusBar(s);\n  iosTitle(s, 8, ABOUT_TITLE_Y', '  glassBackdrop(s);\n  drawStatusBar(s);\n  iosTitle(s, 8, ABOUT_TITLE_Y')
rep(a, 'nyxAaRR(s, hx, hy, hw, hh, 12, blend565(panel,', 'glassRR(s, hx, hy, hw, hh, 12, blend565(panel,')
rep(a, 'nyxAaRR(s, px, cy, pw, NSC_CARD_H_INT, 10, blend565(panel, ac, 22));', 'glassRR(s, px, cy, pw, NSC_CARD_H_INT, 10, blend565(panel, ac, 22));')
rep(a, 'nyxAaRR(s, px, gy, pw, gh, 10, panel);', 'glassRR(s, px, gy, pw, gh, 10, panel);')

h = 'chat_renphone.ino'
rep(h, '  iosBackdrop(s); drawStatusBar(s);\n  s.setTextWrap(false); s.setTextSize(1);\n  if (chatToastFlag)', '  glassBackdrop(s); drawStatusBar(s);\n  s.setTextWrap(false); s.setTextSize(1);\n  if (chatToastFlag)')
rep(h, '  // ---- header ----\n', '  // ---- header ----\n  if (uiGlassOn) drawFrostCard(s, 2, 21, SCR_W - 4, 24, 12, T().surface, 224);   // GLASS_APPS_V1\n')
rep(h, 'iosRR(s, 4, inputY, boxW, 22, 11, T().surface);', 'glassRR(s, 4, inputY, boxW, 22, 11, T().surface);')

b = 'ebook_renphone.ino'
rep(b, '  iosBackdrop(s);\n  drawStatusBar(s);\n  iosTitle(s, 8, 26, RPTR("Buku"));\n  s.unloadFont();', '  glassBackdrop(s);\n  drawStatusBar(s);\n  iosTitle(s, 8, 26, RPTR("Buku"));\n  s.unloadFont();')
rep(b, '      ebkDrawCover(s, 10, ry + 5, i);\n', '      if (uiGlassOn) drawFrostCard(s, 4, ry + 1, SCR_W - 8, EBK_ROW_H - 3, 10, T().surface, 224);   // GLASS_APPS_V1\n      ebkDrawCover(s, 10, ry + 5, i);\n')

rep('CHANGELOG.md', '## ', '## Glass apps (GLASS_APPS_V1, not yet tested on a device)\n- Phone, Gallery, About Phone, Chat and Books use glass cards over the blurred wallpaper. Turn off with `-DRP_GLASS_APPS=0`.\n\n## ', None)

src = {}
for f, o, new, n in E:
    if f not in src:
        src[f] = open(f, encoding='utf-8', newline='').read()
        if 'GLASS_APPS_V1' in src[f]: sys.exit('Sudah pernah dipasang: ' + f)
    if n is None:
        if o not in src[f]: sys.exit('GAGAL, tidak cocok di ' + f)
        src[f] = src[f].replace(o, new, 1); continue
    if src[f].count(o) != n: sys.exit('GAGAL, tidak cocok (%d) di %s: %r' % (src[f].count(o), f, o[:60]))
    src[f] = src[f].replace(o, new)
for f, t in src.items(): open(f, 'w', encoding='utf-8', newline='').write(t)
print('Selesai:', len(src), 'file diubah')

# apply_pet_anim.py -- jalankan dari ~/ren_phone. Tambah 10 animasi Accretion Pet (total 27).
import sys
files = {}
def sub(path, old, new, count=1):
    s = files.get(path) or open(path, encoding='utf-8').read()
    if s.count(old) != count:
        sys.exit('BATAL (tidak ada file yang diubah): %s -> %r ditemukan %d kali' % (path, old[:60], s.count(old)))
    files[path] = s.replace(old, new)

F = 'firmware/accretion_pet/face.h'
I = 'firmware/accretion_pet/accretion_pet.ino'
N = 'firmware/accretion_pet/net.h'
P = 'firmware/phone/accretionpet_renphone.ino'
if 'ACPET_ANIM2' in open(F, encoding='utf-8').read():
    sys.exit('Patch sudah terpasang.')

sub(F, 'dizzy; int fx; };', 'dizzy; int fx; float ph; };   // ACPET_ANIM2: ph = waktu tingkah 0..3 (tidak dihaluskan)')
sub(F, 'gMask = 0x3FFFE,', 'gMask = 0x0FFFFFFE,')
sub(F, 'bit 1..17 =', 'bit 1..27 =')
sub(F, '(int)(t / gSec) % 18;', '(int)(t / gSec) % 28;')
sub(F, 'if (gPlay >= 0) { act = gPlay; k = gPlayK; }\n', 'if (gPlay >= 0) { act = gPlay; k = gPlayK; }\n    f.ph = k;\n')
sub(F, 'if (act == 18 && on) {', 'if (act == 40 && on) {')
sub(F, '    if (act == 15) {', '''    if (act == 18 && on) { f.smile = 0.6f; f.mouth = 1; f.blush = 1; f.gx = 14; f.gy = 8; f.fx = 10; }                              // makan kue
    if (act == 19 && on) { f.top = 0.35f; f.mouth = 1; f.blush = 1; f.gx = -8; f.fx = 11; }                                          // ngopi
    if (act == 20 && on) { if (k < 1.7f) { f.h = 30; f.oh = 0.8f + (k - 0.5f); f.gy = -14; } else { f.h = 10; f.oh = 1.8f; f.gy = 18; f.fx = 12; } }   // bersin
    if (act == 21 && on) { f.top = 0.3f; f.mouth = -0.8f; f.gy = 10; f.r = 120; f.g = 160; f.b = 220; f.fx = 13; }                    // kehujanan
    if (act == 22 && on) { float u = (k - 0.5f) * 3.14159f; f.gx = sinf(u * 1.5f) * 28; f.gy = 10 - fabsf(sinf(u * 3)) * 22; f.mouth = 1; f.fx = 14; }   // main bola
    if (act == 23 && on) { f.gx = 18; f.gy = -14; f.h = 70; f.mouth = -0.2f; f.fx = 15; }                                            // mikir
    if (act == 24 && on) { f.top = 0.4f; f.oh = 0.6f; f.gx = sinf(t * 3) * 12; f.fx = 8; }                                           // bersiul
    if (act == 25 && on) { f.oh = 1.1f; f.gy = -6; f.fx = 16; }                                                                      // tiup gelembung
    if (act == 26 && on) { f.gx = sinf(t * 2.2f) * 28; f.gy = sinf(t * 4.4f) * 10 - 6; f.mouth = 1; f.fx = 17; }                     // kupu-kupu
    if (act == 27 && on) { f.smile = 1; f.mouth = 1; f.blush = 1; f.bob = fabsf(sinf(t * 9)) * -12; f.fx = 18; }                      // pesta
    if (act == 15) {''')
sub(F, '  c.fx = t.fx;\n', '  c.fx = t.fx; c.ph = t.ph;\n')

sub(F, '// ---------------- susun satu frame', '''// ACPET_ANIM2: hiasan untuk tingkah 18..27
static void animExtra(Scene& s, const Face& f, float t) {
  const float k = f.ph, cy = 112 + f.gy + f.bob, mx = 160 + f.gx * 0.4f, my = cy + 66 + f.gy * 0.2f;
  auto box = [&](float x, float y, float w, float h, uint16_t c) { float px[4] = {x, x + w, x + w, x}, py[4] = {y, y, y + h, y + h}; s.add(px, py, 4, c); };
  if (f.fx == 10) {                                        // kue: digigit 3 kali
    const float x = mx + 46, y = my + 4;
    ellipse(s, x, y, 18, 18, rgb(215, 150, 75));
    for (int i = 0; i < 4; i++) ellipse(s, x + (i & 1 ? 6 : -4) + i, y + (i & 2 ? 7 : -6), 3, 3, rgb(90, 50, 25));
    const int bite = (int)clampf((k - 0.8f) / 0.5f, 0, 3);
    for (int i = 0; i < bite; i++) ellipse(s, x - 16 + i * 5, y - 8 + i * 8, 9, 9, 0);
  }
  if (f.fx == 11) {                                        // cangkir + uap
    const float x = 262, y = 176;
    line(s, x + 22, y + 8, x + 30, y + 16, 3, rgb(235, 235, 245)); line(s, x + 30, y + 16, x + 22, y + 24, 3, rgb(235, 235, 245));
    box(x - 20, y, 42, 32, rgb(235, 235, 245)); box(x - 16, y + 3, 34, 6, rgb(130, 80, 45));
    for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) {
      const float ux = x - 11 + i * 12, a = j * 9.0f, b = a + 9;
      line(s, ux + sinf(t * 4 + a * 0.2f + i) * 4, y - 6 - a, ux + sinf(t * 4 + b * 0.2f + i) * 4, y - 6 - b, 2, rgb(170, 180, 200, 1 - j * 0.22f));
    }
  }
  if (f.fx == 12) {                                        // semburan bersin
    const float u = clampf((k - 1.7f) / 0.8f, 0, 1);
    for (int i = 0; i < 12; i++) {
      const float a = 0.3f + i * 0.22f, d = 18 + u * (60 + (i % 3) * 18);
      ellipse(s, mx + cosf(a) * d * 1.5f, cy + 68 + sinf(a) * d * 0.6f, 4 * (1 - u) + 1, 4 * (1 - u) + 1, rgb(160, 220, 255));
    }
  }
  if (f.fx == 13) {                                        // awan + hujan
    const uint16_t c = rgb(150, 160, 185);
    ellipse(s, 135, 30, 26, 18, c); ellipse(s, 165, 22, 30, 22, c); ellipse(s, 195, 32, 24, 16, c);
    for (int i = 0; i < 14; i++) {
      const float p = fmodf(t * 1.3f + i * 0.37f, 1.0f), x = 18 + i * 22.0f, y = 45 + p * 180;
      line(s, x, y, x - 3, y + 10, 1.6f, rgb(110, 190, 255));
    }
  }
  if (f.fx == 14) {                                        // bola memantul
    const float u = (k - 0.5f) * 3.14159f, x = 160 + sinf(u * 1.5f) * 130, y = 218 - fabsf(sinf(u * 3)) * 60;
    ellipse(s, x, y, 14, 14, rgb(255, 110, 70)); ellipse(s, x + cosf(u * 8) * 6, y + sinf(u * 8) * 6, 4, 4, rgb(255, 235, 220));
  }
  if (f.fx == 15) {                                        // titik mikir lalu lampu ide
    const uint16_t c = rgb(235, 235, 245);
    if (k < 1.9f) { for (int i = 0; i < 3; i++) if (k > 0.6f + i * 0.35f) ellipse(s, 250 + i * 22, 56 - i * 11, 4 + i * 2, 4 + i * 2, c); }
    else {
      const uint16_t yl = rgb(255, 225, 70);
      ellipse(s, 278, 40, 14, 14, yl); box(272, 53, 12, 9, rgb(150, 160, 180));
      for (int i = 0; i < 8; i++) { const float a = i * 0.7854f; line(s, 278 + cosf(a) * 20, 40 + sinf(a) * 20, 278 + cosf(a) * 27, 40 + sinf(a) * 27, 2, yl); }
    }
  }
  if (f.fx == 16) for (int i = 0; i < 6; i++) {            // gelembung sabun
    const float p = fmodf(t * 0.5f + i / 6.0f, 1.0f), r = 4 + p * 12;
    const float x = mx + (i & 1 ? 1 : -1) * p * (60 + i * 12) + sinf(p * 9 + i) * 8, y = cy + 68 - p * 150;
    for (int j = 0; j < 12; j++) { const float a = j * 0.5236f, b = a + 0.5236f; line(s, x + cosf(a) * r, y + sinf(a) * r, x + cosf(b) * r, y + sinf(b) * r, 1.1f, rgb(150, 220, 255)); }
    ellipse(s, x - r * 0.35f, y - r * 0.35f, 2, 2, rgb(255, 255, 255));
  }
  if (f.fx == 17) {                                        // kupu-kupu
    const float x = 160 + sinf(t * 2.2f) * 125, y = 44 + sinf(t * 4.4f) * 20, w = 4 + 8 * fabsf(sinf(t * 14));
    const uint16_t c = rgb(255, 150, 210);
    ellipse(s, x - w, y - 5, w, 9, c); ellipse(s, x + w, y - 5, w, 9, c);
    ellipse(s, x - w * 0.7f, y + 7, w * 0.7f, 6, c); ellipse(s, x + w * 0.7f, y + 7, w * 0.7f, 6, c);
    line(s, x, y - 9, x, y + 10, 2, rgb(255, 235, 120));
  }
  if (f.fx == 18) for (int i = 0; i < 24; i++) {           // konfeti
    static const uint8_t C[4][3] = {{255, 90, 120}, {255, 220, 60}, {90, 255, 170}, {60, 200, 255}};
    const float p = fmodf(t * (0.45f + (i % 3) * 0.12f) + i * 0.173f, 1.0f), x = 10 + (i * 67 % 300) + sinf(t * 3 + i) * 8, y = p * 250 - 10;
    const float a = t * 6 + i; line(s, x - cosf(a) * 5, y - sinf(a) * 5, x + cosf(a) * 5, y + sinf(a) * 5, 2.2f, rgb(C[i & 3][0], C[i & 3][1], C[i & 3][2]));
  }
}
// ---------------- susun satu frame''')
sub(F, '  // efek kecil\n', '  animExtra(s, f, t);\n  // efek kecil\n')

sub(I, 'playing = 18; playAt = now;', 'playing = 40; playAt = now;')

sub(N, 'cfgMask{0x3FFFE}', 'cfgMask{0x0FFFFFFE}')
sub(N, 'ACTS[17]', 'ACTS[27]')
sub(N, '"Joget", "Menguap"};', '"Joget", "Menguap",\n  "Makan kue", "Ngopi", "Bersin", "Kehujanan", "Main bola", "Mikir", "Bersiul", "Tiup gelembung", "Kupu-kupu", "Pesta"};')
sub(N, 'v <= 17) playReq', 'v <= 27) playReq')
sub(N, 'a <= 17) playReq', 'a <= 27) playReq')
sub(N, 'i <= 17; i++', 'i <= 27; i++', 3)
# pengaturan lama tetap dipakai, tingkah baru langsung aktif
sub(N, 'cfgMask.store(prefs.getUInt("mask", 0x3FFFE));', 'cfgMask.store(prefs.isKey("mask2") ? prefs.getUInt("mask2") : prefs.getUInt("mask", 0x3FFFE) | 0x0FFC0000);')
sub(N, 'prefs.putUInt("mask", cfgMask);', 'prefs.putUInt("mask2", cfgMask);')

sub(P, 'ACP_ID[17]', 'ACP_ID[27]')
sub(P, 'ACP_EN[17]', 'ACP_EN[27]')
sub(P, '"Joget","Nguap"};', '"Joget","Nguap","Makan","Ngopi","Bersin","Hujan","Bola","Mikir","Siul","Busa","Kupu","Pesta"};')
sub(P, '"Dance","Yawn"};', '"Dance","Yawn","Eat","Coffee","Sneeze","Rain","Ball","Think","Whistle","Bubble","Fly","Party"};')
sub(P, 'SCR_W > SCR_H ? 6 : 3;', 'SCR_W > SCR_H ? 6 : 4;')
sub(P, '(17 + cols - 1)', '(27 + cols - 1)', 2)
sub(P, 'i < 17', 'i < 27', 2)

for p, s in files.items():
    open(p, 'w', encoding='utf-8').write(s)
print('OK: 10 animasi baru terpasang.')

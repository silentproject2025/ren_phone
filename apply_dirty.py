#!/usr/bin/env python3
# apply_dirty.py -- jalankan dari ~/ren_phone. SGPU: S3 cuma menggambar kolom yang berubah per blok 12 baris.
import sys
p = "firmware/phone/mc_touch.h"
s = open(p, encoding="utf-8", newline="").read()
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n")
if "sgpuDrawDirty" in s: sys.exit("Sudah terpasang.")

fn = r'''// SGPU_DIRTY_V1: bandingkan dengan isi layar (sgPrev), kirim hanya kolom yang berubah per blok.
static uint8_t* sgPrev = nullptr;
static uint16_t sgPal[256];
static bool sgValid = false;
static bool sgpuDrawDirty(const uint8_t* fb, const uint16_t* palx, uint16_t** dmab, int &c){
  if(!sgPrev) sgPrev = (uint8_t*)ps_malloc(VF_W * VF_H);
  if(!sgPrev) return false;
  const bool all = !sgValid || memcmp(sgPal, palx, sizeof sgPal) != 0;
  for(int i = 0; i < VF_PKTS; i++){
    const int y = i * VF_LINES, n = min((int)VF_LINES, VF_H - y);
    int l = all ? 0 : VF_W, r = all ? VF_W - 1 : -1;
    if(!all) for(int row = y; row < y + n; row++){
      const uint8_t* a = fb + (size_t)row * VF_W;
      const uint8_t* b = sgPrev + (size_t)row * VF_W;
      for(int x = 0; x < l; x++) if(a[x] != b[x]){ l = x; break; }
      for(int x = VF_W - 1; x > r; x--) if(a[x] != b[x]){ r = x; break; }
    }
    if(r < l) continue;
    memcpy(sgPrev + (size_t)y * VF_W, fb + (size_t)y * VF_W, (size_t)n * VF_W);
    if(mcView == 0){
      const int x0 = ((l * 3 + 1) / 2) & ~1, x1 = min(480, (((r + 1) * 3 + 1) / 2 + 1) & ~1);
      const int y0 = (y * 320 + VF_H - 1) / VF_H, y1 = ((y + n) * 320 + VF_H - 1) / VF_H;
      mcRect(fb, palx, x0, y0, x1 - x0, y1 - y0, dmab, c);
    } else if(mcView == 2){
      const int x0 = l & ~1, x1 = (r + 2) & ~1;
      mcRect(fb, palx, MC_KX + x0, MC_KY + y, x1 - x0, n, dmab, c);
    } else {
      const int x0 = ((l * 5 + 3) / 4) & ~1, x1 = min(400, (((r + 1) * 5 + 3) / 4 + 1) & ~1);
      const int l0 = (y * 5 + 3) / 4, l1 = ((y + n) * 5 + 3) / 4;
      mcRect(fb, palx, MC_LX + x0, MC_LY + l0, x1 - x0, l1 - l0, dmab, c);
    }
  }
  memcpy(sgPal, palx, sizeof sgPal);
  sgValid = true;
  // tombol sentuh: gambar ulang hanya kalau tampilannya berubah
  int kx = 0, ky = 0;
  for(auto &f : mcF) if(f.role == 1){ kx = constrain(f.x - MC_JX, -30, 30); ky = constrain(f.y - MC_JY, -30, 30); break; }
  const uint32_t sig = (uint32_t)(kx + 30) | ((uint32_t)(ky + 30) << 8) | (doomBackArmed() ? 1u << 16 : 0)
                     | (doomLfxRecOn ? 1u << 17 : 0) | ((int32_t)(doomShotOkUntil - millis()) > 0 ? 1u << 18 : 0);
  if(sig != mcSig){
    mcSig = sig;
    mcRect(fb, palx, MC_JX - MC_JR, MC_JY - MC_JR, 2 * MC_JR + 1, 2 * MC_JR + 1, dmab, c);
    mcRect(fb, palx, MC_AX - MC_AR, MC_AY - MC_AR, 2 * MC_AR + 1, 2 * MC_AR + 1, dmab, c);
    mcRect(fb, palx, 8, 6, 36, 30, dmab, c);
    mcRect(fb, palx, 480 - 84, 10, 72, 29, dmab, c);
  }
  return true;
}

'''

def sub(old, new):
    global s
    if s.count(old) != 1: sys.exit("GAGAL: %r ketemu %d. Tidak ada yang diubah." % (old, s.count(old)))
    s = s.replace(old, new)

sig = "static void mcDrawFrame(const uint8_t* fb, const uint16_t* palx, uint32_t mask, uint16_t** dmab, int &c){"
# sgpuDrawDirty butuh mcSig, jadi ditaruh tepat sebelum mcDrawFrame
sub(sig, fn + sig)
sub("    mcViewFresh = false; mcPend = 0; mcPend2 = 0;\n", "    mcViewFresh = false; mcPend = 0; mcPend2 = 0; sgValid = false;\n")
# variabel sgValid dipakai di mcDrawFrame, deklarasinya sudah ada di atasnya
sub("  uint32_t draw = mask;\n", "  if(sgpuRun && (mcView == 0 || mcView == 2 || mcView == 3) && sgpuDrawDirty(fb, palx, dmab, c)) return;   // SGPU_DIRTY_V1\n  uint32_t draw = mask;\n")
open(p, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
print("OK. Lanjut commit + push.")

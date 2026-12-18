#!/usr/bin/env python3
# apply_mc_joyfix.py (MC_JOYFIX_V1): kenop joystick Minecraft tidak lagi "nyangkut" di posisi terakhir.
# Sebab: kenop digambar S3 di atas pita yang datang dari Luckfox, tapi mode jarang tidak mengirim pita yang tidak berubah.
# Perbaikan: S3 menggambar ulang pita joystick dan tombol keluar dari fb miliknya sendiri begitu posisi kenop / status
# tombol keluar berubah (tiap akhir frame). Tidak ada perubahan di Luckfox, jadi Update Luckfox tidak perlu diulang.
# Jalankan dari root repo:  python3 apply_mc_joyfix.py   (mengubah firmware/phone/mc_touch.h dan doom_renphone.ino)
import sys, os
D = "firmware/phone"
T = os.path.join(D, "mc_touch.h"); I = os.path.join(D, "doom_renphone.ino")
for p in (T, I):
    if not os.path.isfile(p):
        sys.exit("file tidak ada: %s (jalankan dari root repo)" % p)
t = open(T, encoding="utf-8").read(); i = open(I, encoding="utf-8").read()
if "MC_JOYFIX_V1" in t or "MC_JOYFIX_V1" in i:
    print("lewati (sudah dipatch)"); sys.exit(0)

ADD_T = r'''
// MC_JOYFIX_V1: mode jarang tidak mengirim pita yang tidak berubah, jadi kenop yang sudah bergeser/dilepas tertinggal di layar.
// Dipanggil di akhir tiap frame: kalau posisi kenop atau status tombol keluar berubah, gambar ulang pita-pita itu dari fb.
static uint32_t mcPaintSig = 0xFFFFFFFFu;
static uint32_t mcSigNow(){
  int kx = 0, ky = 0; uint32_t joy = 0;
  if(mcF[0].role == 1 || mcF[1].role == 1){
    const auto &f = mcF[0].role == 1 ? mcF[0] : mcF[1];
    kx = constrain(f.x - MC_JX, -30, 30); ky = constrain(f.y - MC_JY, -30, 30); joy = 1;
  }
  return (joy << 24) | ((uint32_t)(kx + 30) << 16) | ((uint32_t)(ky + 30) << 8) | (doomBackArmed() ? 2u : 0u);
}
static void mcRepaintCtl(const uint8_t* fb, const uint16_t* palx, uint16_t** dmab, int &c){
  const uint32_t s = mcSigNow();
  if(s == mcPaintSig) return;
  mcPaintSig = s;
  const int sy0 = max(0, (MC_JY - MC_JR) * VF_H / 320 - 1), sy1 = min((int)VF_H, (MC_JY + MC_JR) * VF_H / 320 + 2);
  if(sy1 > sy0) mcBlit(fb, palx, sy0, sy1 - sy0, dmab, c);   // cincin joystick + kenop
  mcBlit(fb, palx, 0, 24, dmab, c);                           // tombol keluar (merah saat siaga)
}
'''
if not t.endswith("\n"): t += "\n"
t += ADD_T

STUB_OLD = "static inline void mcSlotTouch(int,int,int,bool,bool){}\n#endif"
STUB_NEW = "static inline void mcSlotTouch(int,int,int,bool,bool){}\nstatic inline void mcRepaintCtl(const uint8_t*, const uint16_t*, uint16_t**, int&){}   // MC_JOYFIX_V1\n#endif"
HOOK_OLD = "      if(last){\n        frames++;"
HOOK_NEW = "      if(last){\n        if(mcFull()) mcRepaintCtl(fb, palx, dmab, c);   // MC_JOYFIX_V1: gambar ulang kenop/tombol keluar bila berubah\n        frames++;"
for old, label in ((STUB_OLD, "stub"), (HOOK_OLD, "kait")):
    if i.count(old) != 1:
        sys.exit("gagal: titik %s tidak ditemukan tepat satu kali di doom_renphone.ino (%d); file tidak diubah" % (label, i.count(old)))
i = i.replace(STUB_OLD, STUB_NEW).replace(HOOK_OLD, HOOK_NEW)
open(T, "w", encoding="utf-8").write(t); open(I, "w", encoding="utf-8").write(i)
print("selesai: MC_JOYFIX_V1 diterapkan ke", T, "dan", I)

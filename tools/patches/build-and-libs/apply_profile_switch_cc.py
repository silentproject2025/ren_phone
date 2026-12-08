#!/usr/bin/env python3
"""PROFILE_SWITCH_CC_V1  (susulan apply_profile_switch.py + apply_profile_switch_quickboot.py)
Tombol ganti profil di Control Center: chip bulat kecil di ujung kanan strip info
(baterai | Wi-Fi | [api/daun]). Ikon = profil yg SEDANG jalan.
  - Ketuk 1x  -> chip merah + toast "Ketuk lagi: pindah ke <profil>" (4 dtk)
  - Ketuk 2x  -> pindah slot OTA + restart (quick boot dari patch QB)
  - Slot lain belum berisi profil lain -> toast "Slot lain belum berisi profil lain"
Kenapa bukan tile ke-13: grid portrait 3x4 sudah pas di layar 320 px; tile ke-13 = baris ke-5
dan panel meluber. Chip di strip info tidak mengubah tata letak grid sama sekali.
Chip hanya ada di build hemat-ram / high-performance (RP_PROF_ICON).

Pakai (dari root repo, SETELAH 2 patch sebelumnya):  python3 apply_profile_switch_cc.py
Aman dijalankan ulang. Kalau ada potongan tak cocok -> berhenti TANPA mengubah file apa pun.
"""
import sys, pathlib

MARK = "PROFILE_SWITCH_CC_V1"
NEED = "PROFILE_SWITCH_QB_V1"
PH = pathlib.Path("firmware/phone/phone.ino")

EDITS = [
 # 1. forward decl (dipakai openControlCenter & strip info, yg letaknya di atas definisinya)
 ('int ccPanelH(); // forward decl - didefinisikan di bawah, dipakai openControlCenter()\n',
  'int ccPanelH(); // forward decl - didefinisikan di bawah, dipakai openControlCenter()\n'
  '// ' + MARK + ': forward decl utk chip ganti profil di strip info\n'
  'bool otaRollbackReady(); void otaRollbackRefresh(); bool otaRollbackNow(bool); int otaRollbackProfile();\n'
  'static bool rpProfIconDraw(LGFX_Sprite& s, int cx, int cy, int r, uint16_t ink);\n'
  'static bool ccProfScanned=false;        // slot OTA lain cukup dibaca sekali per boot\n'
  'static unsigned long ccProfArmMs=0;     // ketuk pertama chip profil (0 = belum)\n'),
 # 2. baca slot lain saat CC pertama kali dibuka
 ('  ccVolSync();   // CC_VOL_V1: ambil volume tersimpan sebelum slider digambar\n',
  '  ccVolSync();   // CC_VOL_V1: ambil volume tersimpan sebelum slider digambar\n'
  '#if RP_PROF_ICON\n'
  '  if(!ccProfScanned){ ccProfScanned=true; otaRollbackRefresh(); }   // ' + MARK + '\n'
  '#endif\n'
  '  ccProfArmMs=0;\n'),
 # 3. lebar chip + titik belah strip info ikut menyempit
 ('static int ccHdrSplit(){ return ccGridX() + (ccPanelW()-ccGap()*2)/2; }\n',
  '// ' + MARK + ': ruang chip profil di ujung kanan strip info (0 = build tanpa profil)\n'
  'static int ccProfW(){\n'
  '#if RP_PROF_ICON\n'
  '  return ccHdrH()+6;\n'
  '#else\n'
  '  return 0;\n'
  '#endif\n'
  '}\n'
  'static int ccHdrSplit(){ return ccGridX() + (ccPanelW()-ccGap()*2-ccProfW())/2; }\n'
  'static bool ccProfArmed(){ return ccProfArmMs && millis()-ccProfArmMs<=4000UL; }\n'
  'static void ccProfTap(){\n'
  '  int p=otaRollbackProfile();\n'
  '  if(!otaRollbackReady() || p<1 || p==RP_LIBS_PROFILE){\n'
  '    vibTap(); ccProfArmMs=0;\n'
  '    showToast(RPTR("Slot lain belum berisi profil lain"), 2200);\n'
  '    needRedraw=true; return;\n'
  '  }\n'
  '  if(ccProfArmed()){ ccProfArmMs=0; vibExit(); otaRollbackNow(true); return; }   // restart, tdk kembali\n'
  '  ccProfArmMs=millis(); vibTap();\n'
  '  String t=String(RPTR("Ketuk lagi: pindah ke ")) + rpProfName(p);\n'
  '  showToast(t.c_str(), 4000);\n'
  '  needRedraw=true;\n'
  '}\n'),
 # 4. strip info menyisakan ruang chip
 ('  const int gx=ccGridX(), fw=ccPanelW()-ccGap()*2, y=ccHdrY(), h=ccHdrH(), gp=6;\n',
  '  const int gx=ccGridX(), fw=ccPanelW()-ccGap()*2-ccProfW(), y=ccHdrY(), h=ccHdrH(), gp=6;   // ' + MARK + '\n'),
 # 5. gambar chip (akhir ccDrawHeader)
 ('    s.setTextColor(wifiConnected?T().text:T().subtext); s.setCursor(wx+12,ty); s.print(tb);\n  }\n}\n// ===== CC_UX_V2 END =====\n',
  '    s.setTextColor(wifiConnected?T().text:T().subtext); s.setCursor(wx+12,ty); s.print(tb);\n  }\n'
  '#if RP_PROF_ICON\n'
  '  { // ' + MARK + ': chip profil (ikon = profil yg sedang jalan; merah = menunggu ketuk ke-2)\n'
  '    const int pcx=gx+fw+6+h/2, pcy=y+h/2;\n'
  '    const bool arm=ccProfArmed();\n'
  '    const uint16_t bg = arm ? T().danger : blend565(chipC, RP_PROF_COL, 60);\n'
  '    nyxAaCircle(s, pcx, pcy, h/2, bg);\n'
  '    rpProfIconDraw(s, pcx, pcy, 6, arm ? T().bg : RP_PROF_COL2);\n'
  '  }\n'
  '#endif\n'
  '}\n// ===== CC_UX_V2 END =====\n'),
 # 6. sentuhan
 ('    if(x<ccHdrSplit()) ccJump((int)SCR_BATTERY,0); else ccJump((int)SCR_SETTINGS,1);\n',
  '    if(ccProfW() && x>=ccGridX()+ccPanelW()-ccGap()*2-ccProfW()+2){ ccProfTap(); return; }   // ' + MARK + '\n'
  '    if(x<ccHdrSplit()) ccJump((int)SCR_BATTERY,0); else ccJump((int)SCR_SETTINGS,1);\n'),
]

def main():
    if not PH.exists(): sys.exit(f"{PH} tidak ada -- jalankan dari root repo")
    src = PH.read_text(encoding="utf-8")
    if MARK in src: print(f"= {PH}: sudah terpasang, dilewati"); return
    if NEED not in src: sys.exit("GAGAL: jalankan apply_profile_switch.py dan apply_profile_switch_quickboot.py dulu. Tidak ada file yang diubah.")
    out = src
    for i, (old, new) in enumerate(EDITS, 1):
        n = out.count(old)
        if n != 1:
            sys.exit(f"GAGAL {PH}: potongan #{i} ditemukan {n}x (harus 1x):\n{old[:140]!r}\nTidak ada file yang diubah.")
        out = out.replace(old, new)
    PH.write_text(out, encoding="utf-8"); print("+ patched", PH)

if __name__ == "__main__":
    main()

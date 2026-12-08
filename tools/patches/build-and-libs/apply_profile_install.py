#!/usr/bin/env python3
"""PROFILE_INSTALL_V1  (susulan: profile_switch -> quickboot -> cc -> INI)
Kalau profil lain BELUM ada di slot OTA lain, HP mengunduh & memasangnya sendiri:
  channel tujuan = branch yg sedang jalan dgn akhiran profil ditukar
  (main-perf-st7796 <-> main-hemat-st7796; akhiran layar ikut dipertahankan),
  lalu cek info.txt (tanda tangan, sha256, layar, base rev) seperti biasa -> unduh -> pasang
  -> restart ke profil baru dgn quick boot. Profil lama tetap tinggal di slot satunya,
  jadi setelah ini kedua profil terpasang dan ganti profil cukup tukar slot.
Dipakai oleh:
  - chip profil di Control Center (ketuk 2x)
  - app Update > Lanjutan: baris "Pasang profil lain" bila slot lain kosong
Channel pilihan user (NVS "otachan") TIDAK diubah.

Pakai (dari root repo, SETELAH 3 patch sebelumnya):  python3 apply_profile_install.py
Aman dijalankan ulang. Kalau ada potongan tak cocok -> berhenti TANPA mengubah file apa pun.
"""
import sys, pathlib

MARK = "PROFILE_INSTALL_V1"
PH  = pathlib.Path("firmware/phone/phone.ino")
OTA = pathlib.Path("firmware/phone/ota_check_renphone.ino")
NEED = {PH: "PROFILE_SWITCH_CC_V1", OTA: "PROFILE_SWITCH_QB_V1"}

OTA_EDITS = [
 ('int  otaRollbackProfile() { return otaRbProf; }\n',
  'int  otaRollbackProfile() { return otaRbProf; }\n'
  '\n'
  '// ' + MARK + ': channel profil lain = branch yg jalan dgn akhiran profil ditukar.\n'
  '// Akhiran profil selalu SEBELUM akhiran layar (LIBS_PROFILE_OTA_V1). "" = build ini bukan dari mode both.\n'
  'static String otaProfTargetChannel(int want) {\n'
  '  String b = otaBranchName();\n'
  '  const char* from = (RP_LIBS_PROFILE == 2) ? "-perf" : "-hemat";\n'
  '  const char* to   = (want == 1) ? "-hemat" : "-perf";\n'
  '  int i = b.lastIndexOf(from);\n'
  '  if (i < 0) return String("");\n'
  '  return b.substring(0, i) + to + b.substring(i + strlen(from));\n'
  '}\n'
  'static void otaQbootSet(uint8_t v) {\n'
  '  Preferences p;\n'
  '  if (p.begin("otaguard", false)) { p.putUChar("qboot", v); p.end(); }\n'
  '}\n'
  '// Unduh & pasang firmware profil lain ke slot OTA lain. Sukses = restart (tidak kembali).\n'
  '// Gagal = false; alasannya sudah ditampilkan (toast / layar Update Gagal).\n'
  'bool otaInstallOtherProfile() {\n'
  '#if RP_LIBS_PROFILE == 1 || RP_LIBS_PROFILE == 2\n'
  '  const int want = (RP_LIBS_PROFILE == 2) ? 1 : 2;\n'
  '  String ch = otaProfTargetChannel(want);\n'
  '  if (!ch.length()) { showToast(RPTR("Firmware ini bukan build mode both. Pasang lewat channel manual"), 3500); return false; }\n'
  '  if (!wifiConnected) { showToast(RPTR("Sambungkan WiFi dulu di Setting")); return false; }\n'
  '  otaChanLoad();\n'
  '  String keepSel = otaSel; bool keepX = otaCrossDisp;\n'
  '  otaSel = ch; otaCrossDisp = false;        // sementara, TIDAK disimpan ke NVS\n'
  '  otaResetCheck();\n'
  '  otaCheckAndFill();                        // cek tanda tangan / sha256 / layar / base rev seperti biasa\n'
  '  otaSel = keepSel; otaCrossDisp = keepX;\n'
  '  if (!otaCheckedOk || otaStateVal != 2 || updUrl.length() < 8) return false;   // toast alasan sudah tampil\n'
  '  otaQbootSet(1);                           // PROFILE_SWITCH_QB_V1: firmware baru boot cepat\n'
  '  bool ok = updInstallFromURL(updUrl);\n'
  '  if (!ok) { otaQbootSet(0); otaResetCheck(); updUrl = ""; }\n'
  '  needRedraw = true;\n'
  '  return ok;\n'
  '#else\n'
  '  return false;\n'
  '#endif\n'
  '}\n'),
]

PH_EDITS = [
 # forward decl
 ('static unsigned long ccProfArmMs=0;     // ketuk pertama chip profil (0 = belum)\n',
  'static unsigned long ccProfArmMs=0;     // ketuk pertama chip profil (0 = belum)\n'
  'bool otaInstallOtherProfile();          // ' + MARK + '\n'),
 # chip CC: slot kosong -> unduh & pasang
 ('  if(!otaRollbackReady() || p<1 || p==RP_LIBS_PROFILE){\n'
  '    vibTap(); ccProfArmMs=0;\n'
  '    showToast(RPTR("Slot lain belum berisi profil lain"), 2200);\n'
  '    needRedraw=true; return;\n'
  '  }\n'
  '  if(ccProfArmed()){ ccProfArmMs=0; vibExit(); otaRollbackNow(true); return; }   // restart, tdk kembali\n'
  '  ccProfArmMs=millis(); vibTap();\n'
  '  String t=String(RPTR("Ketuk lagi: pindah ke ")) + rpProfName(p);\n',
  '  const bool have = otaRollbackReady() && p>=1 && p!=RP_LIBS_PROFILE;   // ' + MARK + '\n'
  '  const int want = (RP_LIBS_PROFILE==2) ? 1 : 2;\n'
  '  if(ccProfArmed()){\n'
  '    ccProfArmMs=0; vibExit();\n'
  '    if(have){ otaRollbackNow(true); return; }                // restart, tdk kembali\n'
  '    ccOffset=0; ccAnimating=false; controlCenterOpen=false;  // tutup instan: layar unduhan ambil alih\n'
  '    otaInstallOtherProfile();                                // sukses = restart; gagal = alasan ditampilkan\n'
  '    needRedraw=true; return;\n'
  '  }\n'
  '  ccProfArmMs=millis(); vibTap();\n'
  '  String t = have ? String(RPTR("Ketuk lagi: pindah ke ")) + rpProfName(p)\n'
  '                  : String(rpProfName(want)) + RPTR(" belum terpasang. Ketuk lagi: unduh & pasang");\n'),
 # app Update: tampilan baris saat slot lain kosong
 ('      if(rbPend){ pbg = T().danger; pfg = T().bg; }\n    } else {\n      lab = RPTR("URL manual");\n',
  '      if(rbPend){ pbg = T().danger; pfg = T().bg; }\n'
  '#if RP_PROF_ICON\n'
  '      if(!rbOk){   // ' + MARK + ': slot lain kosong -> tawarkan unduh profil lain\n'
  '        bool piPend = (updPendingConfirm == "pinst") && millis()<=updPendingUntil;\n'
  '        lab  = RPTR("Pasang profil lain");\n'
  '        hint = String(rpProfName(RP_LIBS_PROFILE==2 ? 1 : 2)) + RPTR(" belum terpasang");\n'
  '        pill = piPend ? String(RPTR("Yakin?")) : String(RPTR("Unduh"));\n'
  '        pbg  = piPend ? T().danger : T().surface2;\n'
  '        pfg  = piPend ? T().bg : T().text;\n'
  '      }\n'
  '#endif\n'
  '    } else {\n      lab = RPTR("URL manual");\n'),
 # app Update: aksi
 ('      if(!otaRollbackReady()){ showToast(RPTR("Tidak ada versi sebelumnya di slot lain"), 2200); return; }\n',
  '      if(!otaRollbackReady()){\n'
  '#if RP_PROF_ICON\n'
  '        if(updCheckConfirm("pinst")) otaInstallOtherProfile();   // ' + MARK + '\n'
  '#else\n'
  '        showToast(RPTR("Tidak ada versi sebelumnya di slot lain"), 2200);\n'
  '#endif\n'
  '        return;\n'
  '      }\n'),
]

def patch(path, edits):
    src = path.read_text(encoding="utf-8")
    if MARK in src:
        print(f"= {path}: sudah terpasang, dilewati"); return None
    if NEED[path] not in src:
        sys.exit(f"GAGAL {path}: jalankan patch sebelumnya dulu (butuh {NEED[path]}). Tidak ada file yang diubah.")
    out = src
    for i, (old, new) in enumerate(edits, 1):
        n = out.count(old)
        if n != 1:
            sys.exit(f"GAGAL {path}: potongan #{i} ditemukan {n}x (harus 1x):\n{old[:140]!r}\nTidak ada file yang diubah.")
        out = out.replace(old, new)
    return out

def main():
    jobs = [(OTA, OTA_EDITS), (PH, PH_EDITS)]
    for p, _ in jobs:
        if not p.exists(): sys.exit(f"{p} tidak ada -- jalankan dari root repo")
    results = [(p, patch(p, e)) for p, e in jobs]
    for p, out in results:
        if out is not None:
            p.write_text(out, encoding="utf-8"); print("+ patched", p)

if __name__ == "__main__":
    main()

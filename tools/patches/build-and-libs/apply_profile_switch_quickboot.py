#!/usr/bin/env python3
"""PROFILE_SWITCH_QB_V1  (susulan untuk apply_profile_switch.py)
Ganti profil dari app Update -> firmware tujuan selalu boot cepat (quick boot).

Kenapa tidak pakai bootQuickMagic (RTC_NOINIT) yg sudah ada: firmware hemat & perf
dibangun dgn library berbeda, jadi alamat variabel RTC itu bisa beda di kedua image.
Penandanya ditaruh di NVS (namespace "otaguard", kunci "qboot") yg dipakai bersama.
Penanda selalu dihapus di boot berikutnya, jadi tidak pernah "nyangkut".

Pakai (dari root repo, SETELAH apply_profile_switch.py):  python3 apply_profile_switch_quickboot.py
Aman dijalankan ulang. Kalau ada potongan tak cocok -> berhenti TANPA mengubah file apa pun.
"""
import sys, pathlib

MARK = "PROFILE_SWITCH_QB_V1"
NEED = "PROFILE_SWITCH_V1"
PH  = pathlib.Path("firmware/phone/phone.ino")
OTA = pathlib.Path("firmware/phone/ota_check_renphone.ino")

OTA_EDITS = [
 ('    if (!userInitiated) p.putUChar("rbmsg", 1);\n',
  '    if (!userInitiated) p.putUChar("rbmsg", 1);\n'
  '    if (userInitiated && otaRbProf >= 1 && otaRbProf != RP_LIBS_PROFILE)\n'
  '      p.putUChar("qboot", 1);   // ' + MARK + ': ganti profil -> boot cepat di firmware tujuan\n'),
 ('    display.print(t1);\n    delay(1500);\n',
  '    display.print(t1);\n'
  '    delay((otaRbProf >= 1 && otaRbProf != RP_LIBS_PROFILE) ? 700 : 1500);   // ' + MARK + '\n'),
]

PH_EDITS = [
 ('  bootQuickMagic=0;\n',
  '  bootQuickMagic=0;\n'
  '  // ' + MARK + ': baru ganti profil lewat app Update -> boot cepat. Penanda di NVS, bukan RTC,\n'
  '  // karena alamat RTC_NOINIT bisa beda antar firmware hemat/perf. Selalu dihapus begitu terbaca.\n'
  '  { Preferences qp;\n'
  '    if(qp.begin("otaguard", false)){\n'
  '      if(qp.getUChar("qboot", 0)){\n'
  '        qp.putUChar("qboot", 0);\n'
  '        if(esp_reset_reason()==ESP_RST_SW) bootQuickMode=true;\n'
  '      }\n'
  '      qp.end();\n'
  '    } }\n'),
]

def patch(path, edits):
    src = path.read_text(encoding="utf-8")
    if MARK in src:
        print(f"= {path}: sudah terpasang, dilewati"); return None
    if NEED not in src:
        sys.exit(f"GAGAL {path}: jalankan apply_profile_switch.py dulu. Tidak ada file yang diubah.")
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

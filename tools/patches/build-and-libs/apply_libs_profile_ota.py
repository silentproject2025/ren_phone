#!/usr/bin/env python3
"""LIBS_PROFILE_OTA_V1  (susulan untuk apply_libs_profile_both.py)

1) PERBAIKAN: akhiran profil (-hemat / -perf) dipindah ke SEBELUM akhiran layar
   (-st7796 dst). Kode OTA di HP menambahkan akhiran layar di BELAKANG nama
   channel, jadi channel harus berbentuk  channel-main-hemat-st7796
   (bukan main-st7796-hemat, yang tidak akan ditemukan HP).
2) FITUR: pill channel di app Update mendapat 2 pilihan bawaan baru:
   main-hemat dan main-perf (ketuk pill untuk berputar: main > chat > main-hemat > main-perf).

Pakai (dari root repo):  python3 apply_libs_profile_ota.py
Aman dijalankan ulang. Kalau ada potongan tak cocok -> berhenti tanpa mengubah file.
"""
import sys, pathlib

FW = pathlib.Path(".github/workflows/build-firmware.yml")
INO = pathlib.Path("firmware/phone/ota_check_renphone.ino")
MARK = "LIBS_PROFILE_OTA_V1"

SFX_LINE = '          RP_BRANCH="${RP_BRANCH}${LIBS_SFX}"   # LIBS_PROFILE_BOTH_V1\n'
ST_LINE = '          if [ "$VARIANT" = "st7796" ]; then RP_BRANCH="${RP_BRANCH}-st7796"; fi\n'

FW_EDITS = [
    (SFX_LINE, ''),   # buang dari posisi lama (setelah semua akhiran layar)
    (ST_LINE,
     '          RP_BRANCH="${RP_BRANCH}${LIBS_SFX}"   # ' + MARK + ': akhiran profil DULU, baru akhiran layar\n' + ST_LINE),
]

INO_EDITS = [
    ('static const char* const OTA_BUILTIN[] = { "main", "chat" };\n#define OTA_BUILTIN_N 2\n',
     '// ' + MARK + ': main-hemat / main-perf = firmware dgn library kustom profil hemat-ram / high-performance\n'
     '// (dibuat Build Firmware dgn libs_profile=both; HP menambah akhiran layar sendiri, mis. -st7796)\n'
     'static const char* const OTA_BUILTIN[] = { "main", "chat", "main-hemat", "main-perf" };\n#define OTA_BUILTIN_N 4\n'),
]

def patch(path, edits, marker_in_src):
    src = path.read_text(encoding="utf-8")
    if marker_in_src in src:
        print(f"= {path}: sudah terpasang, dilewati"); return None
    out = src
    for i, (old, new) in enumerate(edits, 1):
        n = out.count(old)
        if n != 1:
            sys.exit(f"GAGAL {path}: potongan #{i} ditemukan {n}x (harus 1x):\n{old[:140]!r}\n"
                     f"{'(apply_libs_profile_both.py sudah dijalankan?)' if path == FW else ''}\nTidak ada file yang diubah.")
        out = out.replace(old, new)
    return out

def main():
    for p in (FW, INO):
        if not p.exists():
            sys.exit(f"{p} tidak ada -- jalankan dari root repo")
    a, b = patch(FW, FW_EDITS, MARK), patch(INO, INO_EDITS, MARK)
    if a is not None: FW.write_text(a, encoding="utf-8"); print("+ patched", FW)
    if b is not None: INO.write_text(b, encoding="utf-8"); print("+ patched", INO)

if __name__ == "__main__":
    main()

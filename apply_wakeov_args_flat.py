#!/usr/bin/env python3
# apply_wakeov_args_flat.py -- overlay "Hei Nyx": perintah phone_action selalu GAGAL.
# Penyebab: Gemini Live mengirim args JSON multi-baris ("{\n  \"app\": ..."). nyxVoiceExtract() membaca
# per BARIS dan hanya mengambil baris yang memuat "@@CMD" (isinya cuma "{"), jadi tidak ada yang diantrekan.
# Perbaikan: ratakan \n \r \t jadi spasi sebelum dibungkus "@@CMD ".
# Pakai: python3 apply_wakeov_args_flat.py [path/ke/repo]   (default: folder saat ini)
import sys, os
root = sys.argv[1] if len(sys.argv) > 1 else "."
p = os.path.join(root, "firmware", "phone", "voiceai_renphone.ino")
s = open(p, encoding="utf-8").read()
if "WW_ARGS_FLAT_V1" in s:
    print("sudah terpasang"); sys.exit(0)
old = '      String cmd = String("@@CMD ") + args;\n'
new = ('      for (char* q = args; *q; q++) if (*q == \'\\n\' || *q == \'\\r\' || *q == \'\\t\') *q = \' \';   // WW_ARGS_FLAT_V1: JSON args multi-baris bikin nyxVoiceExtract() gagal\n'
       + old)
if s.count(old) != 1:
    print("GAGAL: baris target tidak ditemukan / tidak unik"); sys.exit(1)
open(p, "w", encoding="utf-8").write(s.replace(old, new))
print("OK: WW_ARGS_FLAT_V1 dipasang di", p)

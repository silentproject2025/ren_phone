#!/usr/bin/env python3
# fix_iconpacks_syntax.py -- ICONPACK_FIX_V1  (target: tools/gen_iconpacks.py)
# Memperbaiki SyntaxError "uicm = load_uic(); iu = parse_extra(ION_PICK_UI)" di tools/gen_iconpacks.py.
# Penyebab: apply_iconpacks_ionicons.py versi pertama menulis blok dengan kurung kurawal { ... } (bukan sintaks Python).
# Perbaikan: "    {   # ICONPACK_IONIC_V1 ..." -> "    if True:   # ICONPACK_IONIC_V1 ..." dan hapus baris "    }" penutupnya.
# Aman dijalankan berulang. Jalankan dari root repo:  python3 fix_iconpacks_syntax.py
import os, sys, re, ast
GEN = os.path.join("tools", "gen_iconpacks.py")
if not os.path.exists(GEN): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % GEN)
raw = open(GEN, encoding="utf-8", newline="").read()
nl = "\r\n" if "\r\n" in raw else "\n"
lines = raw.replace("\r\n", "\n").split("\n")
start = None
for i, ln in enumerate(lines):
    if re.match(r"^    \{\s+# ICONPACK_IONIC_V1: pustaka tambahan\s*$", ln): start = i; break
if start is None:
    try: ast.parse("\n".join(lines)); print("tidak ada yang perlu diperbaiki (sintaks sudah OK)"); sys.exit(0)
    except SyntaxError as e: sys.exit("GAGAL: blok kurung kurawal tidak ketemu, tapi sintaks masih salah: %s (baris %s)" % (e.msg, e.lineno))
end = None
for j in range(start + 1, len(lines)):
    if lines[j] == "    }": end = j; break
    if lines[j] and not lines[j].startswith("        "): break      # blok berakhir tanpa penutup: jangan menebak
if end is None: sys.exit("GAGAL: baris penutup '    }' tidak ketemu setelah baris %d." % (start + 1))
lines[start] = "    if True:   # ICONPACK_IONIC_V1: pustaka tambahan"
del lines[end]
out = "\n".join(lines)
try: ast.parse(out)
except SyntaxError as e: sys.exit("GAGAL: setelah perbaikan sintaks masih salah: %s (baris %s). Berkas TIDAK diubah." % (e.msg, e.lineno))
open(GEN, "w", encoding="utf-8", newline="").write(out.replace("\n", nl))
print("OK: sintaks gen_iconpacks.py diperbaiki (blok dimulai baris %d)" % (start + 1))

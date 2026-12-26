#!/usr/bin/env python3
# FFMPEG_NAND_V1: ffmpeg disalin sekali ke /opt/ren (flash internal), bukan ke /tmp (RAM).
# Sekaligus mencabut "pinjam swap" dari patch VID_SWAPMEM_V1. Jalankan dari akar repo ren_phone.
import sys

U = "firmware/spi_link/luckfox/updater.sh"
V = "firmware/spi_link/vid/vid.c"
u = open(U, encoding="utf-8").read()
v = open(V, encoding="utf-8").read()
if "FFMPEG_NAND_V1" in u:
    sys.exit("sudah terpasang")

def sub(s, old, new):
    if s.count(old) != 1:
        sys.exit("gagal, bagian ini tidak cocok (tidak ada yang diubah): " + old[:60])
    return s.replace(old, new)

u = sub(u, """  t=${TMPX:-/tmp}/x.${1##*/}
""", """  # FFMPEG_NAND_V1: ffmpeg (5 MB) di /tmp memakan RAM. Simpan di flash, salin ulang hanya kalau isinya berubah.
  if [ "${1##*/}" = ffmpeg ]; then
    n=${XDIR:-/opt/ren}/ffmpeg
    cmp -s "$1" "$n" && [ -x "$n" ] && { echo "$n"; return 0; }
    mkdir -p "${n%/*}" 2>/dev/null && cp "$1" "$n.new" 2>/dev/null && chmod +x "$n.new" 2>/dev/null \\
      && mv -f "$n.new" "$n" 2>/dev/null && [ -x "$n" ] && { echo "$n"; return 0; }
    rm -f "$n.new"
  fi
  t=${TMPX:-/tmp}/x.${1##*/}
""")

# salinan di flash jangan ikut dihapus sesudah dipakai
u = sub(u, '[ "$BGF" = "$ROOT/.bin/ffmpeg" ] || rm -f "$BGF"',
           '[ "$BGF" = "$ROOT/.bin/ffmpeg" ] || [ "$BGF" = "${XDIR:-/opt/ren}/ffmpeg" ] || rm -f "$BGF"')
old = '[ "$xf" = "$ROOT/.bin/ffmpeg" ] || rm -f "$xf"'
if u.count(old) != 2:
    sys.exit("gagal: baris hapus ffmpeg tidak cocok (tidak ada yang diubah)")
u = u.replace(old, '[ "$xf" = "$ROOT/.bin/ffmpeg" ] || [ "$xf" = "${XDIR:-/opt/ren}/ffmpeg" ] || rm -f "$xf"')

if "VID_SWAPMEM_V1" in v:
    v = sub(v, "  return a <= 0 || a >= need_kb || (a >= 8192 && a + swap_free_kb() >= need_kb + 4096);",
               "  return a <= 0 || a >= need_kb;   // FFMPEG_NAND_V1: tanpa pinjam swap, link ke S3 sempat putus")

open(U, "w", encoding="utf-8").write(u)
open(V, "w", encoding="utf-8").write(v)
print("OK:", U, V)

#!/bin/sh
# komik.sh -- ubah komik .cbz (dan .pdf bila ada pdftoppm) jadi folder halaman yang bisa dibuka di Galeri.
# Pakai: sh komik.sh /userdata/accretion     (taruh file di folder komik/ pada kartu SD)
R=${1:-/userdata/accretion}
for f in "$R"/komik/*.cbz "$R"/komik/*.pdf; do
  [ -f "$f" ] || continue
  out=${f%.*}
  [ -d "$out" ] && { echo "lewati (sudah ada): $out"; continue; }
  tmp="$out.tmp"; rm -rf "$tmp"; mkdir -p "$tmp/x" || continue
  case "$f" in
    *.cbz) unzip -q -o "$f" -d "$tmp/x" || { echo "gagal buka: $f"; rm -rf "$tmp"; continue; } ;;
    *.pdf) command -v pdftoppm >/dev/null 2>&1 || { echo "PDF dilewati, pdftoppm tidak ada: $f"; rm -rf "$tmp"; continue; }
           pdftoppm -jpeg -r 100 "$f" "$tmp/x/p" || { echo "gagal render: $f"; rm -rf "$tmp"; continue; } ;;
  esac
  find "$tmp/x" -type f \( -iname '*.jpg' -o -iname '*.jpeg' \) | sort >"$tmp/list"
  n=0
  while IFS= read -r p; do n=$((n+1)); mv "$p" "$tmp/$(printf '%04d' $n).jpg"; done <"$tmp/list"
  rm -rf "$tmp/x" "$tmp/list"
  if [ $n -gt 0 ]; then mv "$tmp" "$out"; echo "$out: $n halaman"; else rm -rf "$tmp"; echo "tidak ada halaman JPG: $f"; fi
done
sync

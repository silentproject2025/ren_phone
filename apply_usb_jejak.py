#!/usr/bin/env python3
# USBJEJAK_V1: catat tiap langkah ganti mode ke /userdata/usb.trace untuk mencari titik hang.
import sys
P = "firmware/spi_link/luckfox/usbmode.sh"
s = open(P, encoding="utf-8", newline="").read()
if "USBJEJAK_V1" in s: sys.exit("sudah terpasang")

def ganti(old, new):
    global s
    if s.count(old) != 1: sys.exit("GAGAL, tidak ketemu/ganda: %s (file tidak diubah)" % old)
    s = s.replace(old, new)

ganti('unbind(){ echo "" >"$G/UDC" 2>/dev/null; sleep 1; }\nbind()  { udc >"$G/UDC" 2>/dev/null; }\n',
      'jejak() { echo "$(cut -d\' \' -f1 /proc/uptime) $*" >>"${TRACE:-/userdata/usb.trace}"; sync; }   # USBJEJAK_V1\n'
      'unbind(){ jejak unbind; echo "" >"$G/UDC" 2>/dev/null; sleep 1; jejak unbind-ok; }\n'
      'bind()  { jejak bind; udc >"$G/UDC" 2>/dev/null; r=$?; jejak "bind-ok $r"; return $r; }\n')
ganti('drop()  {   # lepas hanya link yang kita buat\n', 'drop()  {   # lepas hanya link yang kita buat\n  jejak unlink\n')
ganti('  rm -f "$RUN/added"\n  [ -e', '  rm -f "$RUN/added"\n  jejak kosongkan-lun\n  [ -e')
ganti('lun.0/file" 2>/dev/null\n}\nadd()', 'lun.0/file" 2>/dev/null\n  jejak drop-ok\n}\nadd()')
ganti('  unbind; drop\n  for m in', '  jejak "mulai $*"\n  unbind; drop\n  for m in')
open(P, "w", encoding="utf-8", newline="").write(s)
print("OK")

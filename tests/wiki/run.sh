#!/bin/sh
set -e
cd "$(dirname "$0")/../.."
T=$(mktemp -d)
g++ -std=c++11 -Wall -fsanitize=address,undefined tests/wiki/test_wiki.cpp -o "$T/t" && "$T/t"
# wikiprep: gambar 1000x600 harus jadi 480x288
python3 - "$T/i0.src" <<'PY'
import sys, zlib, struct
def ch(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
raw = b''.join(b'\0' + b'\xff\x00\x00' * 1000 for _ in range(600))
open(sys.argv[1], 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', 1000, 600, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw)) + ch(b'IEND', b''))
PY
echo rusak > "$T/i1.src"
gcc -O1 -Wall -fsanitize=address,undefined firmware/spi_link/wikiprep/wikiprep.c -o "$T/wikiprep" -lm
"$T/wikiprep" -d "$T" -w 480 -h 320
python3 - "$T" <<'PY'
import sys, struct, os
d = sys.argv[1]; b = open(d + '/i0.raw', 'rb').read()
assert b[:4] == b'W565' and struct.unpack('<HH', b[4:8]) == (480, 288) and len(b) == 8 + 480 * 288 * 2 and b[8:10] == b'\x00\xf8'
assert os.path.exists(d + '/i1.bad') and not os.path.exists(d + '/i0.src')
print('wikiprep OK')
PY
rm -rf "$T"

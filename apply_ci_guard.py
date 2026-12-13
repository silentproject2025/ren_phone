#!/usr/bin/env python3
# CI_GUARD_V1: semua header ikut tersalin ke build_sketch, dan file yang terlewat ketahuan sebelum kompilasi.
# Jalankan dari root repo ren_phone:  python3 apply_ci_guard.py
import os, sys
Y = '.github/workflows/build-firmware.yml'
C = 'tools/ci/check_sketch_files.py'
CHECK = r'''#!/usr/bin/env python3
# CI_GUARD_V1: setiap .ino di firmware/phone dan setiap #include "lokal" harus ada di folder sketch.
import os, re, sys
src, out = sys.argv[1], sys.argv[2]
miss = [f for f in sorted(os.listdir(src)) if f.endswith('.ino') and f != 'phone.ino' and not os.path.exists(os.path.join(out, f))]
for d, _, files in os.walk(out):
    if d != out: continue                       # src/ berisi pustaka pihak ketiga
    for f in files:
        if not f.endswith(('.ino', '.h')): continue
        for inc in re.findall(r'^[ \t]*#[ \t]*include[ \t]+"([^"]+)"', open(os.path.join(d, f), errors='replace').read(), re.M):
            # hanya header milik proyek; header pustaka (tidak ada di firmware/phone) diabaikan
            if os.path.exists(os.path.join(src, inc)) and not os.path.exists(os.path.join(out, inc)):
                miss.append('%s (dipakai %s)' % (inc, f))
if miss:
    for m in sorted(set(miss)): print('::error::belum disalin ke build_sketch: ' + m)
    sys.exit(1)
print('cek file sketch: lengkap')
'''
s = open(Y, encoding='utf-8', newline='').read()
if 'CI_GUARD_V1' in s: sys.exit('Sudah pernah dipasang')
mark = 'arduino-cli compile --fqbn'
lines = s.split('\n')
hit = [i for i, l in enumerate(lines) if l.strip().startswith(mark) and 'build_sketch' in '\n'.join(lines[max(0, i-250):i])]
if not hit: sys.exit('GAGAL: baris kompilasi tidak ditemukan')
for i in reversed(hit):
    pad = lines[i][:len(lines[i]) - len(lines[i].lstrip())]
    lines[i:i] = [pad + '# CI_GUARD_V1',
                  pad + 'for h in firmware/phone/*.h; do [ -e "build_sketch/$(basename "$h")" ] || cp "$h" build_sketch/; done',
                  pad + 'python3 tools/ci/check_sketch_files.py firmware/phone build_sketch']
os.makedirs('tools/ci', exist_ok=True)
open(C, 'w', encoding='utf-8').write(CHECK)
open(Y, 'w', encoding='utf-8', newline='').write('\n'.join(lines))
print('Selesai: %d titik kompilasi dijaga' % len(hit))

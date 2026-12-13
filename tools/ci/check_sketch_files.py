#!/usr/bin/env python3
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

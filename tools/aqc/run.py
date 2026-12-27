import sys, glob, subprocess, numpy as np
W, H = (int(sys.argv[2]), int(sys.argv[3])) if len(sys.argv) > 3 else (480, 320)
from PIL import Image
src = sys.argv[1]   # folder accretion_mc/test/out
files = sorted(glob.glob(src + '/v[0-9]*.png'))
ims = [Image.open(p).convert('RGB').resize((W, H), Image.NEAREST) for p in files]
sheet = Image.new('RGB', (W, H * len(ims)))
for i, im in enumerate(ims): sheet.paste(im, (0, H * i))
pal = sheet.quantize(256, dither=Image.NONE)
fr = [np.array(im.quantize(palette=pal, dither=Image.NONE)) for im in ims]
rng = np.random.default_rng(1)
def diam(f):                      # HUD kecil berubah
    out = [f]
    for i in range(20):
        g = out[-1].copy(); x, y = rng.integers(0, W - 40), rng.integers(0, H - 30)
        g[y:y+24, x:x+32] = np.roll(g[y:y+24, x:x+32], 3, 1); out.append(g)
    return out
def noleh(f, s): return [np.roll(f, s * i, 1) for i in range(21)]
def noise(): return [rng.integers(0, 256, (H, W), dtype=np.uint8) for _ in range(5)]
cases = {'diam': [diam(f) for f in fr], 'noleh_pelan': [noleh(f, 2) for f in fr],
         'noleh_cepat': [noleh(f, 17) for f in fr], 'ganti_adegan': [fr], 'acak_total': [noise()]}
subprocess.run(['gcc', '-O2', '-Wall', f'-DW={W}', f'-DH={H}', 'sim.c', '-o', '/tmp/sim'], check=True)
print('skenario       frame   RLE B/frame  AQC B/frame  hemat   paket RLE>AQC   encode ms RLE/AQC')
for name, seqs in cases.items():
    tot = np.zeros(7)
    for s in seqs:
        np.stack(s).astype(np.uint8).tofile('/tmp/c.bin')
        r = subprocess.run(['/tmp/sim', '/tmp/c.bin', name], capture_output=True, text=True, check=True).stdout.split()
        n = int(r[1]); v = [float(x) for x in r[2:]]
        tot += [n, v[0]*n, v[1]*n, v[2], v[3], v[4]*n, v[5]*n]
    n, a, b, pa, pb, ea, eb = tot
    print(f'{name:14} {int(n):5} {a/n:12.0f} {b/n:13.0f} {100*(1-b/a):6.1f}%  {pa/n:6.1f} > {pb/n:5.1f}     {ea/n:.2f} / {eb/n:.2f}')

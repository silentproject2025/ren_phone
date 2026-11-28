#!/usr/bin/env python3
# Membuat JPEG progresif + baseline dengan PIL, menjalankan test_prog (stb -> cover -> encoder baseline), lalu
# membandingkan hasilnya dengan ImageOps.fit milik PIL. Pakai:  python3 check_prog.py <folder kerja> <path test_prog>
import sys, os, io, math, subprocess, random
from PIL import Image, ImageDraw, ImageOps, ImageFilter

work, exe = sys.argv[1], sys.argv[2]
random.seed(5)

def scene(w, h):
    im = Image.new("RGB", (w, h))
    px = im.load()
    for y in range(h):
        for x in range(w):
            px[x, y] = (x * 255 // w, y * 255 // h, (x + y) * 255 // (w + h))
    d = ImageDraw.Draw(im)
    for i in range(14):
        x0, y0 = random.randrange(w), random.randrange(h)
        d.ellipse([x0, y0, x0 + random.randrange(20, w // 3), y0 + random.randrange(20, h // 3)],
                  fill=tuple(random.randrange(256) for _ in range(3)))
    return im.filter(ImageFilter.GaussianBlur(1.2))

# (lebar sumber, tinggi sumber, progresif?, subsampling, lebar tujuan, tinggi tujuan)
# Sumber di atas 400 000 piksel sengaja ditolak (rc=12 "terlalu besar"): dekode progresif butuh RAM ~ 6 byte/piksel.
cases = [(480, 320, True, 2, 480, 320), (480, 320, True, 0, 480, 320), (480, 320, False, 2, 480, 320),
         (960, 640, True, 2, 480, 320), (600, 600, True, 2, 480, 320), (320, 480, True, 2, 320, 480),
         (300, 200, True, 2, 480, 320), (600, 300, True, 1, 320, 480)]
TOO_BIG = {3}
bad = 0
for i, (sw, sh, prog, ss, dw, dh) in enumerate(cases):
    src = scene(sw, sh)
    jin = os.path.join(work, "p%d.jpg" % i); jout = os.path.join(work, "q%d.jpg" % i)
    src.save(jin, "JPEG", quality=85, progressive=prog, subsampling=ss)
    isprog = bool(Image.open(jin).info.get("progressive") or Image.open(jin).info.get("progression"))
    r = subprocess.run([exe, jin, jout, str(dw), str(dh)], capture_output=True, text=True)
    if i in TOO_BIG:
        ok = r.returncode == 12
        print("kasus %d: %dx%d (terlalu besar) ditolak rc=%d  %s" % (i, sw, sh, r.returncode, "OK" if ok else "GAGAL"))
        bad += 0 if ok else 1; continue
    if r.returncode != 0:
        print("kasus %d: GAGAL rc=%d %s" % (i, r.returncode, r.stdout.strip())); bad += 1; continue
    out = Image.open(jout); out.load()
    base = not (out.info.get("progressive") or out.info.get("progression"))
    ref = ImageOps.fit(Image.open(jin).convert("RGB"), (dw, dh), Image.BOX, centering=(0.5, 0.5))
    a, b = out.convert("RGB").tobytes(), ref.tobytes()
    mse = sum((x - y) ** 2 for x, y in zip(a, b)) / len(a)
    psnr = 99.0 if mse == 0 else 10 * math.log10(255 * 255 / mse)
    ok = out.size == (dw, dh) and base and psnr > 28 and isprog == prog
    print("kasus %d: %dx%d %s ss=%d -> %dx%d  keluaran baseline=%s  PSNR vs PIL %.1f dB  %s"
          % (i, sw, sh, "progresif" if isprog else "baseline ", ss, dw, dh, base, psnr, "OK" if ok else "GAGAL"))
    bad += 0 if ok else 1
sys.exit(1 if bad else 0)

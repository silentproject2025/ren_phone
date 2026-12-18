#!/usr/bin/env python3
"""Tes wpprep di PC. Pakai: python3 test_wpprep.py <wpprep_cpu> <wpprep_mock>   (dipanggil oleh run.sh)"""
import os, struct, subprocess, sys, tempfile, shutil
from PIL import Image

CPU, MOCK = sys.argv[1], sys.argv[2]
RED, GREEN, BLUE = (230, 20, 20), (20, 200, 40), (30, 40, 230)

def die(msg): print("GAGAL:", msg); sys.exit(1)
def make_src(path, w=1600, h=1200, stripe_h=60, stripe_w=200):
    im = Image.new("RGB", (w, h), GREEN)
    im.paste(RED, (0, 0, w, stripe_h)); im.paste(RED, (0, h - stripe_h, w, h))      # pita atas/bawah merah
    im.paste(BLUE, (0, 0, stripe_w, h)); im.paste(BLUE, (w - stripe_w, 0, w, h))   # pita kiri/kanan biru
    im.paste(RED, (0, 0, stripe_w, stripe_h))
    im.save(path, "JPEG", quality=92)
def run(exe, root, *args, env=None):
    e = dict(os.environ); e.update(env or {})
    r = subprocess.run([exe, "-r", root, *args], capture_output=True, text=True, env=e)
    if r.returncode != 0: die(f"{exe} keluar {r.returncode}: {r.stdout}{r.stderr}")
    return r.stdout
def load(path, W, H):
    d = open(path, "rb").read()
    if d[:4] != b"RPW1": die("magic salah")
    w, h, ssz = struct.unpack_from("<HHI", d, 4)
    if (w, h) != (W, H): die(f"ukuran header {w}x{h}")
    img = d[16:16 + W * H * 2]; blur = d[16 + W * H * 2:]
    bw, bh = (W + d[12] - 1) // d[12], (H + d[12] - 1) // d[12]
    if len(img) != W * H * 2 or len(blur) != bw * bh * 2: die("panjang bagian salah")
    px = lambda x, y: struct.unpack_from(">H", img, (y * W + x) * 2)[0]        # big-endian sprite
    return d, ssz, px
def near(c565, rgb, tol=14):
    r, g, b = (c565 >> 11) << 3, ((c565 >> 5) & 63) << 2, (c565 & 31) << 3
    return abs(r - rgb[0]) <= tol and abs(g - rgb[1]) <= tol and abs(b - rgb[2]) <= tol

def check_outputs(root, tag):
    wp = os.path.join(root, ".wpc")
    # landscape 480x320: crop tengah vertikal 1066 dari 1200 baris -> pita merah atas/bawah (60 px) terpotong, pita biru kiri/kanan tetap (60 px lebar)
    d, ssz, px = load(os.path.join(wp, "wallpaper.jpg_480x320.wp"), 480, 320)
    if ssz != os.path.getsize(os.path.join(root, "wallpaper.jpg")): die("ukuran sumber di header salah")
    if not near(px(240, 160), GREEN): die(f"{tag}: tengah landscape bukan hijau")
    if not near(px(240, 2), GREEN) or not near(px(240, 317), GREEN): die(f"{tag}: pita merah atas/bawah seharusnya terpotong (cover)")
    if not near(px(10, 160), BLUE) or not near(px(470, 160), BLUE): die(f"{tag}: pita biru kiri/kanan seharusnya terlihat")
    # portrait 320x480: crop tengah horizontal 800 dari 1600 kolom -> pita biru terpotong, pita merah atas/bawah tetap (24 px)
    d, ssz, px = load(os.path.join(wp, "wallpaper.jpg_320x480.wp"), 320, 480)
    if not near(px(160, 240), GREEN): die(f"{tag}: tengah portrait bukan hijau")
    if not near(px(2, 240), GREEN) or not near(px(317, 240), GREEN): die(f"{tag}: pita biru seharusnya terpotong (cover)")
    if not near(px(160, 5), RED) or not near(px(160, 474), RED): die(f"{tag}: pita merah atas/bawah portrait seharusnya terlihat")

for exe, label, env in ((CPU, "cpu", {}), (MOCK, "rga-tiruan", {}), (MOCK, "rga-tiruan-kanal-tertukar", {"WPPMOCK_SWAP": "1"}), (MOCK, "rga-tiruan-gagal", {"WPPMOCK_FAIL": "1"}), (MOCK, "rga-tiruan-crash", {"WPPMOCK_CRASH": "1"}), (MOCK, "rga-tiruan-rusak", {"WPPMOCK_BROKEN": "1"})):
    root = tempfile.mkdtemp(prefix="wpp_")
    try:
        make_src(os.path.join(root, "wallpaper.jpg"))
        out = run(exe, root, "-w", "480", "-h", "320", env=env)
        check_outputs(root, label)
        if label == "rga-tiruan" and "RGA dipakai" not in out: die("RGA tiruan sehat seharusnya dipakai:\n" + out)
        if label == "rga-tiruan-kanal-tertukar" and ("pakai BGR" not in out or "RGA dipakai" not in out): die("RGA tertukar kanal seharusnya dikoreksi:\n" + out)
        if label == "rga-tiruan-rusak" and "MENYIMPANG" not in out: die("RGA rusak seharusnya terdeteksi:\n" + out)
        if label == "rga-tiruan-gagal" and "perintah gagal" not in out: die("RGA gagal seharusnya terdeteksi:\n" + out)
        if label == "rga-tiruan-crash" and "crash" not in out: die("RGA crash seharusnya jatuh ke CPU:\n" + out)
        # jalankan lagi: tidak ada yang dikerjakan ulang
        f = os.path.join(root, ".wpc", "wallpaper.jpg_480x320.wp"); m1 = os.stat(f).st_mtime_ns
        out2 = run(exe, root, "-w", "320", "-h", "480", env=env)           # urutan -w/-h terbalik = hasil sama
        if os.stat(f).st_mtime_ns != m1 or "sudah terbaru" not in out2: die("run kedua seharusnya tidak menulis ulang:\n" + out2)
        # sumber berubah -> cache dibuat ulang dgn ukuran sumber baru
        make_src(os.path.join(root, "wallpaper.jpg"), 1700, 1200)
        run(exe, root, "-w", "480", "-h", "320", env=env)
        _, ssz, _ = load(f, 480, 320)
        if ssz != os.path.getsize(os.path.join(root, "wallpaper.jpg")): die("cache tidak diperbarui saat sumber berubah")
        # file usang dibuang; wallpaper per orientasi mengalahkan wallpaper.jpg dan hanya orientasinya yg dibuat
        open(os.path.join(root, ".wpc", "lama.wp"), "wb").write(b"x")
        make_src(os.path.join(root, "wallpaper2.jpg"), 800, 600)
        run(exe, root, "-w", "480", "-h", "320", env=env)
        names = sorted(os.listdir(os.path.join(root, ".wpc")))
        want = ["wallpaper.jpg_320x480.wp", "wallpaper.jpg_320x480.wpx", "wallpaper2.jpg_480x320.wp", "wallpaper2.jpg_480x320.wpx"]   # WPPAL_V1: .wpx ikut dibuat
        if names != want: die(f"isi .wpc salah: {names} seharusnya {want}")
        # sumber terlalu besar -> .bad, tidak dicoba lagi; sumber rusak -> .bad
        shutil.rmtree(os.path.join(root, ".wpc")); os.remove(os.path.join(root, "wallpaper2.jpg"))
        make_src(os.path.join(root, "wallpaper.jpg"), 3000, 2200)
        out = run(exe, root, "-w", "480", "-h", "320", env=env)
        if not os.path.exists(os.path.join(root, ".wpc", "wallpaper.jpg_480x320.wp.bad")): die("sumber 6.6 MP seharusnya ditandai .bad:\n" + out)
        out = run(exe, root, "-w", "480", "-h", "320", env=env)
        if ".bad" not in out: die("run kedua seharusnya melewati yang .bad")
        open(os.path.join(root, "wallpaper.jpg"), "wb").write(b"bukan jpeg")
        run(exe, root, "-w", "480", "-h", "320", env=env)
        # tema menang atas root
        os.makedirs(os.path.join(root, "apps", "theme", "data"))
        make_src(os.path.join(root, "apps", "theme", "data", "wallpaper2.jpg"), 960, 640)
        run(exe, root, "-w", "480", "-h", "320", env=env)
        if not os.path.exists(os.path.join(root, ".wpc", "apps_theme_data_wallpaper2.jpg_480x320.wp")): die("wallpaper app Theme seharusnya dipakai")
    finally:
        shutil.rmtree(root, ignore_errors=True)
    print("  lulus:", label)
# -T: hanya uji RGA
r = subprocess.run([MOCK, "-T"], capture_output=True, text=True)
if r.returncode != 0: die("-T pada RGA tiruan sehat seharusnya 0:\n" + r.stdout)
r = subprocess.run([MOCK, "-T"], capture_output=True, text=True, env=dict(os.environ, WPPMOCK_BROKEN="1"))
if r.returncode == 0: die("-T pada RGA rusak seharusnya 1")
print("LULUS test_wpprep")

# BLUR_DITHER_V1: gradasi halus tidak boleh berpita. Salinan buram dibandingkan dgn nilai ideal (gradasi asli) pada jendela 8x8 piksel buram:
# RGB565 polos membuat dataran selebar puluhan piksel (galat jendela besar), dgn dither galat rata-rata menyusut tajam.
def window_err(path, W, H, r0, r1):
    d = open(path, "rb").read(); div = d[12]; bw, bh = (W + div - 1) // div, (H + div - 1) // div
    blur = d[16 + W * H * 2:]; px = lambda x, y: struct.unpack_from("<H", blur, (y * bw + x) * 2)[0]
    errs = []
    for wy in range(bh // 5, bh - bh // 5 - 8, 8):
        for wx in range(bw // 5, bw - bw // 5 - 8, 8):
            tot = ideal = 0
            for y in range(wy, wy + 8):
                for x in range(wx, wx + 8):
                    r5 = (px(x, y) >> 11) & 31; tot += (r5 << 3) | (r5 >> 2)
                    ideal += r0 + (r1 - r0) * ((x * div + div / 2) / W)       # penskalaan lebar penuh: x layar -> x sumber 1:1 proporsional
            errs.append(abs(tot - ideal) / 64.0)
    return sum(errs) / len(errs)
root = tempfile.mkdtemp(prefix="wpp_grad_")
try:
    im = Image.new("RGB", (1600, 1066)); r0, r1 = 40, 72
    im.putdata([(int(r0 + (r1 - r0) * x / 1599), 100, 100) for y in range(1066) for x in range(1600)])
    im.save(os.path.join(root, "wallpaper.jpg"), "JPEG", quality=100, subsampling=0)
    f = os.path.join(root, ".wpc", "wallpaper.jpg_480x320.wp")
    run(CPU, root, "-w", "480", "-h", "320", "-N"); e_plain = window_err(f, 480, 320, r0, r1); os.remove(f)
    run(CPU, root, "-w", "480", "-h", "320");       e_dith = window_err(f, 480, 320, r0, r1)
    print(f"  gradasi: galat jendela tanpa dither {e_plain:.2f}, dgn dither {e_dith:.2f} (skala 0..255)")
    if not (e_dith < 1.6 and e_dith < e_plain * 0.6): die(f"dither tidak mengurangi pita: {e_plain:.2f} -> {e_dith:.2f}")
finally:
    shutil.rmtree(root, ignore_errors=True)
# BLUR_DITHER_V1: cache revisi lama (byte 15 = 0) harus dibuat ulang oleh wpprep, cache revisi baru dibiarkan
root = tempfile.mkdtemp(prefix="wpp_rev_")
try:
    make_src(os.path.join(root, "wallpaper.jpg"))
    run(CPU, root, "-w", "480", "-h", "320")
    f = os.path.join(root, ".wpc", "wallpaper.jpg_480x320.wp"); d = bytearray(open(f, "rb").read())
    if d[15] != 1: die("header cache baru seharusnya revisi 1")
    m1 = os.stat(f).st_mtime_ns; out = run(CPU, root, "-w", "480", "-h", "320")
    if os.stat(f).st_mtime_ns != m1 or "sudah terbaru" not in out: die("cache revisi baru tidak boleh ditulis ulang")
    d[15] = 0; open(f, "wb").write(d); m2 = os.stat(f).st_mtime_ns
    run(CPU, root, "-w", "480", "-h", "320")
    if open(f, "rb").read()[15] != 1 or os.stat(f).st_mtime_ns == m2: die("cache revisi lama seharusnya dibuat ulang")
    print("  revisi cache: lama dibuat ulang, baru dibiarkan")
finally:
    shutil.rmtree(root, ignore_errors=True)
print("LULUS test_wpprep (+dither)")


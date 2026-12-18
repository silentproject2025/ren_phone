import os, subprocess, sys
from PIL import Image

T = sys.argv[1]; root = T + "/data"; os.makedirs(root + "/.update")
im = Image.new("RGB", (640, 480))
for box, c in (((0,0,320,240),(220,30,30)), ((320,0,640,240),(30,200,30)),
               ((0,240,320,480),(30,30,220)), ((320,240,640,480),(230,230,230))):
    im.paste(c, box)
im.save(root + "/a.jpg", quality=95)

KEYS = "rot fh fv cx0 cy0 cx1 cy1 bright contrast sat warm filter fstr sharp auto half".split()
DEF = dict(cx1=1000, cy1=1000, fstr=100)

def run(n, src="/a.jpg", dst=None, raw=None, **kw):
    dst = dst or f"/o{n}.jpg"
    line = raw if raw is not None else f"{n} " + " ".join(str(kw.get(k, DEF.get(k, 0))) for k in KEYS) + " 480 320"
    open(T + "/job", "w").write(line + f"\n{src}\n{dst}\n")
    subprocess.run([T + "/wpprep", "-E", T + "/job", "-r", root], stdout=subprocess.DEVNULL)
    res = open(root + "/.update/gedit.res").read().split(None, 1)[1].strip()
    return res, (Image.open(root + dst).convert("RGB") if res == "OK" else None)

def near(a, b, tol=14): assert all(abs(x - y) <= tol for x, y in zip(a, b)), (a, b)

r, o = run(1);                 assert o.size == (640, 480); near(o.getpixel((10,10)), (220,30,30))
r, o = run(2, rot=1);          assert o.size == (480, 640); near(o.getpixel((10,10)), (30,30,220))
r, o = run(3, rot=3);          near(o.getpixel((10,10)), (30,200,30))
r, o = run(4, fh=1);           near(o.getpixel((10,10)), (30,200,30))
r, o = run(5, cx0=125, cx1=875);                 assert o.size == (480, 480), o.size          # kotak potong bebas (1:1)
r, o = run(6, cy0=167, cy1=833, half=1);         assert o.size == (320, 159), o.size           # potong + hasil 1/2
r, o = run(13, cx0=500, cy0=500);                assert o.size == (320, 240); near(o.getpixel((5,5)), (230,230,230))   # kuadran kanan-bawah
r, o = run(14, fh=1, cx0=500, cy0=0, cx1=1000, cy1=500); near(o.getpixel((5,5)), (220,30,30))      # kotak dihitung SETELAH cermin
r, o = run(15, rot=1, cx1=500);                  assert o.size == (240, 640), o.size           # kotak SETELAH putar
r, o = run(7, filter=1);       p = o.getpixel((10,10)); assert max(p) - min(p) <= 4, p
r, o = run(8, filter=5);       near(o.getpixel((500,400)), (25,25,25))
r, o = run(16, filter=5, fstr=0);                near(o.getpixel((500,400)), (230,230,230))      # intensitas 0 = tanpa filter
r, o = run(17, filter=1, fstr=50);               p = o.getpixel((10,10)); assert 20 < max(p) - min(p) < 120, p   # setengah hitam-putih
r, o = run(18, filter=6);        assert o.size == (640, 480)
r, o = run(19, filter=7);        assert min(o.getpixel((10,10))) >= 30, o.getpixel((10,10)); assert o.size == (640, 480)   # pudar: hitam terangkat
r, o = run(20, bright=100);      near(o.getpixel((10,10)), (255,94,94), 18)
r, o = run(21, bright=-100);     near(o.getpixel((10,10)), (156,0,0), 18)
r, o = run(22, warm=100);        assert o.getpixel((500,400))[0] > o.getpixel((500,400))[2] + 40
r, o = run(23, sat=-100);        p = o.getpixel((10,10)); assert max(p) - min(p) <= 40, p
r, o = run(9, sharp=100, auto=1, sat=50, bright=10, contrast=20); assert o.size == (640, 480)
r, o = run(24, sharp=40);        assert o.size == (640, 480)
assert run(10, dst="/o1.jpg")[0].startswith("ERR"), "tidak boleh menimpa"
assert run(26, dst="/Smart Crop/o26.jpg")[0] == "OK", "folder tujuan baru (Smart Crop) dibuat otomatis"   # SMARTCROP_EDIT_V1
assert run(11, src="/../x.jpg")[0].startswith("ERR")
assert run(12, src="/tidakada.jpg")[0].startswith("ERR")
assert run(25, dst="/o25.jpg", raw="25 0 0 0 0 0 1000 1000 0 0 0 0 0 100 0 0 0 480 320")[0] == "OK"                 # baris benar
assert run(26, raw="26 0 0 0 0 0 1000 1000 0 0")[0].startswith("ERR"), "kurang nilai"
assert run(27, raw="27 7 5 5 -9 -9 9999 9999 900 900 900 900 99 900 900 5 5 480 320")[0] == "OK"      # nilai liar dijepit
for w, h in ((1,1), (13,7), (641,479)):
    Image.effect_noise((w,h), 60).convert("RGB").save(root + "/n.png")
    r, o = run(100 + w, src="/n.png"); assert o.size == (w, h); o.load()
print("galedit V2: semua tes LULUS")

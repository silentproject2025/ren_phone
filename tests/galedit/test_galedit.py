import os, subprocess, sys
from PIL import Image

T = sys.argv[1]; root = T + "/data"; os.makedirs(root + "/.update")
im = Image.new("RGB", (640, 480))
for box, c in (((0,0,320,240),(220,30,30)), ((320,0,640,240),(30,200,30)),
               ((0,240,320,480),(30,30,220)), ((320,240,640,480),(230,230,230))):
    im.paste(c, box)
im.save(root + "/a.jpg", quality=95)

def run(n, src="/a.jpg", dst=None, **kw):
    keys = "rot fh fv crop pos bright contrast sat filter auto sharp half".split()
    dst = dst or f"/o{n}.jpg"
    open(T + "/job", "w").write(f"{n} " + " ".join(str(kw.get(k, 0)) for k in keys) + f" 480 320\n{src}\n{dst}\n")
    subprocess.run([T + "/wpprep", "-E", T + "/job", "-r", root], stdout=subprocess.DEVNULL)
    res = open(root + "/.update/gedit.res").read().split(None, 1)[1].strip()
    return res, (Image.open(root + dst).convert("RGB") if res == "OK" else None)

def near(a, b, tol=14): assert all(abs(x - y) <= tol for x, y in zip(a, b)), (a, b)

r, o = run(1);                 assert o.size == (640, 480); near(o.getpixel((10,10)), (220,30,30))
r, o = run(2, rot=1);          assert o.size == (480, 640); near(o.getpixel((10,10)), (30,30,220))
r, o = run(3, rot=3);          near(o.getpixel((10,10)), (30,200,30))
r, o = run(4, fh=1);           near(o.getpixel((10,10)), (30,200,30))
r, o = run(5, crop=1);         assert o.size == (480, 480)
r, o = run(6, crop=4, half=1); assert o.size == (320, 213), o.size
r, o = run(7, filter=1);       p = o.getpixel((10,10)); assert max(p) - min(p) <= 4, p
r, o = run(8, filter=5);       near(o.getpixel((500,400)), (25,25,25))
r, o = run(9, sharp=1, auto=1, sat=2, bright=1, contrast=1); assert o.size == (640, 480)
assert run(10, dst="/o1.jpg")[0].startswith("ERR"), "tidak boleh menimpa"
assert run(11, src="/../x.jpg")[0].startswith("ERR")
assert run(12, src="/tidakada.jpg")[0].startswith("ERR")
for w, h in ((1,1), (13,7), (641,479)):
    Image.effect_noise((w,h), 60).convert("RGB").save(root + "/n.png")
    r, o = run(100 + w, src="/n.png"); assert o.size == (w, h); o.load()
print("galedit: semua tes LULUS")

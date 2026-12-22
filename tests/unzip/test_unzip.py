import io, os, random, subprocess, sys, tempfile, zipfile
BIN = sys.argv[1]

def run(data, name="a.zip"):
    root = tempfile.mkdtemp()
    os.mkdir(root + "/.update")
    open(f"{root}/{name}", "wb").write(data)
    open(root + "/.update/unzip.job", "w").write(f"7\n/{name}\n/{name[:-4]}\n")
    p = subprocess.run([BIN, "-r", root, "-f"], capture_output=True, timeout=60)
    assert p.returncode in (0, 1), p.stderr.decode()
    return root, open(root + "/.update/unzip.st").read().split()

def make(files, method=zipfile.ZIP_DEFLATED, level=6):
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w", method, compresslevel=level) as z:
        for n, d in files.items():
            z.writestr(n, d)
    return b.getvalue()

rnd = random.Random(1)
files = {
    "teks.txt": b"halo nyx " * 200000,
    "sub/dalam/acak.bin": bytes(rnd.getrandbits(8) for _ in range(150000)),
    "nama spasi 'kutip'.txt": b"x",
    "kosong.txt": b"",
    "besar.bin": os.urandom(1 << 20) * 5,
}
for method, level in [(zipfile.ZIP_DEFLATED, 1), (zipfile.ZIP_DEFLATED, 9), (zipfile.ZIP_STORED, None), (zipfile.ZIP_DEFLATED, 0)]:
    root, st = run(make(files, method, level))
    assert st[1] == "D" and st[4] == str(len(files)), st
    for n, d in files.items():
        assert open(f"{root}/a/{n}", "rb").read() == d, n

# path traversal ditolak
root, st = run(make({"../jahat": b"1", "/abs": b"2", "ok": b"3"}))
assert st[4:6] == ["1", "2"] and not os.path.exists(root + "/jahat"), st

# CRC salah: file dilewati, tidak tersisa .part
d = bytearray(make({"a": b"abcdef"}, zipfile.ZIP_STORED))
d[d.index(b"abcdef")] ^= 1
root, st = run(bytes(d))
assert st[5] == "1" and os.listdir(root + "/a") == [], st

# bukan ZIP / acak-rusak: tidak boleh crash
assert run(b"bukan zip" * 10)[1][1] == "F"
good = make({"t": files["teks.txt"][:5000], "r": files["sub/dalam/acak.bin"][:3000]})
for _ in range(300):
    d = bytearray(good)
    for _ in range(rnd.randint(1, 8)):
        d[rnd.randrange(len(d))] = rnd.randrange(256)
    run(bytes(d))
print("lfxunzip: semua tes lulus")

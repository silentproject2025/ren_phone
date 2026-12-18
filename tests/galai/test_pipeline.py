#!/usr/bin/env python3
"""Tes ujung-ke-ujung pelabel Galeri: wpprep (NPU tiruan) -> /.gal/labels.bin -> pembaca HP (blok GALLB di gallery_renphone.ino).
Pakai: test_pipeline.py <wpprep_mock> <wpprep_tanpa_npu> <test_gallb> <folder_kerja>"""
import os, shutil, struct, subprocess, sys
from PIL import Image

wp_mock, wp_none, gallb, work = sys.argv[1:5]
fails = 0
def check(c, msg):
    global fails
    if not c: print("GAGAL:", msg); fails += 1

def key64(path, size):
    h = 1469598103934665603
    for b in path.encode() + struct.pack("<II", size, 0):
        h = ((h ^ b) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h

def read_labels(root):
    p = os.path.join(root, ".gal", "labels.bin")
    if not os.path.exists(p): return None
    d = open(p, "rb").read()
    assert d[:4] == b"NLB1" and d[8] == 1
    n = struct.unpack_from("<I", d, 4)[0]
    assert len(d) == 16 + n * 40, "ukuran berkas tak cocok header"
    out = []
    for i in range(n):
        k, cls, pct, cat, name = struct.unpack_from("<QHBB28s", d, 16 + i * 40)
        out.append((k, cls, pct, cat, name.split(b"\0")[0].decode()))
    assert [r[0] for r in out] == sorted(r[0] for r in out), "rekaman tidak terurut"
    return out

def run(wp, root, extra=()):
    r = subprocess.run([wp, "-g", "-c", "-r", root, "-w", "320", "-h", "240", *extra], capture_output=True, text=True, timeout=120)
    assert r.returncode == 0, r.stdout + r.stderr
    return r.stdout

def solid(path, rgb, size=(320, 240)):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    Image.new("RGB", size, rgb).save(path, "JPEG", quality=95)

def mock_cls(rgb): return ((rgb[0] // 32) * 64 + (rgb[1] // 32) * 8 + (rgb[2] // 32)) % 1000

root = os.path.join(work, "root"); shutil.rmtree(root, ignore_errors=True); os.makedirs(os.path.join(root, ".bin"))
labels = os.path.join(root, ".bin", "gal_cls_labels.txt"); model = os.path.join(root, ".bin", "gal_cls.rknn")
with open(labels, "w") as f:
    for i in range(1000): f.write("%d\tcls%03d\n" % (i % 7, i))
open(model, "wb").write(b"dummy")
cols = {"/Pictures/merah.jpg": (208, 16, 16), "/Pictures/hijau.jpg": (16, 208, 16), "/biru.jpg": (16, 16, 208)}
for rel, c in cols.items(): solid(root + rel, c)

# 1) tanpa model: thumbnail tetap dibuat, tidak ada label (build tanpa NPU / model belum dipasang)
os.remove(model)
out = run(wp_mock, root)
check("GALAI: model/label belum ada" in out, "pesan model belum ada")
check(read_labels(root) is None, "tanpa model tidak boleh ada labels.bin")
for rel in cols:
    k = key64(rel, os.path.getsize(root + rel))
    th = os.path.join(root, ".thumbs", "%02x" % (k >> 56), "%016x.th" % k)
    check(os.path.exists(th), "thumbnail %s ada (kunci cocok dgn penamaan HP)" % rel)

# 2) model dipasang SESUDAH thumbnail ada -> putaran label harus tetap melabeli foto lama
open(model, "wb").write(b"dummy")
out = run(wp_mock, root)
recs = read_labels(root); check(recs is not None and len(recs) == 3, "3 label dibuat utk foto lama (ada %s)" % (None if recs is None else len(recs)))
byk = {r[0]: r for r in recs or []}
for rel, c in cols.items():
    r = byk.get(key64(rel, os.path.getsize(root + rel)))
    check(r is not None, "label ada utk " + rel)
    if r: check(r[1] == mock_cls(c) and r[4] == "cls%03d" % mock_cls(c) and r[3] == mock_cls(c) % 7 and r[2] == 80, "isi label %s: %s" % (rel, r))

# 3) jalan lagi: tidak ada yang berubah (tidak decode ulang)
before = open(os.path.join(root, ".gal", "labels.bin"), "rb").read()
out = run(wp_mock, root)
check("GALAI: " in out and "label baru" not in out and "decode" not in out, "putaran kedua tidak mengerjakan apa pun")
check(open(os.path.join(root, ".gal", "labels.bin"), "rb").read() == before, "labels.bin tidak berubah")

# 4) foto rusak -> dicatat 'tak ada label' supaya tidak didecode terus
open(root + "/rusak.jpg", "wb").write(b"bukan gambar" * 20)
run(wp_mock, root); recs = read_labels(root)
check(len(recs) == 4 and any(r[1] == 0xFFFF for r in recs), "foto rusak dicatat GL_NONE")
out = run(wp_mock, root); check("label baru" not in out, "foto rusak tidak dicoba terus")

# 5) foto dihapus -> labelnya dibuang; foto diganti isinya -> dilabeli ulang
os.remove(root + "/rusak.jpg"); os.remove(root + "/biru.jpg")
solid(root + "/Pictures/hijau.jpg", (208, 208, 16), size=(400, 300))
run(wp_mock, root); recs = read_labels(root); names = sorted(r[4] for r in recs)
check(len(recs) == 2, "setelah hapus 2 + ganti 1: 2 label (ada %d)" % len(recs))
check(names == sorted(["cls%03d" % mock_cls((208, 16, 16)), "cls%03d" % mock_cls((208, 208, 16))]), "label foto yang diganti diperbarui: %s" % names)

# 6) pembaca HP (blok GALLB dari gallery_renphone.ino) membaca berkas nyata itu
rels = ["/Pictures/merah.jpg", "/Pictures/hijau.jpg", "/biru.jpg", "/tidak-ada.jpg"]
res = subprocess.run([gallb, root, *rels], capture_output=True, text=True); lines = {l.split()[0]: l.split() for l in res.stdout.splitlines()}
check(lines["/Pictures/merah.jpg"][1:] == ["HIT", "cls%03d" % mock_cls((208, 16, 16)), str(mock_cls((208, 16, 16)) % 7), "80"], "HP membaca label merah: %s" % lines.get("/Pictures/merah.jpg"))
check(lines["/Pictures/hijau.jpg"][1] == "HIT" and lines["/Pictures/hijau.jpg"][2] == "cls%03d" % mock_cls((208, 208, 16)), "HP membaca label foto yang diganti")
check(lines["/biru.jpg"][1] == "MISS" and lines["/tidak-ada.jpg"][1] == "MISS", "foto terhapus / tak dikenal: tak ada label")
shutil.rmtree(os.path.join(root, ".gal"))
res = subprocess.run([gallb, root, *rels], capture_output=True, text=True)
check(res.returncode == 0 and all("MISS" in l for l in res.stdout.splitlines()), "tanpa labels.bin: tidak crash, tidak ada label")

# 7) build tanpa NPU: tetap jalan, tidak membuat .gal
root2 = os.path.join(work, "root2"); shutil.rmtree(root2, ignore_errors=True); os.makedirs(os.path.join(root2, ".bin"))
shutil.copy(labels, root2 + "/.bin/"); open(root2 + "/.bin/gal_cls.rknn", "wb").write(b"x"); solid(root2 + "/a.jpg", (10, 10, 10))
out = run(wp_none, root2); check(not os.path.exists(os.path.join(root2, ".gal")) and "tanpa NPU" in out and "GALAI_NPU_V1" not in out, "build tanpa NPU: tak ada label, tak mengaku punya NPU")
out = run(wp_mock, root2); check("GALAI_NPU_V1" in out, "build NPU mencetak penanda utk updater.sh")

print("test_pipeline: GAGAL %d" % fails if fails else "test_pipeline: LULUS"); sys.exit(1 if fails else 0)

#!/usr/bin/env python3
"""Tes aturan kategori pelabel Galeri (convert_model.categorize) dan kesesuaiannya dgn gallabel_core.h.
Pakai:  test_cats.py                       -> tes aturan (tanpa torch/torchvision)
        test_cats.py <gal_cls_labels.txt>  -> juga memeriksa berkas label NYATA hasil build-npu-model.yml"""
import os, re, sys
R = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(R, "firmware", "spi_link", "galai"))
import convert_model as cm
fails = 0
def check(c, msg):
    global fails
    if not c: print("GAGAL:", msg); fails += 1

# 1) urutan kategori sama dgn gallabel_core.h
h = open(os.path.join(R, "firmware", "phone", "gallabel_core.h"), encoding="utf-8").read()
m = re.search(r"n\[GL_C_COUNT\] = \{([^}]*)\}", h); c_names = re.findall(r'"([^"]*)"', m.group(1))
check(c_names == cm.CATS, "CATS (python) %s != glCatName (C) %s" % (cm.CATS, c_names))
enum = re.search(r"enum \{([^}]*GL_C_COUNT)\s*\}", h).group(1)
check(len(re.findall(r"GL_C_\w+", enum)) - 1 == len(cm.CATS), "jumlah enum GL_C_* = jumlah CATS")

# 2) aturan pada pasangan (indeks, nama) yang pasti
cases = [(0, "tench", "Hewan"), (207, "golden retriever", "Hewan"), (397, "puffer", "Hewan"),
         (407, "ambulance", "Kendaraan"), (468, "cab", "Kendaraan"), (779, "school bus", "Kendaraan"), (817, "sports car", "Kendaraan"),
         (814, "speedboat", "Kendaraan"), (404, "airliner", "Kendaraan"), (671, "mountain bike", "Kendaraan"), (444, "bicycle-built-for-two", "Kendaraan"),
         (963, "pizza", "Makanan"), (967, "espresso", "Makanan"), (968, "cup", ""), (971, "bubble", ""), (980, "volcano", "Pemandangan"),
         (978, "seashore", "Pemandangan"), (981, "ballplayer", "Orang"), (985, "daisy", "Tumbuhan"), (998, "ear", "Tumbuhan"),
         (999, "toilet tissue", ""), (898, "water bottle", ""), (517, "crane", ""), (620, "laptop", ""), (527, "desktop computer", "")]
for i, n, want in cases:
    got = cm.CATS[cm.categorize(i, n)]
    check(got == want, "categorize(%d, %r) = %r, harusnya %r" % (i, n, got, want))
check(cm.categorize(10 ** 6, "van") == 4 and cm.categorize(500, "minivan") == 4 and cm.categorize(500, "caravan") == 0, "batas kata: van / minivan / caravan")

# 3) berkas label nyata (opsional)
if len(sys.argv) > 1:
    rows = [l.rstrip("\n").split("\t", 1) for l in open(sys.argv[1], encoding="utf-8")]
    check(len(rows) == 1000 and all(len(r) == 2 for r in rows), "1000 baris '<kategori>\\t<nama>'")
    anchors = {0: "tench", 207: "golden retriever", 407: "ambulance", 817: "sports car", 963: "pizza", 980: "volcano", 985: "daisy"}
    for i, n in anchors.items(): check(rows[i][1] == n, "indeks %d = %r (harusnya %r): urutan kelas model berubah?" % (i, rows[i][1], n))
    cnt = [0] * len(cm.CATS)
    for c, _ in rows: cnt[int(c)] += 1
    print("jumlah per kategori:", {(cm.CATS[i] or "-"): cnt[i] for i in range(len(cm.CATS))})
    print("kendaraan:", ", ".join(n for c, n in rows if c == "4"))
    check(cnt[1] == 398 and 20 <= cnt[4] <= 90 and cnt[2] >= 40 and cnt[3] >= 9, "jumlah per kategori masuk akal")

print("test_cats: GAGAL %d" % fails if fails else "test_cats: LULUS"); sys.exit(1 if fails else 0)

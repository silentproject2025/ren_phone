#!/usr/bin/env python3
"""GALAI_MODEL_V1 -- bikin gal_cls.rknn (pelabel foto Galeri, NPU RV1103).

Tidak ada training. Bobot MobileNetV2 (ImageNet, 1000 kelas) dari torchvision
diekspor ke ONNX 224x224, lalu dikuantisasi INT8 oleh rknn-toolkit2 (RV1103
hanya mendukung INT8). Kuantisasi butuh gambar kalibrasi: bukan training, hanya
mengukur rentang nilai aktivasi.

Pemakaian (x86 Linux, dijalankan oleh .github/workflows/build-npu-model.yml):
    python convert_model.py --calib <folder_gambar> --out out/
Keluaran: out/gal_cls.rknn  out/gal_cls_labels.txt (1000 baris, urutan indeks, format "<kategori>\t<nama>")
Kategori kasar (indeks CATS) dihitung di sini dari indeks/nama kelas ImageNet, supaya Luckfox tidak perlu tabel sendiri
dan HP bisa menampilkan "Hewan: golden retriever". Aturannya diuji di tests/galai.
"""
import argparse, glob, os, random, re, sys

# Urutan HARUS sama dgn enum GL_C_* di firmware/phone/gallabel_core.h (tes memeriksanya)
CATS = ["", "Hewan", "Makanan", "Pemandangan", "Kendaraan", "Orang", "Tumbuhan"]
_VEHICLE = ["ambulance", "amphibious vehicle", "aircraft carrier", "airliner", "airship", "beach wagon", "bicycle", "bullet train",
            "cab", "canoe", "car", "catamaran", "container ship", "convertible", "fire engine", "fireboat", "go-kart", "golfcart",
            "gondola", "half track", "horse cart", "jeep", "lifeboat", "limousine", "liner", "locomotive", "minibus", "minivan",
            "model t", "moped", "motor scooter", "mountain bike", "moving van", "oxcart", "pickup", "pirate", "police van", "racer",
            "school bus", "schooner", "snowmobile", "snowplow", "space shuttle", "speedboat", "streetcar", "submarine", "tractor",
            "trimaran", "trolleybus", "truck", "unicycle", "van", "warplane", "yawl", "bus"]
_VEHICLE_RE = re.compile(r"\b(" + "|".join(re.escape(w) for w in _VEHICLE) + r")\b")


def categorize(idx, name):
    """Indeks kelas ImageNet-1k + nama -> indeks CATS (0 = tak dikelompokkan).
    0-397 hewan; 924-969 makanan/minuman; 970-980 pemandangan alam; 981-983 orang; 984-998 tumbuhan/jamur;
    kendaraan dikenali dari nama (tersebar di indeks 398-923). Beberapa nama di dalam rentang bukan anggotanya."""
    n = name.lower()
    if 0 <= idx <= 397: return 1
    if n in ("cup", "bubble", "toilet tissue"): return 0
    if 924 <= idx <= 969: return 2
    if 970 <= idx <= 980: return 3
    if 981 <= idx <= 983: return 5
    if 984 <= idx <= 998: return 6
    if _VEHICLE_RE.search(n): return 4
    return 0


def write_labels(path, names):
    with open(path, "w", encoding="utf-8") as f:
        for i, n in enumerate(names):
            f.write("%d\t%s\n" % (categorize(i, n), n.replace("\t", " ")))


def export_onnx(path, labels_path):
    import torch, torchvision
    w = torchvision.models.MobileNet_V2_Weights.IMAGENET1K_V1
    m = torchvision.models.mobilenet_v2(weights=w).eval()
    torch.onnx.export(m, torch.zeros(1, 3, 224, 224), path, opset_version=12,
                      input_names=["input"], output_names=["logits"])
    write_labels(labels_path, w.meta["categories"])


def make_calib(src, dst, want=60):
    """Kumpulkan gambar, jadikan 224x224 (pusat, dan balik kiri-kanan)."""
    from PIL import Image, ImageOps
    os.makedirs(dst, exist_ok=True)
    files = []
    for ext in ("jpg", "jpeg", "png"):
        files += glob.glob(os.path.join(src, "**", "*." + ext), recursive=True)
    random.Random(1).shuffle(files)
    n, lst = 0, []
    for fp in files:
        try:
            im = Image.open(fp).convert("RGB")
        except Exception:
            continue
        if min(im.size) < 96:
            continue
        im = ImageOps.fit(im, (224, 224))
        for tag, v in (("a", im), ("b", ImageOps.mirror(im))):
            p = os.path.join(dst, "c%03d%s.jpg" % (n, tag))
            v.save(p, quality=92)
            lst.append(os.path.abspath(p))
        n += 1
        if len(lst) >= want:
            break
    if len(lst) < 8:
        sys.exit("gambar kalibrasi terlalu sedikit: %d" % len(lst))
    ds = os.path.join(dst, "dataset.txt")
    open(ds, "w").write("\n".join(lst) + "\n")
    print("kalibrasi:", len(lst), "gambar")
    return ds


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--calib", required=True)
    ap.add_argument("--out", default="out")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    onnx = os.path.join(a.out, "gal_cls.onnx")
    export_onnx(onnx, os.path.join(a.out, "gal_cls_labels.txt"))
    ds = make_calib(a.calib, os.path.join(a.out, "calib"))

    from rknn.api import RKNN
    r = RKNN(verbose=False)
    r.config(mean_values=[[123.675, 116.28, 103.53]],
             std_values=[[58.395, 57.12, 57.375]], target_platform="rv1103")
    if r.load_onnx(model=onnx) != 0:
        sys.exit("load_onnx gagal")
    if r.build(do_quantization=True, dataset=ds) != 0:
        sys.exit("build gagal")
    if r.export_rknn(os.path.join(a.out, "gal_cls.rknn")) != 0:
        sys.exit("export gagal")
    r.release()
    print("selesai:", os.path.getsize(os.path.join(a.out, "gal_cls.rknn")), "byte")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""NYXWW_NPU_V1 / FIX5 -- embedding_model.onnx (openWakeWord) -> nyxww_emb.rknn (NPU RV1103, INT8).

Tidak ada training. Kuantisasi INT8 butuh contoh masukan (jendela mel 76x32): dibuat dari file wav yang ada di folder
--audio (contoh rknn-toolkit2 / rknn_model_zoo) + audio sintetis, lewat melspectrogram.onnx yang sama dengan jalur CPU.
FIX5: dua Reshape (awal [N,76,32,1]->[N,1,76,32], akhir [N,96]->[N,1,1,96]) dibuang dulu, supaya masukan NPU 1 kanal [1,1,76,32] dan
keluaran [1,96,1,1] (reshape penukar kanal/tinggi tak cocok dengan tata letak NC1HWC2 NPU RV1103). Diverifikasi identik lewat onnxruntime.
Setelah build, hasil NPU (simulator) dibandingkan dengan onnxruntime FP32 -> out/nyxww_emb_check.txt.

Pemakaian (dijalankan .github/workflows/build-nyxww-npu.yml):
    python tools/nyxww/convert_emb_rknn.py --audio /tmp/rk2 /tmp/zoo --out out      (--keep-reshape = model asli apa adanya)
Model ONNX dicari di --models (default tools/nyxww/models), kalau tak ada diunduh dari rilis openWakeWord."""
import argparse, glob, os, random, sys, urllib.request, wave
import numpy as np

REL = "https://github.com/dscripka/openWakeWord/releases/download/v0.5.1/"
MELH, NMEL = 76, 32


def get_model(name, models, out):
    for d in (models, out):
        p = os.path.join(d, name)
        if os.path.isfile(p):
            return p
    p = os.path.join(out, name)
    print("unduh", REL + name)
    urllib.request.urlretrieve(REL + name, p)
    return p


def strip_reshapes(src, dst):
    """Buang Reshape pertama (masukan) dan terakhir (keluaran). True bila model baru ditulis ke dst."""
    import onnx
    m = onnx.load(src)
    g = m.graph
    n0, nl = g.node[0], g.node[-1]
    if n0.op_type != "Reshape" or n0.input[0] != g.input[0].name or nl.op_type != "Reshape" or nl.output[0] != g.output[0].name:
        print("strip_reshapes: bentuk model tak dikenal, dilewati")
        return False
    inname, r0, last_in = g.input[0].name, n0.output[0], nl.input[0]
    for n in g.node:
        for i, x in enumerate(n.input):
            if x == r0:
                n.input[i] = inname
    g.node.remove(n0)
    g.node.remove(nl)
    g.output[0].name = last_in

    def setdims(vi, dims):
        sh = vi.type.tensor_type.shape
        while len(sh.dim):
            sh.dim.pop()
        for v in dims:
            sh.dim.add().dim_value = v
    setdims(g.input[0], [1, 1, MELH, NMEL])
    setdims(g.output[0], [1, 96, 1, 1])
    while len(g.value_info):
        g.value_info.pop()
    onnx.checker.check_model(m)
    m = onnx.shape_inference.infer_shapes(m)
    onnx.save(m, dst)
    return True


def rewrite_max(src, dst, mode):
    """NYXWW_MAXFIX_CI: ganti tiap node Max(x, konstanta) dengan padanan lain. Kembali (jumlah node, nama keluaran Max pertama)."""
    import onnx
    from onnx import helper, numpy_helper
    m = onnx.load(src)
    g = m.graph
    ini = {i.name: i for i in g.initializer}
    prod = {o: n for n in g.node for o in n.output}
    nodes, inits, cnt, first = [], [], 0, None
    fa = numpy_helper.from_array
    for n in g.node:
        if n.op_type == "Max" and len(n.input) == 2 and (n.input[0] in ini or n.input[1] in ini):
            ci = 0 if n.input[0] in ini else 1
            cname, x, out = n.input[ci], n.input[1 - ci], n.output[0]
            c = float(numpy_helper.to_array(ini[cname]).reshape(-1)[0])
            tg = "mf%d" % cnt
            if mode in ("CLIP", "CLIPM"):
                ins = [x, tg + "_min"]
                inits.append(fa(np.array(c, np.float32), tg + "_min"))
                if mode == "CLIPM":
                    ins.append(tg + "_max")
                    inits.append(fa(np.array(1e4, np.float32), tg + "_max"))
                nodes.append(helper.make_node("Clip", ins, [out], name=tg))
            elif mode == "RELU":    # max(x,c) = relu(x-c)+c
                inits += [fa(np.full((1, 1, 1, 1), -c, np.float32), tg + "_n"), fa(np.full((1, 1, 1, 1), c, np.float32), tg + "_p")]
                nodes += [helper.make_node("Add", [x, tg + "_n"], [tg + "_a"], name=tg + "_a1"),
                          helper.make_node("Relu", [tg + "_a"], [tg + "_r"], name=tg + "_r"),
                          helper.make_node("Add", [tg + "_r", tg + "_p"], [out], name=tg + "_a2")]
            elif mode == "PERCH":   # konstanta per kanal [1,C,1,1]
                q = prod.get(x)
                while q is not None and q.op_type != "Conv":
                    q = prod.get(q.input[0])
                if q is None:
                    raise RuntimeError("PERCH: Conv hulu tak ketemu")
                co = int(numpy_helper.to_array(ini[q.input[1]]).shape[0])
                inits.append(fa(np.full((1, co, 1, 1), c, np.float32), tg + "_c"))
                nodes.append(helper.make_node("Max", [x, tg + "_c"], [out], name=tg))
            elif mode == "NOMAX":
                nodes.append(helper.make_node("Identity", [x], [out], name=tg))
            else:
                raise RuntimeError("mode tak dikenal " + mode)
            if first is None:
                first = out
            cnt += 1
        else:
            nodes.append(n)
    del g.node[:]
    g.node.extend(nodes)
    used = set(i for n in g.node for i in n.input)
    keep = [i for i in g.initializer if i.name in used]
    del g.initializer[:]
    g.initializer.extend(keep + inits)
    while len(g.value_info):
        g.value_info.pop()
    onnx.checker.check_model(m)
    m = onnx.shape_inference.infer_shapes(m)
    onnx.save(m, dst)
    return cnt, first


def load_wav(p):
    try:
        w = wave.open(p)
        if w.getsampwidth() != 2:
            return None
        ch, sr = w.getnchannels(), w.getframerate()
        a = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(np.float32)
    except Exception:
        return None
    if ch > 1:
        a = a[::ch]
    if sr != 16000 and len(a) > 1:
        n = int(len(a) * 16000 / sr)
        a = np.interp(np.linspace(0, len(a) - 1, n), np.arange(len(a)), a).astype(np.float32)
    return a[: 16000 * 30]


def synth(seed):
    """Audio sintetis mirip rentang dinamis ucapan: dengung berharmonik + modulasi suku kata + derau di berbagai volume."""
    r = np.random.RandomState(seed)
    n = 16000 * 6
    t = np.arange(n) / 16000.0
    f0 = 90 + 120 * r.rand() + 20 * np.sin(2 * np.pi * 0.7 * t)
    ph = 2 * np.pi * np.cumsum(f0) / 16000.0
    sig = sum(np.sin(k * ph) / k for k in range(1, 20))
    env = np.clip(np.sin(2 * np.pi * (2 + 3 * r.rand()) * t), 0, None) ** 2
    amp = 10 ** (r.uniform(2.5, 4.3))
    noise = r.randn(n) * 10 ** r.uniform(1.0, 3.5)
    return (amp * 0.3 * sig * env + noise).astype(np.float32)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--audio", nargs="*", default=[])
    ap.add_argument("--models", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "models"))
    ap.add_argument("--out", default="out")
    ap.add_argument("--maxwin", type=int, default=160)
    ap.add_argument("--keep-reshape", action="store_true")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    import onnxruntime as ort
    P = ["CPUExecutionProvider"]
    emb_path = get_model("embedding_model.onnx", a.models, a.out)
    mel_path = get_model("melspectrogram.onnx", a.models, a.out)
    emb = ort.InferenceSession(emb_path, providers=P)
    mel = ort.InferenceSession(mel_path, providers=P)
    ei = emb.get_inputs()[0]
    ref_shape = [1 if (not isinstance(d, int) or d <= 0) else d for d in ei.shape]
    print("embedding input:", ei.name, ei.shape, "->", ref_shape)
    if int(np.prod(ref_shape)) != MELH * NMEL:
        sys.exit("bentuk masukan embedding tak terduga: %s" % ref_shape)

    # ---- FIX5: model tanpa Reshape (masukan 1 kanal) bila terbukti identik ----
    conv_path, shape, in_name, stripped = emb_path, ref_shape, ei.name, False
    if not a.keep_reshape:
        sp = os.path.join(a.out, "embedding_nchw.onnx")
        try:
            if strip_reshapes(emb_path, sp):
                s2 = ort.InferenceSession(sp, providers=P)
                rs, worst = np.random.RandomState(11), 0.0
                for _ in range(6):
                    x = (rs.rand(MELH, NMEL) * 14 - 2).astype(np.float32)
                    y1 = emb.run(None, {ei.name: x.reshape(ref_shape)})[0].reshape(-1)
                    y2 = s2.run(None, {s2.get_inputs()[0].name: x.reshape(1, 1, MELH, NMEL)})[0].reshape(-1)
                    worst = max(worst, float(np.abs(y1 - y2).max()))
                print("model tanpa Reshape: selisih maks vs asli = %.3g" % worst)
                if worst < 1e-3 and s2.get_outputs()[0].shape == [1, 96, 1, 1]:
                    conv_path, shape, in_name, stripped = sp, [1, 1, MELH, NMEL], s2.get_inputs()[0].name, True
                else:
                    print("PERINGATAN: model tanpa Reshape tak identik / bentuk keluaran tak terduga -> pakai model asli")
        except Exception as ex:
            print("strip_reshapes gagal (%s) -> pakai model asli" % ex)
    print("model untuk NPU:", "TANPA Reshape" if stripped else "asli", shape)

    clips = []
    wavs = []
    for d in a.audio:
        wavs += glob.glob(os.path.join(d, "**", "*.wav"), recursive=True)
    random.Random(3).shuffle(wavs)
    for p in wavs[:40]:
        x = load_wav(p)
        if x is not None and len(x) > 16000:
            clips.append(x)
    print("wav ditemukan:", len(clips), "dari", len(wavs))
    for s in range(8):
        clips.append(synth(s))

    wins = []
    for x in clips:
        m = mel.run(None, {mel.get_inputs()[0].name: x[None]})[0].squeeze() / 10.0 + 2.0
        if m.ndim != 2 or m.shape[1] != NMEL:
            sys.exit("keluaran mel tak terduga: %s" % (m.shape,))
        for t0 in range(0, m.shape[0] - MELH + 1, 8):
            wins.append(m[t0:t0 + MELH].astype(np.float32))
    random.Random(5).shuffle(wins)
    wins = wins[: a.maxwin]
    # Awal aliran nyata: bingkai mel hening digital = -8 (lihat prefill_silence di nyxww.c). Ikutkan jendela berpadding -8
    # + satu jendela hening penuh, supaya rentang kuantisasi mencakup -8 .. ~12 dan awal aliran tidak terpotong.
    pad = []
    base = list(wins[:30])
    for i, w0 in enumerate(base):
        p = 8 * (1 + i % 9)
        pad.append(np.vstack([np.full((p, NMEL), -8.0, np.float32), w0[: MELH - p]]))
    pad.append(np.full((MELH, NMEL), -8.0, np.float32))
    wins = wins + pad
    random.Random(6).shuffle(wins)
    if len(wins) < 20:
        sys.exit("contoh masukan terlalu sedikit: %d" % len(wins))
    print("jendela kalibrasi:", len(wins), " rentang nilai: %.2f .. %.2f" % (min(w.min() for w in wins), max(w.max() for w in wins)))

    cd = os.path.join(a.out, "calib_emb")
    os.makedirs(cd, exist_ok=True)
    lst = []
    cal = wins[: max(20, len(wins) * 3 // 4)]
    for i, w in enumerate(cal):
        p = os.path.abspath(os.path.join(cd, "w%04d.npy" % i))
        np.save(p, w.reshape(shape))
        lst.append(p)
    ds = os.path.join(cd, "dataset.txt")
    open(ds, "w").write("\n".join(lst) + "\n")

    from rknn.api import RKNN
    r = RKNN(verbose=False)
    r.config(target_platform="rv1103")
    if r.load_onnx(model=conv_path, inputs=[in_name], input_size_list=[shape]) != 0:
        sys.exit("load_onnx gagal")
    if r.build(do_quantization=True, dataset=ds) != 0:
        sys.exit("build gagal")
    outp = os.path.join(a.out, "nyxww_emb.rknn")
    if r.export_rknn(outp) != 0:
        sys.exit("export gagal")
    print("nyxww_emb.rknn:", os.path.getsize(outp), "byte")

    # ---- cek: simulator RKNN vs onnxruntime FP32 pada jendela yang TIDAK dipakai kalibrasi ----
    lines = ["model untuk NPU: %s %s" % ("TANPA Reshape" if stripped else "asli", shape), "jendela kalibrasi: %d" % len(cal)]
    try:
        if r.init_runtime() != 0:
            raise RuntimeError("init_runtime gagal")
        test = wins[len(cal):][:30] or wins[:30]
        best = None
        for fmt in (["nchw"], None, ["nhwc"]):
            try:
                cs = []
                for w in test:
                    ref = emb.run(None, {ei.name: w.reshape(ref_shape)})[0].reshape(-1)
                    kw = {} if fmt is None else {"data_format": fmt}
                    got = np.array(r.inference(inputs=[w.reshape(shape)], **kw)[0]).reshape(-1)
                    cs.append(float(np.dot(ref, got) / (np.linalg.norm(ref) * np.linalg.norm(got) + 1e-9)))
            except Exception as ex:
                lines.append("data_format=%s gagal: %s" % (fmt, str(ex).strip().splitlines()[-1][:160]))
                continue
            if best is None or np.mean(cs) > best[0]:
                best = (float(np.mean(cs)), float(np.min(cs)), fmt)
            if np.mean(cs) > 0.98:
                break
        if best is None:
            raise RuntimeError("semua data_format gagal")
        lines.append("cosine NPU-simulator vs FP32: rata-rata %.4f, terburuk %.4f (data_format=%s), %d jendela uji" % (best[0], best[1], best[2], len(test)))
        if best[1] < 0.90:
            lines.append("PERINGATAN: kuantisasi INT8 menyimpang jauh; periksa sebelum dipakai")
    except Exception as e:
        lines.append("cek simulator dilewati: %s" % e)
    r.release()
    open(os.path.join(a.out, "nyxww_emb_check.txt"), "w").write("\n".join(lines) + "\n")
    print("\n".join(lines))

    # ---- NYXWW_VARIANTS_CI: varian lain untuk dites di board (NYXWW_CMP); gagal satu varian tidak menahan yang lain ----
    vl = []
    sym = [np.full((MELH, NMEL), -12.0, np.float32), np.full((MELH, NMEL), 12.0, np.float32)]
    for tag, cfg, extra in (("O0", dict(optimization_level=0), None), ("MMSE", dict(quantized_algorithm="mmse"), None),
                            ("SYM", {}, sym), ("O0SYM", dict(optimization_level=0), sym)):
        try:
            ds2 = ds
            if extra:
                cd2 = os.path.join(a.out, "calib_emb_" + tag)
                os.makedirs(cd2, exist_ok=True)
                lst2 = list(lst)
                for i, w0 in enumerate(extra):
                    p = os.path.abspath(os.path.join(cd2, "x%02d.npy" % i))
                    np.save(p, w0.reshape(shape))
                    lst2.append(p)
                ds2 = os.path.join(cd2, "dataset.txt")
                open(ds2, "w").write("\n".join(lst2) + "\n")
            rv = RKNN(verbose=False)
            rv.config(target_platform="rv1103", **cfg)
            if rv.load_onnx(model=conv_path, inputs=[in_name], input_size_list=[shape]) != 0:
                raise RuntimeError("load_onnx gagal")
            if rv.build(do_quantization=True, dataset=ds2) != 0:
                raise RuntimeError("build gagal")
            op = os.path.join(a.out, "nyxww_emb_%s.rknn" % tag)
            if rv.export_rknn(op) != 0:
                raise RuntimeError("export gagal")
            msg = "varian %s: %d byte" % (tag, os.path.getsize(op))
            try:
                if rv.init_runtime() != 0:
                    raise RuntimeError("init_runtime gagal")
                t2 = wins[len(cal):][:30] or wins[:30]
                cs = []
                for w in t2:
                    ref = emb.run(None, {ei.name: w.reshape(ref_shape)})[0].reshape(-1)
                    got = np.array(rv.inference(inputs=[w.reshape(shape)], data_format=["nchw"])[0]).reshape(-1)
                    cs.append(float(np.dot(ref, got) / (np.linalg.norm(ref) * np.linalg.norm(got) + 1e-9)))
                msg += ", simulator vs FP32: rata-rata %.4f terburuk %.4f" % (np.mean(cs), np.min(cs))
            except Exception as ex:
                msg += ", cek simulator dilewati: %s" % str(ex).strip().splitlines()[-1][:120]
            rv.release()
        except Exception as ex:
            msg = "varian %s GAGAL: %s" % (tag, str(ex).strip().splitlines()[-1][:160] if str(ex).strip() else ex.__class__.__name__)
        print(msg)
        vl.append(msg)
    open(os.path.join(a.out, "nyxww_emb_variants.txt"), "w").write("\n".join(vl) + "\n")

    # ---- NYXWW_H24_CI: hybrid. Layer 1 (konv 1->24) dihitung di CPU, sisa model di NPU (masukan [1,24,74,32]) -> nyxww_emb_H24.rknn ----
    h24 = []
    open(os.path.join(a.out, "nyxww_cuts.bin"), "wb").write(b"NCUT\x00\x00\x00\x00")   # NYXWW_CUT_CI: penampung, supaya langkah unggah rilis tak gagal bila potongan tak terbuat
    open(os.path.join(a.out, "nyxww_cuts.txt"), "w").write("potongan belum dibuat\n")
    open(os.path.join(a.out, "nyxww_fix.bin"), "wb").write(b"NCUT\x00\x00\x00\x00")   # NYXWW_MAXFIX_CI: penampung (supaya langkah unggah rilis tak gagal)
    open(os.path.join(a.out, "nyxww_fix.txt"), "w").write("varian Max belum dibuat\n")
    try:
        if not stripped:
            raise RuntimeError("model tanpa Reshape tak tersedia")
        import onnx, onnx.utils
        gm = onnx.load(conv_path)
        tname = next(n.output[0] for n in gm.graph.node if n.op_type == "Max")
        pa = os.path.join(a.out, "emb_part1.onnx"); pb0 = os.path.join(a.out, "emb_h24_raw.onnx"); pb = os.path.join(a.out, "emb_h24.onnx")
        onnx.utils.extract_model(conv_path, pa, [in_name], [tname])
        onnx.utils.extract_model(conv_path, pb0, [tname], [gm.graph.output[0].name])
        hm = onnx.load(pb0)                      # ganti nama tensor masukan yang berisi ':' dan '/' jadi nama sederhana
        for n in hm.graph.node:
            for i, x in enumerate(n.input):
                if x == tname:
                    n.input[i] = "mid_in"
        hm.graph.input[0].name = "mid_in"
        onnx.save(hm, pb)
        s1 = ort.InferenceSession(pa, providers=P); s2 = ort.InferenceSession(pb, providers=P)
        i1 = s1.get_inputs()[0].name
        mids = [s1.run(None, {i1: w.reshape(shape)})[0].astype(np.float32) for w in wins]
        worst = 0.0
        for w, m in zip(wins[:6], mids[:6]):
            y1 = emb.run(None, {ei.name: w.reshape(ref_shape)})[0].reshape(-1)
            y2 = s2.run(None, {"mid_in": m})[0].reshape(-1)
            worst = max(worst, float(np.abs(y1 - y2).max()))
        h24.append("model H24 (masukan %s): selisih maks vs asli = %.3g" % (list(mids[0].shape), worst))
        cd3 = os.path.join(a.out, "calib_h24"); os.makedirs(cd3, exist_ok=True)
        lst3 = []
        for i, m in enumerate(mids[: len(cal)]):
            p = os.path.abspath(os.path.join(cd3, "m%04d.npy" % i)); np.save(p, m); lst3.append(p)
        ds3 = os.path.join(cd3, "dataset.txt"); open(ds3, "w").write("\n".join(lst3) + "\n")
        rh = RKNN(verbose=False)
        rh.config(target_platform="rv1103")
        if rh.load_onnx(model=pb, inputs=["mid_in"], input_size_list=[list(mids[0].shape)]) != 0:
            raise RuntimeError("load_onnx H24 gagal")
        if rh.build(do_quantization=True, dataset=ds3) != 0:
            raise RuntimeError("build H24 gagal")
        oph = os.path.join(a.out, "nyxww_emb_H24.rknn")
        if rh.export_rknn(oph) != 0:
            raise RuntimeError("export H24 gagal")
        h24.append("nyxww_emb_H24.rknn: %d byte" % os.path.getsize(oph))
        try:
            if rh.init_runtime() != 0:
                raise RuntimeError("init_runtime gagal")
            cs = []
            for w, m in zip(wins[len(cal):][:30] or wins[:30], mids[len(cal):][:30] or mids[:30]):
                ref = emb.run(None, {ei.name: w.reshape(ref_shape)})[0].reshape(-1)
                got = np.array(rh.inference(inputs=[m], data_format=["nchw"])[0]).reshape(-1)
                cs.append(float(np.dot(ref, got) / (np.linalg.norm(ref) * np.linalg.norm(got) + 1e-9)))
            h24.append("H24 simulator vs FP32: rata-rata %.4f terburuk %.4f" % (np.mean(cs), np.min(cs)))
        except Exception as ex:
            h24.append("H24 cek simulator dilewati: %s" % str(ex).strip().splitlines()[-1][:120])
        rh.release()
        # ---- NYXWW_CUT_CI: bagi dua graf H24: tiap potongan = model RKNN dengan keluaran di tengah graf; semua dikemas ke nyxww_cuts.bin ----
        try:
            import struct
            gb = onnx.load(pb)
            nodes = list(gb.graph.node)
            packs, cl = [], []
            for idx in (0, 1, 2, 5, 6, 9, 12, 15, 18, 19, 32, 45, 58):
                if idx >= len(nodes) - 1:
                    continue
                nm = ("c%02d_%s" % (idx, nodes[idx].op_type))[:23]
                try:
                    pk = os.path.join(a.out, "cut_%02d.onnx" % idx)
                    onnx.utils.extract_model(pb, pk, ["mid_in"], [nodes[idx].output[0]])
                    rk = RKNN(verbose=False)
                    rk.config(target_platform="rv1103")
                    if rk.load_onnx(model=pk, inputs=["mid_in"], input_size_list=[list(mids[0].shape)]) != 0:
                        raise RuntimeError("load_onnx gagal")
                    if rk.build(do_quantization=True, dataset=ds3) != 0:
                        raise RuntimeError("build gagal")
                    pr = os.path.join(a.out, "cut_%02d.rknn" % idx)
                    if rk.export_rknn(pr) != 0:
                        raise RuntimeError("export gagal")
                    packs.append((nm, open(pr, "rb").read()))
                    msg = "%s: %d byte" % (nm, os.path.getsize(pr))
                    try:
                        if rk.init_runtime() != 0:
                            raise RuntimeError("init_runtime gagal")
                        se = ort.InferenceSession(pk, providers=P)
                        cs, dif = [], 0.0
                        o0 = None
                        for m in mids[len(cal):][:6] or mids[:6]:
                            ref = se.run(None, {"mid_in": m})[0].reshape(-1)
                            got = np.array(rk.inference(inputs=[m], data_format=["nchw"])[0]).reshape(-1)
                            cs.append(float(np.dot(ref, got) / (np.linalg.norm(ref) * np.linalg.norm(got) + 1e-9)))
                            if o0 is not None:
                                dif = max(dif, float(np.abs(got - o0).max()))
                            o0 = got
                        msg += ", simulator vs FP32 rata-rata %.4f, keluaran simulator berubah antar masukan: %s" % (np.mean(cs), "ya" if dif > 0 else "TIDAK")
                    except Exception as ex:
                        msg += ", cek simulator dilewati: %s" % str(ex).strip().splitlines()[-1][:100]
                    rk.release()
                except Exception as ex:
                    msg = "%s GAGAL: %s" % (nm, str(ex).strip().splitlines()[-1][:120] if str(ex).strip() else ex.__class__.__name__)
                print(msg)
                cl.append(msg)
            with open(os.path.join(a.out, "nyxww_cuts.bin"), "wb") as fo:
                fo.write(b"NCUT" + struct.pack("<I", len(packs)))
                for nm, data in packs:
                    fo.write(nm.encode().ljust(24, b"\0")[:24] + struct.pack("<I", len(data)) + data)
            open(os.path.join(a.out, "nyxww_cuts.txt"), "w").write("\n".join(cl) + "\n")
        except Exception as ex:
            open(os.path.join(a.out, "nyxww_cuts.txt"), "w").write("potongan GAGAL: %s\n" % ex)
            print("potongan GAGAL:", ex)
        # ---- NYXWW_MAXFIX_CI: node Max (konstanta -0.4) mati di NPU -> ganti dengan padanan lain; 3 model per varian (k_ potongan, v_ H24, f_ penuh 1 kanal) ----
        try:
            import struct
            fl, fpacks = [], []
            rs_t = [m for m in (mids[len(cal):][:8] or mids[:8])]
            ws_t = [x for x in (wins[len(cal):][:8] or wins[:8])]

            def bld(pth, inname, shp, dset, tag):
                rk = RKNN(verbose=False)
                rk.config(target_platform="rv1103")
                if rk.load_onnx(model=pth, inputs=[inname], input_size_list=[shp]) != 0:
                    raise RuntimeError("load_onnx gagal")
                if rk.build(do_quantization=True, dataset=dset) != 0:
                    raise RuntimeError("build gagal")
                pr = os.path.join(a.out, "fx_%s.rknn" % tag)
                if rk.export_rknn(pr) != 0:
                    raise RuntimeError("export gagal")
                return rk, open(pr, "rb").read()

            def sim(rk, ins, refs):
                if rk.init_runtime() != 0:
                    raise RuntimeError("init_runtime gagal")
                cs = []
                for x0, rf in zip(ins, refs):
                    got = np.array(rk.inference(inputs=[x0], data_format=["nchw"])[0]).reshape(-1)
                    cs.append(float(np.dot(rf, got) / (np.linalg.norm(rf) * np.linalg.norm(got) + 1e-9)))
                return float(np.mean(cs))

            refs_full = [emb.run(None, {ei.name: x0.reshape(ref_shape)})[0].reshape(-1) for x0 in ws_t]
            for mode in ("CLIP", "CLIPM", "RELU", "PERCH", "NOMAX"):
                tg = mode.lower()
                # f_: model penuh 1 kanal, semua di NPU
                try:
                    pf = os.path.join(a.out, "fx_%s.onnx" % tg)
                    n_, _ = rewrite_max(conv_path, pf, mode)
                    sf = ort.InferenceSession(pf, providers=P)
                    dif = max(float(np.abs(emb.run(None, {ei.name: x0.reshape(ref_shape)})[0].reshape(-1) - sf.run(None, {sf.get_inputs()[0].name: x0.reshape(shape)})[0].reshape(-1)).max()) for x0 in ws_t[:4])
                    rk, data = bld(pf, in_name, shape, ds, "f_" + tg)
                    fpacks.append(("f_" + tg, data))
                    msg = "f_%s: %d node Max diganti, selisih ONNX vs asli %.3g, %d byte" % (tg, n_, dif, len(data))
                    try:
                        msg += ", simulator vs FP32 %.4f" % sim(rk, [x0.reshape(shape) for x0 in ws_t], refs_full)
                    except Exception as ex:
                        msg += ", cek simulator dilewati: %s" % str(ex).strip().splitlines()[-1][:80]
                    rk.release()
                except Exception as ex:
                    msg = "f_%s GAGAL: %s" % (tg, str(ex).strip().splitlines()[-1][:120] if str(ex).strip() else ex.__class__.__name__)
                print(msg)
                fl.append(msg)
                # v_ + k_: H24 (layer 1 di CPU) dan potongan sampai Max pertama
                try:
                    ph = os.path.join(a.out, "hx_%s.onnx" % tg)
                    n_, first = rewrite_max(pb, ph, mode)
                    sh = ort.InferenceSession(ph, providers=P)
                    s0 = ort.InferenceSession(pb, providers=P)
                    dif = max(float(np.abs(s0.run(None, {"mid_in": m0})[0].reshape(-1) - sh.run(None, {"mid_in": m0})[0].reshape(-1)).max()) for m0 in rs_t[:4])
                    rk, data = bld(ph, "mid_in", list(mids[0].shape), ds3, "v_" + tg)
                    fpacks.append(("v_" + tg, data))
                    msg = "v_%s: %d node Max diganti, selisih ONNX vs H24 asli %.3g, %d byte" % (tg, n_, dif, len(data))
                    try:
                        msg += ", simulator vs FP32 %.4f" % sim(rk, rs_t, refs_full)
                    except Exception as ex:
                        msg += ", cek simulator dilewati: %s" % str(ex).strip().splitlines()[-1][:80]
                    rk.release()
                    pk = os.path.join(a.out, "hxk_%s.onnx" % tg)
                    onnx.utils.extract_model(ph, pk, ["mid_in"], [first])
                    rk, data = bld(pk, "mid_in", list(mids[0].shape), ds3, "k_" + tg)
                    fpacks.append(("k_" + tg, data))
                    msg += " | k_%s: %d byte" % (tg, len(data))
                    rk.release()
                except Exception as ex:
                    msg = "v_/k_%s GAGAL: %s" % (tg, str(ex).strip().splitlines()[-1][:120] if str(ex).strip() else ex.__class__.__name__)
                print(msg)
                fl.append(msg)
            with open(os.path.join(a.out, "nyxww_fix.bin"), "wb") as fo:
                fo.write(b"NCUT" + struct.pack("<I", len(fpacks)))
                for nm, data in fpacks:
                    fo.write(nm.encode().ljust(24, b"\0")[:24] + struct.pack("<I", len(data)) + data)
            open(os.path.join(a.out, "nyxww_fix.txt"), "w").write("\n".join(fl) + "\n")
            # NYXWW_PERM_CI: model permanen = H24 + Max->Clip (terbukti di board: cos 0.99, tata letak L2); di perangkat dipasang sebagai nyxww_emb.rknn
            hc = dict(fpacks).get("v_clip")
            if hc:
                open(os.path.join(a.out, "nyxww_emb_h24c.rknn"), "wb").write(hc)
        except Exception as ex:
            open(os.path.join(a.out, "nyxww_fix.txt"), "w").write("varian Max GAGAL: %s\n" % ex)
            print("varian Max GAGAL:", ex)
    except Exception as ex:
        h24.append("H24 GAGAL: %s" % (str(ex).strip().splitlines()[-1][:160] if str(ex).strip() else ex.__class__.__name__))
    print("\n".join(h24))
    open(os.path.join(a.out, "nyxww_emb_h24.txt"), "w").write("\n".join(h24) + "\n")


if __name__ == "__main__":
    main()

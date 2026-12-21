#!/usr/bin/env python3
# tools/gen_ui3d.py -- UI3D_V1
# Ikon Fluent Emoji 3D (MIT (c) Microsoft Corporation) utk Control Center + chip Setting
# -> firmware/phone/icons_ui3d.h  (48x48, palet 256 warna RGB565 + alpha 4-bit; format SAMA dgn ic3d di icons_data.h)
# Jalankan dari ROOT repo:  python3 tools/gen_ui3d.py            (butuh internet + python3-pil)
#                           python3 tools/gen_ui3d.py --offline  (pakai cache tools/ui3d_cache)
import os, sys, io, urllib.request, urllib.parse
from PIL import Image
N = 48
OUT = os.path.join("firmware", "phone", "icons_ui3d.h")
CACHE = os.path.join("tools", "ui3d_cache")
BASE = "https://raw.githubusercontent.com/microsoft/fluentui-emoji/main/assets/%s/3D/%s_3d.png"
OFFLINE = "--offline" in sys.argv

# kode UIC_* (iconpack_core.h) -> nama folder Fluent Emoji (kandidat dicoba berurutan)
MAP = [
 (0x80, ["Antenna bars"]),            # UIC_WIFI_HI
 (0x81, ["Antenna bars"]),            # UIC_WIFI_MID
 (0x82, ["Antenna bars"]),            # UIC_WIFI_LO
 (0x83, ["Antenna bars"]),            # UIC_WIFI_OFF (dibuat redup oleh pemanggil)
 (0x84, ["Airplane"]),                # UIC_AIRPLANE
 (0x85, ["Crescent moon"]),           # UIC_MOON (DND)
 (0x86, ["Artist palette"]),          # UIC_PALETTE
 (0x87, ["Mobile phone with arrow"]), # UIC_ROTATE
 (0x88, ["Vibration mode"]),          # UIC_SHAKE
 (0x89, ["Locked"]),                  # UIC_LOCK
 (0x8A, ["Light bulb"]),              # UIC_BULB
 (0x8B, ["Bell"]),                    # UIC_BELL
 (0x8C, ["Bell with slash"]),         # UIC_BELL_OFF
 (0x8D, ["Headphone"]),               # UIC_BT
 (0x8E, ["Camera with flash"]),       # UIC_CAPTURE
 (0x8F, ["Battery"]),                 # UIC_BATSAVE
 (0xA5, ["Sun"]),                     # UIC_SUN
 (0xA6, ["Input latin letters", "Input latin lowercase"]),  # UIC_TEXT
 (0xA7, ["Globe with meridians"]),    # UIC_GLOBE
 (0xA8, ["Puzzle piece"]),            # UIC_GRID
 (0xA9, ["Framed picture"]),          # UIC_IMAGE
 (0xAA, ["High voltage"]),            # UIC_BOLT
 (0xAB, ["Bullseye"]),              # UIC_CROSSHAIR
 (0xAC, ["Round pushpin"]),  # UIC_TAP
 (0xAD, ["Cloud"]),                   # UIC_CLOUD_UP
 (0xAE, ["Keyboard"]),                # UIC_KEYBOARD
 (0xAF, ["Level slider"]),           # UIC_ARROWS_UD
 (0xB0, ["Bar chart"]),               # UIC_CHART
 (0xB1, ["Information"]),             # UIC_INFO
 (0xB2, ["Wastebasket"]),             # UIC_TRASH
 (0xB3, ["Hammer and wrench"]),       # UIC_CODE
 (0xB4, ["Electric plug"]),           # UIC_POWER
]

def fname(n): return n.lower().replace(" ", "_").replace("-", "_")
def fetch(name):
    os.makedirs(CACHE, exist_ok=True)
    p = os.path.join(CACHE, fname(name) + ".png")
    if os.path.exists(p): return open(p, "rb").read()
    if OFFLINE: return None
    u = BASE % (urllib.parse.quote(name), fname(name))
    try:
        d = urllib.request.urlopen(u, timeout=30).read()
    except Exception:
        return None
    if d[:4] != b"\x89PNG": return None
    open(p, "wb").write(d); return d

def convert(png):
    im = Image.open(io.BytesIO(png)).convert("RGBA")
    px = im.load(); w, h = im.size
    pm = Image.new("RGBA", im.size)                      # premultiply -> tepi tidak berhalo saat diperkecil
    q = pm.load()
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            q[x, y] = (r * a // 255, g * a // 255, b * a // 255, a)
    sm = pm.resize((N, N), Image.LANCZOS); s = sm.load()
    rgb = Image.new("RGB", (N, N)); rp = rgb.load(); a4 = []
    vis = []
    for y in range(N):
        for x in range(N):
            r, g, b, a = s[x, y]
            if a > 0:
                r, g, b = min(255, r * 255 // a), min(255, g * 255 // a), min(255, b * 255 // a)
                vis.append((r, g, b))
            a4.append(min(15, (a * 15 + 127) // 255))
    mean = tuple(sum(c[i] for c in vis) // len(vis) for i in range(3)) if vis else (0, 0, 0)
    for y in range(N):
        for x in range(N):
            r, g, b, a = s[x, y]
            if a > 0: rp[x, y] = (min(255, r * 255 // a), min(255, g * 255 // a), min(255, b * 255 // a))
            else: rp[x, y] = mean
    qi = rgb.quantize(colors=255, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = qi.getpalette()[:765]
    pal += [0] * (765 - len(pal))
    p565 = []
    for i in range(255):
        r, g, b = pal[i*3:i*3+3]
        p565.append(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3))
    p565.append(0)
    idx = list(qi.tobytes())
    for j in range(N * N):
        if a4[j] == 0: idx[j] = 255
    al = bytes(((a4[2*j] << 4) | a4[2*j+1]) for j in range(N * N // 2))   # nibble tinggi dulu (sama dgn ic3d)
    return p565, idx, al

def main():
    uniq = {}; order = []; entries = []
    for code, cands in MAP:
        key = None
        for c in cands:
            if c in uniq: key = c; break
            d = fetch(c)
            if d: uniq[c] = convert(d); order.append(c); key = c; break
        if key is None: print("LEWAT 0x%02X: %s" % (code, cands)); continue
        entries.append((code, key))
    L = ["// icons_ui3d.h -- DIHASILKAN oleh tools/gen_ui3d.py (Fluent Emoji 3D, MIT (c) Microsoft Corporation). Jangan diedit tangan.",
         "// UI3D_V1: ikon 3D utk Control Center + chip Setting. 48x48, palet 256 warna RGB565 (indeks 255 = transparan) + alpha 4-bit.",
         "struct Ui3dDef { uint8_t code; const uint16_t* p; const uint8_t* i; const uint8_t* a; };"]
    for n, name in enumerate(order):
        p, i, a = uniq[name]
        L.append("// %s" % name)
        L.append("static const uint16_t u3p%d[256] PROGMEM = {%s};" % (n, ",".join("0x%04X" % v for v in p)))
        L.append("static const uint8_t u3i%d[%d] PROGMEM = {%s};" % (n, N*N, ",".join(str(v) for v in i)))
        L.append("static const uint8_t u3a%d[%d] PROGMEM = {%s};" % (n, N*N//2, ",".join(str(v) for v in a)))
    L.append("static const Ui3dDef ui3dTbl[] = {")
    for code, name in entries:
        n = order.index(name); L.append("  { 0x%02X, u3p%d, u3i%d, u3a%d }, // %s" % (code, n, n, n, name))
    L.append("};"); L.append("#define UI3D_COUNT %d" % len(entries))
    open(OUT, "w", encoding="utf-8", newline="\n").write("\n".join(L) + "\n")
    print("OK: %d ikon unik, %d entri -> %s (%d byte)" % (len(order), len(entries), OUT, os.path.getsize(OUT)))
main()

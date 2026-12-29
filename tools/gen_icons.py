#!/usr/bin/env python3
# tools/gen_icons.py -- NYX_ICONS_V1
# Ambil ikon Phosphor (MIT) -> mask alpha 4-bit 32x32 -> firmware/phone/icons_data.h
#
# Jalankan dari ROOT repo (Termux):
#   pkg install python python-pillow librsvg
#   python3 tools/gen_icons.py
#
# Opsi:
#   --weight bold|fill|regular|light|thin   bobot bawaan (default bold)
#   --size 32                               sisi mask (default 32; 24 hemat flash, 40 lebih tajam)
#   --offline                               pakai cache tools/icons_cache saja (tanpa internet)
#
# Ikon yg gagal diunduh/dirender dilewati: ikon lama gambar-tangan tetap dipakai untuk simbol itu.
import os, sys, io, shutil, subprocess, argparse, urllib.request
from PIL import Image

VER  = "2.1.1"
BASE = "https://cdn.jsdelivr.net/npm/@phosphor-icons/core@%s/assets/%s/%s.svg"
OUT  = os.path.join("firmware", "phone", "icons_data.h")
CACHE = os.path.join("tools", "icons_cache")

# sym (huruf di apps[]) -> (bobot atau None=bawaan, [nama Phosphor, urut dicoba])
# Sengaja TIDAK dipetakan: 'Y' 'W' 'L' 'I' '!' -- dipakai juga sbg glyph feedback/Dynamic Island.
# (DOOM, Wallpaper, Pomodoro dipindah ke sym baru 'j' 'f' 'l' lewat apply_icons_fix.py.)
MAP = {
 'J': (None,   ["clock"]),
 '+': (None,   ["calculator"]),
 '3': (None,   ["cube"]),
 '@': (None,   ["gear-six", "gear"]),
 'N': (None,   ["note-pencil", "notepad"]),
 'C': (None,   ["paint-brush", "paint-brush-broad"]),
 'A': (None,   ["chat-circle-dots", "chat-circle"]),
 'F': (None,   ["folder"]),
 'M': (None,   ["film-strip", "film-reel"]),
 'U': (None,   ["download-simple", "arrow-circle-down"]),
 'B': (None,   ["battery-high", "battery-full"]),
 'S': (None,   ["worm", "snake", "wave-sine"]),
 'V': (None,   ["bird"]),
 '2': (None,   ["number-square-two", "squares-four"]),
 'X': (None,   ["hash-straight", "hash", "x"]),
 'K': (None,   ["wall", "bricks"]),
 'Q': (None,   ["question"]),
 'O': (None,   ["planet", "moon-stars"]),
 'E': (None,   ["globe-hemisphere-east", "globe"]),
 'G': (None,   ["images", "image"]),
 'Z': ("fill", ["ghost"]),
 'P': (None,   ["lightbulb"]),
 'R': ("fill", ["fire"]),
 '#': (None,   ["squares-four"]),
 'H': (None,   ["cpu"]),
 '*': (None,   ["planet", "star"]),
 'D': (None,   ["game-controller"]),
 'y': (None,   ["monitor-play", "cube"]),
 'T': ("fill", ["trophy"]),
 'w': (None,   ["waveform"]),
 'm': (None,   ["music-notes"]),
 't': (None,   ["timer", "stopwatch"]),
 'v': (None,   ["microphone"]),
 'g': (None,   ["image-square", "image"]),
 'k': (None,   ["camera"]),
 'h': ("fill", ["sparkle", "robot"]),
 'u': (None,   ["wifi-high"]),
 's': (None,   ["satellite", "orbit", "rocket", "shooting-star"]),
 'e': (None,   ["pulse", "activity"]),
 'a': ("fill", ["airplane-tilt"]),
 'x': (None,   ["cloud-sun"]),
 'b': (None,   ["book-open"]),
 'p': ("fill", ["phone"]),
 'q': (None,   ["castle-turret", "crown-simple"]),
 'c': (None,   ["chat-circle"]),
 'r': (None,   ["broadcast", "wifi-high"]),
 'z': (None,   ["cloud-arrow-up", "floppy-disk"]),
 'n': (None,   ["package"]),
 'd': (None,   ["code"]),
 'i': (None,   ["info"]),
 'o': (None,   ["user"]),
 '~': (None,   ["map-trifold"]),
 '^': (None,   ["compass"]),
 '?': (None,   ["books"]),
 '&': (None,   ["shovel"]),
 '=': (None,   ["cube-transparent"]),
 ';': (None,   ["file-pdf"]),
 # sym baru (dipasang apply_icons_fix.py): app yg dulu berbagi simbol dgn glyph feedback / Dynamic Island
 'j': ("fill", ["skull"]),                          # DOOM  (dulu '!')
 'f': (None,   ["mountains", "image"]),             # Wallpaper (dulu 'W')
 'l': (None,   ["hourglass-medium", "hourglass"]),  # Pomodoro (dulu 'T' = trofi)
 '$': (None,   ["terminal-window", "terminal"]),   # Terminal Luckfox
 '%': ("fill", ["leaf"]),                          # PROFILE_SWITCH_V1: ikon boot profil hemat-ram
}

# TABLER_V1: ikon bawaan = Tabler (MIT). Nama Phosphor di MAP hanya dipakai utk bobot "fill".
TABLER_VER = "3.56.0"
TABLER = dict((l[0], l[2:]) for l in (
 "~=map-2 ^=compass ?=books &=shovel ==cube-3d-sphere ;=file-type-pdf J=clock +=calculator 3=cube @=settings N=notes C=brush "
 "A=message-dots F=folder M=movie U=download B=battery-4 S=bug V=feather 2=number-2 X=hash K=wall Q=question-mark O=planet "
 "E=world G=photo Z=ghost P=bulb R=flame #=layout-grid H=cpu *=star D=device-gamepad-2 y=device-tv T=trophy w=wave-sine "
 "m=music t=stopwatch v=microphone g=photo k=camera h=sparkles u=wifi s=satellite e=activity a=plane x=cloud b=book p=phone "
 "q=chess c=message-circle r=antenna-bars-5 z=cloud-upload n=package d=code i=info-circle o=user j=skull f=mountain "
 "l=hourglass $=terminal-2 %=leaf").split())

def fetch_tabler(sym, w, offline):
    os.makedirs(CACHE, exist_ok=True)
    name = TABLER.get(sym)
    if not name: return None, None
    for kind in (["filled", "outline"] if w == "fill" else ["outline"]):
        cp = os.path.join(CACHE, "tabler-%s-%s.svg" % (name, kind))
        if not os.path.exists(cp):
            if offline: continue
            try:
                url = "https://cdn.jsdelivr.net/npm/@tabler/icons@%s/icons/%s/%s.svg" % (TABLER_VER, kind, name)
                with urllib.request.urlopen(url, timeout=20) as r: b = r.read()
                open(cp, "wb").write(b)
            except Exception:
                continue
        return open(cp, "rb").read().replace(b'stroke-width="2"', b'stroke-width="2.25"'), name
    return None, None

def svg_url(name, w):
    fn = name if w == "regular" else "%s-%s" % (name, w)
    return BASE % (VER, w, fn)

def fetch(name, w, offline):
    os.makedirs(CACHE, exist_ok=True)
    cp = os.path.join(CACHE, "%s-%s.svg" % (name, w))
    if os.path.exists(cp):
        return open(cp, "rb").read()
    if offline:
        return None
    try:
        with urllib.request.urlopen(svg_url(name, w), timeout=20) as r:
            b = r.read()
        open(cp, "wb").write(b)
        return b
    except Exception:
        return None

def raster(svg, px):
    svg = svg.replace(b"currentColor", b"#000000")
    if shutil.which("rsvg-convert"):
        p = subprocess.run(["rsvg-convert", "-w", str(px), "-h", str(px), "-f", "png"],
                           input=svg, capture_output=True)
        if p.returncode == 0:
            return Image.open(io.BytesIO(p.stdout)).convert("RGBA")
    try:
        import cairosvg
        return Image.open(io.BytesIO(cairosvg.svg2png(bytestring=svg, output_width=px, output_height=px))).convert("RGBA")
    except Exception:
        pass
    for exe in ("magick", "convert"):
        if shutil.which(exe):
            p = subprocess.run([exe, "-background", "none", "-density", "384", "svg:-", "-resize", "%dx%d" % (px, px), "png:-"],
                               input=svg, capture_output=True)
            if p.returncode == 0 and p.stdout:
                return Image.open(io.BytesIO(p.stdout)).convert("RGBA")
    sys.exit("GAGAL: tidak ada perender SVG. Jalankan: pkg install librsvg")

def mask4(svg, n):
    big = raster(svg, n * 4)                       # render 4x lalu rata-rata area -> tepi halus
    a = big.getchannel("A").resize((n, n), Image.BOX)
    px = list(a.tobytes())
    q = [min(15, (v * 15 + 127) // 255) for v in px]
    if len(q) % 2: q.append(0)
    return bytes((q[i] << 4) | q[i + 1] for i in range(0, len(q), 2))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--weight", default="bold")
    ap.add_argument("--size", type=int, default=32)
    ap.add_argument("--offline", action="store_true")
    a = ap.parse_args()
    if not os.path.isdir(os.path.join("firmware", "phone")):
        sys.exit("GAGAL: jalankan dari root repo.")
    n = a.size
    if n % 2: sys.exit("GAGAL: --size harus genap.")
    rows, ok, miss = [], [], []
    for sym, (wt, names) in MAP.items():
        w = wt or a.weight
        svg, used = fetch_tabler(sym, w, a.offline)
        if not svg:
            miss.append("%s (%s)" % (sym, "/".join(names))); continue
        rows.append((sym, mask4(svg, n))); ok.append("%s=%s" % (sym, used))
    L = ["// icons_data.h -- DIHASILKAN oleh tools/gen_icons.py (Tabler Icons %s, MIT (c) Pawel Kuna). Jangan diedit tangan." % TABLER_VER,
         "// NYX_ICONS_V1: mask alpha 4-bit %dx%d, 2 piksel per byte (nibble tinggi dulu)." % (n, n),
         "#pragma once", "#include <Arduino.h>",
         "#define NYX_IC_N %d" % n,
         "struct NyxIconDef { char sym; const uint8_t* m; };"]
    for sym, b in rows:
        nm = "nyxic_%02x" % ord(sym)
        body = ",".join("0x%02X" % v for v in b)
        L.append("static const uint8_t %s[%d] PROGMEM = {%s};" % (nm, len(b), body))
    L.append("static const NyxIconDef nyxIconTbl[] = {")
    for sym, _ in rows:
        L.append("  { '%s', nyxic_%02x }," % ("\\\\" if sym == "\\" else ("\\'" if sym == "'" else sym), ord(sym)))
    L.append("};")
    L.append("#define NYX_ICON_COUNT %d" % len(rows))
    open(OUT, "w", encoding="utf-8", newline="\n").write("\n".join(L) + "\n")
    tot = sum(len(b) for _, b in rows)
    print("OK   %d ikon -> %s  (+%.1f KB flash)" % (len(rows), OUT, tot / 1024.0))
    if miss: print("LEWAT (pakai ikon lama):", ", ".join(miss))

if __name__ == "__main__":
    main()

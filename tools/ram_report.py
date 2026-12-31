#!/usr/bin/env python3
"""RAM_REPORT_V2: laporan RAM statis yang rinci dari file .map + nm + source sketch.
Pakai: ram_report.py <file.map> [top_n] [path_nm] [file.elf] [folder_sketch]. Hanya membaca."""
import re, sys, os, glob, collections, subprocess
arg = sys.argv[1:] + [""] * 5
mp, top, nm, elf, src = arg[0], int(arg[1] or 150), arg[2], arg[3], arg[4]
L = open(mp, errors="ignore").read().splitlines()
hdr = re.compile(r'^ (\.\S+)\s*(?:(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s*(.*))?$')
cont = re.compile(r'^\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s*(.*)$')

def region(a, name):
    if 0x3fc80000 <= a < 0x3fd00000 and re.search(r'\.(bss|data|noinit|dram)', name): return "DRAM internal"
    if 0x40370000 <= a < 0x403e0000: return "IRAM internal"
    if 0x3c000000 <= a < 0x3e000000: return "PSRAM (.ext_ram)" if "ext_ram" in name else "Flash data (rodata)"
    if 0x42000000 <= a < 0x44000000: return "Flash kode"
    return None

rows = []; i = 0; start = next((k for k, l in enumerate(L) if l.startswith("Linker script and memory map")), 0)
i = start
while i < len(L):
    m = hdr.match(L[i]); i += 1
    if not m: continue
    name, a, s, o = m.groups()
    if a is None:
        if i >= len(L): break
        c = cont.match(L[i])
        if not c: continue
        a, s, o = c.groups(); i += 1
    a, s = int(a, 16), int(s, 16); r = region(a, name)
    if not s or not r: continue
    o = (o or "").strip(); lib = re.search(r'([\w.+-]+\.a)\((.*?)\)', o)
    rows.append((r, s, name, lib.group(1) if lib else "-", lib.group(2) if lib else o.split('/')[-1]))

def table(title, counter, n=None):
    print(f"\n== {title} ==")
    for k, v in counter.most_common(n): print(f"{v:>8} B  {k}")

def group(rs, key):
    c = collections.Counter()
    for x in rs: c[key(x)] += x[1]
    return c

print("# RINGKASAN PER WILAYAH MEMORI")
for r, v in group(rows, lambda x: x[0]).most_common(): print(f"{v:>9} B  {v/1024:8.1f} KB  {r}")
dram = [x for x in rows if x[0] == "DRAM internal"]
table("DRAM internal per jenis section", group(dram, lambda x: "." + x[2].split(".")[1]))
table("DRAM internal per library", group(dram, lambda x: x[3]))
table(f"DRAM internal per file objek (top {top})", group(dram, lambda x: f"{x[4]}  [{x[3]}]"), top)
table(f"IRAM internal per library (top {top})", group([x for x in rows if x[0] == "IRAM internal"], lambda x: x[3]), top)

syms = []
if nm and elf and os.path.exists(elf):
    out = subprocess.run([nm, "-C", "-l", "-S", "-t", "d", elf], capture_output=True, text=True, errors="ignore").stdout
    for l in out.splitlines():
        head, _, loc = l.partition("\t")
        p = head.split(None, 3)
        if len(p) == 4 and p[2] in "bBdD": syms.append((int(p[1]), int(p[0]), p[3], os.path.basename(loc)))
for judul, lo, hi in (("DRAM internal", 0x3fc80000, 0x3fd00000), ("PSRAM / eksternal", 0x3c000000, 0x3e000000)):
    s = sorted((x for x in syms if lo <= x[1] < hi), reverse=True)
    if not s: continue
    c = collections.Counter()
    for x in s: c[x[3].rsplit(":", 1)[0] or "(tanpa info baris)"] += x[0]
    table(f"{judul}: total simbol per file source", c)
    print(f"\n== {judul}: {min(top, len(s))} simbol terbesar (dari {len(s)}) ==")
    for size, _, n, loc in s[:top]: print(f"{size:>8} B  {n[:80]}  <- {loc or '?'}")

if src:
    print("\n== Task FreeRTOS di sketch (stack dipakai saat HP jalan, tidak terhitung di atas) ==")
    pat = re.compile(r'(xTaskCreate\w*|createTaskPsramStack\w*)\s*\(\s*(\w+)\s*,\s*"([^"]+)"\s*,\s*([^,]+),')
    for f in sorted(glob.glob(os.path.join(src, "*.ino")) + glob.glob(os.path.join(src, "*.h"))):
        for n, l in enumerate(open(f, errors="ignore"), 1):
            m = pat.search(l.split("//")[0])
            if m:
                jenis = "PSRAM" if "Psram" in m[1] else "internal/cek kode" if "Static" in m[1] else "internal"
                print(f"{m[4].strip():>18}  {m[3]:<14} {jenis:<18} {os.path.basename(f)}:{n}")

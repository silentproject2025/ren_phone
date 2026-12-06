#!/usr/bin/env python3
# apply_iconpacks_more.py -- ICONPACK_MORE_V1  (target: tools/gen_iconpacks.py, docs/third-party-icons.md, CHANGELOG.md)
# Menambah dua pack Phosphor ke tab "Icons" app Theme: Phosphor Light dan Phosphor Regular (sebelumnya Bold, Fill, Thin).
# Memakai tabel nama Phosphor yang sudah ada, jadi cakupan ikonnya sama dengan Fill/Thin. Firmware TIDAK diubah:
# batas ICP_MAX_PACKS = 12, dan sekarang ada 8 pack -> 10. Pack baru muncul setelah workflow "Build Icon Packs" menerbitkan rilis "iconpacks".
# Jalankan dari root repo:  python3 apply_iconpacks_more.py
import os, sys
GEN = os.path.join("tools", "gen_iconpacks.py")
DOC = os.path.join("docs", "third-party-icons.md")
CL = "CHANGELOG.md"
for p in (GEN, DOC, CL):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
def rd(p): return open(p, encoding="utf-8", newline="").read()
g, d, cl = rd(GEN), rd(DOC), rd(CL)
if "ICONPACK_MORE_V1" in g: print("sudah terpasang"); sys.exit(0)
nls = {GEN: "\r\n" if "\r\n" in g else "\n", DOC: "\r\n" if "\r\n" in d else "\n", CL: "\r\n" if "\r\n" in cl else "\n"}
g, d, cl = [t.replace("\r\n", "\n") for t in (g, d, cl)]
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)

g = sub(g, '  "phosphor-thin": ("Phosphor Thin", "thin"),\n',
           '  "phosphor-thin": ("Phosphor Thin", "thin"),\n'
           '  "phosphor-light": ("Phosphor Light", "light"),     # ICONPACK_MORE_V1\n'
           '  "phosphor-regular": ("Phosphor Regular", "regular"),   # ICONPACK_MORE_V1 (berkas tanpa akhiran bobot, ditangani gi.svg_url)\n', "PHOSPHOR")
if "Phosphor MIT (Fill, Thin;" in g:
    g = g.replace("Phosphor MIT (Fill, Thin;", "Phosphor MIT (Fill, Thin, Light, Regular;", 1)

d = sub(d, "| Phosphor Fill / Thin |", "| Phosphor Fill / Thin / Light / Regular |", "tabel lisensi")

m = "## Unreleased\n"
if m not in cl: sys.exit("GAGAL: '## Unreleased' tidak ada di CHANGELOG.md")
cl = cl.replace(m, m + "- New: two more icon packs in the Theme app *Icons* tab, **Phosphor Light** and **Phosphor Regular** (ICONPACK_MORE_V1). They reuse the existing Phosphor name table, so they cover the same app and UI icons as Fill and Thin. Firmware unchanged (the limit is 12 packs, there are now 10). The packs appear after the *Build Icon Packs* workflow publishes the `iconpacks` release. Script: `apply_iconpacks_more.py`\n", 1)
for p, t in ((GEN, g), (DOC, d), (CL, cl)):
    open(p, "w", encoding="utf-8", newline="").write(t.replace("\n", nls[p]))
print("OK: ICONPACK_MORE_V1 terpasang")

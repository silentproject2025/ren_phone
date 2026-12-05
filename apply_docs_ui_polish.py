#!/usr/bin/env python3
# apply_docs_ui_polish.py -- UIPOLISH_DOCS_V1  (hanya dokumentasi, tidak mengubah firmware)
# Target: CHANGELOG.md, README.md, docs/features/system-ui.md
#  - CHANGELOG: tujuh entri UI (LC_UI_V3, LC_LOCKOUT_V1, LC_MENU_V1, GLASS_UI_V1, PAGER_FEEL_V1, DI_SWIPE_DEFER_V1, ICONZOOM_V1)
#    ganti "Not yet compiled or tested on a device." -> "Tested on a device.", plus satu entri "Changed" utk dokumen
#  - README: tiga baris baru di tabel fitur System UI (OK), daftar apply_*.py, dan daftar "Newest additions"
#  - docs/features/system-ui.md: bagian baru "PIN pad and glass look"
# Edit README/docs bersifat lunak: kalau satu pola tidak ketemu, dilaporkan dan dilewati (tidak membatalkan yang lain).
# Jalankan dari root repo:  python3 apply_docs_ui_polish.py
import os, sys
CL = "CHANGELOG.md"; RM = "README.md"; SU = os.path.join("docs", "features", "system-ui.md")
for p in (CL, RM, SU):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
def rd(p): return open(p, encoding="utf-8", newline="").read()
cl, rm, su = rd(CL), rd(RM), rd(SU)
if "UIPOLISH_DOCS_V1" in cl: print("sudah terpasang"); sys.exit(0)
nls = {CL: "\r\n" if "\r\n" in cl else "\n", RM: "\r\n" if "\r\n" in rm else "\n", SU: "\r\n" if "\r\n" in su else "\n"}
cl, rm, su = [t.replace("\r\n", "\n") for t in (cl, rm, su)]
rep = []

# ---- CHANGELOG ----
marks = ["LC_UI_V3", "DI_SWIPE_DEFER_V1", "PAGER_FEEL_V1", "GLASS_UI_V1", "LC_LOCKOUT_V1", "LC_MENU_V1", "ICONZOOM_V1"]
olds = ["Not yet compiled or tested on a device.", "Not yet tested on a device."]; new = "Tested on a device."
out = []; hit = set()
for ln in cl.split("\n"):
    for m in marks:
        if ("(" + m + ")") in ln:
            for old in olds:
                if old in ln:
                    ln = ln.replace(old, new); hit.add(m)
    out.append(ln)
cl = "\n".join(out)
miss = [m for m in marks if m not in hit]
rep.append("CHANGELOG: %d/7 entri ditandai 'Tested on a device'%s" % (len(hit), (" (tidak ketemu: " + ", ".join(miss) + ")") if miss else ""))
um = "## Unreleased\n"
if um not in cl: sys.exit("GAGAL: '## Unreleased' tidak ada di CHANGELOG.md")
cl = cl.replace(um, um +
 "- Changed: README and docs updated for the UI polish round (docs only, no firmware change; UIPOLISH_DOCS_V1). "
 "New *PIN pad and glass look* section in `docs/features/system-ui.md`, three new rows in the README feature table, and the patch list now mentions the PIN pad, glass look and page swipe feel. "
 "All the UI changes of this round were tested on a real device: the PIN pad (LC_UI_V3, LC_LOCKOUT_V1), the lock-type menu (LC_MENU_V1), the glass look of the calculator, numeric keypad and Home page dots (GLASS_UI_V1), "
 "the landscape page swipe (PAGER_FEEL_V1, DI_SWIPE_DEFER_V1) and the zoom block that follows the icon style (ICONZOOM_V1).\n", 1)

# ---- README ----
def soft(text, o, n, label):
    c = text.count(o)
    if c != 1:
        rep.append("README/docs: SKIP '%s' (ditemukan %dx)" % (label, c)); return text
    rep.append("README/docs: OK   '%s'" % label); return text.replace(o, n)

row_anchor = "| | App Switcher carousel closes faster without a lingering card — [details](./docs/features/system-ui.md) | `OK` |\n"
rows = (row_anchor +
 "| | PIN pad and lock-type menu in a glass look: round glass keys with a thin ring, dots in a capsule that turns red and shakes on a wrong PIN, backspace icon, readable lockout countdown (for example `4:59`) — [details](./docs/features/system-ui.md#pin-pad-and-glass-look-ok) | `OK` |\n"
 "| | Landscape Home swipe tuned like a phone launcher (slightly diagonal swipes and short quick flicks turn the page), page dots that stretch with the swipe, and the Dynamic Island no longer competes with the swipe | `OK` |\n"
 "| | Calculator and numeric keypad in the same glass look; the app open/close zoom block follows the *Icon style* (black or white background) | `OK` |\n")
rm = soft(rm, row_anchor, rows, "tabel fitur")
rm = soft(rm, "weather, icons and icon style, voice picker", "weather, icons and icon style, PIN pad and glass look, page swipe feel, voice picker", "daftar apply_*.py")
rm = soft(rm, "the App Switcher, every Music addition", "the App Switcher, the PIN pad and glass look, the landscape page swipe feel, every Music addition", "Newest additions")

# ---- docs/features/system-ui.md ----
sec_anchor = "## Status bar icons, Control Center music card and Battery saver (SYSUI) `BETA`"
sec = ("## PIN pad and glass look `OK`\n\n"
"A round of UI polish for the lock PIN pad and a few screens that share its look. All of it only changes how things are drawn (or how a gesture is read); button positions, touch areas and the PIN hash/lockout logic are unchanged.\n\n"
"| Feature | Marker | What it does |\n|---|---|---|\n"
"| **PIN pad** | `LC_UI_V3` | Keys are translucent glass circles with a thin ring; a pressed key fills with the accent colour and gets a soft halo. Small letters (ABC, DEF, ...) appear under the digits when the keys are big enough (portrait). The PIN dots sit in a glass capsule (empty = small dot, entered = big dot) that turns red on a wrong PIN. *Batal* is plain text. Pattern nodes get a faint ring. |\n"
"| **Lockout screen** | `LC_LOCKOUT_V1` | The countdown reads `4:59` or `1:00:00` instead of raw seconds. While locked out the digit keys are dimmed and show no press effect. |\n"
"| **Lock-type menu** | `LC_MENU_V1` | The *Kunci Layar* menu (None / PIN / Pattern / Cancel) uses the same glass panel with a ring and pill buttons; *Cancel* is a ghost button. |\n"
"| **Calculator, numeric keypad, Home page dots** | `GLASS_UI_V1` | Calculator and keypad buttons are pills with a thin ring. The active Home page dot is a pill that stretches and follows the swipe. |\n"
"| **Landscape page swipe** | `PAGER_FEEL_V1` | A slightly diagonal swipe counts as a page swipe (vertical drags do nothing in landscape), the release speed also uses the average speed of the whole stroke so short quick swipes flip the page, and the flick threshold is 0.12 px/ms. |\n"
"| **Swipe and Dynamic Island** | `DI_SWIPE_DEFER_V1` | While a Home page is moving, the island's redraw requests are deferred and drawn once when the motion ends, so a pulsing or expanded island no longer makes the swipe stutter. The island freezes for a moment during the swipe. |\n"
"| **Zoom block and icon style** | `ICONZOOM_V1` | With *Icon style* set to black or white background, the open/close zoom block uses the same colour as the icon (same rule as `drawAppIcon()`) instead of the app's own colour. |\n\n")
su = soft(su, sec_anchor, sec + sec_anchor, "system-ui.md bagian baru")

for p, t in ((CL, cl), (RM, rm), (SU, su)):
    open(p, "w", encoding="utf-8", newline="").write(t.replace("\n", nls[p]))
print("\n".join(rep)); print("OK: UIPOLISH_DOCS_V1 terpasang")

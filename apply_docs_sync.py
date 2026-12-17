#!/usr/bin/env python3
"""DOCS_SYNC_V1: samakan README.md, CHANGELOG.md dan CHANGELOG-accretion-v3.md dengan kode sekarang.

Yang diubah:
  README.md
    * baris "Code size": dihitung ULANG dari repo (aturan sama dengan tools/count_loc.sh)
    * tabel fitur: baris PSRAM_BSS_V5 dan DOOM_LFX_ONLY_V1
    * daftar BETA, tabel dokumen, daftar batasan (DOOM di Accretion v3 hanya lewat Luckfox)
    * bagian memori: ukuran build Accretion v3 (log CI) + pembacaan HWmonitor Accretion v3
  CHANGELOG.md            : entri PSRAM_BSS_V5, HP_WARM_FAST_V1 (dan hitung ulang baris kode)
  CHANGELOG-accretion-v3.md : entri DOOM_LFX_ONLY_V1 + ukuran build

Entri fitur hanya ditulis kalau penanda patch-nya memang ada di kode (jadi tidak menulis patch yang belum dipasang).
Pakai dari root repo:
  python3 apply_docs_sync.py --check
  python3 apply_docs_sync.py
Idempoten. Kalau satu anchor tidak cocok persis 1x, TIDAK ADA berkas yang diubah.
"""
import sys, re, pathlib

CHECK = "--check" in sys.argv
root = pathlib.Path(".")
RD, CL, CL3 = root/"README.md", root/"CHANGELOG.md", root/"CHANGELOG-accretion-v3.md"
for p in (RD, CL, CL3, root/"firmware/phone", root/"firmware/cam_bt_coprocessor"):
    if not p.exists(): sys.exit(f"GAGAL: {p} tidak ada (jalankan dari root repo)")

def rd(p): return p.read_text(encoding="utf-8", errors="surrogateescape")

# ---------- hitung baris (sama dengan tools/count_loc.sh: wc -l = jumlah '\n') ----------
EXCL = {"stb_image.h","MjpegClass.h","emoji_data.h","kamus_data.h","i18n_dict.h","icons_data.h","boot_logo.h"}
ph = root/"firmware/phone"
files = sorted([f for f in list(ph.glob("*.ino"))+list(ph.glob("*.h")) if f.name not in EXCL] + list((ph/"extras").glob("*.cpp")))
main = sum(f.read_bytes().count(b"\n") for f in files)
cam  = sum(f.read_bytes().count(b"\n") for f in (root/"firmware/cam_bt_coprocessor").iterdir() if f.is_file())
fm, fc = f"{main:,}", f"{cam:,}"

# ---------- penanda patch ----------
def has(marker, *paths):
    return any(marker in rd(root/q) for q in paths if (root/q).exists())
HAS_V5   = has("PSRAM_BSS_V5", "third_party/esp_doom_core/g_game.c", "third_party/esp_doom_core/st_stuff.c")
HAS_LFX  = has("DOOM_LFX_ONLY_V1", "firmware/phone/display_conf.h")
HAS_PAGE = has("HP_WARM_FAST_V1", "firmware/phone/pager_renphone.ino")

rdt, clt, cl3t = rd(RD), rd(CL), rd(CL3)
ALREADY = "PSRAM_BSS_V5" in clt or "DOCS_SYNC_V1" in clt
if ALREADY:
    # mode tambal: versi sebelumnya sudah terpasang -> hanya tambahkan paragraf pembacaan HWmonitor yang belum ada
    if "Accretion v3 reading (HWmonitor" in rdt:
        sys.exit("sudah terpasang (DOCS_SYNC_V1): tidak ada yang perlu ditambah")
    MEM = ("**Accretion v3 reading (HWmonitor, ESP32 tab, photo from the maintainer's device).** Taken 1 minute 1 second after boot at 240 MHz with WiFi, Bluetooth and the SD icon on: "
           "internal RAM 154 of 245 KB in use (62%), largest contiguous free block 45 KB (+ 32 KB reserve), PSRAM 2,144 of 7,939 KB (28%), chip at 63.8 C, battery 57%. "
           "One reading on one unit, not a controlled before/after of `DOOM_LFX_ONLY_V1` or `PSRAM_BSS_V5`: total internal RAM (245 KB) differs from the readings above because "
           "it is another variant and profile, so compare the free amount (about 91 KB) and the largest block, not the in-use figure.\n\n")
    if rdt.count("\n\n## Hardware\n") != 1: sys.exit("GAGAL: anchor '## Hardware' README")
    if CHECK: print("OK (mode tambal): akan menambah paragraf pembacaan HWmonitor"); sys.exit(0)
    RD.write_text(rdt.replace("\n\n## Hardware\n", "\n\n" + MEM + "## Hardware\n", 1), encoding="utf-8", errors="surrogateescape")
    print("selesai (mode tambal): paragraf pembacaan HWmonitor ditambahkan ke README.md"); sys.exit(0)

edits = []   # (nama, teks_berkas_var, anchor, pengganti, mode)
def E(which, old, new): edits.append((which, old, new))

# ---------- README ----------
m = re.search(r"\| \*\*Code size\*\* \| [\d,]+ lines of main firmware", rdt)
m2 = re.search(r"\+ [\d,]+ lines of coprocessor firmware", rdt)
if not (m and m2): sys.exit("GAGAL: baris Code size README tidak ditemukan")
rdt = rdt.replace(m.group(0), f"| **Code size** | {fm} lines of main firmware", 1)
rdt = rdt.replace(m2.group(0), f"+ {fc} lines of coprocessor firmware", 1)

V4ROW_PFX = "| | [`PSRAM_BSS_V4`](./docs/psram-bss4.md)"
lines = rdt.split("\n")
idx = [i for i, l in enumerate(lines) if l.startswith(V4ROW_PFX)]
if len(idx) != 1: sys.exit(f"GAGAL: anchor baris PSRAM_BSS_V4 cocok {len(idx)}x")
new_rows = []
if HAS_V5:
    new_rows.append("| | `PSRAM_BSS_V5`: about 9 KB more of cold, zero-initialised static data (45 declarations in the sketch, 43 in the Doom core: status strings, app state, HUD and menu tables, chat buffer) moved from internal RAM to PSRAM. Hot data (render, DMA, ISR, audio, NES `ppu`/`cpu`/`apu`) stays in internal RAM | `BETA` (not tested on a device yet) |")
if HAS_LFX:
    new_rows.append("| | `DOOM_LFX_ONLY_V1` ([details](./docs/doom-lfx-only.md)): on Accretion v3 the local Doom engine is no longer built (about 22 KB less static internal RAM by `ram_report`, plus flash); DOOM there runs only through the Luckfox. Other boards still build it (`-DRP_DOOM_LOCAL=1`) | `BETA` |")
lines[idx[0]+1:idx[0]+1] = new_rows
rdt = "\n".join(lines)

BETA_ANCHOR = "Also `BETA` and new in 1.0.7: the **accent color from the wallpaper**"
if rdt.count(BETA_ANCHOR) != 1: sys.exit("GAGAL: anchor daftar BETA README")
beta_bits = []
if HAS_PAGE: beta_bits.append("the faster page warm-up of the landscape Home pager (`HP_WARM_FAST_V1`)")
if HAS_V5:   beta_bits.append("`PSRAM_BSS_V5`")
if HAS_LFX:  beta_bits.append("`DOOM_LFX_ONLY_V1` (Accretion v3 without the local Doom engine)")
if beta_bits:
    rdt = rdt.replace(BETA_ANCHOR, "Also `BETA` and unreleased: " + ", ".join(beta_bits) + "; none of them tested on a device yet. " + BETA_ANCHOR, 1)

if HAS_LFX:
    DOCROW = "| PSRAM_BSS_V4: which static RAM moved to PSRAM and what stays in internal RAM (Indonesian) | [docs/psram-bss4.md](./docs/psram-bss4.md) |\n"
    if rdt.count(DOCROW) != 1: sys.exit("GAGAL: anchor tabel dokumen README")
    rdt = rdt.replace(DOCROW, DOCROW + "| DOOM_LFX_ONLY_V1: Doom engine not built on Accretion v3 (Indonesian) | [docs/doom-lfx-only.md](./docs/doom-lfx-only.md) |\n", 1)
    LIM = "- DOOM needs a contiguous block of about 6.25 MB of PSRAM"
    if rdt.count(LIM) != 1: sys.exit("GAGAL: anchor batasan DOOM README")
    rdt = rdt.replace(LIM, "- On Accretion v3 DOOM runs only through the Luckfox (the local engine is not built, `DOOM_LFX_ONLY_V1`): if the Luckfox is off or its `doom` program or WAD is missing, the DOOM app shows a message instead of falling back to the ESP32.\n" + LIM, 1)

BUILD_PAR = ("**Build size, Accretion v3 (CI compile log).** `accretion3` high-performance variant, `app3M_fat9M_16MB` partition scheme: "
             "sketch 3,233,771 bytes (88%) of 3,670,016 bytes of program storage; global variables 92,372 bytes (28%) of 327,680 bytes of dynamic memory, "
             "leaving 235,308 bytes for local variables. These are compile-time figures from the Arduino build, not the runtime HWmonitor reading above, "
             "and they are not comparable with other variants.\n\n")
HW = "\n## Hardware\n"
if rdt.count(HW) != 1: sys.exit("GAGAL: anchor '## Hardware' README")
MEM_PAR = ("**Accretion v3 reading (HWmonitor, ESP32 tab, photo from the maintainer's device).** Taken 1 minute 1 second after boot at 240 MHz with WiFi, Bluetooth and the SD icon on: "
           "internal RAM 154 of 245 KB in use (62%), largest contiguous free block 45 KB (+ 32 KB reserve), PSRAM 2,144 of 7,939 KB (28%), chip at 63.8 C, battery 57%. "
           "One reading on one unit, not a controlled before/after of `DOOM_LFX_ONLY_V1` or `PSRAM_BSS_V5`: total internal RAM (245 KB) differs from the readings above because "
           "it is another variant and profile, so compare the free amount (about 91 KB) and the largest block, not the in-use figure.\n\n")
rdt = rdt.replace("\n\n## Hardware\n", "\n\n" + BUILD_PAR + MEM_PAR + "## Hardware\n", 1)

# ---------- CHANGELOG.md ----------
head = "## Unreleased\n\n"
if clt.count(head) != 1: sys.exit("GAGAL: anchor '## Unreleased' CHANGELOG.md")
ent = []
ent.append(f"- Changed: README code-size figures counted again (DOCS_SYNC_V1): {fm} lines of main firmware and {fc} of coprocessor firmware (same rules as `bash tools/count_loc.sh`). README and changelogs now also list `PSRAM_BSS_V5`, `DOOM_LFX_ONLY_V1` and the Accretion v3 build size. Docs only.")
if HAS_PAGE:
    ent.append("- Fixed: the first swipes of the landscape Home pager lagged until you had swiped to the last page and back (HP_WARM_FAST_V1). Page images were built lazily, far pages were warmed only after Home had been still for 250 ms and in order from page 0, so a quick sequence of swipes rendered the next page in the middle of the gesture (a render plus a 300 KB copy). Now, once the fast mode is on, the wait before warming is 60 ms and far pages are warmed nearest-first (right, then left). Not yet tested on a device; if it still lags, look for `slot halaman N gagal (PSRAM kurang?)` in the serial log.")
if HAS_V5:
    ent.append("- Improved: about 9 KB of static internal RAM moved to PSRAM (PSRAM_BSS_V5), on top of `PSRAM_BSS_V4`. 45 sketch declarations (status and message strings, app state, the gamepad text ring, the OTA SHA context; about 2.6 KB) and 43 declarations in the Doom core (status bar and HUD widgets, menu and iwad tables, level buttons, chat buffer, statdump; about 6.5 KB) now use `EXT_RAM_BSS_ATTR`. Only cold, zero-initialised data moved; the render path, DMA, ISR, audio and the NES `ppu`/`cpu`/`apu` stay in internal RAM. Not yet tested on a device; check Doom, chess, calls and OTA after flashing.")
clt = clt.replace(head, head + "\n".join(ent) + "\n", 1)

# ---------- CHANGELOG-accretion-v3.md ----------
head3 = "## Unreleased\n"
if cl3t.count(head3) != 1: sys.exit("GAGAL: anchor '## Unreleased' CHANGELOG-accretion-v3.md")
ent3 = []
if HAS_LFX:
    ent3.append("- Changed: the local Doom engine (ESP-DOOM) is no longer built for Accretion v3 (DOOM_LFX_ONLY_V1). DOOM already runs on the Luckfox here, so the engine only cost about 22 KB of static internal RAM (by `ram_report`) and flash. New macro `RP_DOOM_LOCAL` (0 on v3, 1 on every other variant); `doom_renphone.ino` wraps the local engine in `#if RP_DOOM_LOCAL`, and CI copies only `IDoomInput.h` for `accretion3` and passes `-DRP_DOOM_LOCAL=<0|1>`. If the Luckfox is not ready the DOOM app shows a message, there is no ESP32 fallback. Back to the old behaviour: see `docs/doom-lfx-only.md`. Not yet tested on a device.")
ent3.append("- CI build size (`accretion3`, high-performance): sketch 3,233,771 bytes (88% of 3,670,016), global variables 92,372 bytes (28% of 327,680), 235,308 bytes left for local variables.")
cl3t = cl3t.replace(head3, head3 + "\n".join(ent3) + "\n", 1)

if CHECK:
    print(f"OK: anchor cocok. Firmware utama {fm} baris, co-prosesor {fc} baris.")
    print(f"entri: V5={HAS_V5} LFX_ONLY={HAS_LFX} PAGER={HAS_PAGE}")
    sys.exit(0)
RD.write_text(rdt, encoding="utf-8", errors="surrogateescape")
CL.write_text(clt, encoding="utf-8", errors="surrogateescape")
CL3.write_text(cl3t, encoding="utf-8", errors="surrogateescape")
print(f"selesai. Firmware utama {fm} baris, co-prosesor {fc} baris.")
print(f"entri: V5={HAS_V5} LFX_ONLY={HAS_LFX} PAGER={HAS_PAGE}")

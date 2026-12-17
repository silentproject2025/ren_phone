#!/usr/bin/env python3
"""DOCS_SYNC_V2: README, changelogs and feature docs brought in line with the code (Accretion v3, DOOM sound, emulators, video).

What changes (docs only, no firmware file is touched):
  README.md                  app counts from `apps[]` (52 / 53 on Accretion v3), LOC from tools/count_loc.sh, testing-status note,
                             feature table rows, new section "Accretion v3 (Luckfox) at a glance", limitations, layout, CI, docs, licences
  CHANGELOG.md               entries confirmed on devices are marked tested; DOCS_SYNC_V2 entry
  CHANGELOG-accretion-v3.md  same, plus LFX_SND_V1 / LFX_SND_BATCH_V1 / LFX_SND_GATE_V1 entries
  docs/features/games.md, docs/features/media.md, firmware/spi_link/vid/README.md, firmware/spi_link/accretion_doom/README.md

Run from the repository root:
  python3 apply_docs_sync.py --check
  python3 apply_docs_sync.py
Idempotent. If one anchor does not match exactly once, NO file is changed.
"""
import re, subprocess, sys, pathlib

CHECK = "--check" in sys.argv
MARK = "DOCS_SYNC_V2"
P = {k: pathlib.Path(v) for k, v in dict(
    rd="README.md", cl="CHANGELOG.md", c3="CHANGELOG-accretion-v3.md", gm="docs/features/games.md",
    md="docs/features/media.md", vr="firmware/spi_link/vid/README.md", dr="firmware/spi_link/accretion_doom/README.md",
    loc="tools/count_loc.sh").items()}
for p in P.values():
    if not p.exists(): sys.exit(f"FAILED: {p} not found (run from the repository root)")
rd = lambda p: p.read_text(encoding="utf-8", errors="surrogateescape")
wr = lambda p, t: p.write_text(t, encoding="utf-8", errors="surrogateescape")
T = {k: rd(p) for k, p in P.items() if k != "loc"}
if MARK in T["cl"]: sys.exit("already applied (DOCS_SYNC_V2)")

def sub(t, old, new, name):
    n = t.count(old)
    if n != 1: sys.exit(f"FAILED: anchor '{name}' matches {n}x (must be 1x). No file changed.")
    return t.replace(old, new, 1)

# ---------------------------------------------------------------- LOC (same rules as the README row)
out = subprocess.run(["bash", str(P["loc"])], capture_output=True, text=True).stdout
m1, m2 = re.search(r"Firmware utama : (\d+)", out), re.search(r"Co-prosesor\s+: (\d+)", out)
if not (m1 and m2): sys.exit("FAILED: tools/count_loc.sh gave no numbers")
MAIN, CAM = int(m1.group(1)), int(m2.group(1))
fmt = lambda n: f"{n:,}"

# ================================================================ README
r = T["rd"]
r = sub(r, "| **Built-in apps** | 51 entries in the app table, 52 on Accretion v3 (adds *Terminal*); 3 more when the optional NASA apps are switched on with `-DRP_NO_NASAAPPS=0`. Home Layout and Developer options are hidden from the Home grid and opened from Settings, so the default Home grid shows 49 icons (50 on Accretion v3) |",
        "| **Built-in apps** | 52 entries in the app table, 53 on Accretion v3 (adds *Terminal*); 3 more when the optional NASA apps are switched on with `-DRP_NO_NASAAPPS=0` (the count is checked at compile time by a `static_assert` on `apps[]` in `phone.ino`). Home Layout and Developer options are hidden from the Home grid and opened from Settings, so the default Home grid shows 50 icons (51 on Accretion v3) |", "app count")
r, n1 = re.subn(r"[\d,]+ lines of main firmware", f"{fmt(MAIN)} lines of main firmware", r)
r, n2 = re.subn(r"[\d,]+ lines of coprocessor firmware", f"{fmt(CAM)} lines of coprocessor firmware", r)
if n1 != 1 or n2 != 1: sys.exit("FAILED: LOC row not found exactly once")

r = sub(r, "> - **Accretion v3** (Accretion v2 plus a Luckfox Pico Mini B linked over SPI) is `EXP`. The Luckfox now serves files as the phone's storage and can run DOOM (confirmed on a device). Terminal, the HWmonitor Luckfox tab, shared shutdown and updating the Luckfox from the phone are `OK`: tested on a device by the maintainer. See the [Accretion v3 changelog](./CHANGELOG-accretion-v3.md) and [Hardware](./docs/hardware.md#accretion-v3-variant).",
"> - **Accretion v3** (Accretion v2 plus a Luckfox Pico Mini B linked over SPI) is the newest platform and is still labelled `EXP` as a whole (one unit). These parts are `OK`: tested on a device by the maintainer: the Luckfox as the phone's storage; **DOOM on the Luckfox** (above 35 fps, FPS counter, smooth drag-to-look, quick save / quick load / autosave, the WAD picker, sound effects through the speaker and through the TWS earbuds); the **GBA and NES emulators** with sound; the **video player** (MP4 with sound, cache, RAM buffer, adaptive speed, 1:1 view); Terminal, the HWmonitor Luckfox tab, shared shutdown and updating the Luckfox from the phone; *Luckfox Score*, the boot loader animation, automatic freeing of space before an upload, the storage warning, the wallpaper and Gallery thumbnail pipeline (`wpprep`, RGA) and the wallpaper cache. Doom sound on the other board variants (local engine, `DOOM_AUDIO_V1`) was tested by an outside tester in another city. The Maps (*Peta*) screen rendered by the Luckfox is not confirmed yet (`BETA`). See [Accretion v3 at a glance](#accretion-v3-luckfox-at-a-glance), the [Accretion v3 changelog](./CHANGELOG-accretion-v3.md) and [Hardware](./docs/hardware.md#accretion-v3-variant).", "v3 status bullet")
r = sub(r, "(`HP_WARM_FAST_V1`), `PSRAM_BSS_V5`, `DOOM_LFX_ONLY_V1` (Accretion v3 without the local Doom engine); none of them tested on a device yet.",
        "(`HP_WARM_FAST_V1`) and `PSRAM_BSS_V5`; neither is tested on a device yet.", "beta bullet")

# feature table
r = sub(r, "| | Charging animation on the lock screen | `OK` |\n",
        "| | Charging animation on the lock screen | `OK` |\n| | Lock Screen clock styles, 25 in total (*Settings > Lock Screen > Clock style*): besides the first four there are *Segmen* (7-segment), *Titik* (dot matrix), *Flip*, *Cincin*, *Biner*, *Kata* (the time in words), *Analog Mini*, *Analog Angka*, *Garis*, *Neon*, *Gradien*, *Timbul*, *Besar-Kecil*, *Progres*, *Analog Romawi*, *Orbit*, *Kaca* (frosted glass), *Jangkung*, *Surya* (sun/moon arc), *Kapsul* and *Balon*; size, colour and position from *Atur jam* work for all. The landscape Home pager is warmed up while the screen is still locked (`-DRP_LOCK_PREWARM=0` turns it off) | `OK` |\n", "clock row")
r = sub(r, "| | Flights (aircraft radar around the weather city, airplanes.live) | `BETA` |\n",
        "| | Flights (aircraft radar around the weather city, airplanes.live) | `BETA` |\n| | Maps (*Peta*): offline tiles from `/maps/<z>/<x>/<y>.565` (made with `tools/make_tiles.py`), missing tiles downloaded from OpenStreetMap, place search through Nominatim, zoom 3-18. On Accretion v3 one full map screen is rendered by the Luckfox (`mapsrender`); if that program is missing or fails, the app reads tiles one by one as before | `BETA` |\n", "maps row")
old_v3 = ("| **Accretion v3** | Storage through the Luckfox, DOOM running on the Luckfox | `OK` |\n"
"| | Terminal (command catalog, free input behind a warning toggle), HWmonitor Luckfox tab, shared shutdown, Luckfox update from the phone | `OK` |\n"
"| | Wallpaper, Gallery thumbnails and photo edits prepared on the Luckfox (`wpprep`, uses the RGA when its self-test passes) | `BETA` |\n")
new_v3 = ("| **Accretion v3** | Storage through the Luckfox; updating the Luckfox from the phone (launcher, updater, `splfsd` and the programs below) | `OK` |\n"
"| | DOOM on the Luckfox: above 35 fps (camera interpolated between game tics) with an FPS counter, sparse frames and smooth drag-to-look, quick save / quick load / autosave, WAD picker with each game's own title picture, red/blue swap (hold 1 s) | `OK` |\n"
"| | DOOM sound: 16-channel effects mixer on the Luckfox (11,025 Hz mono), sent as PCM over the SPI link to the speaker or the TWS earbuds; packets are batched and silent chunks are not sent, so the frame rate holds. No music | `OK` |\n"
"| | *Emulator* app: GBA (gpSP) and NES (QuickNES) running on the Luckfox, with battery saves, save states and 22,050 Hz sound | `OK` |\n"
"| | Video player on the Luckfox (MP4, M4V, MOV, MKV with H.264) with MP3 sound to the speaker or earbuds, a decoded-frame cache, a RAM ring buffer, adaptive speed, resume, 1:1 or enlarged view | `OK` |\n"
"| | Terminal (command catalog, free input behind a warning toggle), HWmonitor Luckfox tab, shared shutdown | `OK` |\n"
"| | *Luckfox Score* (six Luckfox tests in *About Phone*), boot loader animation, automatic freeing of space before an upload, storage warning, SPI link profiler and optional pipeline | `OK` |\n"
"| | Wallpaper, Gallery thumbnails, screen-sized copies and the double-tap zoom image prepared on the Luckfox (`wpprep`, uses the RGA when its self-test passes); wallpaper cache in FFat while the Luckfox boots. The photo editor itself stays `BETA` (see the Gallery row) | `OK` |\n")
r = sub(r, old_v3, new_v3, "v3 rows")
r = sub(r, "| **Games** | [Inferno, NES, DOOM, Maze, classics, PPU demo](./docs/features/games.md) | `OK` |",
        "| **Games** | [Inferno, NES (GBA and NES *Emulator* on Accretion v3), DOOM with sound effects, Maze, classics, PPU demo](./docs/features/games.md) | `OK` |", "games row")
r = sub(r, "Other boards still build it (`-DRP_DOOM_LOCAL=1`) | `BETA` |",
        "Other boards still build it (`-DRP_DOOM_LOCAL=1`) | `OK` (Accretion v3) |\n| | `DOOM_AUDIO_V1`: sound effects for the local Doom engine on every variant except Accretion v3. `RenPhoneDoomPCM` writes the existing 8-channel mixer (`DoomSound.cpp`) to the speaker, or to the earbuds when *Output* in Music is Bluetooth. `-DRP_DOOM_AUDIO=0` makes DOOM silent again; `-DRP_DOOM_MUSIC=1` adds a chiptune music synth | `OK` (effects, tested by an outside tester) / `BETA` (music, never tested) |", "platform row")

# architecture, limits
r = sub(r, "AVI video sound still needs Bluetooth, and the speaker path is `BETA` (see [Hardware](./docs/hardware.md)).",
        "AVI video sound still needs Bluetooth, and the speaker path is `BETA` (see [Hardware](./docs/hardware.md)). DOOM sound effects (local engine and Doom on the Luckfox), the Luckfox emulators and the Luckfox video player use the same switch: the speaker, or the earbuds when *Output* in Music is Bluetooth.", "arch audio")
r = sub(r, "sound needs the optional MAX98357A speaker (Music, online music and calls only, `BETA`); AVI video sound and everything else stay silent. Online music and AVI video share one PSRAM ring, so opening a video stops an online track. DOOM has no sound at all.",
        "sound needs the optional MAX98357A speaker (Music, online music, calls, DOOM and the Luckfox emulators and videos; the speaker path of Music, online music and calls is `BETA`); AVI video sound stays silent without Bluetooth. Online music and AVI video share one PSRAM ring, so opening a video stops an online track. DOOM plays sound effects only, no music (the synth behind `-DRP_DOOM_MUSIC=1` is untested). Through earbuds sound arrives about 150-250 ms after the picture.", "limit audio")
r = sub(r, "the DOOM app shows a message instead of falling back to the ESP32.\n",
        "the DOOM app shows a message instead of falling back to the ESP32.\n- The Accretion v3 SPI link carries about 545 packets per second (4,096 bytes, about 1.83 ms each) shared by video frames, sound and input, and the Luckfox programs send 256-colour frames (320x200). DOOM, the emulators and the video player therefore trade frame rate against sound and picture detail; see [Accretion v3 at a glance](#accretion-v3-luckfox-at-a-glance).\n", "limit v3 link")

# layout / CI / docs / licences
r = sub(r, "Accretion v3 Luckfox side (file daemon, updater, DOOM, `wpprep`, RGA test) and the standalone SPI link tests",
        "Accretion v3 Luckfox side (file daemon `splfsd`, updater, DOOM, GBA/NES emulators `emu`, video player `vid`, `wpprep`, `mapsrender`, RGA test) and the standalone SPI link tests", "layout spi_link")
r = sub(r, "iconpack, langit, nyxapp, sat, security, splink, sysmem, tcbpool, vtx_sparse, wallpaper, wificsi, wpprep",
        "iconpack, langit, lfxscore, mapsrender, nyxapp, sat, security, splink, sysmem, tcbpool, vtx_sparse, wallpaper, wificsi, wpprep", "layout tests")
r = sub(r, "Newer one-shot patch scripts (Gallery, glass UI, Luckfox); run from the repository root",
        "Newer one-shot patch scripts (Gallery, glass UI, clock styles, Luckfox, DOOM, video, sound, docs); run from the repository root", "layout apply")
r = sub(r, "builds `splfsd`, DOOM, the RGA test and `wpprep`, then uploads them",
        "builds `splfsd`, DOOM, the GBA/NES emulators (`emugba`, `emunes`), the video player (`vid` plus a small `ffmpeg`), `mapsrender`, the RGA test and `wpprep` (the optional programs may fail without blocking the release), then uploads them", "ci luckfox")
r = sub(r, "| DOOM_LFX_ONLY_V1: Doom engine not built on Accretion v3 (Indonesian) | [docs/doom-lfx-only.md](./docs/doom-lfx-only.md) |\n",
        "| DOOM_LFX_ONLY_V1: Doom engine not built on Accretion v3 (Indonesian) | [docs/doom-lfx-only.md](./docs/doom-lfx-only.md) |\n| DOOM on the Luckfox: build, WAD folder, sparse frames, quick save (Indonesian) | [firmware/spi_link/accretion_doom/README.md](./firmware/spi_link/accretion_doom/README.md) |\n| Video player on the Luckfox: install, options, cache, buffer (Indonesian) | [firmware/spi_link/vid/README.md](./firmware/spi_link/vid/README.md) |\n| `wpprep`: wallpaper and Gallery preparation on the Luckfox | [firmware/spi_link/wpprep/README.md](./firmware/spi_link/wpprep/README.md) |\n", "docs rows")
r = sub(r, "| audio-tools, arduino-libhelix, ESP32-A2DP | Libraries for the ESP32-CAM coprocessor firmware |",
        "| audio-tools, arduino-libhelix, ESP32-A2DP | Libraries for the ESP32-CAM coprocessor firmware |\n| gpSP, QuickNES (libretro cores) | GBA and NES cores of the Luckfox emulators; fetched at pinned revisions by `firmware/spi_link/emu/Makefile` |\n| FFmpeg, librga | Built (FFmpeg) or linked (Rockchip librga) by the *Release Luckfox* workflow for the video player, `wpprep` and the RGA test |", "licence rows")

SEC = r'''## Accretion v3 (Luckfox) at a glance

Accretion v3 adds a **Luckfox Pico Mini B** (RV1103, one Cortex-A7 core) next to the ESP32-S3 on a 40 MHz SPI link. The Luckfox is the SPI master: it serves the microSD card as the phone's storage and runs the heavy programs. The ESP32-S3 draws the frames it receives, plays the audio and sends touch input back. Wiring is in [Hardware](./docs/hardware.md#accretion-v3-variant).

| Luckfox program | What it does | Source |
|---|---|---|
| `splfsd` + `updater.sh` | File server for the phone (storage, Terminal, system info for HWmonitor, benchmark for *Luckfox Score*, shutdown) and the launcher that stops it while another program owns the link | `firmware/spi_link/luckfox/` |
| `doom` | DOOM (doomgeneric core) with sound effects, quick save and sparse frames | `firmware/spi_link/accretion_doom/luckfox/` |
| `emugba`, `emunes` | GBA (gpSP) and NES (QuickNES) emulators | `firmware/spi_link/emu/` |
| `vid` + `ffmpeg` | Video player: H.264 decoded on the Luckfox, MP3 sound | `firmware/spi_link/vid/` |
| `wpprep` | Prepares the wallpaper, Gallery thumbnails and screen-sized copies (RGA when its self-test passes, CPU otherwise) | `firmware/spi_link/wpprep/` |
| `mapsrender` | Renders one full map screen from tiles (Maps app) | `firmware/spi_link/mapsrender/` |
| `rga_test` | RGA resize self-test, result in `rga_test.txt` | `firmware/spi_link/rga_test/` |

**Install and update.** No PC or ADB is needed. The *Release Luckfox* workflow builds the programs and uploads them with `info.txt` to the `luckfox-latest` pre-release; **Update > Luckfox** on the phone downloads and installs them (and shows the item number and total). Run the workflow after any change under `firmware/spi_link/` that the Luckfox needs, then press *Update Luckfox*. The updater writes marker files in `/.update/` (`play.ok` for DOOM, `emu.ok` for the emulators, `mp4.ok` for video) and each app checks its marker, so an app whose program is missing shows a message instead of failing. If the SD card is nearly full, the phone first removes the old copy of the program it is about to upload (never `splfsd`, its config or the updater).

**Where files go.** The folder the phone shows as the SD card is `/userdata/accretion` on the Luckfox:

| What | Where |
|---|---|
| DOOM WADs (`doom2`, `doom1`, `doom`, `freedoom2`, `freedoom1`, `plutonia`, `tnt`) | the root of the SD folder; more than one WAD opens the picker |
| GBA and NES ROMs (`.gba`, `.nes`) | `roms/` (the root is also scanned) |
| Videos (`.mp4`, `.m4v`, `.mov`, `.mkv`, H.264) | `videos/`; names may only use letters, digits and `. _ - /` |
| DOOM saves | `.savegame/` (`doomsav4.dsg` quick save, `doomsav5.dsg` autosave) |
| Emulator saves | next to the ROM (`<rom>.sav` battery, `<rom>.state` save state) |
| Wallpaper caches made by `wpprep` | `.wpc/` |

**DOOM.** The Luckfox runs the game and sends 320x200 frames; the phone shows them in the middle of the screen and sends buttons. Only the 12-line blocks that changed are sent (*sparse frames*), and a finger drag becomes mouse movement for smooth looking. The game can render above 35 fps by interpolating the camera between tics, with an FPS counter on screen. **QS** and **QL** save and load quickly (slot 4); leaving the app autosaves (slot 5) and **QL** continues from the newest save. A WAD from another game is refused for quick load. On Accretion v3 the local Doom engine is not built at all (`RP_DOOM_LOCAL=0`), which frees about 22 KB of internal RAM; if the Luckfox is not ready, the app says so.

**Sound.** The `doom` program mixes up to 16 effect channels at 11,025 Hz mono, in step with the real clock, and sends PCM packets only when the phone has opened its audio output. The phone plays them through the speaker, or through the TWS earbuds when *Output* in Music is Bluetooth (the ESP32-CAM resamples to 44.1 kHz stereo; expect 150-250 ms of lag behind the picture). Every PCM packet is a full 4,096-byte SPI frame, so two settings keep the cost low: packets wait for at least `LFX_SND_MIN` samples (640, about 58 ms) and chunks that are all zero are skipped (`LFX_SND_GATE`). There is no music. The GBA and NES emulators send mono 22,050 Hz audio the same way, and the video player streams MP3 and lets the audio clock drive the video timing.

**Emulators and video.** Open the *Emulator* app, pick a ROM or a video. GBA and NES use the Luckfox's own cores; **QS** / **QL** make and load save states. The video player decodes each file once into a cache next to it (`<video>.r<rot>.f<fps>.vc`, about 54 MB per minute) and plays from that at up to 14 fps, resumes where you stopped and deletes the oldest caches when the card is nearly full. While the cache builds in the background, the loader comets turn on screen. A RAM ring evens out decode speed and the player slows down instead of stuttering when decoding is slower than the video. On 480x320 screens a button switches between the 1:1 and the enlarged view.

**Build flags** (phone firmware unless noted):

| Flag | Default | Effect |
|---|---|---|
| `RP_DOOM_LOCAL` | 1 (0 on Accretion v3) | Build the local ESP32 Doom engine |
| `RP_DOOM_AUDIO` | 1 | Sound effects for the local engine; 0 = silent |
| `RP_DOOM_MUSIC` | 0 | Chiptune music synth for the local engine (untested) |
| `DOOM_TWS`, `DOOM_TWS_PREFILL`, `DOOM_TWS_BACKLOG_HI` / `_LO` | 1, 16384 bytes, 300 / 150 ms | Doom sound to the earbuds, and how much may queue in the ESP32-CAM before new audio is dropped |
| `LFX_SND_MIN`, `LFX_SND_GATE` (Luckfox `doom` Makefile) | 640 samples, 1 | Samples per sound packet; skip silent chunks (set `LFX_SND_GATE=0` if the earbuds crackle) |
| `DOOM_UNCAPPED_V1` (Luckfox `doom` Makefile) | 1 | Render above 35 fps; 0 = capped |
| `DOOM_LFX_FPS_HUD`, `DOOM_LFX_PROF` | 1, 1 | FPS counter, and the cyan link-timing lines under it |
| `RP_LFX_HALT_MS`, `BOOT_LFX_WAIT_MS` | 5000, 20000 | How long shutdown waits for the Luckfox, and how long boot waits for it |
| `RP_LOCK_PREWARM` | 1 | Warm the landscape Home pager while the screen is locked |

The link carries about 545 packets per second, so every extra packet costs frame rate; the profiler lines (`gap`, `wait`, `dma`, `drw`, `unp`) show where the time goes, and an empty file `.update/pipe` in the Luckfox data folder switches on the optional pipeline. Details per program are in the READMEs under `firmware/spi_link/` and in the [Accretion v3 changelog](./CHANGELOG-accretion-v3.md).

'''
r = sub(r, "## Quick start\n\n### Option A", SEC + "## Quick start\n\n### Option A", "section insert")
r = sub(r, "- [Hardware](#hardware)\n- [Quick start](#quick-start)\n", "- [Hardware](#hardware)\n- [Accretion v3 (Luckfox) at a glance](#accretion-v3-luckfox-at-a-glance)\n- [Quick start](#quick-start)\n", "toc")
T["rd"] = r

# ================================================================ changelogs
TESTED = "Tested on a device by the maintainer."
c3 = T["c3"]
for a, b in [("Not yet compiled on the Luckfox or tested on a device.", TESTED),
             ("Not yet tested on a device.", TESTED),
             ("Tested only on a PC with a simulated phone; the phone code is not compiled or tested on a device.", "Tested on a device by the maintainer (earlier also on a PC with a simulated phone)."),
             ("(LFX_SCORE_V1, not yet tested on a device)", "(LFX_SCORE_V1, tested on a device by the maintainer)"),
             ("(GALRGA_V1, not yet tested on a device)", "(GALRGA_V1, tested on a device by the maintainer)")]:
    c3 = c3.replace(a, b)
NEW_C3 = (
"- Changed: Luckfox DOOM sound packets are sent less often (LFX_SND_BATCH_V1). Every PCM packet is a full 4,096-byte SPI frame (about 1.83 ms of a link that tops out near 545 packets/s), and one was sent per game frame (about 35 per second), which cost roughly 2 fps. A packet now waits for `LFX_SND_MIN` samples (default 640, about 58 ms) so about 17 are sent per second; sound is about 35 ms later. `-DLFX_SND_MIN=256` restores the old behaviour. Luckfox side only. Tested on a device by the maintainer. Script: `apply_doom_snd_batch.py`\n"
"- Changed: Luckfox DOOM no longer sends sound packets that are all zero (LFX_SND_GATE_V1). The mixer produces samples continuously, silence included; the phone already writes silence by itself when its queue is empty, so skipping them is inaudible and costs nothing on the link while no effect is playing. `-DLFX_SND_GATE=0` sends everything again (try this if earbuds crackle). Luckfox side only. Tested on a device by the maintainer. Script: `apply_doom_snd_gate.py`\n"
"- New: DOOM sound effects on the Luckfox (LFX_SND_V1). `snd_luckfox.c` mixes up to 16 channels of the WAD's DMX effects to mono 16-bit 11,025 Hz in step with the real clock and the sender thread sends them in `A` packets (format 1) after each frame, only when the phone reports its audio output as open. The phone plays them through the speaker, or the earbuds with `DOOM_TWS_V1`. There is no music. Tested on a device by the maintainer.\n"
"- Changed: docs (DOCS_SYNC_V2). README now has an *Accretion v3 (Luckfox) at a glance* section (programs, install and update, file locations, DOOM, sound, emulators, video, build flags) and the testing notes match what was confirmed on a device. Script: `apply_docs_sync.py`\n")
c3 = sub(c3, "## Unreleased\n", "## Unreleased\n" + NEW_C3, "c3 unreleased")
T["c3"] = c3

cl = T["cl"]
MARKS = ["DOOM_TWS_V1", "VID_EXTRA_V1", "VID_CACHE_V2", "VID_CACHE_V1", "VID_FIT_V1", "DOOM_WADPICK_V2", "DOOM_WADPICK_V1", "LOCK_PREWARM_V1",
         "AVI_LOADER_V1", "WPPIPE_V1", "CLKSTYLE_MORE3_V1", "CLKSTYLE_MORE2_V1", "CLKSTYLE_MORE_V1", "DOOM_AUDIO_V1"]
pat = re.compile(r"Not yet (?:compiled(?: in CI)? or |compiled and )?(?:confirmed|tested)(?: on a device)?\.|Not yet tested on a device\.")
lines, done = cl.split("\n"), set()
for i, ln in enumerate(lines):
    for mk in MARKS:
        if mk in ln and ln.startswith("- "):
            new = pat.sub("Tested on a device by the maintainer.", ln)
            if mk == "DOOM_AUDIO_V1": new = new.replace("Tested on a device by the maintainer.", "Tested on devices by the maintainer and by an outside tester in another city.")
            if new != ln: lines[i] = new; done.add(mk)
missing = [m for m in MARKS if m not in done and m not in ("DOOM_WADPICK_V1",)]
if missing: sys.exit(f"FAILED: no 'not yet tested' sentence found for {missing}. No file changed.")
cl = "\n".join(lines)
cl = sub(cl, "## Unreleased\n\n", "## Unreleased\n\n- Changed: README and docs completed against the code (DOCS_SYNC_V2). New *Accretion v3 (Luckfox) at a glance* section; app count corrected to 52 (53 on Accretion v3) from `apps[]`; Maps, the Luckfox emulators and the video player, the 25 clock styles and the DOOM sound flags are listed; the testing notes follow what the maintainer confirmed on devices. Code size recounted with `bash tools/count_loc.sh`: " + f"{fmt(MAIN)} lines of main firmware and {fmt(CAM)} of coprocessor firmware. Docs only. Script: `apply_docs_sync.py`\n", "cl unreleased")
T["cl"] = cl

# ================================================================ feature docs and sub-READMEs
g = T["gm"]
g = sub(g, "| **DOOM** | Based on doomgeneric.",
        "| **Emulator** (Accretion v3) | Takes the place of *NES* on Accretion v3: GBA (gpSP) and NES (QuickNES) run on the Luckfox, and the same app plays videos. ROMs go in `roms/` of the Luckfox SD folder, videos in `videos/`. Battery saves in `<rom>.sav`, save states (**QS** / **QL**) in `<rom>.state`, 22,050 Hz mono sound to the speaker or the earbuds. See [Accretion v3 at a glance](../../README.md#accretion-v3-luckfox-at-a-glance). |\n| **DOOM** | Based on doomgeneric.", "games emulator row")
g = g.rstrip("\n") + """

## DOOM sound

| Where DOOM runs | Sound |
|---|---|
| Accretion v3 (on the Luckfox) | Effects only. Mixed on the Luckfox and sent as PCM over the SPI link (11,025 Hz mono) to the speaker, or to the earbuds when *Output* in Music is Bluetooth. |
| Every other variant (local ESP32 engine) | Effects only (`DOOM_AUDIO_V1`). The 8-channel mixer in `DoomSound.cpp` writes through `RenPhoneDoomPCM` to the same output. If the speaker cannot be opened, DOOM keeps running silently. |

Music is not played. `-DRP_DOOM_AUDIO=0` makes the local engine silent again; `-DRP_DOOM_MUSIC=1` switches on a chiptune synth (`mus_synth.cpp`) that has never been tested and costs CPU and RAM. Through earbuds the sound lags the picture by roughly 150-250 ms; the speaker is much closer.

## DOOM on Accretion v3

The Luckfox runs the game. Controls on the phone: movement stick, drag to look, Fire, Use, OK, Pause/menu, Run, Map, **QS** (quick save), **QL** (quick load) and a small **R/B** pill (hold for 1 s) that swaps red and blue. Leaving the app autosaves; **QL** continues from the newest save. With more than one WAD in the Luckfox folder, a picker shows a card per WAD with the game's own title picture; tap a card, then *Mulai*. Quick load refuses a save made with another WAD.
"""
T["gm"] = g
md = T["md"]
md = md.rstrip("\n") + """

## Luckfox video player (Accretion v3) `OK`

On Accretion v3 the *Emulator* app also lists videos from `videos/` on the Luckfox SD folder (`.mp4`, `.m4v`, `.mov`, `.mkv`, H.264). The Luckfox decodes them (the `vid` program with a small `ffmpeg`) and sends 320x200 frames over the SPI link; sound is MP3 sent as PCM to the speaker or the earbuds, following *Output* in Music, and the audio clock drives the video timing (an optional `.vid_aoff` file next to the video holds a delay correction in ms, default 180 for earbuds). Each video is decoded once into a cache file and played from it at up to 14 fps; the cache builds in the background, playback starts when the rest can finish in time, and the oldest caches are removed when the card is nearly full. A RAM ring evens out decoding and the player slows down rather than stutters. Controls: OK pauses, left and right move 10 s, up rotates 90 degrees, a button switches between 1:1 and the enlarged view on 480x320 screens; leaving the app stops playback and the next start resumes. Install and options: [firmware/spi_link/vid/README.md](../../firmware/spi_link/vid/README.md).
"""
T["md"] = md
v = T["vr"]
v = sub(v, "**Belum diuji di perangkat dan belum ada tombol/app di UI HP** (app \"Video\" di firmware HP masih harus dibuat).",
        "**Diuji di perangkat oleh maintainer** (video, suara, cache, buffer, laju adaptif). Video dipilih dan diputar dari app *Emulator* di HP (folder `videos/`).", "vid status")
T["vr"] = v
d = T["dr"]
d = d.rstrip("\n") + """

## Suara DOOM (LFX_SND_V1) dan biaya link
`snd_luckfox.c` memadukan sampai 16 kanal efek DMX menjadi mono 16-bit 11025 Hz mengikuti jam nyata. Thread pengirim mengirimnya ke HP dalam paket `A` (format 1) sesudah tiap frame, hanya kalau HP melaporkan keluaran audionya terbuka. Musik tidak ada.
Satu paket PCM = satu frame SPI penuh (4096 byte, ~1,83 ms; link maks ~545 paket/dtk), jadi dua pengaturan menjaga FPS:

| Makro (CFLAGS di Makefile) | Bawaan | Arti |
|---|---|---|
| `LFX_SND_MIN` | 640 | Sampel minimum per paket (~58 ms). 256 = perilaku lama (~35 paket/dtk, FPS turun ~2). |
| `LFX_SND_GATE` | 1 | Potongan PCM yang semuanya nol tidak dikirim; HP menulis hening sendiri. 0 = kirim semua (coba kalau earbuds berderak). |
"""
T["dr"] = d

if CHECK:
    print(f"OK: all anchors match once. LOC would be {fmt(MAIN)} main + {fmt(CAM)} coprocessor"); sys.exit(0)
for k in T: wr(P[k], T[k])
print(f"applied DOCS_SYNC_V2 | LOC {fmt(MAIN)} main + {fmt(CAM)} coprocessor")

#!/usr/bin/env python3
# apply_mc_stack_fix.py (MC_STACK_V1): perbaiki crash "Stack canary watchpoint triggered" saat ketuk *Main* di app Minecraft
# pada board TANPA Luckfox (Aether, ES3C35P, Accretion v1, v2).
#
# Penyebab: mc_world_gen() punya larik lokal `int hmap[64*64]` = 16 KB DI STACK. Di Luckfox (Linux) stack-nya 8 MB jadi aman,
# tapi di ESP32-S3 stack loopTask Arduino cuma 8 KB -> melompati batas stack -> watchpoint canary -> panic.
# Perbaikan: hmap jadi uint8_t (tinggi maks 22, muat 1 byte), statis, dan dipindah ke PSRAM lewat MC_BSS_ATTR
# (sama seperti larik kerja renderer). Tidak ada berkas baru; mc_core.h di firmware/phone dan accretion_mc tetap SAMA.
# Tambahan: tes PC sekarang gagal kalau ada fungsi inti dengan frame stack > 2 KB, supaya kesalahan ini tidak terulang.
#
# Jalankan dari root repo:  python3 apply_mc_stack_fix.py
import sys, os

MARK = "MC_STACK_V1"
CORES = ("firmware/spi_link/accretion_mc/mc_core.h", "firmware/phone/mc_core.h")
RUNSH = "firmware/spi_link/accretion_mc/test/run.sh"
CHLOG = "CHANGELOG.md"

def rd(p):
    return open(p, encoding="utf-8").read()

def wr(p, s):
    open(p, "w", encoding="utf-8", newline="\n").write(s)

def once(s, old, new, path):
    n = s.count(old)
    if n != 1:
        sys.exit("GAGAL %s: potongan ditemukan %d kali (harus 1):\n%s" % (path, n, old[:200]))
    return s.replace(old, new)

for f in CORES + (RUNSH, CHLOG):
    if not os.path.exists(f):
        sys.exit("berkas tidak ada: %s (jalankan dari root repo)" % f)

# ---- 1) mc_core.h (kedua salinan, harus identik) ----
for f in CORES:
    s = rd(f)
    if MARK in s:
        print("lewati (sudah dipatch):", f); continue
    s = once(s,
        "static void mc_world_gen(mc_world_t* w, uint32_t seed) {\n"
        "  memset(w->b, 0, sizeof w->b); w->seed = seed;\n"
        "  int hmap[MC_W * MC_D];\n",
        "// MC_STACK_V1: peta tinggi TIDAK boleh di stack. Dulu `int hmap[64*64]` = 16 KB; stack loopTask ESP32-S3 cuma 8 KB -> panic\n"
        "// \"Stack canary watchpoint\". Sekarang 4 KB, statis, dan di PSRAM di ESP32 (-DMC_BSS_ATTR=EXT_RAM_BSS_ATTR). Tinggi maks 22 -> uint8_t.\n"
        "#ifndef MC_BSS_ATTR\n"
        "#define MC_BSS_ATTR\n"
        "#endif\n"
        "static void mc_world_gen(mc_world_t* w, uint32_t seed) {\n"
        "  memset(w->b, 0, sizeof w->b); w->seed = seed;\n"
        "  static uint8_t MC_BSS_ATTR hmap[MC_W * MC_D];\n",
        f)
    s = once(s, "hmap[z * MC_W + x] = h;", "hmap[z * MC_W + x] = (uint8_t)h;", f)
    wr(f, s)
    print("ok:", f)

a, b = rd(CORES[0]), rd(CORES[1])
if a != b:
    sys.exit("GAGAL: kedua salinan mc_core.h tidak identik setelah patch")

# ---- 2) tes PC: tolak frame stack besar di kode inti ----
s = rd(RUNSH)
if MARK in s:
    print("lewati (sudah dipatch):", RUNSH)
else:
    s = once(s,
        "gcc -O2 -Wall -Wno-misleading-indentation",
        "# MC_STACK_V1: tanpa sanitizer (ASan memperbesar frame). Stack loopTask ESP32-S3 cuma 8 KB: tak ada fungsi inti boleh > 2 KB.\n"
        "gcc -O2 -c -Werror=frame-larger-than=2048 -Wno-misleading-indentation -Wno-unused-function -o /dev/null mc_pc.c || { echo \"GAGAL: ada fungsi mc_core.h dengan frame stack > 2 KB (pindahkan ke static / MC_BSS_ATTR)\"; exit 1; }\n"
        "gcc -O2 -Wall -Wno-misleading-indentation",
        RUNSH)
    wr(RUNSH, s)
    print("ok:", RUNSH)

# ---- 3) CHANGELOG ----
s = rd(CHLOG)
if MARK in s:
    print("lewati (sudah dipatch):", CHLOG)
else:
    entry = ("- Fixed: tapping *Main* in the Minecraft app on boards without a Luckfox (Aether, ES3C35P, v1, v2) crashed the ESP32-S3 with "
             "`Guru Meditation Error: Core 0 panic'ed (Unhandled debug exception)`, `Stack canary watchpoint triggered` (MC_STACK_V1). "
             "`mc_world_gen()` kept a 16 KB height map (`int hmap[64*64]`) on the stack, but the Arduino loop task has only 8 KB. "
             "The map is now 4 KB (`uint8_t`), static and in PSRAM (`MC_BSS_ATTR`). The PC test `accretion_mc/test/run.sh` now also "
             "fails if any function in `mc_core.h` needs more than 2 KB of stack. Luckfox builds are unaffected (Linux stack). "
             "NOT yet run on a real board. Script: `apply_mc_stack_fix.py`\n")
    s = once(s, "## Unreleased\n\n", "## Unreleased\n\n" + entry, CHLOG)
    wr(CHLOG, s)
    print("ok:", CHLOG)

print("selesai. Cek: git diff --stat   (harus 4 berkas: 2x mc_core.h, test/run.sh, CHANGELOG.md)")

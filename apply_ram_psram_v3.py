#!/usr/bin/env python3
# RAM_PSRAM_V3: sisa buffer/variabel "dingin" ke PSRAM. Jalankan dari root repo ren_phone.
import sys, os
D = "firmware/phone/"
if not os.path.isfile(D + "phone.ino"): sys.exit("Jalankan dari folder ren_phone.")
A = "EXT_RAM_BSS_ATTR"
def pre(f, start):     # sisipkan atribut setelah 'static' (berlaku untuk semua nama di baris itu)
    return (f, start, start.replace("static ", f"static {A} ", 1))
def suf(f, old, name_dim):   # atribut hanya untuk satu nama
    return (f, old, old.replace(name_dim, f"{name_dim} {A}", 1))
edits = [
  pre("sysmem_renphone.ino", "static sysmem::Mgr smM;"),
  pre("features_renphone.ino", "static float wxDMax[5], wxDMin[5];"),
  pre("features_renphone.ino", "static int   wxDCode[5], wxDRain[5];"),
  pre("features_renphone.ino", "static int8_t  wxHT[WX_HOURS];"),
  pre("features_renphone.ino", "static uint8_t wxHC[WX_HOURS], wxHR[WX_HOURS], wxHD[WX_HOURS], wxHHr[WX_HOURS];"),
  pre("maps_renphone.ino", "static double mapRLat[MAP_NRES], mapRLon[MAP_NRES], mapPinLat, mapPinLon;"),
  pre("maps_renphone.ino", "static uint32_t mapBadAt[8];"),
  suf("maps_renphone.ino", "mapBad[8];", "mapBad[8]"),
  suf("maps_renphone.ino", "static char mapQ[64], ", "mapQ[64]"),
  suf("maps_renphone.ino", "mapErr[32];", "mapErr[32]"),
  pre("phone.ino", "static uint8_t    hwmonLfxHist[HWMON_HIST_LEN];"),
  pre("phone.ino", "static uint16_t accBase[THEME_COUNT][2];"),
  pre("gallery_edit.h", "static char      geDst[GAL_PATH_MAX];"),
  pre("chess_renphone.ino", "static bool   chsHL[64];"),
  ("mcmp_renphone.ino", "static char mpHost[96], mpUser[48], mpPass[64], ",
   f"static char mpHost[96] {A}, mpUser[48] {A}, mpPass[64] {A}, "),
  pre("about_renphone.ino", "static uint32_t      nscRaw[5];"),
  pre("about_renphone.ino", "static uint32_t      nscSc[5];"),
  pre("about_renphone.ino", "static uint32_t nlfRaw[NLF_PHASES], nlfAux[NLF_PHASES], nlfSc[NLF_PHASES];"),
]
files = {}
for f, old, new in edits:
    t = files[f] if f in files else open(D + f, encoding="utf-8").read()
    if new not in t:
        if t.count(old) != 1: sys.exit(f"Batal, tidak ada yang diubah: {f}: {old!r} cocok {t.count(old)}x")
        t = t.replace(old, new)
    files[f] = t
for f, t in files.items():
    open(D + f, "w", encoding="utf-8").write(t)
print("OK: RAM_PSRAM_V3 diterapkan.")

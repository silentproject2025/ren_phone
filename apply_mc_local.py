#!/usr/bin/env python3
"""MC_LOCAL_V1 -- app Minecraft untuk varian TANPA Luckfox (ESP32-S3 merender sendiri).

File baru (sudah ada di repo bersama patch ini):
  firmware/phone/mc_local_renphone.ino   app: dunia di PSRAM, task render, kontrol sentuh
  firmware/phone/mc_core.h               salinan IDENTIK firmware/spi_link/accretion_mc/mc_core.h (MC_SCALE_N_V1: skala 4)
Patch ini hanya mengubah firmware/phone/phone.ino: mendaftarkan app di apps[] untuk RP_LFX_LINK=0, menambah jari kedua,
dan menjaga layar tetap digambar ulang selagi bermain. Accretion v3 tidak berubah (tetap Minecraft versi Luckfox).

Jalankan dari akar repo:  python3 apply_mc_local.py          (pasang)
                          python3 apply_mc_local.py --check  (hanya periksa; "sudah terpasang" kalau sudah)
"""
import sys, pathlib, filecmp

ROOT = pathlib.Path(__file__).resolve().parent
PH = ROOT / "firmware" / "phone" / "phone.ino"
MARK = "MC_LOCAL_V1"

EDITS = [
    # (nama, anchor lama, pengganti)
    ("deklarasi",
     "void tglEnter(); void tglExit(); void drawTgl(LGFX_Sprite&); void tglTouch(int,int,bool,bool);   // TGL_APP_V1\n#endif\n",
     "void tglEnter(); void tglExit(); void drawTgl(LGFX_Sprite&); void tglTouch(int,int,bool,bool);   // TGL_APP_V1\n#endif\n"
     "#if !RP_LFX_LINK\n"
     "void mcEnter(); void mcExit(); void drawMc(LGFX_Sprite&); void mcTouch(int,int,bool,bool); void mcTouch2(int,int,bool,bool);   // MC_LOCAL_V1 (mc_local_renphone.ino)\n"
     "#endif\n"
     "bool mcLocalPlaying();   // MC_LOCAL_V1: true selagi dunia lokal berjalan (false di Accretion v3)\n"),
    ("apps[]",
     "  { \"Peta\", '~', 0, mapsEnter, mapsExit, drawMaps, mapsTouch, SCR_MAPS },   // MAPS_V1\n#if RP_LFX_LINK\n  { \"Terminal\"",
     "  { \"Peta\", '~', 0, mapsEnter, mapsExit, drawMaps, mapsTouch, SCR_MAPS },   // MAPS_V1\n"
     "#if !RP_LFX_LINK\n  { \"Minecraft\", '&', 0, mcEnter, mcExit, drawMc, mcTouch, SCR_MC },   // MC_LOCAL_V1: varian tanpa Luckfox, paling akhir\n#endif\n"
     "#if RP_LFX_LINK\n  { \"Terminal\""),
    ("APP_COUNT",
     "#define APP_COUNT (55 - RP_NASA_N)   // NO_NASAAPPS_V1 + MAPS_V1\n",
     "#define APP_COUNT (56 - RP_NASA_N)   // NO_NASAAPPS_V1 + MAPS_V1 + MC_LOCAL_V1\n"),
    ("warna",
     "  apps[APP_COUNT-1].color=0x3D7F; // TGL_APP_V1: TinyGL - biru\n#endif\n",
     "  apps[APP_COUNT-1].color=0x3D7F; // TGL_APP_V1: TinyGL - biru\n#endif\n"
     "#if !RP_LFX_LINK\n  apps[APP_COUNT-1].color=0x5DC9; // MC_LOCAL_V1: Minecraft - hijau rumput\n#endif\n"),
    ("jari kedua",
     "        else if(curScreen()==SCR_DOOM) doomTouch2(x2,y2,held2,new2);  // idem\n",
     "        else if(curScreen()==SCR_DOOM) doomTouch2(x2,y2,held2,new2);  // idem\n"
     "#if !RP_LFX_LINK\n        else if(curScreen()==SCR_MC) mcTouch2(x2,y2,held2,new2);   // MC_LOCAL_V1: gerak + lihat bersamaan\n#endif\n"),
    ("gambar ulang",
     "    if(curScreen()==SCR_MAPS && mapsPending) needRedraw=true;   // MAPS_V1\n",
     "    if(curScreen()==SCR_MAPS && mapsPending) needRedraw=true;   // MAPS_V1\n"
     "    if(curScreen()==SCR_MC && mcLocalPlaying()) needRedraw=true;   // MC_LOCAL_V1: game jalan terus selagi layar dibuka\n"),
]

def main():
    check = "--check" in sys.argv
    for need in ("firmware/phone/mc_local_renphone.ino", "firmware/phone/mc_core.h", "firmware/spi_link/accretion_mc/mc_core.h"):
        if not (ROOT / need).exists():
            print("file hilang:", need); return 1
    if not filecmp.cmp(ROOT / "firmware/phone/mc_core.h", ROOT / "firmware/spi_link/accretion_mc/mc_core.h", shallow=False):
        print("mc_core.h di firmware/phone BEDA dari accretion_mc/ -- salin ulang (harus identik)"); return 1
    src = PH.read_text(encoding="utf-8")
    if MARK in src:
        print("sudah terpasang (MC_LOCAL_V1)"); return 0
    out = src
    for name, old, new in EDITS:
        if out.count(old) != 1:
            print(f"anchor '{name}' tidak ditemukan tepat sekali (ketemu {out.count(old)}x) -- phone.ino sudah berubah?"); return 1
        out = out.replace(old, new, 1)
    if check:
        print("siap dipasang (6 edit phone.ino)"); return 0
    PH.write_text(out, encoding="utf-8")
    print("terpasang: 6 edit di phone.ino. Commit juga mc_local_renphone.ino, mc_core.h, dan accretion_mc/mc_core.h")
    return 0

if __name__ == "__main__":
    sys.exit(main())

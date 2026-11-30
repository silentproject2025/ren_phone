#!/usr/bin/env python3
# apply_sysui_ux_v1.py -- SYSUI_UX_V1
# Jalankan dari root repo:  python3 tools/patches/apply_sysui_ux_v1.py
#
#   1. Control Center: geser ke ATAS dari mana saja di panel (bukan slider) = tutup panel.
#      Jari yang bergeser dulu membatalkan ketukan tile, jadi tidak ada aksi nyasar.
#   2. Control Center: label tile Rotasi menampilkan status (Auto / Kunci).
#   3. Dynamic Island: geser ke SAMPING pada pil = tutup pil; pil berikutnya di antrean
#      langsung tampil. Geser sisi pendek tidak lagi dihitung sebagai ketukan.
# Aman dijalankan ulang (cek penanda). Jika satu pola tidak cocok, TIDAK ADA berkas yang diubah.
import sys

MARK = "SYSUI_UX_V1"
PH = "firmware/phone/phone.ino"
CL = "CHANGELOG.md"

def rd(p):
    with open(p, encoding="utf-8", newline="") as f:
        return f.read()

def wr(p, s):
    with open(p, "w", encoding="utf-8", newline="") as f:
        f.write(s)

def sub(s, old, new, label):
    n = s.count(old)
    if n != 1:
        sys.exit("GAGAL: pola '%s' cocok %d kali (harus 1). Tidak ada berkas diubah." % (label, n))
    return s.replace(old, new)

def main():
    s = rd(PH)
    if MARK in s:
        print("Sudah diterapkan (%s)." % MARK); return
    nl = "\r\n" if "\r\n" in s else "\n"
    s = s.replace("\r\n", "\n")

    # --- 1a. state geser CC
    s = sub(s,
        "int  ccHoldIdx=-1;            // tile yg sedang ditekan (-1 = tidak ada)\n",
        "int  ccHoldIdx=-1;            // tile yg sedang ditekan (-1 = tidak ada)\n"
        "bool ccSwArm=false; int ccSwX0=0, ccSwY0=0;   // SYSUI_UX_V1: geser ke atas = tutup Control Center\n",
        "ccHoldIdx")

    # --- 1b. arm saat jari baru menempel
    s = sub(s,
        "    if(newT) ccTouch(tx,ty);\n    else if(touched && ccSliderDrag) ccSliderSet(tx);",
        "    if(newT){\n"
        "      ccTouch(tx,ty);\n"
        "      ccSwArm=(controlCenterOpen && !ccAnimating && !ccSliderDrag);   // SYSUI_UX_V1\n"
        "      ccSwX0=tx; ccSwY0=ty;\n"
        "    }\n"
        "    else if(touched && ccSliderDrag) ccSliderSet(tx);",
        "cc newT")

    # --- 1c. deteksi geser, sebelum ccHoldTick supaya tidak ada ketukan/tahan-lama sesudahnya
    s = sub(s,
        "    ccHoldTick(touched,tx,ty); // CC-LONGPRESS",
        "    if(touched && ccSwArm && !ccSliderDrag && !ccAnimating){   // SYSUI_UX_V1\n"
        "      int up=ccSwY0-ty;\n"
        "      if(up>=28 && abs(tx-ccSwX0)<=up){\n"
        "        ccSwArm=false; ccHoldIdx=-1; ccPressIdx=-1;\n"
        "        vibTap(); closeControlCenter();\n"
        "      }\n"
        "    }\n"
        "    if(!touched) ccSwArm=false;\n"
        "    ccHoldTick(touched,tx,ty); // CC-LONGPRESS",
        "ccHoldTick call")

    # --- 2. label tile Rotasi
    s = sub(s,
        "      else if(i==3) strlcpy(lbuf, themes[themeIdx].name, sizeof(lbuf));\n",
        "      else if(i==3) strlcpy(lbuf, themes[themeIdx].name, sizeof(lbuf));\n"
        "      else if(i==4) strlcpy(lbuf, autoRotateEnabled ? \"Auto\" : RPTR(\"Kunci\"), sizeof(lbuf));   // SYSUI_UX_V1\n",
        "cc label rotasi")

    # --- 3a. flag geser samping DI
    s = sub(s,
        "int           diPressX = 0, diPressY = 0;\n",
        "int           diPressX = 0, diPressY = 0;\n"
        "bool          diPressMoved = false;   // SYSUI_UX_V1: jari sudah bergeser ke samping -> bukan ketukan\n",
        "diPressX")
    s = sub(s,
        "      diPressActive=true; diPressLongFired=false;\n      diPressStartMs=millis();",
        "      diPressActive=true; diPressLongFired=false; diPressMoved=false;\n      diPressStartMs=millis();",
        "diPress newT")

    # --- 3b. cabang geser samping / batal / tahan
    s = sub(s,
        "    } else if(abs(mdx)>14 || mdy<-10){\n"
        "      diPressActive=false; // geser ke samping/atas -- bukan gestur DI, batalkan tracking\n"
        "    } else if(millis()-diPressStartMs > DI_LONGPRESS_MS){\n",
        "    } else if(abs(mdx)>=30 && abs(mdy)<=14){   // SYSUI_UX_V1: usap ke samping = tutup pil\n"
        "      diPressActive=false; diPressLongFired=true;\n"
        "      diHide(); vibTap();\n"
        "      { char qI; String qT,qB; uint16_t qC; unsigned long qE; bool qP;\n"
        "        if(diQueuePop(qI,qT,qC,qB,qE,qP)) diShowNow(qI,qT,qC,qE,qP,qB); }\n"
        "      needRedrawNow();\n"
        "    } else if(mdy<-10 || (abs(mdx)>14 && abs(mdy)>14)){\n"
        "      diPressActive=false; // geser diagonal/ke atas -- bukan gestur DI, batalkan tracking\n"
        "    } else if(abs(mdx)>14){\n"
        "      diPressMoved=true;   // SYSUI_UX_V1: sedang menggeser ke samping; tunggu 30 px, lepas sebelum itu bukan ketukan\n"
        "    } else if(millis()-diPressStartMs > DI_LONGPRESS_MS){\n",
        "di hold branch")
    s = sub(s,
        "    if(!diPressLongFired) diHandleTap();\n",
        "    if(!diPressLongFired && !diPressMoved) diHandleTap();   // SYSUI_UX_V1\n",
        "di release")

    wr(PH, s.replace("\n", nl))

    c = rd(CL)
    cnl = "\r\n" if "\r\n" in c else "\n"
    c = c.replace("\r\n", "\n")
    entry = ("- Improved: Control Center and Dynamic Island gestures (SYSUI_UX_V1). Control Center: swipe up from anywhere on the panel "
             "(except the brightness slider) to close it; the Rotation tile now shows *Auto* or *Kunci*. Dynamic Island: swipe the pill "
             "sideways (30 px) to dismiss it and the next queued pill shows at once; a short sideways drag no longer counts as a tap. "
             "Drawing and touch code only. Not yet compiled or tested on a device.\n")
    c = sub(c, "## Unreleased\n", "## Unreleased\n" + entry, "changelog")
    wr(CL, c.replace("\n", cnl))
    print("OK: %s diterapkan." % MARK)

main()

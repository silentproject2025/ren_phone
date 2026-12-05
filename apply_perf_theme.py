#!/usr/bin/env python3
"""LIBS_PERF_UI_V1 -- tampilan "gaming flagship" untuk firmware yang dibangun dengan library profil HIGH PERFORMANCE.

Yang berubah (hanya di build high-performance; build lain tampil seperti biasa):
  * Boot sequence : setelah "NyxOS" muncul -> ikon api + "HIGH PERFORMANCE" + meter segmen (amber -> merah) terisi,
                    lalu tetap tampil di bawah tagline. Bisa dilewati dengan ketuk, seperti animasi lain.
  * About Phone   : bingkai kartu identitas beraksen oranye-api, pil "HI-PERF" + ikon, baris "Profil library".
  * Settings      : kartu profil (avatar) diberi cincin api + lencana ikon; footer "NyxOS vX  HI-PERF".
  * Ikon          : simbol 'R' (api) dari icon pack aktif (jatuh ke Phosphor bawaan bila pack belum dimuat).
Semua build dgn library kustom juga mendapat baris "Profil library" di About (Hemat RAM / High Performance / Kustom).

Cara kerja: workflow build-firmware.yml menambah -DRP_LIBS_PROFILE=<n> HANYA bila library kustom benar-benar terpasang
(0 = bawaan core, 1 = hemat, 2 = perf, 3 = custom). Kalau rilis libs belum ada dan build jatuh ke library bawaan,
tampilannya tetap normal (tidak berbohong).

Pakai (dari root repo):  python3 apply_perf_theme.py
Aman dijalankan ulang. Kalau ada potongan tak cocok -> berhenti TANPA mengubah file apa pun.
"""
import sys, pathlib

MARK = "LIBS_PERF_UI_V1"
WF = pathlib.Path(".github/workflows/build-firmware.yml")
PH = pathlib.Path("firmware/phone/phone.ino")
AB = pathlib.Path("firmware/phone/about_renphone.ino")
CONF = pathlib.Path("firmware/phone/perf_conf.h")

CONF_TEXT = r'''// perf_conf.h -- LIBS_PERF_UI_V1
// RP_LIBS_PROFILE disuntik workflow (-DRP_LIBS_PROFILE=n) hanya bila library kustom terpasang:
//   0 = library bawaan core   1 = hemat-ram   2 = high-performance   3 = custom
#pragma once
#ifndef RP_LIBS_PROFILE
#define RP_LIBS_PROFILE 0
#endif
#define RP_PERF          (RP_LIBS_PROFILE == 2)
#define RP_PERF_COL      0xFA60      // oranye-api  (RGB565 ~ 255,76,0)
#define RP_PERF_COL2     0xFD20      // amber       (RGB565 ~ 255,164,0)
#define RP_PERF_SYM      'R'         // simbol ikon "api" (icon pack aktif; bawaan Phosphor "fire")

static inline const char* rpLibsProfileName() {
#if RP_LIBS_PROFILE == 1
  return "Hemat RAM";
#elif RP_LIBS_PROFILE == 2
  return "High Performance";
#elif RP_LIBS_PROFILE == 3
  return "Kustom";
#else
  return "Bawaan core";
#endif
}
'''

BOOT_FUNCS = r'''// LIBS_PERF_UI_V1: lencana "HIGH PERFORMANCE" di boot (hanya build dgn library profil high-performance)
#if RP_LIBS_PROFILE == 2
void bootDrawPerfBadge(int cx,int cy,float p){   // p 0..1 = terang label + jumlah segmen menyala
  if(p<0.0f) p=0.0f; if(p>1.0f) p=1.0f;
  const int by=cy+46;
  const char* lb="HIGH PERFORMANCE"; const int tw=(int)strlen(lb)*6;
  const uint16_t C1=RP_PERF_COL, C2=RP_PERF_COL2;
  nyxIconDraw(canvas,RP_PERF_SYM,cx-tw/2-6,by+4,(int)(4+4*p),lerpColor565(0x0000,C2,p));   // ikon api dari icon pack
  canvas.setTextSize(1);
  canvas.setTextColor(lerpColor565(0x0000,C1,p));
  canvas.setCursor(cx-tw/2+4,by); canvas.print(lb);
  const int N=12, sw=8, gp=2, tot=N*(sw+gp)-gp; const int x0=cx-tot/2;   // meter segmen ala rev counter
  const int lit=(int)(p*N+0.5f);
  for(int i=0;i<N;i++){
    uint16_t c=(i<lit)? lerpColor565(C2,0xF800,(float)i/(float)(N-1)) : bootRGB(30,30,34);
    canvas.fillRect(x0+i*(sw+gp),by+16,sw,4,c);
  }
}
void bootStagePerf(int w,int h,unsigned long DUR){
  if(bootSkipReq) return;
  const int cx=w/2, cy=h/2-16;
  unsigned long t0=millis();
  for(;;){
    float lp=(float)(millis()-t0)/DUR; if(lp>1.0f) lp=1.0f;
    float p=navEase(lp);
    canvas.fillSprite(0x0000);
    bootDrawNyxText(cx,cy,0,1.0f);
    bootDrawPerfBadge(cx,cy,p);
    push();
    if(lp>=1.0f) break;
    if(bootSkipPoll()) return;
    delay(1);
    if(wifiConnected && webServerRunning) webServer.handleClient();
    yield();
  }
}
#endif

'''

def PERF_CALL(ms):
    return ('#if RP_LIBS_PROFILE == 2\n    bootStagePerf(w,h,%d);                   // %s\n#endif\n' % (ms, MARK))

TAGLINE_FN = 'void bootStageHorizonTagline(int w,int h,unsigned long DUR,unsigned long holdMs){\n'
TAG_A = '    canvas.setCursor(cx-twTag/2,cy+26); canvas.print(tag);\n\n    push();\n    if(lp>=1.0f) break;\n    if(bootSkipPoll()) return; // v125\n'
TAG_B = '    canvas.setCursor(cx-twTag/2,cy+26); canvas.print(tag);\n    push();\n  }\n\n  // v124: layar TIDAK difade hitam lagi di sini.'
QUICK = '    bootStageHorizonReveal(w,h,1000);        // titik meledak -> huruf "NyxOS" terlempar (lebih cepat)\n'
COLD = '    bootStageHorizonReveal(w,h,1500);        // 3) garis cahaya -> "NyxOS" muncul\n'

def badge_call(indent):
    return '#if RP_LIBS_PROFILE == 2\n%sbootDrawPerfBadge(cx,cy,1.0f);   // %s\n#endif\n' % (indent, MARK)

PH_EDITS = [
    ('#include "display_conf.h"\n',
     '#include "display_conf.h"\n#include "perf_conf.h"   // ' + MARK + ': RP_LIBS_PROFILE / tampilan high-performance\n'),
    (TAGLINE_FN, BOOT_FUNCS + TAGLINE_FN),
    (TAG_A, TAG_A.replace('\n\n    push();', '\n' + badge_call('    ') + '\n    push();', 1)),
    (TAG_B, TAG_B.replace('canvas.print(tag);\n    push();', 'canvas.print(tag);\n' + badge_call('    ') + '    push();', 1)),
    (QUICK, QUICK + PERF_CALL(350)),
    (COLD, COLD + PERF_CALL(900)),
    # Settings: kartu profil
    ('        ownerDrawAvatar(s,acx,acy,ar);\n        int tx0=acx+ar+10;\n',
     '        ownerDrawAvatar(s,acx,acy,ar);\n'
     '#if RP_LIBS_PROFILE == 2   // ' + MARK + ': cincin api + lencana ikon di kartu profil\n'
     '        nyxAaCircleRing(s,acx,acy,ar+1,RP_PERF_COL);\n'
     '        { int bx=acx+ar-5, by=acy+ar-5; nyxAaCircle(s,bx,by,9,T().bg); nyxAaCircle(s,bx,by,8,RP_PERF_COL); nyxIconDraw(s,RP_PERF_SYM,bx,by,6,0xFFFF); }\n'
     '#endif\n'
     '        int tx0=acx+ar+10;\n'),
    # Settings: footer
    ('char fb[40]; snprintf(fb,sizeof(fb),"NyxOS %s",vl);',
     'char fb[40]; snprintf(fb,sizeof(fb),"NyxOS %s%s",vl,RP_LIBS_PROFILE==2?"  HI-PERF":"");   // ' + MARK),
]

AB_EDITS = [
    ('    nyxAaRR(s, hx, hy, hw, hh, 12, blend565(panel, T().accent, 30));\n',
     '    nyxAaRR(s, hx, hy, hw, hh, 12, blend565(panel, (RP_PERF ? (uint16_t)RP_PERF_COL : (uint16_t)T().accent), 30));   // ' + MARK + '\n'),
    ('    s.setCursor(tx, l2 + 14); s.print(RP_BOARD_NAME);\n  }\n',
     '    s.setCursor(tx, l2 + 14); s.print(RP_BOARD_NAME);\n'
     '#if RP_LIBS_PROFILE == 2   // ' + MARK + ': pil "HI-PERF" di kartu identitas\n'
     '    { const char* pt = "HI-PERF"; int pwid = (int)strlen(pt) * 6 + 26; int pxx = hx + hw - 8 - pwid, pyy = hy + hh - 20;\n'
     '      nyxAaRR(s, pxx, pyy, pwid, 14, 7, blend565(panel, RP_PERF_COL, 70));\n'
     '      nyxIconDraw(s, RP_PERF_SYM, pxx + 9, pyy + 7, 5, RP_PERF_COL2);\n'
     '      s.setTextColor(RP_PERF_COL); s.setCursor(pxx + 19, pyy + 3); s.print(pt); }\n'
     '#endif\n'
     '  }\n'),
    ('  aboutAdd("Waktu build", a);\n',
     '  aboutAdd("Waktu build", a);\n'
     '#if RP_LIBS_PROFILE != 0   // ' + MARK + '\n'
     '  aboutAdd("Profil library", rpLibsProfileName());\n'
     '#endif\n'),
]

WF_EDITS = [
    ('          echo "::notice::Library kustom (mbedTLS di PSRAM) terpasang utk core $CORE_NOW"\n',
     '          echo "::notice::Library kustom (mbedTLS di PSRAM) terpasang utk core $CORE_NOW"\n'
     '          echo "LIBS_INSTALLED=1" >> "$GITHUB_ENV"   # ' + MARK + '\n'),
    ('          PD_FLAG=""\n',
     '          # ' + MARK + ': tandai profil library HANYA bila library kustom benar-benar terpasang\n'
     '          LIBP_FLAG=""\n'
     '          if [ "${LIBS_INSTALLED:-0}" = "1" ]; then\n'
     '            case "$LIBS_TAG" in\n'
     '              arduino-libs-hemat) LIBP_FLAG=" -DRP_LIBS_PROFILE=1" ;;\n'
     '              arduino-libs-perf)  LIBP_FLAG=" -DRP_LIBS_PROFILE=2" ;;\n'
     '              *)                  LIBP_FLAG=" -DRP_LIBS_PROFILE=3" ;;\n'
     '            esac\n'
     '          fi\n'
     '          PD_FLAG=""\n'),
    ('${DISP_FLAG}${PD_FLAG}${CHS_FLAGS}${JAM_FLAG}', '${DISP_FLAG}${PD_FLAG}${LIBP_FLAG}${CHS_FLAGS}${JAM_FLAG}'),
]

def patched(path, edits):
    if not path.exists():
        sys.exit(f"{path} tidak ada -- jalankan dari root repo")
    src = path.read_text(encoding="utf-8")
    if MARK in src:
        return None
    out = src
    for i, (old, new) in enumerate(edits, 1):
        n = out.count(old)
        if n != 1:
            sys.exit(f"GAGAL {path}: potongan #{i} ditemukan {n}x (harus 1x):\n{old[:150]!r}\nTidak ada file yang diubah.")
        out = out.replace(old, new)
    return out

def main():
    jobs = [(WF, patched(WF, WF_EDITS)), (PH, patched(PH, PH_EDITS)), (AB, patched(AB, AB_EDITS))]
    for p, new in jobs:
        if new is None: print(f"= {p}: sudah terpasang, dilewati")
    for p, new in jobs:
        if new is not None: p.write_text(new, encoding="utf-8"); print("+ patched", p)
    if not CONF.exists():
        CONF.write_text(CONF_TEXT, encoding="utf-8"); print("+ dibuat", CONF)

if __name__ == "__main__":
    main()

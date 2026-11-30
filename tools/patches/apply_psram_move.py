#!/usr/bin/env python3
# apply_psram_move.py -- PSRAM_MOVE_V1
# Jalankan dari root repo:  python3 tools/patches/apply_psram_move.py
#
# Memindahkan data statis yang jarang diakses dari RAM internal ke PSRAM (~6,5 KB internal bebas):
#   chess_renphone.ino : chsNet, chsHab, chsBkH/M/C   (EXT_RAM_BSS_ATTR; hanya dipakai di loop/task biasa,
#                        BUKAN di rekursi pencarian chsAiEval*; chess_smp.cpp tidak menyentuhnya)
#   phone.ino          : mjpegFileSizes/ThumbDur/ResumeMs (EXT_RAM_BSS_ATTR; uint32 biasa)
#                        triviaQs (array String -> pointer, dialokasikan di PSRAM saat triviaEnter())
# SENGAJA TIDAK dipindah: emjStage / nyxLineBuf / lineBuf / nesPalette (DMA / jalur render), nofrendo ppu,
# chsAi* (rekursi pencarian), i18nKey/Idx, infZBuf, TCB task (wajib internal), notifHist / nesRomList /
# mjpegFileList (array String: tidak cocok EXT_RAM_BSS_ATTR).
# Aman dijalankan ulang (cek penanda). Jika satu pola tidak cocok, TIDAK ADA berkas yang diubah.
import os, sys

MARK = "PSRAM_MOVE_V1"
PH = os.path.join("firmware", "phone", "phone.ino")
CH = os.path.join("firmware", "phone", "chess_renphone.ino")
CL = "CHANGELOG.md"

def rd(p):
    with open(p, encoding="utf-8", newline="") as f: return f.read()
def wr(p, s):
    with open(p, "w", encoding="utf-8", newline="") as f: f.write(s)
def sub(s, old, new, label):
    n = s.count(old)
    if n != 1: sys.exit("GAGAL: pola '%s' cocok %d kali (harus 1). Tidak ada berkas diubah." % (label, n))
    return s.replace(old, new)
def norm(s):
    nl = "\r\n" if "\r\n" in s else "\n"
    return s.replace("\r\n", "\n"), nl

def main():
    for p in (PH, CH, CL):
        if not os.path.exists(p): sys.exit("GAGAL: %s tidak ada. Jalankan dari root repo." % p)
    if MARK in rd(PH): print("Sudah diterapkan (%s)." % MARK); return

    c, cnl = norm(rd(CH))
    c = sub(c, "static float    chsNet[CHS_NP];\n", "static float    chsNet[CHS_NP] EXT_RAM_BSS_ATTR;   // PSRAM_MOVE_V1\n", "chsNet")
    c = sub(c, "static float    chsHab[CHS_HAB_N];\n", "static float    chsHab[CHS_HAB_N] EXT_RAM_BSS_ATTR;   // PSRAM_MOVE_V1\n", "chsHab")
    c = sub(c, "static uint32_t chsBkH[CHS_BK_N];\nstatic uint16_t chsBkM[CHS_BK_N];\nstatic uint8_t  chsBkC[CHS_BK_N];\n",
               "static uint32_t chsBkH[CHS_BK_N] EXT_RAM_BSS_ATTR;   // PSRAM_MOVE_V1\nstatic uint16_t chsBkM[CHS_BK_N] EXT_RAM_BSS_ATTR;\nstatic uint8_t  chsBkC[CHS_BK_N] EXT_RAM_BSS_ATTR;\n", "chsBk")

    p, pnl = norm(rd(PH))
    p = sub(p, "uint32_t mjpegFileSizes[MJPEG_MAX_FILES];\n", "uint32_t mjpegFileSizes[MJPEG_MAX_FILES] EXT_RAM_BSS_ATTR;   // PSRAM_MOVE_V1\n", "mjpegFileSizes")
    p = sub(p, "uint32_t  mjpegThumbDur[MJPEG_MAX_FILES];  ", "uint32_t  mjpegThumbDur[MJPEG_MAX_FILES] EXT_RAM_BSS_ATTR;  ", "mjpegThumbDur")
    p = sub(p, "uint32_t  mjpegResumeMs[MJPEG_MAX_FILES];  ", "uint32_t  mjpegResumeMs[MJPEG_MAX_FILES] EXT_RAM_BSS_ATTR;  ", "mjpegResumeMs")
    p = sub(p, "TriviaQuestion triviaQs[TRIVIA_MAX_Q];\n",
        "TriviaQuestion* triviaQs = nullptr;   // PSRAM_MOVE_V1: dialokasikan di PSRAM oleh triviaQsEnsure() (dipanggil triviaEnter() & pembangun soal)\n"
        "#include <new>\n"
        "static bool triviaQsEnsure(){\n"
        "  if(triviaQs) return true;\n"
        "  TriviaQuestion* q=(TriviaQuestion*)rpAllocPs(sizeof(TriviaQuestion)*TRIVIA_MAX_Q);\n"
        "  if(!q) return false;\n"
        "  for(int i=0;i<TRIVIA_MAX_Q;i++) new (&q[i]) TriviaQuestion();\n"
        "  triviaQs=q; return true;\n"
        "}\n", "triviaQs")
    p = sub(p, "void triviaEnter(){ triviaPage=TRV_SETUP; triviaCatScrollY=0; }\n",
               "void triviaEnter(){ triviaPage=TRV_SETUP; triviaCatScrollY=0; triviaQsEnsure(); }   // PSRAM_MOVE_V1\n", "triviaEnter")
    p = sub(p, "  String resultsArr = triviaExtractResultsArray(body);\n  String objs[TRIVIA_MAX_Q];\n",
               "  if(!triviaQsEnsure()){ triviaPage=TRV_ERROR; needRedrawNow(); return; }   // PSRAM_MOVE_V1\n"
               "  String resultsArr = triviaExtractResultsArray(body);\n  String objs[TRIVIA_MAX_Q];\n", "trivia builder")

    k, knl = norm(rd(CL))
    k = sub(k, "## Unreleased\n",
        "## Unreleased\n"
        "- Improved: ~6.5 KB less internal static RAM (PSRAM_MOVE_V1). Moved to PSRAM: chess style model and habit table plus personal opening book "
        "(`chsNet`, `chsHab`, `chsBkH/M/C`, 4.5 KB; used at the root of a move and while learning, not inside the search recursion), `triviaQs` (now a "
        "pointer allocated in PSRAM when Trivia opens, 1.7 KB) and the three MJPEG `uint32` lists (0.4 KB). Deliberately left alone: DMA and render buffers, "
        "nofrendo PPU, the chess search stacks, the i18n cache, task control blocks (must stay internal) and the `String` arrays. Not yet compiled or tested on a device.\n", "changelog")

    wr(CH, c.replace("\n", cnl)); wr(PH, p.replace("\n", pnl)); wr(CL, k.replace("\n", knl))
    print("OK: %s diterapkan." % MARK)

main()

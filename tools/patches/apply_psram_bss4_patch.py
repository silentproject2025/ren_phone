#!/usr/bin/env python3
"""PSRAM_BSS_V4: sisa array/objek BSS (nol-init) di RAM internal -> PSRAM (EXT_RAM_BSS_ATTR).

Dasar: ram_report st7796 (laporan statis) + pembacaan kode tiap simbol. Hanya data yang
  - nol-init (tanpa nilai awal selain 0 / "" / {0}), karena .ext_ram.bss tidak memuat nilai awal,
  - hanya disentuh task biasa / loop() (BUKAN ISR, BUKAN IRAM_ATTR, BUKAN buffer DMA),
  - tidak ada di jalur panas per-byte / per-sampel / per-node.

TIER 1 (default)  : data "dingin" -- string, state app, cache kecil. Risiko performa ~nol.
TIER 2 (--warm)   : data "hangat" -- baris blur, state game/home/settings, objek server. Hampir pasti tak terasa
                    karena cache data CPU, tapi diukur dulu di perangkat (lihat docs/psram-bss4.md).

SENGAJA TIDAK DIPINDAH (alasannya ada di docs/psram-bss4.md):
  TCB task (wajib internal), emjStage / nyxLineBuf / lineBuf / nesPalette / nesPalWire (DMA / jalur render),
  chsAi* + chsBd (rekursi pencarian catur, juga dikompilasi di PC harness), rxb di musTask (baca UART 2-3 Mbaud),
  musEq/musWaEq/musWaPk (jalur audio), rxLast/wsSub* (callback audio/WiFi), smM (state allocator SysMem),
  header sprite canvas/homeCache/transShot/wallpaperImg (dibaca tiap panggilan gambar), hwsEng/hwsGen,
  array String (nesRomList, mjpegFileList, updFileList, vaHist), .data berinisialisasi (apps, themes, kb*, S_sfx, *_defaults_list).

Pakai dari root repo:
  python3 tools/patches/apply_psram_bss4_patch.py --check          # cek anchor saja
  python3 tools/patches/apply_psram_bss4_patch.py                  # tier 1
  python3 tools/patches/apply_psram_bss4_patch.py --warm           # tier 1 + 2
Idempoten. Kalau satu anchor tidak cocok persis 1x, TIDAK ADA berkas yang diubah.
"""
import re, sys, pathlib

CHECK = "--check" in sys.argv
WARM = "--warm" in sys.argv
ATTR = "EXT_RAM_BSS_ATTR"
P = pathlib.Path("firmware/phone")

# (tier, file, awalan baris deklarasi persis [setelah strip, tanpa komentar], [nama yang diberi atribut])
SPEC = [
  # ---------------- TIER 1 : dingin ----------------
  (1, "chat_renphone.ino",    "static int               chatHitN = 0, chatHitR[24][4], chatHitIdx[24];", ["chatHitR", "chatHitIdx"]),
  (1, "avatar_renphone.ino",  "static AvEntry   avC[AV_CACHE_N];", ["avC"]),
  (1, "avatar_renphone.ino",  "static char      avQ[AV_Q_N][AV_USER_MAX + 1];", ["avQ"]),
  (1, "heaplog_renphone.ino", "static const char* rphlLabel[RPHL_MAX];", ["rphlLabel"]),
  (1, "heaplog_renphone.ino", "static uint32_t rphlFree[RPHL_MAX];", ["rphlFree"]),
  (1, "heaplog_renphone.ino", "static uint32_t rphlLargest[RPHL_MAX];", ["rphlLargest"]),
  (1, "heaplog_renphone.ino", "static uint32_t rphlTotal[RPHL_MAX];", ["rphlTotal"]),
  (1, "heaplog_renphone.ino", "static uint32_t rphlMin[RPHL_MAX];", ["rphlMin"]),
  (1, "heaplog_renphone.ino", "static uint32_t rphlPsram[RPHL_MAX];", ["rphlPsram"]),
  (1, "heaplog_renphone.ino", "static uint32_t rphlMs[RPHL_MAX];", ["rphlMs"]),
  (1, "heaplog_renphone.ino", "static uint16_t rphlTasks[RPHL_MAX];", ["rphlTasks"]),
  (1, "weather_renphone.ino", "static char     wxaRName[WXA_MAXRES][32];", ["wxaRName"]),
  (1, "weather_renphone.ino", "static char     wxaRReg[WXA_MAXRES][44];", ["wxaRReg"]),
  (1, "weather_renphone.ino", "static char     wxaRLat[WXA_MAXRES][16];", ["wxaRLat"]),
  (1, "weather_renphone.ino", "static char     wxaRLon[WXA_MAXRES][16];", ["wxaRLon"]),
  (1, "brokercfg_renphone.ino", "static char bcH[2][96], bcU[2][64], bcP[2][96];", ["bcH", "bcU", "bcP"]),
  (1, "nyxstore_renphone.ino", "static char     nsErr[96], nsStatus[48];", ["nsErr", "nsStatus"]),
  (1, "nyxstore_renphone.ino", "static bool     nsWantSha = false; static char nsShaCalc[65];", ["nsShaCalc"]),
  (1, "nyxstore_renphone.ino", "static char     nsDir[48], nsTmpPath[96], nsDstPath[96];", ["nsDir", "nsTmpPath", "nsDstPath"]),
  (1, "nyxextras_renphone.ino", "static char     nyxRstBt[160] = \"\";", ["nyxRstBt"]),
  (1, "nyxextras_renphone.ino", "static float nyxEn[NYX_EN_N];", ["nyxEn"]),
  (1, "nyxextras_renphone.ino", "static char nyxSnapNote[180]  = \"\";", ["nyxSnapNote"]),
  (1, "nyxextras_renphone.ino", "static char nyxThPath[64] = \"\";", ["nyxThPath"]),
  (1, "ebook_renphone.ino",   "static uint16_t* ebkCvPool = nullptr; static uint32_t ebkCvKey[EBK_CV_SLOTS]; static int ebkCvNext = 0;", ["ebkCvKey"]),
  (1, "ebook_renphone.ino",   "static EbBook    ebkBook;", ["ebkBook"]),
  (1, "ebook_renphone.ino",   "static char      ebkName[EBK_NAME_LEN];", ["ebkName"]),
  (1, "ebook_renphone.ino",   "static EbLay     ebkLay;", ["ebkLay"]),
  (1, "ebook_renphone.ino",   "static EbBook jb;", ["jb"]),
  (1, "gallery_renphone.ino", "static uint32_t  galSlotTag[GAL_SLOTS];", ["galSlotTag"]),
  (1, "gallery_renphone.ino", "static uint32_t  galSlotUse[GAL_SLOTS];", ["galSlotUse"]),
  (1, "gallery_renphone.ino", "static unsigned long galSlotBorn[GAL_SLOTS];", ["galSlotBorn"]),
  (1, "gallery_renphone.ino", "static char      galPendingPath[GAL_PATH_MAX] = \"\";", ["galPendingPath"]),
  (1, "gallery_renphone.ino", "static char       galScanCur[64], galScanCover[44];", ["galScanCur", "galScanCover"]),
  (1, "gallery_renphone.ino", "static char     galDelDir[64];", ["galDelDir"]),
  (1, "creators_renphone.ino", "static char          crnNames[CRN_MAX][CRN_NAME_LEN];", ["crnNames"]),
  (1, "kamus_renphone.ino",   "static KmsSugs     kmsCur;", ["kmsCur"]),
  (1, "about_renphone.ino",   "static uint8_t        eggLnLen[EGG_MAX_LINES];", ["eggLnLen"]),
  (1, "ina219_renphone.ino",  "static char inaHelp[260];", ["inaHelp"]),
  (1, "backup_renphone.ino",  "static int           bkR[BKR_N][4];", ["bkR"]),
  (1, "gutenberg_renphone.ino", "static bool      gutSelExists = false; static char gutSelName[96] = \"\";", ["gutSelName"]),
  (1, "gutenberg_renphone.ino", "static char      gutMsg[64] = \"\";", ["gutMsg"]),
  (1, "gutenberg_renphone.ino", "static char      gutDiag[96] = \"\";", ["gutDiag"]),
  (1, "gutenberg_renphone.ino", "static char      gutCT[64] = \"\";", ["gutCT"]),
  (1, "gutenberg_renphone.ino", "static char      gutPartUrl[GUT_URL_LEN + 8] = \"\";", ["gutPartUrl"]),
  (1, "gutenberg_renphone.ino", "static char      gutDoneName[96] = \"\";", ["gutDoneName"]),
  (1, "gutenberg_renphone.ino", "static GutReg    gutReg[GUT_REG_N];", ["gutReg"]),
  (1, "gutenberg_renphone.ino", "static uint8_t   gutHave[GUT_CAP];", ["gutHave"]),
  (1, "camera_renphone.ino",  "static char      camLastPhoto[64] = \"\";", ["camLastPhoto"]),
  (1, "camera_renphone.ino",  "static char      camLastVideo[64] = \"\";", ["camLastVideo"]),
  (1, "camera_renphone.ino",  "static char      camRecPath[64] = \"\";", ["camRecPath"]),
  (1, "call_renphone.ino",    "static char              callReqArg[72] = \"\";", ["callReqArg"]),
  (1, "call_renphone.ino",    "static char     callScanName[CALL_SCAN_MAX][24];", ["callScanName"]),
  (1, "call_renphone.ino",    "static char     callScanIp[CALL_SCAN_MAX][16];", ["callScanIp"]),
  (1, "call_renphone.ino",    "static char tHost[64] = \"\", tHostName[64] = \"\", tUser[40] = \"\", tPass[40] = \"\", tName[24] = \"\";",
                              ["tHost", "tHostName", "tUser", "tPass", "tName"]),
  (1, "call_renphone.ino",    "static char tProxyName[64] = \"\";", ["tProxyName"]),
  (1, "call_renphone.ino",    "static char     authNonceLast[80] = \"\"; static uint32_t authNc = 0;", ["authNonceLast"]),
  (1, "call_renphone.ino",    "static char      turnUser[100], turnPass[100], turnRealm[80], turnNonce[130];",
                              ["turnUser", "turnPass", "turnRealm", "turnNonce"]),
  (1, "theme_renphone.ino",   "static char              thKey[96] = \"\";", ["thKey"]),
  (1, "voiceai_renphone.ino", "static char   vaErrBuf[64]   = \"\";", ["vaErrBuf"]),
  (1, "musicbt_renphone.ino", "static int           musHist[16];", ["musHist"]),
  (1, "musicbt_renphone.ino", "static char          musNetTitle[64] = \"\";", ["musNetTitle"]),
  (1, "musicbt_renphone.ino", "static char          musCoverPath[96];", ["musCoverPath"]),
  (1, "musicbt_renphone.ino", "static char              lyTitle[64] = \"\", lyArtist[40] = \"\", lyPath[96] = \"\";", ["lyTitle", "lyArtist", "lyPath"]),
  (1, "musicbt_renphone.ino", "static char              lyNT[64], lyNA[40];", ["lyNT", "lyNA"]),
  (1, "musicbt_renphone.ino", "static char    ryvInfo[96] = \"\";", ["ryvInfo"]),
  (1, "musicbt_renphone.ino", "static char line[JAM_TITLE_LEN + JAM_ARTIST_LEN + JAM_URL_LEN + JAM_IMG_LEN + 24];", ["line"]),
  (1, "musjam.h",             "static char              jamCvUrl[JAM_IMG_LEN];", ["jamCvUrl"]),
  (1, "musjam.h",             "static char              jamAQ[64], jamATag[16];", ["jamAQ", "jamATag"]),
  (1, "musspk.h",             "static char              spkCmdPath[128];", ["spkCmdPath"]),
  (1, "phone.ino",            "char WIFI_SSID[64]=\"\", WIFI_PASSWORD[64]=\"\";", ["WIFI_SSID", "WIFI_PASSWORD"]),
  (1, "phone.ino",            "ScannedWifi scannedWifis[MAX_SCANNED_WIFI];", ["scannedWifis"]),
  (1, "phone.ino",            "uint32_t updFileSizes[UPDATE_MAX_FILES];", ["updFileSizes"]),
  (1, "phone.ino",            "uint8_t  hwmonHist0[HWMON_HIST_LEN], hwmonHist1[HWMON_HIST_LEN];", ["hwmonHist0", "hwmonHist1"]),
  (1, "sat_renphone.ino",     "static SatPass satPass[SAT_MAX_PASS];", ["satPass"]),
  (1, "sat_renphone.ino",     "static SatPass satPassTmp[SAT_MAX_PASS];", ["satPassTmp"]),
  (1, "features_renphone.ino", "static unsigned long swLaps[SW_MAX_LAPS];", ["swLaps"]),
  (1, "remote_renphone.ino",  "static uint8_t  rcEvT[RC_EV_MAX];", ["rcEvT"]),
  (1, "remote_renphone.ino",  "static int16_t  rcEvX[RC_EV_MAX], rcEvY[RC_EV_MAX];", ["rcEvX", "rcEvY"]),

  # ---------------- TIER 2 : hangat (--warm) ----------------
  (2, "musicbt_renphone.ino", "static uint16_t rowBE[WPB_MAX_W];", ["rowBE"]),      # 2 kemunculan -> ditangani khusus (lihat DUP)
  (2, "phone.ino",            "static uint16_t rowBE[WPB_MAX_W];", ["rowBE"]),
  (2, "phone.ino",            "int settRT[SETT_MAXROWS], settRG[SETT_MAXROWS], settRY[SETT_MAXROWS], settRH[SETT_MAXROWS], settRA[SETT_MAXROWS];",
                              ["settRT", "settRG", "settRY", "settRH", "settRA"]),
  (2, "phone.ino",            "const char* settRL[SETT_MAXROWS];", ["settRL"]),
  (2, "phone.ino",            "int  homeOrder[APP_COUNT];", ["homeOrder"]),
  (2, "phone.ino",            "int  homeVis[APP_COUNT];", ["homeVis"]),
  (2, "phone.ino",            "int homeShow[APP_COUNT];", ["homeShow"]),
  (2, "phone.ino",            "int homeFilteredIdx[APP_COUNT];", ["homeFilteredIdx"]),
  (2, "phone.ino",            "int appNotifCount[APP_COUNT] = {0};", ["appNotifCount"]),
  (2, "phone.ino",            "unsigned long appLastUsedMs[APP_COUNT] = {0};", ["appLastUsedMs"]),
  (2, "phone.ino",            "unsigned long appBounceMs[APP_COUNT] = {0};", ["appBounceMs"]),
  (2, "phone.ino",            "InfBlood infBlood[INF_MAX_BLOOD];", ["infBlood"]),
  (2, "phone.ino",            "InfEnemy infEnemies[INF_MAX_ENEMIES];", ["infEnemies"]),
  (2, "phone.ino",            "InfFireball infFireballs[INF_MAX_FIREBALLS];", ["infFireballs"]),
  (2, "phone.ino",            "InfItem infItems[INF_MAX_ITEMS];", ["infItems"]),
  (2, "phone.ino",            "float infEmberBaseX[INF_EMBER_COUNT], infEmberSeed[INF_EMBER_COUNT];", ["infEmberBaseX", "infEmberSeed"]),
  (2, "phone.ino",            "bool mazePellet[MAZE_ROWS][MAZE_COLS];", ["mazePellet"]),
  (2, "phone.ino",            "MazeGhost mazeGhosts[MAZE_MAX_GHOSTS];", ["mazeGhosts"]),
  (2, "phone.ino",            "BootStar bootStars[BOOT_STAR_N];", ["bootStars"]),
  (2, "phone.ino",            "WebServer webServer(80);", ["webServer"]),
  (2, "gamepad_renphone.ino", "static WebSocketsServer padWs(81);", ["padWs"]),
  (2, "nyxapp_renphone.ino",  "static nyx::MemMgr   nyxMM;", ["nyxMM"]),
  (2, "nyxapp_renphone.ino",  "static nyx::Host     nyxHost;", ["nyxHost"]),
  (2, "nyxapp_renphone.ino",  "static nyx::Backend  nyxBE;", ["nyxBE"]),
  (2, "ppu_engine_renphone.ino", "static NyxSprite nyxPpuSprites[NYX_PPU_MAX_SPRITES];", ["nyxPpuSprites"]),
  (2, "ppu_engine_renphone.ino", "static float ppuEntX[PPU_DEMO_MAX_ENT], ppuEntY[PPU_DEMO_MAX_ENT];", ["ppuEntX", "ppuEntY"]),
  (2, "ppu_engine_renphone.ino", "static float ppuEntVX[PPU_DEMO_MAX_ENT], ppuEntVY[PPU_DEMO_MAX_ENT];", ["ppuEntVX", "ppuEntVY"]),
  (2, "avi_renphone.ino",     "static uint32_t aviVqSize[AVI_SLOTS_MAX];", ["aviVqSize"]),
  (2, "avi_renphone.ino",     "static uint32_t aviVqIdx[AVI_SLOTS_MAX];", ["aviVqIdx"]),
]
# deklarasi yang sah muncul lebih dari sekali (variabel lokal-statis bernama sama di fungsi berbeda): {(file, awalan): jumlah}
DUP = {("musicbt_renphone.ino", "static uint16_t rowBE[WPB_MAX_W];"): 2}

def add_attr(line, names):
    """Sisipkan ATTR setelah dimensi tiap nama. Mengembalikan (baris_baru, jumlah_diubah)."""
    n = 0
    for nm in names:
        # objek dengan argumen konstruktor: atribut SEBELUM nama  ->  "WebServer EXT_RAM_BSS_ATTR webServer(80);"
        ctor = re.compile(r'\b' + re.escape(nm) + r'\s*\((?!.*\bEXT_RAM_BSS_ATTR\b)')
        if ctor.search(line) and not re.search(r'\b' + re.escape(nm) + r'\s*\[', line):
            new, c = re.subn(r'\b(' + re.escape(nm) + r')\b(?=\s*\()', ATTR + r' \1', line, count=1)
            if c: line = new; n += 1
            continue
        pat = re.compile(r'(\b' + re.escape(nm) + r'\b(?:\s*\[[^\]]*\])*)(?!\s*' + ATTR + r')')
        new, c = pat.subn(lambda m: m.group(1) + " " + ATTR, line, count=1)
        if c: line = new; n += 1
    return line, n

cache, bad, plan = {}, 0, []
for tier, fn, prefix, names in SPEC:
    if tier == 2 and not WARM: continue
    f = P / fn
    if fn not in cache:
        if not f.exists(): print(f"GAGAL   {fn}: berkas tidak ada (jalankan dari root repo)"); sys.exit(1)
        with open(f, encoding="utf-8", newline="") as fh: cache[fn] = fh.read()
    text = cache[fn]
    lines = text.split("\n")
    want = DUP.get((fn, prefix), 1)
    idx = [i for i, l in enumerate(lines) if l.lstrip().startswith(prefix)]
    if len(idx) != want:
        def _done(nm):   # sudah dipasang? "nama[dim] ATTR" atau "ATTR nama(" (objek ber-konstruktor)
            return re.search(r'\b' + re.escape(nm) + r'\b(?:\s*\[[^\]]*\])*\s*' + ATTR, text) or \
                   re.search(ATTR + r'\s+' + re.escape(nm) + r'\s*\(', text)
        if len(idx) == 0 and all(_done(nm) for nm in names):
            print(f"sudah   {fn}: {', '.join(names)}"); continue
        print(f"GAGAL   {fn}: '{prefix[:60]}' ditemukan {len(idx)}x (harus {want}x)"); bad += 1; continue
    changed = 0
    for i in idx:
        ln = lines[i]
        # pisahkan komentar // di ujung supaya regex tidak menyentuhnya
        cut = ln.find("//")
        code, tail = (ln, "") if cut < 0 else (ln[:cut], ln[cut:])
        new, c = add_attr(code, names)
        if c: lines[i] = new + tail; changed += c
    if changed == 0:
        print(f"sudah   {fn}: {', '.join(names)}"); continue
    if changed != len(names) * len(idx):
        print(f"GAGAL   {fn}: sebagian nama tidak cocok di '{prefix[:50]}'"); bad += 1; continue
    cache[fn] = "\n".join(lines)
    plan.append((tier, fn, names))
    print(f"{'cocok  ' if CHECK else 'pasang '} T{tier} {fn}: {', '.join(names)}")

if bad:
    print(f"PSRAM_BSS_V4: {bad} anchor GAGAL -- tidak ada berkas diubah"); sys.exit(1)
if not CHECK:
    for fn, t in cache.items():
        with open(P / fn, "w", encoding="utf-8", newline="") as fh: fh.write(t)
print("PSRAM_BSS_V4:", "cek OK" if CHECK else "selesai", f"({len(plan)} deklarasi{', tier 1+2' if WARM else ', tier 1'})")

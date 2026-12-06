#!/usr/bin/env python3
# apply_voiceai_search.py -- VA_SEARCH_V1
# Jalankan dari root repo:  python3 apply_voiceai_search.py   (--check = cek anchor saja, tidak menulis)
#
# Suara AI (Gemini Live, WebSocket) bisa mencari di internet lewat "Grounding with Google Search":
#   - Saklar baru di Pilih suara > tab Model: chip "Pencarian internet: Nyala / Mati". BAWAAN: MATI.
#   - Kalau nyala, pesan setup Live ditambah  "tools":[{"googleSearch":{}}]  (pencarian dijalankan di sisi server Google,
#     firmware tidak perlu menangani tool call).
#   - Disimpan di FFat /voiceai.cfg sebagai baris  search=1  (berkas lama tanpa baris ini = mati).
#   - Kalau server menutup sambungan dengan kode 1011 saat pencarian nyala (kuota grounding free tier dilaporkan 0 di model
#     Live 3.x), pencarian dimatikan di RAM (tidak disimpan), layar menampilkan pesannya, dan ketukan berikutnya tersambung
#     tanpa pencarian.
#   - AI Chat tidak terpengaruh (pencariannya diatur patch apply_ai_search.py).
#   BELUM DICOMPILE / DITES DI BOARD.
import os, sys

M = "VA_SEARCH_V1"
F_VA = os.path.join("firmware", "phone", "voiceai_renphone.ino")
F_CL = "CHANGELOG.md"
F_DOC = os.path.join("docs", "features", "voice-and-ai.md")
CHECK = "--check" in sys.argv


def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)


def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)


if not os.path.exists(F_VA): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % F_VA)
va = rd(F_VA)
if M in va: print("sudah terpasang"); sys.exit(0)
if "VA_VOICE_PICK_V1" not in va: sys.exit("GAGAL: butuh VA_VOICE_PICK_V1 (apply_voice_pick_patch.py) lebih dulu.")

# ---- 1) state ----
va = sub(va,
    'static uint8_t vaPickTab = 0, vaPickPage = 0;          // tab 0 Wanita, 1 Pria, 2 Model\n',
    'static uint8_t vaPickTab = 0, vaPickPage = 0;          // tab 0 Wanita, 1 Pria, 2 Model\n'
    'static bool    vaSearchOn = false;                     // ' + M + ': Live memakai Google Search (bawaan mati; disimpan di /voiceai.cfg baris search=)\n',
    "state")

# ---- 2) simpan ----
va = sub(va,
    'String cur = String("voice=") + vaVoiceName + "\\nlmodel=" + vaLiveModelId + "\\ntmodel=" + vaTtsModelId + "\\n";',
    'String cur = String("voice=") + vaVoiceName + "\\nlmodel=" + vaLiveModelId + "\\ntmodel=" + vaTtsModelId + "\\nsearch=" + (vaSearchOn ? "1" : "0") + "\\n";   // ' + M,
    "prefs save")

# ---- 3) muat ----
va = sub(va, '  String v, lm, tm;\n  bool fromFile = false;',
             '  String v, lm, tm, se;\n  bool fromFile = false;', "prefs load vars")
va = sub(va, 'tm = vaCfgGet(t, "tmodel"); fromFile = true;',
             'tm = vaCfgGet(t, "tmodel"); se = vaCfgGet(t, "search"); fromFile = true;', "prefs load read")
va = sub(va,
    '  if ((i = vaTableFind(VA_TM_ID, VA_TM_N, tm.c_str())) >= 0) strcpy(vaTtsModelId, VA_TM_ID[i]);\n',
    '  if ((i = vaTableFind(VA_TM_ID, VA_TM_N, tm.c_str())) >= 0) strcpy(vaTtsModelId, VA_TM_ID[i]);\n'
    '  vaSearchOn = (se == "1");                              // ' + M + '\n',
    "prefs load apply")

# ---- 4) pesan setup Live ----
va = sub(va,
    '    "\\"inputAudioTranscription\\":{},\\"outputAudioTranscription\\":{}}}", vaLiveModelId, vaVoiceName);',
    '    "\\"inputAudioTranscription\\":{},\\"outputAudioTranscription\\":{}%s}}", vaLiveModelId, vaVoiceName,\n'
    '    vaSearchOn ? ",\\"tools\\":[{\\"googleSearch\\":{}}]" : "");   // ' + M,
    "live setup json")

# ---- 5) kuota / ditolak server -> matikan pencarian di RAM ----
va = sub(va,
    'snprintf(m, sizeof(m), "Ditutup server (%d) %s", code, rs);\n          vaSetErr(m);',
    'snprintf(m, sizeof(m), "Ditutup server (%d) %s", code, rs);\n'
    '          if (vaSearchOn && code == 1011) { vaSearchOn = false; snprintf(m, sizeof(m), "Pencarian ditolak server (kuota?), dimatikan"); }   // ' + M + ': tidak disimpan; ketuk lagi = tanpa pencarian\n'
    '          vaSetErr(m);',
    "close frame")

# ---- 6) UI: rect + gambar + sentuh ----
va = sub(va,
    'static bool vaPkHit(int x, int y, int rx, int ry, int rw, int rh) {',
    'static void vaPkSeRect(int* x, int* y, int* w, int* h) {   // ' + M + ': chip saklar pencarian, di bawah catatan model\n'
    '  int tx, ty, tw, th; vaPkTmRect(0, &tx, &ty, &tw, &th);\n'
    '  *x = 8; *y = ty + th + 32; *w = SCR_W - 16; *h = 22;\n'
    '}\n'
    'static bool vaPkHit(int x, int y, int rx, int ry, int rw, int rh) {',
    "se rect")
va = sub(va,
    '    vaPkNote(s, y + h + 18, RPTR("Dipakai di sambungan Live berikutnya"));\n',
    '    vaPkNote(s, y + h + 18, RPTR("Dipakai di sambungan Live berikutnya"));\n'
    '    vaPkSeRect(&x, &y, &w, &h);                          // ' + M + '\n'
    '    vaChip(s, x, y, w, h, vaSearchOn ? RPTR("Pencarian internet: Nyala") : RPTR("Pencarian internet: Mati"), vaSearchOn);\n'
    '    s.setTextColor(T().subtext);\n'
    '    vaPkNote(s, y + h + 8, RPTR("Free tier: kuota bisa 0, sambungan putus"));\n',
    "se draw")
va = sub(va,
    '    }\n  }\n}\n\nvoid drawVoiceAi(LGFX_Sprite& s) {',
    '    }\n'
    '    vaPkSeRect(&rx, &ry, &rw, &rh);                      // ' + M + '\n'
    '    if (vaPkHit(x, y, rx, ry, rw, rh)) { vaSearchOn = !vaSearchOn; vaPkChanged(); return; }\n'
    '  }\n}\n\nvoid drawVoiceAi(LGFX_Sprite& s) {',
    "se touch")

# ---- 7) CHANGELOG + docs ----
cl = rd(F_CL) if os.path.exists(F_CL) else None
if cl is not None and "## Unreleased\n" in cl and M not in cl:
    entry = ("- New: Suara AI (Live) can search the web (VA_SEARCH_V1). *Pilih suara > Model* has a new chip, *Pencarian internet: Nyala / Mati* (default off). "
             "When on, the Live setup message carries `\"tools\":[{\"googleSearch\":{}}]`, so Gemini searches on Google's side and the answer comes back as normal audio. "
             "The choice is kept in `/voiceai.cfg` (`search=1`). If the server closes the connection with code 1011 while search is on (the free tier can have no grounding quota on "
             "Live 3.x models), search is switched off in RAM, the screen says so, and the next tap connects without search. AI Chat is separate (`apply_ai_search.py`). "
             "Not yet compiled or tested on a device. Script: `apply_voiceai_search.py`\n")
    cl = cl.replace("## Unreleased\n", "## Unreleased\n" + entry, 1)
doc = rd(F_DOC) if os.path.exists(F_DOC) else None
if doc is not None and M not in doc:
    anchor = "**Voice and model picker (`VA_VOICE_PICK_V1`, `BETA`).**"
    if doc.count(anchor) == 1:
        doc = doc.replace(anchor,
            "**Web search in Suara AI (VA_SEARCH_V1, `BETA`).** *Pilih suara > Model* has a *Pencarian internet* chip (default off). When on, Gemini can search Google while it answers "
            "(for example today's gold price). It needs search quota on your API key: on the free tier Live 3.x models may have none, and the server then closes the connection "
            "(code 1011). The phone says so, switches search off for that session and the next tap connects without it. The setting is kept in `/voiceai.cfg`.\n\n" + anchor, 1)
    else:
        doc = None

if CHECK:
    print("OK: semua anchor cocok (tidak ada yang ditulis).")
    sys.exit(0)

wr(F_VA, va)
if cl is not None: wr(F_CL, cl)
if doc is not None: wr(F_DOC, doc)
print("OK: VA_SEARCH_V1 terpasang. Build firmware, lalu nyalakan di Suara AI > chip suara > tab Model.")

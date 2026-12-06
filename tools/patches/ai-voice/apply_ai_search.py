#!/usr/bin/env python3
# apply_ai_search.py -- AI_SEARCH_V1
# Jalankan dari root repo:  python3 apply_ai_search.py   (--check = cek anchor saja, tidak menulis)
#
# AI Chat (Gemini) bisa mencari di internet sebelum menjawab lewat "Grounding with Google Search":
#   - Payload doGeminiHttpRequest() ditambah  "tools":[{"google_search":{}}]  (Gemini yang memutuskan perlu mencari atau tidak).
#   - Hanya untuk AI Chat. Catur (gemModelOverride) TIDAK memakai pencarian.
#   - Kalau API menolak (HTTP 429 / 400 / 403, mis. kuota grounding free tier = 0 di model 3.x), pencarian
#     dimatikan 10 menit dan percobaan berikutnya (retry bawaan, maks 3x) memakai payload biasa tanpa tools,
#     jadi AI Chat tetap menjawab (tanpa pencarian) dan tidak error.
#   - AI_SOFT_TIMEOUT_MS 15000 -> 22000 karena jawaban dengan pencarian lebih lama (hard timeout 30000 tidak berubah).
#   - Suara AI (Live, WebSocket) TIDAK diubah: di model Live 3.x kuota grounding free tier dilaporkan 0 dan koneksi
#     bisa putus, jadi tidak dinyalakan otomatis.
#   - Saran: pilih model "2.5 Flash" di AI Chat (kuota grounding model 2.5 ikut kuota harian model biasa).
#   BELUM DICOMPILE / DITES DI BOARD.
import os, sys

M = "AI_SEARCH_V1"
F_PHONE = os.path.join("firmware", "phone", "phone.ino")
F_CL = "CHANGELOG.md"
F_DOC = os.path.join("docs", "features", "voice-and-ai.md")
CHECK = "--check" in sys.argv


def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)


def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)


if not os.path.exists(F_PHONE): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % F_PHONE)
ph = rd(F_PHONE)
if M in ph: print("sudah terpasang"); sys.exit(0)

# ---- 1) timeout lunak lebih longgar ----
ph = sub(ph,
    'const unsigned long AI_SOFT_TIMEOUT_MS = 15000; // 15s -> paksa putus socket',
    'const unsigned long AI_SOFT_TIMEOUT_MS = 22000; // 22s -> paksa putus socket (' + M + ': dulu 15s; jawaban dengan pencarian lebih lama)',
    "AI_SOFT_TIMEOUT_MS")

# ---- 2) state, tepat sebelum doGeminiHttpRequest ----
STATE = r'''// =====================================================================
//  AI_SEARCH_V1 -- AI Chat mencari di internet (Grounding with Google Search) sebelum menjawab.
//  aiSearchOn      : saklar (true = nyala). Hanya AI Chat; catur (gemModelOverride) tidak memakainya.
//  aiSearchOffUntil: kalau API menolak payload ber-tools (429/400/403), pencarian dimatikan 10 menit dan
//                    percobaan berikutnya memakai payload biasa, jadi AI Chat tetap menjawab tanpa pencarian.
//  BELUM DICOMPILE / DITES DI BOARD.
// =====================================================================
static bool aiSearchOn = true;
static unsigned long aiSearchOffUntil = 0;           // 0 = tidak diblokir
static bool aiSearchBlocked() { return aiSearchOffUntil != 0 && (int32_t)(millis() - aiSearchOffUntil) < 0; }

'''
ph = sub(ph, 'bool doGeminiHttpRequest(const String& promptText, String& outResponse) {\n',
         STATE + 'bool doGeminiHttpRequest(const String& promptText, String& outResponse) {\n'
         '  const bool useSearch = aiSearchOn && !(gemModelOverride && gemModelOverride[0]) && !aiSearchBlocked();   // ' + M + '\n',
         "doGeminiHttpRequest signature")

# ---- 3) payload: tambah tools ----
ph = sub(ph, 'jsonPayload.reserve(escapedPrompt.length() + 40);',
         'jsonPayload.reserve(escapedPrompt.length() + 80);', "jsonPayload.reserve")
ph = sub(ph, 'jsonPayload += "\\"}]}]}";',
         'jsonPayload += useSearch ? "\\"}]}],\\"tools\\":[{\\"google_search\\":{}}]}" : "\\"}]}]}";   // ' + M,
         "jsonPayload close")

# ---- 4) fallback kalau ditolak ----
ph = sub(ph,
    '      outResponse = "HTTP Error " + String(httpCode) + ": " + errBody.substring(0, 150);',
    '      outResponse = "HTTP Error " + String(httpCode) + ": " + errBody.substring(0, 150);\n'
    '      if (useSearch && (httpCode == 429 || httpCode == 400 || httpCode == 403)) {   // ' + M + ': tools ditolak -> retry tanpa pencarian\n'
    '        aiSearchOffUntil = millis() + 600000UL; if (aiSearchOffUntil == 0) aiSearchOffUntil = 1;\n'
    '        Serial.printf("[Gemini] pencarian ditolak (HTTP %d), dimatikan 10 menit\\n", httpCode);\n'
    '      }',
    "error branch")

# ---- 5) CHANGELOG + docs ----
cl = rd(F_CL) if os.path.exists(F_CL) else None
if cl is not None and "## Unreleased\n" in cl and M not in cl:
    entry = ("- New: AI Chat can search the web before answering (AI_SEARCH_V1). The request now carries `\"tools\":[{\"google_search\":{}}]` "
             "(Grounding with Google Search), so Gemini decides when a search is needed (for example today's gold price). AI Chat only: Chess keeps "
             "its plain request and Suara AI (Live) is unchanged. If the API refuses the tool (HTTP 429, 400 or 403, for example when the free tier has no "
             "grounding quota on a 3.x model), search is switched off for 10 minutes and the retry sends the plain request, so AI Chat still answers, without "
             "search. The soft timeout is 22 s (was 15 s) because answers with search take longer. Model 2.5 Flash is the safest choice on the free tier. "
             "Not yet compiled or tested on a device. Script: `apply_ai_search.py`\n")
    cl = cl.replace("## Unreleased\n", "## Unreleased\n" + entry, 1)
doc = rd(F_DOC) if os.path.exists(F_DOC) else None
if doc is not None and M not in doc:
    anchor = "**Screen layout (CHAT_UI_V2).**"
    if doc.count(anchor) == 1:
        doc = doc.replace(anchor,
            "**Web search (AI_SEARCH_V1).** AI Chat sends the Google Search tool with every question, so Gemini can look things up when it needs current facts. "
            "If your API key has no search quota for the chosen model (common on the free tier with 3.x models), the phone turns search off for 10 minutes and answers without it. "
            "Model 2.5 Flash is the safest choice. Chess and Suara AI do not use search.\n\n" + anchor, 1)
    else:
        doc = None

if CHECK:
    print("OK: semua anchor cocok (tidak ada yang ditulis).")
    sys.exit(0)

wr(F_PHONE, ph)
if cl is not None: wr(F_CL, cl)
if doc is not None: wr(F_DOC, doc)
print("OK: AI_SEARCH_V1 terpasang. Build firmware, lalu pilih model 2.5 Flash di AI Chat.")

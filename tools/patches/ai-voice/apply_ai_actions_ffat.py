#!/usr/bin/env python3
# apply_ai_actions_ffat.py -- NYX_AI_ACT_V1 + AI_MEM_FFAT_V1
# Jalankan dari root repo:  python3 apply_ai_actions_ffat.py   (--check = cek anchor saja)
#  1) AI_MEM_FFAT_V1 : riwayat AI Chat disimpan ke FFat bila SD tidak terdeteksi. Task Gemini (stack PSRAM) TIDAK
#                      menyentuh flash: ia hanya baca/tulis String RAM; baca & tulis FFat dilakukan loop utama.
#  2) NYX_AI_ACT_V1  : AI Chat bisa BERINTERAKSI, bukan cuma buka app:
#       - music play name=<judul>  (putar lagu tertentu dari daftar)
#       - note add|replace|clear|open text=...   (tulis ke Notepad)
#       - pomodoro start|pause|reset|skip focus=15|25|45|50
#       - notif clear
#       - STATUS HP kini memuat: isi catatan, notifikasi terbaru, daftar lagu, status Pomodoro
#         sehingga AI bisa menjawab "apa isi catatanku", "ada notif apa", "putar lagu X".
import os, sys
M = "NYX_AI_ACT_V1"
PH = os.path.join("firmware", "phone")
F_PHONE = os.path.join(PH, "phone.ino")
F_NYX = os.path.join(PH, "nyxextras_renphone.ino")
F_NOTIF = os.path.join(PH, "phone_notif_center.ino")
F_FACT = os.path.join(PH, "factory_renphone.ino")
CHECK = "--check" in sys.argv
def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)
for p in (F_PHONE, F_NYX, F_NOTIF, F_FACT):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
ph, nx, nf, fc = rd(F_PHONE), rd(F_NYX), rd(F_NOTIF), rd(F_FACT)
if M in nx: print("sudah terpasang"); sys.exit(0)

# ============ 1) phone.ino : memori AI -> FFat ============
ph = sub(ph, 'String loadAiMemory(){\n  if(!sdReady) return "";\n',
r'''// AI_MEM_FFAT_V1: SD tidak ada -> riwayat dijaga di RAM (aiMemRam) dan disalin ke flash internal (FFat).
// ATURAN: task Gemini ber-stack PSRAM DILARANG menyentuh flash (assert cache). Task hanya membaca/menulis
// String di RAM; baca FFat (aiMemFfLoadOnce) dan tulis FFat (aiMemFfPoll) HANYA dari loop utama.
#define AI_MEMORY_FF_TMP  "/ai_memory.tmp"
#define AI_MEMORY_RAM_CAP 6144   // batas total riwayat di RAM/FFat (byte)
#define AI_MEMORY_ANS_CAP 1200   // satu jawaban disimpan maksimal segini (hemat flash & RAM)
void nyxSnapRefresh();           // NYX_AI_ACT_V1 (nyxextras_renphone.ino)
static String aiMemRam;
static bool   aiMemFfLoaded = false;
static volatile bool aiMemFfDirty = false;
static unsigned long aiMemFfDirtyMs = 0;

static void aiMemRamTrim(){
  const String sep = "\n---\n";
  for(;;){
    int n = 0, idx = 0;
    while((idx = aiMemRam.indexOf(sep, idx)) >= 0){ n++; idx += sep.length(); }
    if(n <= AI_MEMORY_MAX_ENTRIES && (int)aiMemRam.length() <= AI_MEMORY_RAM_CAP) break;
    int p = aiMemRam.indexOf(sep);
    if(p < 0){ aiMemRam = ""; break; }
    aiMemRam.remove(0, p + sep.length());
  }
}
static String aiMemRamTail(){
  String c = aiMemRam;
  if((int)c.length() > AI_MEMORY_MAX_CHARS){
    c = c.substring(c.length() - AI_MEMORY_MAX_CHARS);
    int fb = c.indexOf("\n---\n");
    if(fb >= 0) c = c.substring(fb + 5);
  }
  return c;
}
static void aiMemRamAppend(const String& q, const String& a){
  String aa = a;
  if((int)aa.length() > AI_MEMORY_ANS_CAP){
    aa = aa.substring(0, AI_MEMORY_ANS_CAP);
    int L = (int)aa.length();
    while(L > 0 && (((uint8_t)aa[L-1]) & 0xC0) == 0x80) L--;   // buang byte lanjutan UTF-8 yang kepotong
    if(L > 0 && (((uint8_t)aa[L-1]) & 0xC0) == 0xC0) L--;       // dan byte awalnya
    aa.remove(L);
    aa += "..";
  }
  aiMemRam += "User: " + q + "\n";
  aiMemRam += "AI: " + aa + "\n---\n";
  aiMemRamTrim();
  aiMemFfDirty = true; aiMemFfDirtyMs = millis();
}
// loop utama saja (dipanggil triggerGeminiAI sebelum task dibuat)
void aiMemFfLoadOnce(){
  if(aiMemFfLoaded) return;
  aiMemFfLoaded = true;
  if(sdReady || !ffatReady) return;
  const char* src = FFat.exists(AI_MEMORY_PATH) ? AI_MEMORY_PATH : (FFat.exists(AI_MEMORY_FF_TMP) ? AI_MEMORY_FF_TMP : nullptr);
  if(!src) return;
  File f = FFat.open(src, FILE_READ);
  if(!f || f.isDirectory()){ if(f) f.close(); return; }
  if(f.size() > 3 * AI_MEMORY_RAM_CAP){ f.close(); return; }   // berkas aneh -> abaikan
  String c = f.readString(); f.close();
  if(c.length() && !c.startsWith("User: ")) c = "";
  aiMemRam = c; aiMemRamTrim();
}
// loop utama saja (dipanggil nyxExtrasLoopPoll): salin RAM -> FFat lewat berkas sementara + rename
void aiMemFfPoll(){
  if(!aiMemFfDirty || aiLoading) return;
  if((long)(millis() - aiMemFfDirtyMs) < 800L) return;
  aiMemFfDirty = false;
  if(sdReady || !ffatReady) return;
  File w = FFat.open(AI_MEMORY_FF_TMP, FILE_WRITE);
  if(!w){ aiMemFfDirty = true; aiMemFfDirtyMs = millis() + 10000UL; return; }
  size_t n = w.print(aiMemRam);
  w.close();
  if(n != (size_t)aiMemRam.length()){
    FFat.remove(AI_MEMORY_FF_TMP);
    aiMemFfDirty = true; aiMemFfDirtyMs = millis() + 10000UL;   // FFat penuh/gagal -> coba lagi 10 dtk kemudian
    return;
  }
  if(FFat.exists(AI_MEMORY_PATH)) FFat.remove(AI_MEMORY_PATH);
  FFat.rename(AI_MEMORY_FF_TMP, AI_MEMORY_PATH);
}

String loadAiMemory(){
  if(!sdReady) return aiMemRamTail();   // AI_MEM_FFAT_V1
''', "loadAiMemory")
ph = sub(ph, 'void appendAiMemory(const String& q, const String& a){\n  if(!sdReady) return;\n',
 'void appendAiMemory(const String& q, const String& a){\n  if(!sdReady){ aiMemRamAppend(q, a); return; }   // AI_MEM_FFAT_V1\n', "appendAiMemory")
ph = sub(ph, 'void clearAiMemory(){\n  if(!sdReady) return;\n  SD_MMC.remove(AI_MEMORY_PATH);\n}',
r'''void clearAiMemory(){   // loop utama saja (tombol Baru)
  aiMemRam = ""; aiMemFfDirty = false; aiMemFfLoaded = true;   // AI_MEM_FFAT_V1
  if(ffatReady){
    if(FFat.exists(AI_MEMORY_PATH))   FFat.remove(AI_MEMORY_PATH);
    if(FFat.exists(AI_MEMORY_FF_TMP)) FFat.remove(AI_MEMORY_FF_TMP);
  }
  if(sdReady) SD_MMC.remove(AI_MEMORY_PATH);
}''', "clearAiMemory")
ph = sub(ph, '  aiLastPrompt = aiPrompt;\n  aiPrompt = "";\n',
 '  aiLastPrompt = aiPrompt;\n  aiPrompt = "";\n  aiMemFfLoadOnce();   // AI_MEM_FFAT_V1: baca riwayat dari FFat (sekali) di loop utama, bukan di task Gemini\n  nyxSnapRefresh();    // NYX_AI_ACT_V1: foto isi catatan/notifikasi/daftar lagu utk STATUS HP\n', "triggerGeminiAI hook")

fc = sub(fc, '    SD_MMC.remove("/ai_memory.txt");\n  }\n  nvs_flash_erase();',
 '    SD_MMC.remove("/ai_memory.txt");\n  }\n  if (ffatReady) {   // AI_MEM_FFAT_V1\n    if (FFat.exists("/ai_memory.txt")) FFat.remove("/ai_memory.txt");\n    if (FFat.exists("/ai_memory.tmp")) FFat.remove("/ai_memory.tmp");\n  }\n  nvs_flash_erase();', "factory")

# ============ 2) phone_notif_center.ino : akses judul notifikasi ============
nf = sub(nf, 'void nsClearAll(){',
r'''// NYX_AI_ACT_V1: salin judul notifikasi terbaru (maks 5) ke teks datar utk STATUS HP milik AI Chat
int nsCopyTitles(char* out, int cap){
  int n = 0; out[0] = 0;
  for(int i = 0; i < notifHistCount && i < 5; i++){
    String t = emjToWire(notifHist[i].title);
    if(notifHist[i].badge.length()){ t += " ("; t += emjToWire(notifHist[i].badge); t += ")"; }
    int L = (int)t.length();
    if(n + L + 3 >= cap) break;
    if(n){ out[n++] = ';'; out[n++] = ' '; }
    memcpy(out + n, t.c_str(), L); n += L; out[n] = 0;
  }
  return n;
}
void nsClearAll(){''', "nsClearAll")

# ============ 3) nyxextras_renphone.ino ============
nx = sub(nx, '#define NYX_CMD_LEN 120', '#define NYX_CMD_LEN 360   // NYX_AI_ACT_V1: cukup utk note text', "cmd len")
nx = sub(nx, 'cache.reserve(1700);', 'cache.reserve(2700);', "reserve instr")
nx = sub(nx, 'cache += "- music (op=play|pause|next|prev|shuffle)\\n";',
 'cache += "- music (op=play|pause|next|prev|shuffle; op=play + name=judul/bagian judul memutar lagu tertentu dari DAFTAR LAGU di STATUS)\\n";', "instr music")
nx = sub(nx, 'cache += "- screenshot, lock, home, back\\n";',
 r'''cache += "- note (op=add|replace|clear|open; text=isi maksimal 250 huruf tanpa baris baru) menulis ke Notepad\n";
  cache += "- pomodoro (op=start|pause|reset|skip; focus=15|25|45|50 menit)\n";
  cache += "- notif (op=clear) hapus semua notifikasi\n";
  cache += "- screenshot, lock, home, back\n";''', "instr new")
nx = sub(nx, 'cache += "\\nKalau user bertanya soal kondisi HP',
 'cache += "\\nIsi catatan, notifikasi terbaru, dan daftar lagu ada di STATUS HP: pakai itu untuk menjawab (\\"apa isi catatanku\\", \\"ada notif apa\\") atau memilih judul lagu persis, tanpa @@CMD. ";\n  cache += "\\nKalau user bertanya soal kondisi HP', "instr hint")
nx = sub(nx, 's.reserve(340);', 's.reserve(1500);', "reserve status")
nx = sub(nx, '  s += "layar sekarang: "; s += scr; s += ".\\n\\n";',
 r'''  s += "layar sekarang: "; s += scr; s += ".";
  s += pomoRunning ? " Pomodoro jalan" : " Pomodoro berhenti";   // NYX_AI_ACT_V1
  s += ", sisa "; s += String((unsigned long)(pomoRemainMs / 60000UL)); s += " mnt.\n";
  if (nyxSnapNote[0])  { s += "ISI CATATAN: "; s += nyxSnapNote; s += "\n"; }
  if (nyxSnapNotif[0]) { s += "NOTIFIKASI TERBARU: "; s += nyxSnapNotif; s += "\n"; }
  if (nyxSnapSongs[0]) { s += "DAFTAR LAGU: "; s += nyxSnapSongs; s += "\n"; }
  s += "\n";''', "status end")

# snapshot + helper sebelum nyxVoiceStatus
nx = sub(nx, '// Kondisi HP saat ini (dibaca di task Gemini',
r'''// ---------- NYX_AI_ACT_V1: foto data HP utk STATUS (diisi di LOOP UTAMA, dibaca task Gemini; hanya char[]) ----------
static char nyxSnapNote[180]  = "";
static char nyxSnapNotif[260] = "";
static char nyxSnapSongs[900] = "";
int  nsCopyTitles(char* out, int cap);
void nsClearAll();
void nyxSnapRefresh() {
  String t = emjToWire(noteText);
  t.replace("\r", ""); t.replace("\n", " / ");
  if (t.length() > 170) t = t.substring(0, 170);
  strncpy(nyxSnapNote, t.c_str(), sizeof(nyxSnapNote) - 1); nyxSnapNote[sizeof(nyxSnapNote) - 1] = 0;
  nsCopyTitles(nyxSnapNotif, sizeof(nyxSnapNotif));
  int n = musListCount(), len = 0;
  nyxSnapSongs[0] = 0;
  for (int i = 0; i < n && i < 30; i++) {
    char ti[40]; musGetTitle(ti, sizeof(ti), i);
    int l = (int)strlen(ti);
    if (!l || !strcmp(ti, "...")) continue;
    if (len + l + 4 >= (int)sizeof(nyxSnapSongs)) break;
    if (len) { memcpy(nyxSnapSongs + len, " | ", 3); len += 3; }
    memcpy(nyxSnapSongs + len, ti, l); len += l; nyxSnapSongs[len] = 0;
  }
}

// Kondisi HP saat ini (dibaca di task Gemini''', "snapshot")

# helper JSON teks + handler, sebelum nyxVoiceRun
nx = sub(nx, 'static void nyxVoiceRun(const char* js) {',
r'''// string JSON dgn escape (\" \\ \n \t \uXXXX) -- utk isi catatan
static bool nyxJText(const char* js, const char* key, char* out, int cap) {
  char pat[20]; snprintf(pat, sizeof(pat), "\"%s\"", key);
  const char* p = strstr(js, pat);
  if (!p) return false;
  p += strlen(pat);
  while (*p == ' ' || *p == ':') p++;
  if (*p != '"') return false;
  p++;
  int n = 0;
  while (*p && *p != '"' && n < cap - 1) {
    if (*p == '\\' && p[1]) {
      p++;
      if (*p == 'n' || *p == 't') out[n++] = ' ';
      else if (*p == 'u') { out[n++] = '?'; for (int k = 0; k < 4 && p[1]; k++) p++; }
      else out[n++] = *p;
      p++;
    } else out[n++] = *p++;
  }
  out[n] = 0;
  return n > 0;
}

static void nyxMusicPlayName(const char* want) {
  musBegin();
  int n = musListCount();
  if (n == 0) { musPost('r', 0, nullptr); showToast(RPTR("Daftar lagu dimuat, coba lagi"), 1600); return; }
  char w[40]; strncpy(w, want, sizeof(w) - 1); w[sizeof(w) - 1] = 0; nyxLower(w);
  int best = -1;
  for (int i = 0; i < n; i++) {
    char t[64]; musGetTitle(t, sizeof(t), i); nyxLower(t);
    if (strstr(t, w)) { best = i; break; }
  }
  if (best < 0) { showToast(RPTR("Lagu tidak ditemukan"), 1600); return; }
  musPost('p', best, nullptr);
  showToast(RPTR("Memutar lagu"), 1200);
}

static void nyxNoteOp(const char* js) {
  char op[12];
  if (!nyxJStr(js, "op", op, sizeof(op))) strcpy(op, "add");
  nyxLower(op);
  if (!strcmp(op, "open")) { navPush(SCR_NOTEPAD); return; }
  if (curScreen() == SCR_NOTEPAD) { showToast(RPTR("Tutup Notepad dulu"), 1600); return; }   // jangan timpa ketikan user
  char tb[260];
  if (!strcmp(op, "clear")) {
    noteText = "";
  } else {
    if (!nyxJText(js, "text", tb, sizeof(tb))) { showToast(RPTR("Isi catatan kosong"), 1400); return; }
    String t = emjNormalize(String(tb));
    if (!strcmp(op, "replace")) noteText = t;
    else if (!strcmp(op, "add") || !strcmp(op, "append")) {
      if ((int)(noteText.length() + t.length()) > 4000) { showToast(RPTR("Catatan penuh"), 1500); return; }
      if (noteText.length() && !noteText.endsWith("\n")) noteText += "\n";
      noteText += t;
    } else { showToast(RPTR("Perintah catatan tak dikenal"), 1400); return; }
  }
  saveNote();
  notepadSavedText = noteText;
  showToast(sdReady ? RPTR("Catatan diperbarui") : RPTR("Catatan diubah (tanpa SD: hilang saat restart)"), 1800);
}

static void nyxPomoOp(const char* js) {
  char op[12];
  if (!nyxJStr(js, "op", op, sizeof(op))) { showToast(RPTR("Perintah Pomodoro kosong"), 1400); return; }
  nyxLower(op);
  long f = 0;
  if (nyxJInt(js, "focus", f) && !pomoRunning) {
    int best = 0;
    for (int i = 1; i < 4; i++) if (labs(POMO_FOCUS_OPTS[i] - f) < labs(POMO_FOCUS_OPTS[best] - f)) best = i;
    pomoFocusIdx = best;
    if (pomoPhase == POMO_FOCUS) pomoResetPhase();
  }
  if (!strcmp(op, "start")) {
    if (pomoRemainMs == 0) pomoResetPhase();
    pomoRunning = true; pomoLastTickMs = millis();
    showToast(RPTR("Mulai fokus!"), 1300);
  } else if (!strcmp(op, "pause")) {
    pomoRunning = false; showToast(RPTR("Dijeda"), 1200);
  } else if (!strcmp(op, "reset")) {
    pomoRunning = false; pomoPhase = POMO_FOCUS; pomoCyclesDone = 0; pomoResetPhase();
    showToast(RPTR("Direset"), 1200);
  } else if (!strcmp(op, "skip")) {
    pomoAdvancePhase();
  } else if (strcmp(op, "set")) { showToast(RPTR("Perintah Pomodoro tak dikenal"), 1400); return; }
}

static void nyxVoiceRun(const char* js) {''', "helpers")

nx = sub(nx, '    nyxMusicOp(op);\n  } else if (strcmp(a, "volume") == 0) {',
r'''    char nm[40];
    if (!strcmp(op, "play") && nyxJStr(js, "name", nm, sizeof(nm))) nyxMusicPlayName(nm);   // NYX_AI_ACT_V1
    else nyxMusicOp(op);
  } else if (strcmp(a, "volume") == 0) {''', "music branch")
nx = sub(nx, '  } else if (strcmp(a, "led") == 0) {\n    nyxLedOp(js);',
r'''  } else if (strcmp(a, "note") == 0) {
    nyxNoteOp(js);
  } else if (strcmp(a, "pomodoro") == 0) {
    nyxPomoOp(js);
  } else if (strcmp(a, "notif") == 0) {
    char op[12];
    if (nyxJStr(js, "op", op, sizeof(op)) && !strcmp(op, "clear")) { nsClearAll(); showToast(RPTR("Notifikasi dihapus"), 1300); }
    else { showToast(RPTR("Perintah notifikasi tak dikenal"), 1400); return; }
  } else if (strcmp(a, "led") == 0) {
    nyxLedOp(js);''', "new branches")
nx = sub(nx, '  nyxVoiceTick();\n  nyxThumbTick();', '  nyxVoiceTick();\n  aiMemFfPoll();   // AI_MEM_FFAT_V1\n  nyxThumbTick();', "poll hook")
nx = nx.replace("// NYX-CMD-V2\n", "// NYX-CMD-V2  (" + M + ": + note, pomodoro, notif, music name)\n", 1)

if CHECK: print("OK: semua anchor ditemukan"); sys.exit(0)
wr(F_PHONE, ph); wr(F_NYX, nx); wr(F_NOTIF, nf); wr(F_FACT, fc)
print("terpasang:", M)

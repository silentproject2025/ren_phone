// LFX_TERM_V3 -- Terminal Luckfox: output penuh, katalog dibuka lewat chip "Menu".
// Ketik bebas terkunci sampai "Mode bebas" aktif (tersimpan) (peringatan + hitung mundur 5 dtk).
#if RP_LFX_LINK
struct TermCmd { uint8_t cat; const char* label; const char* cmd; uint8_t ask; };
static const char* const TERM_CATN[] = { "Disk", "Sistem", "Jaringan", "Alat", "Log", "Aksi", "USB" };
#define TERM_NCAT 7
static const TermCmd TERM_CAT[] = {
  {0,"df -h","df -h",0}, {0,"folder data","cat /userdata/accretion.root",0},
  {0,"ls data","ls -la \"$(cat /userdata/accretion.root 2>/dev/null || echo /userdata/accretion)\"",0},
  {0,"ls userdata","ls -la /userdata",0}, {0,"ls oem","ls -la /oem",0}, {0,"ls sdcard","ls -la /mnt/sdcard",0},
  {0,"du userdata","du -ak /userdata",0}, {0,"du sistem","du -xsk /usr/* /oem/* /root /var /opt",0},
  {0,"file >1MB","find / -xdev -type f -size +1024k -exec ls -lh {} \\;",0}, {0,"mount","mount",0}, {0,"partisi","cat /proc/mtd",0},
  {1,"free","free",0}, {1,"meminfo","head -n 20 /proc/meminfo",0}, {1,"uptime","uptime",0}, {1,"ps","ps",0},
  {1,"top","top -b -n 1 | head -n 20",0}, {1,"uname","uname -a",0}, {1,"versi OS","cat /etc/os-release",0},
  {1,"cpu","cat /proc/cpuinfo",0}, {1,"suhu","cat /sys/class/thermal/thermal_zone0/temp",0}, {1,"tanggal","date",0}, {1,"modul","lsmod",0},
  {2,"ifconfig","ifconfig -a",0}, {2,"route","route -n",0}, {2,"dns","cat /etc/resolv.conf",0},
  {2,"ping","ping -c 3 8.8.8.8",0}, {2,"port","netstat -ltn",0}, {2,"hostname","hostname",0},
  {3,"spidev","ls -l /dev/spidev*",0}, {3,"i2c","ls -l /dev/i2c*",0}, {3,"video","ls -l /dev/video*",0},
  {3,"usb","lsusb",0}, {3,"gpio","cat /sys/kernel/debug/gpio",0}, {3,"interrupt","cat /proc/interrupts",0},
  {4,"splfsd log","tail -n 40 /tmp/splfsd.log",0}, {4,"dmesg","dmesg | tail -n 40",0},
  {4,"error","dmesg | grep -iE 'error|fail' | tail -n 30",0}, {4,"conf","cat /userdata/splfsd.conf",0},
  {4,"status update","cat \"$(cat /userdata/accretion.root)/.update/state\"",0},
  {5,"sync","sync && echo OK",0}, {5,"stop doom","killall doom && echo OK",1},
  {5,"reboot","sleep 1; reboot",1}, {5,"matikan","sleep 1; poweroff",1},
  {6,"status","sh /userdata/usbmode.sh status",0},
  {6,"flashdisk","sh /userdata/usbmode.sh msc",1},
  {6,"keyboard","sh /userdata/usbmode.sh hid",1},
  {6,"disk+kbd","sh /userdata/usbmode.sh msc hid",1},
  {6,"disk+kbd+net","sh /userdata/usbmode.sh msc hid net",1},
  {6,"test","sh /userdata/usbmode.sh test",1},
  {6,"ADB only","sh /userdata/usbmode.sh off",0},
};
#define TERM_N ((int)(sizeof(TERM_CAT)/sizeof(TERM_CAT[0])))
#define TERM_CAP 40000
#define TERM_TOP (STATUS_H + 28)
enum { TV_MAIN, TV_SET, TV_WARN, TV_TYPE, TV_CAT };
enum { TB_CAT = 100, TB_SET = 200, TB_TYPE, TB_STOP, TB_CLEAR, TB_NO, TB_YES, TB_FREE, TB_RUN, TB_CLOSE, TB_MENU };
static int  termView = TV_MAIN, termSel = 0, termAsk = -1, termScroll = 0, termMax = 0, termX0 = 0, termY0 = 0, termLy = 0, termLeft = 0;
static bool termFree = false, termRun = false, termMoved = false, termDown = false;   // termFree tersimpan (ui/termfree)
static char* termBuf = nullptr;
static size_t termLen = 0;
static uint32_t termOff = 0, termLastMs = 0, termWarnMs = 0;
static String termInput;
static int termHx[32] EXT_RAM_BSS_ATTR, termHy[32] EXT_RAM_BSS_ATTR, termHw[32] EXT_RAM_BSS_ATTR, termHid[32] EXT_RAM_BSS_ATTR, termHn = 0;   // daerah sentuh, diisi saat menggambar

static const char* termUser() { const char* u = devRegName(); return (u && u[0]) ? u : "ren"; }
static void termAdd(const char* t, size_t n) {
  if (!termBuf || n >= TERM_CAP / 2) return;
  if (termLen + n >= TERM_CAP) {                              // buang separuh paling lama
    size_t cut = termLen / 2;
    memmove(termBuf, termBuf + cut, termLen - cut); termLen -= cut;
  }
  memcpy(termBuf + termLen, t, n); termLen += n; termScroll = 0; needRedraw = true;
}
static void termPrint(const char* t) { termAdd(t, strlen(t)); }
static void termPrompt(const char* c) { termPrint(termUser()); termPrint("@luckfox:~$ "); termPrint(c); termPrint("\n"); }

static void termExec(const char* c) {
  if (termRun) { showToast(RPTR("Tunggu atau tekan Stop dulu")); return; }
  termPrompt(c);
  if (!strcmp(c, "clear")) { termLen = 0; return; }
  if (!strcmp(c, "help")) {
    for (int i = 0; i < TERM_N; i++) { termPrint("  "); termPrint(TERM_CAT[i].cmd); termPrint("\n"); }
    return;
  }
  int st = lfxSD.termStart(c);
  if (st == FS_OK) { termRun = true; termOff = 0; }
  else if (st == FS_EBADPATH || st == FS_EBADOP) termPrint(RPTR("[splfsd lama: update Luckfox dulu]\n"));
  else if (st == FS_ELINK) termPrint(RPTR("[Luckfox tidak menjawab]\n"));
  else termPrint(RPTR("[gagal: masih ada perintah jalan?]\n"));
}

void termPoll() {
  if (termView == TV_WARN) {
    int left = 5 - (int)((millis() - termWarnMs) / 1000); if (left < 0) left = 0;
    if (left != termLeft) { termLeft = left; needRedraw = true; }
    return;
  }
  if (!termRun || millis() - termLastMs < 250) return;
  termLastMs = millis();
  static uint8_t* chunk = nullptr;
  if (!chunk) chunk = (uint8_t*)ps_malloc(FS_CHUNK);
  if (!chunk) return;
  uint16_t n = 0; uint32_t running = 0, code = 0;
  int st = lfxSD.termRead(termOff, chunk, FS_CHUNK, &n, &running, &code);
  if (st != FS_OK) { if (st != FS_ELINK) { termRun = false; termPrint("[error link]\n"); } return; }
  if (n) { termAdd((const char*)chunk, n); termOff += n; }
  else if (!running) {
    termRun = false;
    char t[48]; snprintf(t, sizeof t, RPTR("\n[selesai: %u%s]\n"), (unsigned)code, code == 124 ? RPTR(" dihentikan") : "");
    termPrint(t);
  }
}
static void termSetFree(bool on) {                            // TERM_FREE_SAVE_V1
  termFree = on;
  Preferences p; if (p.begin("ui", false)) { p.putBool("termfree", on); p.end(); }
}
void termEnter() {
  { Preferences p; if (p.begin("ui", true)) { termFree = p.getBool("termfree", false); p.end(); } }
  if (!termBuf) termBuf = (char*)ps_malloc(TERM_CAP);
  termView = TV_MAIN; termScroll = 0; termDown = false; termAsk = -1;
  if (!termLen) termPrint(RPTR("Terminal Luckfox. Tekan Menu untuk pilih perintah.\n"));
}
void termExit() {
  if (termRun) { lfxSD.termStop(); termPrint(RPTR("\n[dihentikan]\n")); }
  termRun = false; kbVisible = false; kbTarget = nullptr;
}

static void termChip(LGFX_Sprite& s, int x, int y, int w, const char* t, uint16_t bg, int id) {
  nyxAaRR(s, x, y, w, 24, 12, bg);
  s.setTextColor(0xFFFF); s.setCursor(x + (w - (int)strlen(t) * 6) / 2, y + 8); s.print(t);
  if (termHn < 32) { termHx[termHn] = x; termHy[termHn] = y; termHw[termHn] = w; termHid[termHn++] = id; }
}
static void termText(LGFX_Sprite& s, int bot) {
  const int cols = min((SCR_W - 10) / 6, 90), vis = (bot - TERM_TOP) / 11;
  const uint16_t green = 0x47E9;
  char line[92], prompt[40];
  snprintf(prompt, sizeof prompt, "%s@luckfox:~$ ", termUser());
  size_t plen = strlen(prompt);
  int total = 0;
  for (int pass = 0; pass < 2; pass++) {                       // 0 = hitung baris, 1 = gambar
    int ln = 0, col = 0, first = total - vis - termScroll / 11; if (first < 0) first = 0;
    bool isPrompt = false;
    for (size_t i = 0; i <= termLen; i++) {
      char ch = '\n';
      if (i < termLen) ch = termBuf[i];
      if (ch == '\t') ch = ' ';
      if (ch == '\n' || col >= cols) {
        if (pass && ln >= first && ln < first + vis) {
          line[col] = 0;
          s.setTextColor(isPrompt ? green : 0xDEFB); s.setCursor(5, TERM_TOP + (ln - first) * 11 + 2); s.print(line);
        }
        ln++; col = 0; isPrompt = false;
        if (ch == '\n') continue;
      }
      if (ch >= 32 && ch < 127) {
        if (col == 0) isPrompt = termLen - i >= plen && !memcmp(termBuf + i, prompt, plen);
        line[col++] = ch;
      }
    }
    total = ln;
    termMax = max(0, (total - vis) * 11);
  }
}

void drawTerm(LGFX_Sprite& s) {
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1); s.fillScreen(0x0000);
  const int bot = backHidden() ? SCR_H - 10 : backY() - 4;     // batas bawah output
  const uint16_t gray = 0x2945, blue = 0x2B5F, red = 0xD104, dim = 0x52AA, on = 0x0400;
  const int W = SCR_W, half = (W - 18) / 2, by = backY() - 28;
  termHn = 0;
  drawStatusBar(s);
  s.setTextColor(0x47E9); s.setCursor(6, STATUS_H + 9);
  if (termView == TV_MAIN && termAsk < 0) {          // semua tombol di baris atas
    s.print("luckfox");
    termChip(s, W - 200, STATUS_H + 1, 46, "Menu", blue, TB_MENU);
    termChip(s, W - 150, STATUS_H + 1, 46, RPTR("Ketik"), termFree ? gray : dim, TB_TYPE);
    if (termRun) termChip(s, W - 100, STATUS_H + 1, 48, RPTR("Stop"), red, TB_STOP);
    else         termChip(s, W - 100, STATUS_H + 1, 48, "Bersih", gray, TB_CLEAR);
    termChip(s, W - 48, STATUS_H + 1, 42, RPTR("Atur"), gray, TB_SET);
  } else s.printf("%s@luckfox", termUser());
  if (termView == TV_SET) {
    s.setTextColor(0xFFFF); s.setCursor(10, TERM_TOP + 20); s.print(RPTR("Mode bebas (ketik perintah)"));
    termChip(s, 10, TERM_TOP + 38, 70, termFree ? "ON" : "OFF", termFree ? red : dim, TB_FREE);
    termChip(s, 6, by, W - 12, RPTR("Kembali"), gray, TB_CLOSE);
  } else if (termView == TV_WARN) {
    const char* a[] = { "PERINGATAN", "Perintah bebas jalan sebagai root.", "Salah ketik bisa hapus file atau", "bikin Luckfox gagal boot." };
    for (int i = 0; i < 4; i++) { s.setTextColor(i ? 0xFFFF : red); s.setCursor(10, TERM_TOP + 20 + i * 16); s.print(a[i]); }
    char t[16];
    if (termLeft > 0) snprintf(t, sizeof t, RPTR("Tunggu %d"), termLeft); else strcpy(t, RPTR("Aktifkan"));
    termChip(s, 6, by, half, RPTR("Batal"), gray, TB_NO);
    termChip(s, 12 + half, by, half, t, termLeft > 0 ? dim : red, TB_YES);
  } else if (termView == TV_TYPE) {
    termText(s, kbY() - 46);
    s.setTextColor(0x47E9); s.setCursor(5, kbY() - 42); s.printf("$ %s_", termInput.c_str());
    termChip(s, W - 156, kbY() - 28, 60, RPTR("Tutup"), gray, TB_CLOSE);
    termChip(s, W - 90, kbY() - 28, 84, "Jalankan", blue, TB_RUN);
  } else if (termAsk >= 0) {
    termText(s, by - 24);
    s.setTextColor(red); s.setCursor(8, by - 18); s.printf(RPTR("Jalankan \"%s\"?"), TERM_CAT[termAsk].label);
    termChip(s, 6, by, half, RPTR("Batal"), gray, TB_NO);
    termChip(s, 12 + half, by, half, "Jalankan", red, TB_YES);
  } else if (termView == TV_CAT) {
    const int per = W >= 400 ? TERM_NCAT : 3, cw = (W - 12 - (per - 1) * 5) / per;
    int y = TERM_TOP + 2;
    for (int i = 0; i < TERM_NCAT; i++)
      termChip(s, 6 + (i % per) * (cw + 5), y + (i / per) * 28, cw, RPTR(TERM_CATN[i]), i == termSel ? on : gray, TB_CAT + i);
    y += ((TERM_NCAT + per - 1) / per) * 28 + 8;
    int x = 6;
    for (int i = 0; i < TERM_N; i++) {
      if (TERM_CAT[i].cat != termSel) continue;
      int w = strlen(TERM_CAT[i].label) * 6 + 18;
      if (x + w > W - 6) { x = 6; y += 28; }
      termChip(s, x, y, w, TERM_CAT[i].label, TERM_CAT[i].ask ? red : blue, i);
      x += w + 5;
    }
    termChip(s, 6, by, W - 12, RPTR("Tutup"), gray, TB_CLOSE);
  } else {
    termText(s, bot);
  }
  if (kbVisible) drawKb(s); else drawBack(s);
  drawToast(s);
}

static void termHit(int id) {
  needRedraw = true;
  if (id < TERM_N) { termView = TV_MAIN; if (TERM_CAT[id].ask) termAsk = id; else termExec(TERM_CAT[id].cmd); }
  else if (id >= TB_CAT && id < TB_CAT + TERM_NCAT) termSel = id - TB_CAT;
  else if (id == TB_MENU) termView = TV_CAT;
  else if (id == TB_SET) { termView = TV_SET; termAsk = -1; kbVisible = false; kbTarget = nullptr; }
  else if (id == TB_CLOSE) { termView = TV_MAIN; kbVisible = false; kbTarget = nullptr; }
  else if (id == TB_STOP) lfxSD.termStop();
  else if (id == TB_CLEAR) { termLen = 0; termScroll = 0; }
  else if (id == TB_FREE) { if (termFree) termSetFree(false); else { termView = TV_WARN; termWarnMs = millis(); termLeft = 5; } }
  else if (id == TB_TYPE) {
    if (!termFree) termView = TV_SET;
    else { termView = TV_TYPE; kbTarget = &termInput; kbVisible = true; kbMode = KB_LOWER; }
  }
  else if (id == TB_NO) { termAsk = -1; termView = TV_MAIN; }
  else if (id == TB_YES) {
    if (termView == TV_WARN) { if (termLeft == 0) { termSetFree(true); termView = TV_MAIN; } }
    else if (termAsk >= 0) { int a = termAsk; termAsk = -1; termExec(TERM_CAT[a].cmd); }
  }
  else if (id == TB_RUN && termFree && termInput.length() && termInput.length() < 200) { termExec(termInput.c_str()); termInput = ""; }
}
static bool termFind(int x, int y) {
  for (int i = 0; i < termHn; i++)
    if (x >= termHx[i] && x < termHx[i] + termHw[i] && y >= termHy[i] - 2 && y < termHy[i] + 26) { termHit(termHid[i]); return true; }
  return false;
}
void termTouch(int x, int y, bool held, bool isNew) {
  if (kbVisible) {
    if (!isNew) return;
    if (y >= kbY() - 2) kbTouch(x, y); else termFind(x, y);
    needRedraw = true; return;
  }
  if (isNew) {
    if (isBack(x, y)) { if (termView == TV_CAT) { termView = TV_MAIN; needRedraw = true; } else navBack(); return; }
    termDown = true; termMoved = false; termX0 = x; termY0 = termLy = y; return;
  }
  if (!termDown) return;
  if (held) {
    if (abs(y - termY0) > 8) termMoved = true;
    if (termMoved) { termScroll = constrain(termScroll + (y - termLy), 0, termMax); termLy = y; needRedraw = true; }
    return;
  }
  termDown = false;
  if (!termMoved) termFind(termX0, termY0);      // saat dilepas koordinat = 0,0, pakai posisi awal
}
#endif

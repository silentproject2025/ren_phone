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
  {6,"ADB only","sh /userdata/usbmode.sh off",0},
};
#define TERM_N ((int)(sizeof(TERM_CAT)/sizeof(TERM_CAT[0])))
#define TERM_CAP 40000
#define TERM_TOP (STATUS_H + 28)
enum { TV_MAIN, TV_SET, TV_WARN, TV_TYPE, TV_CAT, TV_USB };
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

// ---- USBPANEL_V1: panel USB (flashdisk, touchpad & keyboard, presentasi, makro) ----
// USB-HID-KEYS-BEGIN (logika murni, bisa dites di PC)
static bool usbKeyOf(char c, uint8_t& mod, uint8_t& key) {
  static const char PLAIN[] = " -=[]\\;'`,./", SHIFT[] = "_+{}|:\"~<>?", NUMS[] = "!@#$%^&*()";
  static const uint8_t PK[] = { 0x2C,0x2D,0x2E,0x2F,0x30,0x31,0x33,0x34,0x35,0x36,0x37,0x38 };
  static const uint8_t SK[] = { 0x2D,0x2E,0x2F,0x30,0x31,0x33,0x34,0x35,0x36,0x37,0x38 };
  mod = 0;
  if (c >= 'a' && c <= 'z') { key = 4 + c - 'a'; return true; }
  if (c >= 'A' && c <= 'Z') { key = 4 + c - 'A'; mod = 2; return true; }
  if (c >= '1' && c <= '9') { key = 30 + c - '1'; return true; }
  if (c == '0') { key = 39; return true; }
  if (c == '\n') { key = 0x28; return true; }
  if (!c) return false;
  const char* p;
  if ((p = strchr(PLAIN, c))) { key = PK[p - PLAIN]; return true; }
  if ((p = strchr(SHIFT, c))) { key = SK[p - SHIFT]; mod = 2; return true; }
  if ((p = strchr(NUMS, c))) { key = 30 + (p - NUMS); mod = 2; return true; }
  return false;
}
// satu perintah shell (< 200 huruf) utk maks. 10 tombol; mengembalikan jumlah karakter yg terpakai
static int usbKeyCmd(char* out, size_t cap, const char* text) {
  size_t n = snprintf(out, cap, "[ -c /dev/hidg0 ]&&{ k(){ printf \"\\\\$1\\0\\\\$2\\0\\0\\0\\0\\0\">/dev/hidg0;printf '\\0\\0\\0\\0\\0\\0\\0\\0'>/dev/hidg0;};");
  int used = 0, keys = 0;
  for (; text[used] && keys < 10; used++) {
    uint8_t m, k;
    if (!usbKeyOf(text[used], m, k)) continue;
    n += snprintf(out + n, cap - n, "k %o %o;", m, k); keys++;
  }
  snprintf(out + n, cap - n, "}");
  return used;
}
static void usbComboCmd(char* out, size_t cap, uint8_t mod, uint8_t key) {
  snprintf(out, cap, "[ -c /dev/hidg0 ]&&{ printf '\\%o\\0\\%o\\0\\0\\0\\0\\0'>/dev/hidg0;printf '\\0\\0\\0\\0\\0\\0\\0\\0'>/dev/hidg0;}", mod, key);
}
static void usbMouseCmd(char* out, size_t cap, int btn, int dx, int dy) {
  size_t n = snprintf(out, cap, "[ -c /dev/hidg1 ]&&{ printf '\\%o\\%o\\%o\\0'>/dev/hidg1;", btn, dx & 255, dy & 255);
  if (btn) n += snprintf(out + n, cap - n, "printf '\\0\\0\\0\\0'>/dev/hidg1;");
  snprintf(out + n, cap - n, "}");
}
// USB-HID-KEYS-END

enum { UP_SHEET, UP_DISK, UP_PAD, UP_SLIDE, UP_MACRO, UP_TYPE };
enum { UB_OPEN = 300, UB_DISK, UB_PAD, UB_SLIDE, UB_MACRO, UB_CLOSE, UB_BACK, UB_LCLICK, UB_RCLICK, UB_TYPE, UB_SEND,
       UB_AUTO, UB_PREV, UB_NEXT, UB_F5, UB_ESC, UB_KEY = 320 };
struct UsbMacro { const char* label; uint8_t mod, key; };
static const UsbMacro USB_MACRO[] = { {"Lock PC",8,0x0F}, {"Desktop",8,0x07}, {"Alt+Tab",4,0x2B}, {"Screenshot",10,0x16},
                                      {"Copy",1,0x06}, {"Paste",1,0x19}, {"Undo",1,0x1D}, {"Enter",0,0x28} };
static int usbPage = UP_SHEET, usbDx = 0, usbDy = 0, usbClick = 0, usbLx = 0, usbLy = 0;
static bool usbPadDown = false, usbPadMoved = false, usbBusy = false;
static uint32_t usbAnimMs = 0, usbSlideMs = 0, usbDownMs = 0;
static String usbCmd, usbText;      // antrean: satu perintah + teks yg belum terketik
static char usbInfo[48] = "";
static int usbHx[12], usbHy[12], usbHw[12], usbHh[12], usbHid[12], usbHn = 0;

static const char* usbT(const char* id, const char* en) { return uiLang == LANG_ID ? id : en; }
// USBPOP_V1: panel naik sendiri saat komputer dicolok. Penanda: laporan mouse nol hanya "terkirim" bila ada komputer.
static int8_t usbAuto = -1, usbSeen = -1;          // usbSeen: -1 belum tahu, 0 tidak ada komputer, 1 ada
static uint8_t usbCur = 0;                         // 0 = ADB/tak diketahui, 1 = hid, 2 = msc
static uint32_t usbGraceMs = 0;                    // jeda setelah ganti mode (USB tersambung ulang)
static bool usbAutoOn() {
  if (usbAuto < 0) { Preferences p; usbAuto = 1; if (p.begin("ui", true)) { usbAuto = p.getBool("usbauto", true); p.end(); } }
  return usbAuto == 1;
}
static void usbQueue(const char* c) { usbCmd = c; }
static void usbMode(const char* arg) { usbCur = !strncmp(arg, "hid", 3) ? 1 : !strcmp(arg, "msc") ? 2 : 0; usbGraceMs = millis(); char c[64]; snprintf(c, sizeof c, "sh /userdata/usbmode.sh %s", arg); usbQueue(c); snprintf(usbInfo, sizeof usbInfo, "%s", usbT("Menyiapkan USB...", "Preparing USB...")); }
// USBHID_V1: gerak mouse dikirim langsung lewat link (tidak menunggu shell). false = daemon lama.
static bool usbHidOk = true;
static void usbMouseDirect() {
  static uint32_t last = 0;
  if (!(usbClick || usbDx || usbDy) || millis() - last < 8) return;
  last = millis();
  const int dx = constrain(usbDx, -127, 127), dy = constrain(usbDy, -127, 127);
  uint8_t d[8] = { (uint8_t)usbClick, (uint8_t)dx, (uint8_t)dy, 0, 0, 0, 0, 0 };
  const int st = lfxSD.hid(1, d, usbClick ? 8 : 4);
  if (st == FS_EBADOP) { usbHidOk = false; snprintf(usbInfo, sizeof usbInfo, "%s", usbT("Update Luckfox agar kursor halus", "Update Luckfox for a smooth cursor")); needRedraw = true; return; }
  usbDx -= dx; usbDy -= dy; usbClick = 0;     // gagal (mode belum siap) = dibuang, jangan menumpuk
}
static void usbBase() {                            // mode saat panel ditinggalkan
  if (!usbAutoOn()) usbMode("off");
  else if (usbCur != 1) usbMode("hid keep");
}
static void usbOpen() { termView = TV_USB; usbPage = UP_SHEET; usbAnimMs = millis(); usbInfo[0] = 0; usbHidOk = true; needRedraw = true; }
void usbAutoPoll() {
  static uint32_t last = 0, asked = 0;
  static uint8_t miss = 0;
  if (millis() - last < 1500) return;
  last = millis();
  if (!usbAutoOn() || locked || curScreen() != SCR_HOME || !lfxAlive() || termRun) return;
  if (usbGraceMs && millis() - usbGraceMs < 8000) return;
  static const uint8_t zero[4] = { 0, 0, 0, 0 };
  const int st = lfxSD.hid(1, zero, 4);
  if (st == FS_ENOENT) {                           // belum mode hid (mis. baru boot)
    if (!asked || millis() - asked > 60000) { asked = millis(); usbCur = 1; usbGraceMs = millis(); lfxSD.termStart("sh /userdata/usbmode.sh hid keep"); }
    return;
  }
  if (st == FS_OK) {
    miss = 0; usbCur = 1;
    const bool baru = usbSeen == 0;
    usbSeen = 1;
    if (baru) { navPush(SCR_TERM); usbOpen(); }
  } else if (st == FS_EIO && ++miss >= 2) { miss = 2; usbSeen = 0; }
}
static void usbPoll() {
  if (termView != TV_USB) return;
  if (usbHidOk) usbMouseDirect();
  if (millis() - usbAnimMs < 260) needRedraw = true;
  if (usbPage == UP_SLIDE) { static uint32_t sec = 0; if (millis() / 1000 != sec) { sec = millis() / 1000; needRedraw = true; } }
  static uint32_t last = 0;
  if (millis() - last < 60) return;
  last = millis();
  if (usbBusy) {
    static uint8_t* b = nullptr;
    if (!b) b = (uint8_t*)ps_malloc(FS_CHUNK);
    if (!b) return;
    uint16_t n = 0; uint32_t running = 0, code = 0;
    int st = lfxSD.termRead(termOff, b, FS_CHUNK, &n, &running, &code);
    if (st != FS_OK) { if (st != FS_ELINK) usbBusy = false; return; }
    if (n) {                                                  // baris terakhir jadi keterangan
      termOff += n;
      int e = n; while (e && b[e - 1] == '\n') e--;
      int a = e; while (a && b[a - 1] != '\n') a--;
      snprintf(usbInfo, sizeof usbInfo, "%.*s", e - a, (const char*)b + a); needRedraw = true;
    } else if (!running) usbBusy = false;
    return;
  }
  char c[220];
  if (usbCmd.length()) { snprintf(c, sizeof c, "%s", usbCmd.c_str()); usbCmd = ""; }
  else if (!usbHidOk && (usbClick || usbDx || usbDy)) {   // daemon lama: lewat shell (patah)
    const int dx = constrain(usbDx, -127, 127), dy = constrain(usbDy, -127, 127);
    usbMouseCmd(c, sizeof c, usbClick, dx, dy); usbDx -= dx; usbDy -= dy; usbClick = 0;
  } else if (usbText.length()) usbText.remove(0, usbKeyCmd(c, sizeof c, usbText.c_str()));
  else return;
  if (lfxSD.termStart(c) == FS_OK) { usbBusy = true; termOff = 0; }
  else { snprintf(usbInfo, sizeof usbInfo, "%s", usbT("Luckfox tidak menjawab", "Luckfox not responding")); needRedraw = true; }
}
static void usbBtn(LGFX_Sprite& s, int x, int y, int w, int h, const char* t, uint16_t bg, int id) {
  nyxAaRR(s, x, y, w, h, 10, bg);
  s.setTextColor(0xFFFF); s.setCursor(x + (w - (int)strlen(t) * 6) / 2, y + h / 2 - 4); s.print(t);
  if (usbHn < 12) { usbHx[usbHn] = x; usbHy[usbHn] = y; usbHw[usbHn] = w; usbHh[usbHn] = h; usbHid[usbHn++] = id; }
}
static void usbDraw(LGFX_Sprite& s) {
  const uint16_t gray = 0x2945, blue = 0x2B5F, dim = 0x52AA;
  const int W = SCR_W, half = (W - 18) / 2, bot = backHidden() ? SCR_H - 6 : backY() - 4;
  usbHn = 0;
  const float t = min(1.0f, (millis() - usbAnimMs) / 240.0f);
  const int h = usbPage == UP_SHEET ? 148 : bot - STATUS_H - 4;
  const int top = bot - h + (usbPage == UP_SHEET ? (int)(h * (1 - t) * (1 - t)) : 0);
  nyxAaRR(s, 0, top, W, SCR_H - top + 14, 14, 0x10A2);
  s.setTextColor(0xFFFF); s.setCursor(10, top + 8);
  if (usbPage == UP_SHEET) {
    s.print("USB");
    usbBtn(s, W - 90, top + 3, 84, 17, usbAutoOn() ? "Auto: ON" : "Auto: OFF", usbAutoOn() ? 0x0400 : dim, UB_AUTO);
    const int bh = 34;
    usbBtn(s, 6, top + 22, half, bh, "Flashdisk", blue, UB_DISK);
    usbBtn(s, 12 + half, top + 22, half, bh, "Touchpad", blue, UB_PAD);
    usbBtn(s, 6, top + 62, half, bh, usbT("Presentasi", "Presentation"), blue, UB_SLIDE);
    usbBtn(s, 12 + half, top + 62, half, bh, usbT("Makro", "Macros"), blue, UB_MACRO);
    usbBtn(s, 6, top + 106, W - 12, 32, RPTR("Tutup"), gray, UB_CLOSE);
    return;
  }
  s.print(usbInfo);
  const int by = bot - 32, y0 = top + 22;
  if (usbPage == UP_DISK) {
    s.setCursor(10, y0 + 16); s.print(usbT("Kartu muncul sbg drive di laptop.", "The card shows up as a drive."));
    s.setCursor(10, y0 + 32); s.print(usbT("Eject dulu sebelum menekan Selesai.", "Eject it before tapping Done."));
    usbBtn(s, 6, by, W - 12, 30, usbT("Selesai", "Done"), gray, UB_BACK);
    return;
  }
  if (usbPage == UP_PAD) {
    const int ph = by - 36 - y0;
    nyxAaRR(s, 6, y0, W - 12, ph, 10, gray);                  // area geser (ketuk = klik kiri)
    const int q = (W - 24) / 3;
    usbBtn(s, 6, by - 32, q, 28, usbT("Kiri", "Left"), dim, UB_LCLICK);
    usbBtn(s, 12 + q, by - 32, q, 28, usbT("Kanan", "Right"), dim, UB_RCLICK);
    usbBtn(s, 18 + 2 * q, by - 32, q, 28, usbT("Ketik", "Type"), blue, UB_TYPE);
  } else if (usbPage == UP_SLIDE) {
    char tm[12]; const uint32_t d = (millis() - usbSlideMs) / 1000;
    snprintf(tm, sizeof tm, "%02u:%02u", (unsigned)(d / 60), (unsigned)(d % 60));
    s.setTextSize(3); s.setCursor(W / 2 - 45, y0 + 4); s.print(tm); s.setTextSize(1);
    const int bh = by - y0 - 72;
    usbBtn(s, 6, y0 + 34, half, bh, "<", gray, UB_PREV);
    usbBtn(s, 12 + half, y0 + 34, half, bh, ">", blue, UB_NEXT);
    usbBtn(s, 6, by - 34, half, 30, usbT("Mulai (F5)", "Start (F5)"), dim, UB_F5);
    usbBtn(s, 12 + half, by - 34, half, 30, "Esc", dim, UB_ESC);
  } else if (usbPage == UP_MACRO) {
    const int bh = (by - y0 - 4) / 4;
    for (int i = 0; i < 8; i++) usbBtn(s, 6 + (i % 2) * (half + 6), y0 + (i / 2) * bh, half, bh - 4, USB_MACRO[i].label, blue, UB_KEY + i);
  }
  usbBtn(s, 6, by, W - 12, 30, usbT("Kembali", "Back"), gray, UB_BACK);
}
static void usbHit(int id) {
  char c[220];
  needRedraw = true;
  if (id == UB_OPEN) { if (termRun) { showToast(RPTR("Tunggu atau tekan Stop dulu")); return; } usbOpen(); return; }
  if (id == UB_CLOSE) {
    if (usbCmd.length()) { if (usbBusy) lfxSD.termStop(); lfxSD.termStart(usbCmd.c_str()); usbCmd = ""; }   // jangan hilangkan "off" yg antre
    usbBusy = false; termView = TV_MAIN;
  }
  else if (id == UB_PAD && usbPage == UP_TYPE) { usbPage = UP_PAD; return; }
  else if (id == UB_AUTO) {
    usbAuto = usbAutoOn() ? 0 : 1; usbSeen = -1;
    Preferences p; if (p.begin("ui", false)) { p.putBool("usbauto", usbAuto == 1); p.end(); }
    usbMode(usbAuto ? "hid keep" : "off");
  }
  else if (id == UB_DISK) { usbPage = UP_DISK; usbMode("msc"); }
  else if (id == UB_PAD || id == UB_SLIDE || id == UB_MACRO) {
    usbPage = id == UB_PAD ? UP_PAD : id == UB_SLIDE ? UP_SLIDE : UP_MACRO; usbSlideMs = millis(); if (!(usbAutoOn() && usbCur == 1)) usbMode(usbAutoOn() ? "hid keep" : "hid");
  }
  else if (id == UB_BACK) { usbPage = UP_SHEET; usbDx = usbDy = usbClick = 0; usbText = ""; usbBase(); }
  else if (id == UB_LCLICK) usbClick = 1;
  else if (id == UB_RCLICK) usbClick = 2;
  else if (id == UB_TYPE) { usbPage = UP_TYPE; termInput = ""; kbTarget = &termInput; kbVisible = true; kbMode = KB_LOWER; }
  else if (id == UB_SEND) { usbText += termInput; termInput = ""; }
  else if (id == UB_PREV || id == UB_NEXT || id == UB_F5 || id == UB_ESC) {
    usbComboCmd(c, sizeof c, 0, id == UB_PREV ? 0x50 : id == UB_NEXT ? 0x4F : id == UB_F5 ? 0x3E : 0x29); usbQueue(c);
  }
  else if (id >= UB_KEY && id < UB_KEY + 8) { usbComboCmd(c, sizeof c, USB_MACRO[id - UB_KEY].mod, USB_MACRO[id - UB_KEY].key); usbQueue(c); }
}
static bool usbFind(int x, int y) {
  for (int i = 0; i < usbHn; i++)
    if (x >= usbHx[i] && x < usbHx[i] + usbHw[i] && y >= usbHy[i] && y < usbHy[i] + usbHh[i]) { usbHit(usbHid[i]); return true; }
  return false;
}
static void usbTouch(int x, int y, bool held, bool isNew) {
  if (isNew) {
    usbPadDown = false;
    if (usbFind(x, y)) return;
    const int bot = backHidden() ? SCR_H - 6 : backY() - 4;
    if (usbPage == UP_PAD && y > STATUS_H + 26 && y < bot - 68) { usbPadDown = true; usbPadMoved = false; usbLx = x; usbLy = y; usbDownMs = millis(); }
    return;
  }
  if (!usbPadDown) return;
  if (held) {
    const int dx = x - usbLx, dy = y - usbLy;
    if (abs(dx) + abs(dy) > 2) { usbPadMoved = true; usbDx += dx * 2; usbDy += dy * 2; usbLx = x; usbLy = y; }
  } else { usbPadDown = false; if (!usbPadMoved && millis() - usbDownMs < 300) usbClick = 1; }
}

void termPoll() {
  if (termView == TV_USB) { usbPoll(); return; }   // USBPANEL_V1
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
  termView = TV_MAIN; termScroll = 0; termDown = false; termAsk = -1; usbBusy = false;
  if (!termLen) termPrint(RPTR("Terminal Luckfox. Tekan Menu untuk pilih perintah.\n"));
}
void termExit() {
  if (termRun) { lfxSD.termStop(); termPrint(RPTR("\n[dihentikan]\n")); }
  if (termView == TV_USB) {                                   // USBPANEL_V1: kembalikan ke ADB
    if (usbBusy) lfxSD.termStop();
    if (!usbAutoOn()) lfxSD.termStart("sh /userdata/usbmode.sh off");
    else if (usbCur != 1) { lfxSD.termStart("sh /userdata/usbmode.sh hid keep"); usbCur = 1; usbGraceMs = millis(); }
    usbBusy = false; usbCmd = ""; usbText = ""; usbDx = usbDy = usbClick = 0; termView = TV_MAIN;
  }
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
    termChip(s, 4, STATUS_H + 1, 34, "USB", blue, UB_OPEN);   // USBPANEL_V1
    termChip(s, W - 200, STATUS_H + 1, 46, "Menu", blue, TB_MENU);
    termChip(s, W - 150, STATUS_H + 1, 46, RPTR("Ketik"), termFree ? gray : dim, TB_TYPE);
    if (termRun) termChip(s, W - 100, STATUS_H + 1, 48, RPTR("Stop"), red, TB_STOP);
    else         termChip(s, W - 100, STATUS_H + 1, 48, "Bersih", gray, TB_CLEAR);
    termChip(s, W - 48, STATUS_H + 1, 42, RPTR("Atur"), gray, TB_SET);
  } else s.printf("%s@luckfox", termUser());
  if (termView == TV_USB) {                                   // USBPANEL_V1
    if (usbPage == UP_TYPE) {
      s.setTextColor(0x47E9); s.setCursor(5, kbY() - 42); s.printf("> %s_", termInput.c_str());
      usbHn = 0;
      usbBtn(s, W - 156, kbY() - 30, 60, 26, RPTR("Tutup"), gray, UB_PAD);
      usbBtn(s, W - 90, kbY() - 30, 84, 26, usbT("Kirim", "Send"), blue, UB_SEND);
    } else { if (usbPage == UP_SHEET) termText(s, bot); usbDraw(s); }
  } else if (termView == TV_SET) {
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
  if (id >= UB_OPEN) { usbHit(id); return; }   // USBPANEL_V1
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
  if (termView == TV_USB) {                                   // USBPANEL_V1
    if (usbPage == UP_TYPE) {
      if (!isNew) return;
      if (y >= kbY() - 2) kbTouch(x, y); else usbFind(x, y);
      if (usbPage != UP_TYPE) { kbVisible = false; kbTarget = nullptr; }
      needRedraw = true; return;
    }
    if (isNew && isBack(x, y)) { if (usbPage == UP_SHEET) usbHit(UB_CLOSE); else usbHit(UB_BACK); return; }
    usbTouch(x, y, held, isNew); return;
  }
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

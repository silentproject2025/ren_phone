#!/usr/bin/env python3
# apply_chat_bg_v1.py -- CHAT_BG_V1
# Jalankan dari root repo:  python3 tools/patches/apply_chat_bg_v1.py   (--check = hanya cek jangkar)
#
# Chat "siaga" di latar. Chip "Siaga" di header Chat membuka menu 4 pilihan:
#   Mati              : tersambung hanya saat app Chat terbuka (perilaku lama, default)
#   Tetap tersambung  : task MQTT jalan terus, pesan masuk langsung jadi notifikasi
#   Berkala           : tiap CHAT_POLL_MS konek sebentar, ambil riwayat retained, putus lagi
#   Hybrid            : tetap tersambung selagi RAM internal lega; kalau sempit turun ke Berkala
# Pesan baru dari orang lain (selagi Chat tidak tampil / HP terkunci) -> pil Dynamic Island +
# badge di ikon Chat + getar. Penanda "sudah dilihat" (seq) disimpan di NVS supaya tidak
# memberi notifikasi ulang untuk pesan lama setelah reboot.
#
# Hanya mengubah firmware/phone/chat_renphone.ino (+ docs). Format payload/topic tidak berubah.
# Aman dijalankan ulang (cek penanda). BELUM DICOBA COMPILE di board asli.
import os, sys

MARK = "CHAT_BG_V1"
CH = os.path.join("firmware", "phone", "chat_renphone.ino")
D1 = os.path.join("docs", "features", "chat.md")
D2 = os.path.join("docs", "limitations.md")
CL = "CHANGELOG.md"
CHECK = "--check" in sys.argv


def rd(p):
    with open(p, encoding="utf-8", newline="") as f:
        return f.read()


def wr(p, s):
    with open(p, "w", encoding="utf-8", newline="") as f:
        f.write(s)


def sub(s, old, new, label):
    n = s.count(old)
    if n != 1:
        sys.exit("GAGAL: pola '%s' ditemukan %dx (harus tepat 1x). Tidak ada berkas yang diubah." % (label, n))
    return s.replace(old, new)


def region(s, a, b, new, label):
    i = s.find(a)
    j = s.find(b)
    if i < 0 or j < 0 or j <= i or s.count(a) != 1 or s.count(b) != 1:
        sys.exit("GAGAL: wilayah '%s' tidak ditemukan utuh. Tidak ada berkas yang diubah." % label)
    return s[:i] + new + s[j:]


if not os.path.exists(CH):
    sys.exit("Jalankan dari root repo (berkas %s tidak ada)." % CH)

src = rd(CH)
if MARK in src:
    print("%s sudah terpasang -- tidak ada yang diubah." % MARK)
    sys.exit(0)

# ---------------------------------------------------------------------
# 1. deklarasi (sebelum chatCfgLoad, supaya bisa dibaca dari sana)
# ---------------------------------------------------------------------
DECL = r'''// ---------------------------------------------------------------------
// CHAT_BG_V1: Chat siaga di latar. Mode dipilih lewat chip "Siaga" di header Chat.
// ---------------------------------------------------------------------
#define CHAT_BG_OFF         0          // hanya tersambung saat app Chat terbuka (perilaku lama)
#define CHAT_BG_ALWAYS      1          // tetap tersambung di latar
#define CHAT_BG_POLL        2          // cek berkala: konek sebentar, ambil riwayat, putus
#define CHAT_BG_HYBRID      3          // tersambung selagi RAM lega, kalau sempit turun ke berkala
#define CHAT_POLL_MS        120000UL   // jeda antar cek (Berkala / Hybrid saat RAM sempit)
#define CHAT_POLL_RETRY_MS  30000UL    // jeda ulang kalau cek gagal
#define CHAT_HYB_LOW        8000       // Hybrid: blok kontigu RAM internal < ini -> lepas koneksi
#define CHAT_HYB_MARGIN     12000      // Hybrid: sambung lagi kalau blok >= CHAT_MIN_BLOCK + ini

static volatile uint8_t  chatBgMode = CHAT_BG_OFF;
static volatile bool     chatSessionLive = false;   // task: sesi MQTT sudah "siap" (riwayat masuk)
static volatile bool     chatViewing = false;       // UI: Chat sedang tampil & HP tidak terkunci
static bool              chatBgMenu = false;        // menu pilihan siaga terbuka
static uint32_t          chatNotifRef = 0;          // seq tertinggi yang sudah dilihat/diberitahukan (disimpan di NVS)
static uint32_t          chatNotifSaved = 0;
static uint32_t          chatNotifMax = 0;          // seq tertinggi di batch riwayat yang sedang masuk
static uint32_t          chatNotifShown = 0;        // seq pesan yang namanya/isinya dipakai notifikasi
static bool              chatNotifBaseline = false; // pemasangan pertama: batch pertama hanya jadi acuan, tanpa notifikasi
static int               chatNotifCount = 0;
static volatile bool     chatNotifFlag = false;
static char              chatNotifName[CHAT_USER_LEN] = "";
static char              chatNotifText[CHAT_TEXT_LEN] = "";

'''
src = sub(src, "static void chatCfgLoad() {", DECL + "static void chatCfgLoad() {", "chatCfgLoad")

# muat mode & penanda dari NVS
src = sub(src,
          '    chatName = p.getString("name", "");\n    p.end();',
          '    chatName = p.getString("name", "");\n'
          '    chatBgMode = p.getUChar("bg", CHAT_BG_OFF);          // CHAT_BG_V1\n'
          '    if (chatBgMode > CHAT_BG_HYBRID) chatBgMode = CHAT_BG_OFF;\n'
          '    chatNotifRef = p.getUInt("seen", 0); chatNotifSaved = chatNotifRef;\n'
          '    p.end();',
          "load nvs")

# ---------------------------------------------------------------------
# 2. fungsi bantu (setelah chatBcForce, supaya chatConfigured & chatBcWait sudah dikenal)
# ---------------------------------------------------------------------
HELP = r'''static bool chatBcForce = false;              // BROKERCFG_V1: ambil ulang manual (tombol "Ambil ulang") -> boleh menimpa config lama

// CHAT_BG_V1: siaga di latar hanya jalan kalau mode bukan Mati, login ada, dan tidak sedang mengubah login
static bool chatBgReady() { return chatBgMode != CHAT_BG_OFF && chatConfigured() && !chatCfgMode && !chatBcWait; }

static const char* chatBgLabel(int m) {
  static const char* L[4] = { "Mati", "Terus", "Berkala", "Hybrid" };
  return L[(m >= 0 && m < 4) ? m : 0];
}

static void chatBgSave() {
  Preferences p;
  if (p.begin("chat", false)) { p.putUChar("bg", chatBgMode); p.end(); }
}

static void chatNotifSave() {
  Preferences p;
  if (p.begin("chat", false)) { p.putUInt("seen", chatNotifRef); p.end(); }
  chatNotifSaved = chatNotifRef;
}
'''
OLDF = ('static bool chatBcForce = false;              // BROKERCFG_V1: ambil ulang manual '
        '(tombol "Ambil ulang") -> boleh menimpa config lama\n')
src = sub(src, OLDF, HELP, "chatBcForce")

# ---------------------------------------------------------------------
# 3. kandidat notifikasi saat pesan baru disisipkan (jalan di task jaringan, chatMx sudah dipegang)
# ---------------------------------------------------------------------
src = sub(src,
          "      chatCount++;\n      if (seq > chatLastSeq) chatLastSeq = seq;\n      chatDirty = true;\n",
          r'''      chatCount++;
      if (seq > chatLastSeq) chatLastSeq = seq;
      chatDirty = true;
      if (seq > chatNotifRef) {                                  // CHAT_BG_V1
        if (seq > chatNotifMax) chatNotifMax = seq;
        if (!chatNotifBaseline && !chatViewing && strcmp(m.user, chatName.c_str()) != 0) {
          chatNotifCount++;
          if (seq >= chatNotifShown) {                           // yang ditampilkan = pesan terbaru di batch
            chatNotifShown = seq;
            const char* body = m.text;
            if (body[0] == '{' && body[1] == 'r' && body[2] == ':') { const char* e = strchr(body, '}'); if (e) body = e + 1; }
            strncpy(chatNotifName, m.user, sizeof(chatNotifName) - 1); chatNotifName[sizeof(chatNotifName) - 1] = 0;
            strncpy(chatNotifText, body, sizeof(chatNotifText) - 1);   chatNotifText[sizeof(chatNotifText) - 1] = 0;
          }
          chatNotifFlag = true;
        }
        if (chatConn == 1) chatNotifRef = seq;                   // pesan live: sudah dihitung, jangan dihitung lagi
      }
''',
          "chatInsert")

# ---------------------------------------------------------------------
# 4. task jaringan ditulis ulang (mendukung sesi latar)
# ---------------------------------------------------------------------
TASK = r'''// CHAT_BG_V1: apakah sesi MQTT yang sedang berjalan masih perlu dipertahankan?
// kind: 1 = menetap (app terbuka / Terus / Hybrid), 2 = sekali cek (Berkala)
static bool chatKeepSession(int kind, bool ready) {
  if (chatActive) return true;
  if (!chatBgReady()) return false;
  if (kind == 2) return !ready;                         // Berkala: bubar begitu riwayat masuk
  return chatBgMode == CHAT_BG_ALWAYS || chatBgMode == CHAT_BG_HYBRID;
}

static void chatTaskFunc(void*) {
  uint32_t nextPollAt = 0;          // kapan cek Berkala berikutnya (millis)
  uint32_t hybRecheck = 0;          // Hybrid: kapan boleh coba menetap lagi
  bool hybLow = false;              // Hybrid: RAM sempit -> sementara pakai Berkala
  int fails = 0;
  for (;;) {
    const bool fg = chatActive;
    const uint8_t mode = chatBgMode;
    if (fg || mode != CHAT_BG_HYBRID) hybLow = false;
    if (hybLow && (int32_t)(millis() - hybRecheck) >= 0) {
      hybRecheck = millis() + 10000UL;
      if (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) >= (size_t)(CHAT_MIN_BLOCK + CHAT_HYB_MARGIN)) hybLow = false;
    }
    int kind = 0;                                      // 0 diam, 1 menetap, 2 sekali cek
    if (fg) kind = 1;
    else if (chatBgReady()) {
      if (mode == CHAT_BG_ALWAYS || (mode == CHAT_BG_HYBRID && !hybLow)) kind = 1;
      else if ((int32_t)(millis() - nextPollAt) >= 0) kind = 2;      // Berkala, atau Hybrid saat RAM sempit
    }
    if (kind == 0) { vTaskDelay(pdMS_TO_TICKS(250)); continue; }

    if (WiFi.status() != WL_CONNECTED) {
      if (fg) { chatConn = 2; chatSetErr("WiFi belum terhubung"); chatDirty = true; }
      vTaskDelay(pdMS_TO_TICKS(fg ? 1500 : 5000)); continue;
    }
    {   // CHAT_RAM_FIX_V1: tunggu RAM dilepas dulu (lwIP butuh waktu), baru menyerah
      size_t lb = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
      for (int w = 0; lb < CHAT_MIN_BLOCK && w < 40 && chatActive; w++) {
        vTaskDelay(pdMS_TO_TICKS(100));
        lb = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
      }
      if (fg && !chatActive) continue;
      if (lb < CHAT_MIN_BLOCK) {
        if (chatActive) {
          char eb[44];
          snprintf(eb, sizeof(eb), "RAM padat: blok %uK, perlu %uK", (unsigned)(lb / 1024), (unsigned)(CHAT_MIN_BLOCK / 1024));
          chatConn = 2; chatSetErr(eb); chatDirty = true;
          Serial.printf("[chat] RAM padat: largestBlock=%u freeInternal=%u perlu=%u\n",
                        (unsigned)lb, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)CHAT_MIN_BLOCK);
          vTaskDelay(pdMS_TO_TICKS(2000)); continue;
        }
        if (mode == CHAT_BG_HYBRID) { hybLow = true; hybRecheck = millis() + 10000UL; }
        nextPollAt = millis() + CHAT_POLL_RETRY_MS;
        vTaskDelay(pdMS_TO_TICKS(kind == 1 ? 10000 : 2000)); continue;
      }
    }
    String host = chatCleanHost(), user = chatUser, pass = chatPass;
    chatConn = 0; chatSessionLive = false; chatDirty = true;
    chatNotifBaseline = (chatNotifRef == 0);           // pemasangan pertama: batch pertama jadi acuan saja
    bool failed = false, ready = false, dropped = false;
    {
      WiFiClientSecure net;             // dilepas (buffer TLS) begitu blok ini selesai
      net.setInsecure();
      PubSubClient mqtt(net);
      mqtt.setServer(host.c_str(), CHAT_PORT);
      mqtt.setBufferSize(512);
      mqtt.setKeepAlive(30);
      mqtt.setSocketTimeout(8);
      mqtt.setCallback(chatMqttCb);
      char cid[28];
      snprintf(cid, sizeof(cid), "renphone-%08x", (unsigned)esp_random());
      if (mqtt.connect(cid, user.c_str(), pass.c_str())) {
        mqtt.subscribe(CHAT_TOPIC_BASE "+", 1);
        mqtt.subscribe(CHAT_TOPIC_TYPING, 0);
        uint32_t readyAt = millis() + 1500UL;          // beri waktu riwayat retained masuk
        uint32_t ramChk = millis() + 5000UL;
        while (chatKeepSession(kind, ready) && mqtt.connected() && WiFi.status() == WL_CONNECTED) {
          mqtt.loop();
          if (!ready && (int32_t)(millis() - readyAt) >= 0) {
            ready = true; chatConn = 1; chatSessionLive = true; chatErrBuf[0] = 0; chatDirty = true; fails = 0;
            if (chatNotifMax > chatNotifRef) chatNotifRef = chatNotifMax;   // batch riwayat selesai
            chatNotifBaseline = false;
          }
          if (ready && chatSendPending) {
            String body = "";
            xSemaphoreTake(chatMx, portMAX_DELAY);
            body = chatSendQ;                            // "<nama>\n<pesan>"
            uint32_t seq = chatLastSeq + 1;
            xSemaphoreGive(chatMx);
            int nl = body.indexOf('\n');
            String nm = nl >= 0 ? body.substring(0, nl) : String("HP");
            String tx = nl >= 0 ? body.substring(nl + 1) : body;
            tx.replace("\n", " ");
            tx = emjToWire(tx);                          // emoji: kirim UTF-8 standar (HP lama/PC tetap bisa baca)
            time_t nowT = time(nullptr);
            uint32_t ts = (nowT > 1700000000) ? (uint32_t)nowT : 0;
            char topic[40];
            snprintf(topic, sizeof(topic), CHAT_TOPIC_BASE "%u", (unsigned)(seq % CHAT_SLOTS));
            String payload = String((unsigned long)seq) + "|" + String((unsigned long)ts) + "|" + nm + "|" + tx;
            if (mqtt.publish(topic, (const uint8_t*)payload.c_str(), (unsigned int)payload.length(), true)) {
              // pesan kita sendiri ikut kembali lewat langganan -> chatInsert() yg memasukkannya
              chatSendPending = false;
            } else {
              chatSendPending = false;
              chatOutState = 2;
              chatToast("Pesan gagal terkirim");
            }
          }
          if (ready && chatTypeSendReq) {
            chatTypeSendReq = false;
            mqtt.publish(CHAT_TOPIC_TYPING, chatTypeNameBuf);      // QoS 0, tidak retained
          }
          if (ready && chatBgMode == CHAT_BG_HYBRID && !chatActive && (int32_t)(millis() - ramChk) >= 0) {
            ramChk = millis() + 5000UL;                  // Hybrid: RAM mulai sempit -> lepas koneksi, pakai Berkala
            if (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) < (size_t)CHAT_HYB_LOW) {
              hybLow = true; hybRecheck = millis() + 15000UL; dropped = true;
              break;
            }
          }
          vTaskDelay(pdMS_TO_TICKS(chatActive ? 20 : 100));        // di latar cukup 10 Hz
        }
        if (!dropped && chatKeepSession(kind, ready)) {            // loop berhenti padahal masih dibutuhkan = koneksi putus
          failed = true;
          chatConn = 2;
          if (WiFi.status() != WL_CONNECTED) chatSetErr("WiFi putus");
          else chatSetErr("Koneksi ke broker terputus");
          chatDirty = true;
        }
      } else {
        failed = true;
        chatConn = 2;
        chatErrFromState(mqtt.state());
        chatDirty = true;
      }
      mqtt.disconnect();
      net.stop();
    }
    chatSessionLive = false;
    if (failed) fails++;
    nextPollAt = millis() + (failed ? CHAT_POLL_RETRY_MS : CHAT_POLL_MS);
    if (chatActive) {
      int waitMs = 3000 * (fails < 5 ? (fails > 0 ? fails : 1) : 5);   // 3..15 dtk
      for (int w = 0; w < waitMs && chatActive; w += 100) vTaskDelay(pdMS_TO_TICKS(100));
    } else if (failed && kind == 1) {                  // sesi menetap di latar putus: jeda dulu sebelum sambung lagi
      int waitMs = 5000 * (fails < 6 ? (fails > 0 ? fails : 1) : 6);   // 5..30 dtk
      for (int w = 0; w < waitMs && !chatActive && chatBgReady(); w += 100) vTaskDelay(pdMS_TO_TICKS(100));
    }
  }
}

'''
src = region(src, "static void chatTaskFunc(void*) {", "static bool chatEnsureInit() {", TASK, "chatTaskFunc")

# ---------------------------------------------------------------------
# 5. siklus hidup app: jangan reset status "terhubung" kalau sesi latar masih hidup
# ---------------------------------------------------------------------
src = sub(src,
          "  chatConn = 0;\n  chatErrBuf[0] = 0;\n  chatActive = !chatCfgMode && !chatBcWait;",
          "  if (!chatSessionLive) chatConn = 0;          // CHAT_BG_V1: sesi latar yang masih hidup tetap \"terhubung\"\n"
          "  chatBgMenu = false;\n"
          "  chatErrBuf[0] = 0;\n  chatActive = !chatCfgMode && !chatBcWait;",
          "chatEnter")
src = sub(src,
          "  chatActive = false;     // task melepas koneksi TLS sendiri\n  chatConn = 0;",
          "  chatActive = false;     // task melepas koneksi TLS sendiri (kecuali mode siaga menahannya)\n"
          "  chatBgMenu = false;\n"
          "  if (!chatSessionLive) chatConn = 0;",
          "chatExit")

# ---------------------------------------------------------------------
# 6. chatLoopPoll: auto-start task latar, notifikasi, simpan penanda
# ---------------------------------------------------------------------
src = sub(src,
          "void chatLoopPoll() {\n  if (chatDirty) {\n    chatDirty = false;\n    if (curScreen() == SCR_CHAT) needRedraw = true;\n  }\n",
          r'''void chatLoopPoll() {
  if (chatDirty) {
    chatDirty = false;
    if (curScreen() == SCR_CHAT) needRedraw = true;
  }
  // ---- CHAT_BG_V1 ----
  static bool bgBoot = false;
  static uint32_t notifSaveAt = 0;
  if (!bgBoot && millis() > 20000UL) {            // setelah boot tenang: nyalakan task latar tanpa perlu membuka Chat
    bgBoot = true;
    if (!chatCfgLoaded) chatCfgLoad();
    if (chatBgMode != CHAT_BG_OFF && chatConfigured()) chatEnsureInit();
  }
  chatViewing = (curScreen() == SCR_CHAT) && !locked;
  if (chatNotifFlag && chatMx) {
    char nm[CHAT_USER_LEN]; char tx[34]; int cnt = 0;
    if (xSemaphoreTake(chatMx, pdMS_TO_TICKS(20)) == pdTRUE) {
      cnt = chatNotifCount; chatNotifCount = 0; chatNotifShown = 0; chatNotifFlag = false;
      strncpy(nm, chatNotifName, sizeof(nm) - 1); nm[sizeof(nm) - 1] = 0;
      strncpy(tx, chatNotifText, sizeof(tx) - 1); tx[sizeof(tx) - 1] = 0;
      xSemaphoreGive(chatMx);
    }
    if (cnt > 0 && curScreen() != SCR_CHAT) {
      emjCutZ(tx, 30);
      String t;
      if (cnt > 1) t = String("Chat: ") + String(cnt) + String(" pesan baru");
      else         t = String(nm) + String(": ") + String(tx);
      diNotify('c', t, T().accent, 3500, false, String(""), SCR_CHAT, true);
      notifAdd(SCR_CHAT, cnt);
      vibTap();
    }
  }
  if (chatNotifRef != chatNotifSaved && (int32_t)(millis() - notifSaveAt) >= 0) {   // tulis NVS paling sering tiap 10 dtk
    notifSaveAt = millis() + 10000UL;
    chatNotifSave();
  }
''',
          "chatLoopPoll")

# ---------------------------------------------------------------------
# 7. menu pilihan (gambar + sentuhan), disisipkan sebelum drawChat
# ---------------------------------------------------------------------
MENU = r'''// CHAT_BG_V1: menu "Siaga di latar" (ditumpuk di atas area pesan)
#define CHAT_BGM_X   6
#define CHAT_BGM_RH  26
#define CHAT_BGM_HD  20
static void chatBgMenuGeom(int* py, int* pw, int* ph) {
  *py = CHAT_TOP + 2; *pw = SCR_W - 12; *ph = CHAT_BGM_HD + CHAT_BGM_RH * 4 + 4;
}

static void chatDrawBgMenu(LGFX_Sprite& s) {
  int py, pw, ph; chatBgMenuGeom(&py, &pw, &ph);
  static const char* NM[4] = { "Mati", "Tetap tersambung", "Berkala", "Hybrid" };
  static const char* DS[4] = { "Tersambung hanya saat app dibuka", "Pesan masuk langsung, boros RAM",
                               "Cek tiap 2 menit, hemat RAM", "Tersambung selagi RAM lega" };
  iosRR(s, CHAT_BGM_X, py, pw, ph, 8, T().surface);
  s.setTextColor(T().accent); s.setCursor(CHAT_BGM_X + 8, py + 6); s.print(RPTR("Siaga di latar"));
  for (int i = 0; i < 4; i++) {
    int ry = py + CHAT_BGM_HD + i * CHAT_BGM_RH;
    bool sel = (chatBgMode == i);
    if (sel) iosRR(s, CHAT_BGM_X + 4, ry, pw - 8, CHAT_BGM_RH - 2, 6, T().surface2);
    int cx = CHAT_BGM_X + 16, cy = ry + 12;
    nyxAaCircle(s, cx, cy, 5, sel ? (uint16_t)T().accent : (uint16_t)T().subtext);
    nyxAaCircle(s, cx, cy, 3, sel ? (uint16_t)T().surface2 : (uint16_t)T().surface);
    if (sel) nyxAaCircle(s, cx, cy, 2, T().accent);
    s.setTextColor(T().text);    s.setCursor(CHAT_BGM_X + 30, ry + 4);  s.print(RPTR(NM[i]));
    s.setTextColor(T().subtext); s.setCursor(CHAT_BGM_X + 30, ry + 14); s.print(RPTR(DS[i]));
  }
}

static void chatBgMenuTouch(int x, int y) {
  int py, pw, ph; chatBgMenuGeom(&py, &pw, &ph);
  if (x < CHAT_BGM_X || x > CHAT_BGM_X + pw || y < py || y > py + ph) { chatBgMenu = false; needRedraw = true; return; }
  if (y < py + CHAT_BGM_HD) return;
  int i = (y - py - CHAT_BGM_HD) / CHAT_BGM_RH;
  if (i < 0 || i > 3) return;
  chatBgMode = (uint8_t)i;
  chatBgSave();
  static char tb[32];
  snprintf(tb, sizeof(tb), "Siaga: %s", chatBgLabel(i));
  showToast(tb, 1600);
  vibTap();
  chatBgMenu = false;
  needRedraw = true;
}

'''
src = sub(src, "void drawChat(LGFX_Sprite& s) {", MENU + "void drawChat(LGFX_Sprite& s) {", "drawChat")

# header: chip "Siaga" di kiri tombol "Ambil ulang"; status teks dipersempit
src = sub(src, "  int maxSt = (SCR_W - 54 - 84) / 6;", "  int maxSt = (SCR_W - 54 - 84 - 44) / 6;        // CHAT_BG_V1: sisakan ruang chip Siaga", "maxSt")
src = sub(src,
          '  s.setTextColor(chatBcWait ? (uint16_t)T().subtext : (uint16_t)T().accent); chatPrintCentered(s, SCR_W - 78, 74, 29, RPTR("Ambil ulang"));\n',
          '  s.setTextColor(chatBcWait ? (uint16_t)T().subtext : (uint16_t)T().accent); chatPrintCentered(s, SCR_W - 78, 74, 29, RPTR("Ambil ulang"));\n'
          '  iosRR(s, SCR_W - 78 - 44, 24, 40, 18, 9, T().surface2);          // CHAT_BG_V1: chip Siaga (aksen = aktif)\n'
          '  s.setTextColor(chatBgMode != CHAT_BG_OFF ? (uint16_t)T().accent : (uint16_t)T().subtext);\n'
          '  chatPrintCentered(s, SCR_W - 78 - 44, 40, 29, RPTR("Siaga"));\n',
          "header chip")
src = sub(src,
          '  cuSendBtn(s, SCR_W - 56, inputY, 52, 22, canSend, chatSendPending, RPTR("Kirim"));\n',
          '  cuSendBtn(s, SCR_W - 56, inputY, 52, 22, canSend, chatSendPending, RPTR("Kirim"));\n'
          '  if (chatBgMenu) chatDrawBgMenu(s);                                // CHAT_BG_V1\n',
          "menu draw")

# sentuhan: menu menelan sentuhan; chip membuka menu
src = sub(src,
          "    lpStart = millis(); lpX = x; lpY = y; lpFired = false;\n",
          "    lpStart = millis(); lpX = x; lpY = y; lpFired = false;\n"
          "    if (chatBgMenu && !isBack(x, y)) { chatBgMenuTouch(x, y); return; }   // CHAT_BG_V1\n"
          "    if (x >= SCR_W - 78 - 44 && x < SCR_W - 78 - 2 && y >= 24 && y <= 42) { chatBgMenu = true; needRedraw = true; return; }\n",
          "touch")

if CHECK:
    print("OK: semua jangkar cocok (mode --check, tidak ada berkas yang diubah).")
    sys.exit(0)

wr(CH, src)

# ---------------------------------------------------------------------
# 8. dokumentasi
# ---------------------------------------------------------------------
if os.path.exists(D1):
    d = rd(D1)
    if MARK not in d:
        d = d.replace("- No notification while the app is closed; new messages are seen as soon as Chat is opened.",
                      "- With *Siaga* set to **Mati** (default) there is no notification while the app is closed; new messages are seen as soon as Chat is opened. See [Background standby](#background-standby) to change that.")
        add = '''
## Background standby

`CHAT_BG_V1`. The **Siaga** chip in the Chat header (left of *Ambil ulang*) opens a menu with four modes. The choice is stored on the phone (NVS, key `bg`).

| Mode | What it does | Cost |
|---|---|---|
| **Mati** (default) | Connected only while the Chat app is open (old behaviour). | None |
| **Tetap tersambung** | The MQTT task stays connected after you leave Chat. A new message shows up at once. | Holds the TLS connection and its internal RAM all the time; more battery. |
| **Berkala** | Every 2 minutes (`CHAT_POLL_MS`) the phone connects, reads the 24 retained slots, disconnects. | RAM is free in between; the notification can be up to 2 minutes late. |
| **Hybrid** | Stays connected while the largest free internal block is at least `CHAT_HYB_LOW` (8 KB). When RAM gets tight it drops the connection and falls back to *Berkala*; it reconnects when the block is back above `CHAT_MIN_BLOCK + CHAT_HYB_MARGIN`. | Between the two. |

A message from someone else that arrives while Chat is not on screen (or the phone is locked) shows a Dynamic Island pill, a badge on the Chat icon and a short vibration. The highest *seen* sequence number is kept in NVS (`seen`), so old messages do not notify again after a reboot; right after a fresh install the first batch only sets that reference and does not notify.

Needs a stored broker login (open Chat once, or use *Ambil ulang*) and WiFi. In *Berkala*, history is the only thing fetched; "is typing" is not.
'''
        if "## Background standby" not in d:
            d = d.replace("## Limitations\n", add.lstrip("\n") + "\n## Limitations\n", 1)
        wr(D1, d)

if os.path.exists(D2):
    d = rd(D2)
    d = d.replace("there is no notification while the app is closed.",
                  "there is no notification while the app is closed unless *Siaga* (Chat header) is switched on.")
    wr(D2, d)

if os.path.exists(CL):
    c = rd(CL)
    entry = ("- New: Chat standby in the background (CHAT_BG_V1). The **Siaga** chip in the Chat header opens a menu: *Mati* (old behaviour, default), "
             "*Tetap tersambung* (task stays connected), *Berkala* (connect every 2 min, read retained history, disconnect) and *Hybrid* (stay connected while "
             "internal RAM is comfortable, fall back to *Berkala* when it is tight). New messages from others raise a Dynamic Island pill, an app badge and a vibration "
             "while Chat is not on screen. The last seen sequence number is stored in NVS so old messages do not notify again. Also fixed the reconnect back-off, which "
             "always restarted at 3 s because its failure counter was reset on every loop.\n")
    if "CHAT_BG_V1" not in c:
        c = c.replace("## Unreleased\n", "## Unreleased\n" + entry, 1)
        wr(CL, c)

print("Selesai: %s terpasang di %s." % (MARK, CH))

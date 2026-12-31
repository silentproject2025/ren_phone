// =====================================================================
// chat_renphone.ino -- app "Chat": chat pribadi antar HP lewat broker MQTT (bebas pilih broker)
//
// Tidak ada server buatan sendiri: sebuah broker MQTT (TLS port 8883, login username+password)
// yang jadi "servernya". Tidak terikat ke satu penyedia; contoh gratis: EMQX Cloud Serverless.
// Lihat chat-mqtt/README.md. (HiveMQ Cloud Serverless gratis sudah dihentikan Des 2026.)
//
// SKEMA TOPIK
//   renphone/chat/m/<slot>   slot = seq % 24   -> RING 24 slot, SETIAP pesan dikirim RETAINED
//   payload                  "<seq>|<ts epoch>|<nama>|<pesan>"
//   Tiap HP subscribe renphone/chat/m/+ . Saat tersambung, broker langsung mengirim isi 24
//   slot retained = RIWAYAT 24 pesan terakhir (termasuk yg dikirim waktu app ini tertutup).
//   Pesan live masuk lewat topik yg sama. Urutan & duplikat ditangani lewat nomor seq.
//   renphone/chat/t          indikator "sedang mengetik": payload = "<nama>", TIDAK retained, QoS 0.
//                            Dikirim paling sering tiap 2,5 dtk selagi user mengetik; penerima menampilkan
//                            titik-titik 4,5 dtk sejak paket terakhir (HP lama yg tak langganan topik ini tetap normal).
//   seq berikutnya = seq tertinggi yg pernah dilihat + 1. Kalau dua HP kirim di detik yg
//   persis sama bisa bertabrakan di slot yg sama (salah satu hilang) -- jarang utk pemakaian
//   pribadi. Kirim DIBLOKIR ~1,5 dtk setelah tersambung supaya riwayat selesai diterima dulu.
//
// Cara kerja di HP:
//   * Satu task FreeRTOS permanen (stack PSRAM, core 0) mengurus jaringan. Task HANYA
//     tersambung selagi app Chat terbuka (chatActive); app ditutup -> koneksi TLS dilepas
//     supaya RAM internal (~35 KB utk TLS) kembali. UI tidak pernah menunggu jaringan.
//   * Pesan disimpan di PSRAM (40 terakhir) + mutex, UI hanya membaca.
//   * Konfigurasi (broker, username, password, nama) di NVS "chat". Mengetik di keyboard
//     layar itu menyiksa -> bisa juga taruh file /chat.cfg di SD card:
//         host=xxxxxxxx.ala.eu-central-1.emqxsl.com
//         user=namauser
//         pass=passwordnya
//         name=Ren
//
// KEAMANAN: koneksi memakai setInsecure() (sertifikat broker TIDAK diverifikasi), sama spt
// fitur jaringan lain di firmware ini. Buat kredensial khusus HP dengan izin HANYA ke topik
// renphone/chat/# (kalau broker-nya menyediakan ACL). Jangan kirim hal sensitif.
//
// Aturan arduino-cli di proyek ini: fungsi di file ini TIDAK boleh menerima/mengembalikan
// tipe struct/kelas library buatan sendiri (prototype otomatis disisipkan sebelum tipenya
// dikenal) -> PubSubClient hanya dipakai sbg variabel lokal di dalam chatTaskFunc().
// =====================================================================
#include <PubSubClient.h>

#define CHAT_MAX_MSG   40
#define CHAT_SLOTS     24
#define CHAT_USER_LEN  18
#define CHAT_TEXT_LEN  202
#define CHAT_TZ_SEC    (7*3600)      // WIB (UTC+7); ubah kalau beda zona waktu
#define CHAT_TOP       (STATUS_H+22)
#define CHAT_PORT      8883
#define CHAT_MIN_BLOCK 12000          // blok kontigu RAM internal minimum utk TLS: sama dgn ambang Gemini (mbedTLS di PSRAM); dulu 22000 / 30000
#define CHAT_TOPIC_BASE "renphone/chat/m/"
#define CHAT_TOPIC_TYPING "renphone/chat/t"
#define CHAT_TYPE_SHOW_MS  4500UL     // indikator mengetik bertahan segini sejak paket terakhir
#define CHAT_TYPE_SEND_GAP 2500UL     // jeda minimum antar paket "mengetik" yg kita kirim
#define CHAT_ANIM_MS       280UL      // animasi pesan live baru masuk
// ukuran bubble
#define CB_PADX     8
#define CB_PADT     5
#define CB_LINE     10
#define CB_TIMEH    9
#define CB_PADB     3
#define CB_NAMEH    11
#define CB_GAP_SAME 3
#define CB_GAP_NEW  8
#define CB_QUOTE_H  20                // tinggi kotak kutipan balasan di dalam bubble
#define CB_TYPE_H   26                // tinggi slot indikator mengetik (bubble 20 + celah)
#define CB_DATE_H   16                // CHAT_UI_V2: tinggi chip tanggal ("Hari ini") saat hari berganti
#define CB_AV_COL   22                // AVATAR_NET_V1: kolom foto pengirim di kiri bubble orang lain
#define CB_AV_R     9                 // jari-jari foto pengirim

struct ChatMsg { uint32_t seq; uint32_t ts; char user[CHAT_USER_LEN]; char text[CHAT_TEXT_LEN]; uint32_t born; };   // born = millis() saat pesan LIVE masuk (0 = riwayat, tanpa animasi)

static ChatMsg*          chatMsgs = nullptr;        // PSRAM
static int               chatCount = 0;
static uint32_t          chatLastSeq = 0;
static SemaphoreHandle_t chatMx = nullptr;
static TaskHandle_t      chatTask = nullptr;
static StackType_t*      chatStack = nullptr;
static StaticTask_t*      chatTCB = nullptr;

static String chatHost = "", chatUser = "", chatPass = "", chatName = "", chatInput = "";
static String chatSendQ = "";
static bool   chatCfgLoaded = false;
static bool   chatCfgMode = false;
static int    chatCfgEdit = -1;                     // field yg sedang diketik (-1 = tidak ada)
static bool   chatOld = false;                        // LVCM_V1: true = tampilan klasik
bool chatLvOn() { return !chatOld && !chatCfgMode && chatMsgs; }
static int    chatScroll = 0;
static int    chatUnread = 0;                        // CHAT_UI_V2: pesan masuk selagi user menggulir ke atas
static uint32_t chatSeenSeq = 0;                     // CHAT_UI_V2: seq tertinggi yang sudah dihitung UI

static volatile bool     chatActive = false;        // app terbuka & terkonfigurasi
static volatile uint8_t  chatConn = 0;              // 0 menyambung, 1 siap, 2 error
static volatile bool     chatDirty = false;         // ada data baru -> redraw
static volatile bool     chatSendPending = false;
static volatile bool     chatToastFlag = false;
static char              chatErrBuf[44] EXT_RAM_BSS_ATTR = "";
static char              chatToastBuf[44] EXT_RAM_BSS_ATTR = "";
// indikator "sedang mengetik"
// status pesan yg KITA kirim: bubble sementara "Mengirim..." -> hilang digantikan bubble asli (+tanda terkirim)
// begitu pesannya kembali dari broker; kalau gagal/10 dtk tak kembali -> "Gagal" + ketuk untuk kirim ulang.
static volatile uint8_t  chatOutState = 0;                   // 0 tidak ada, 1 mengirim, 2 gagal
static char              chatOutText[CHAT_TEXT_LEN] EXT_RAM_BSS_ATTR = "";
EXT_RAM_BSS_ATTR static char              chatOutName[CHAT_USER_LEN] = "";
static uint32_t          chatOutMs = 0;
static int               chatOutX = 0, chatOutY = 0, chatOutW = 0, chatOutH = 0;   // area bubble (utk ketuk kirim ulang)
// BALAS: tahan bubble -> bar "Membalas ..." di atas kotak input. Format di kabel: "{r:Nama:kutipan}isi pesan"
// (HP berfirmware lama menampilkannya apa adanya; yg baru menggambar kutipan di dalam bubble).
static bool              chatReplyOn = false;
EXT_RAM_BSS_ATTR static char              chatReplyName[CHAT_USER_LEN] = "";
EXT_RAM_BSS_ATTR static char              chatReplyQuote[30] = "";
static int               chatHitN = 0, chatHitR[24][4] EXT_RAM_BSS_ATTR, chatHitIdx[24] EXT_RAM_BSS_ATTR;   // area bubble yg tampil (utk tahan-balas)
EXT_RAM_BSS_ATTR static char              chatPeerName[CHAT_USER_LEN] = "";   // diisi callback MQTT (di bawah chatMx), dibaca UI
static volatile uint32_t chatPeerTypeUntil = 0;              // millis() sampai kapan indikator tampil (0 = mati)
EXT_RAM_BSS_ATTR static char              chatTypeNameBuf[CHAT_USER_LEN] = "";// nama yg dikirim task jaringan
static volatile bool     chatTypeSendReq = false;
static uint32_t          chatTypeSentMs = 0;
static float             chatTypeAnim = 0.0f;                // 0..1: tinggi slot indikator (muncul/hilang halus)

// ---------------------------------------------------------------------
// konfigurasi
// ---------------------------------------------------------------------
// ---------------------------------------------------------------------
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
// CHAT_DEL_V1: tahan bubble -> menu Balas / Hapus untuk saya / Hapus untuk semua (hanya pesan sendiri).
//  * Hapus untuk saya  = sembunyikan di HP ini; seq disimpan di NVS "chat"/"hid" (riwayat retained akan datang lagi tiap sambung).
//  * Hapus untuk semua = publish "tombstone" RETAINED ke slot yg sama: "<seq>|<ts>|<nama>|{x:del}". Penerima TIDAK membuang
//    pesan ber-seq itu, tapi mengubahnya jadi bubble "Pesan telah dihapus" (hanya kalau namanya sama; kalau pesan aslinya
//    tak pernah diterima, tombstone sendiri jadi bubble itu). HP berfirmware lama menampilkan "{x:del}" apa adanya.
#define CHAT_DEL_MARK  "{x:del}"
#define CHAT_HID_N     64
static bool              chatMenuOn = false, chatMenuOwn = false, chatMenuAll = false, chatMenuDelMsg = false;   // DelMsg: yg ditahan sudah "Pesan telah dihapus"
static uint32_t          chatMenuSeq = 0;
static int               chatMenuX = 0, chatMenuY = 0;
static uint32_t          chatHid[CHAT_HID_N] EXT_RAM_BSS_ATTR;
static int               chatHidN = 0;
static volatile bool     chatDelPending = false;
static volatile uint32_t chatDelSeq = 0;
static uint32_t          chatDelTs = 0;
EXT_RAM_BSS_ATTR static char              chatDelName[CHAT_USER_LEN] = "";
static uint32_t          chatNotifRef = 0;          // seq tertinggi yang sudah dilihat/diberitahukan (disimpan di NVS)
static uint32_t          chatNotifSaved = 0;
static uint32_t          chatNotifMax = 0;          // seq tertinggi di batch riwayat yang sedang masuk
static uint32_t          chatNotifShown = 0;        // seq pesan yang namanya/isinya dipakai notifikasi
static bool              chatNotifBaseline = false; // pemasangan pertama: batch pertama hanya jadi acuan, tanpa notifikasi
static int               chatNotifCount = 0;
static volatile bool     chatNotifFlag = false;
EXT_RAM_BSS_ATTR static char              chatNotifName[CHAT_USER_LEN] = "";
static char              chatNotifText[CHAT_TEXT_LEN] EXT_RAM_BSS_ATTR = "";

static void chatCfgLoad() {
  Preferences p;
  if (p.begin("chat", false)) {
    chatHost = p.getString("host", "");
    chatUser = p.getString("user", "");
    chatPass = p.getString("pass", "");
    chatName = p.getString("name", "");
    chatBgMode = p.getUChar("bg", CHAT_BG_OFF);          // CHAT_BG_V1
    if (chatBgMode > CHAT_BG_HYBRID) chatBgMode = CHAT_BG_OFF;
    chatNotifRef = p.getUInt("seen", 0); chatNotifSaved = chatNotifRef;
    { size_t hn = p.getBytesLength("hid");                  // CHAT_DEL_V1
      chatHidN = (hn >= 4 && hn <= sizeof(chatHid)) ? (int)(p.getBytes("hid", chatHid, hn) / 4) : 0; }
    p.end();
  }
  if (!chatName.length()) { chatName = devRegName(); chatName.trim(); }       // AVATAR_NET_V1: username = foto tampil di Chat orang lain
  if (!chatName.length()) { chatName = ownerName(); chatName.trim(); }
  if (!chatName.length()) chatName = "HP";
  chatCfgLoaded = true;
}

static void chatCfgSave() {
  chatHost.trim(); chatUser.trim(); chatPass.trim(); chatName.trim();
  chatName = emjAsciiOnly(chatName);            // nama pengguna: ASCII saja (emoji di nama tidak dikirim)
  if (chatName.length() > 16) chatName = chatName.substring(0, 16);
  if (creatorNameIs(chatName.c_str()) && !(devRegNameSynced() && strcasecmp(chatName.c_str(), devRegName()) == 0)) chatName = "";   // CREATOR_NET_V1: bukan pemilik username kreator itu
  if (!chatName.length()) chatName = "HP";
  Preferences p;
  if (p.begin("chat", false)) {
    p.putString("host", chatHost);
    p.putString("user", chatUser);
    p.putString("pass", chatPass);
    p.putString("name", chatName);
    p.end();
  }
}

static bool chatConfigured() { return chatHost.length() > 3 && chatUser.length() > 0 && chatPass.length() > 0; }

static bool chatBcWait = false;               // BROKERCFG_V1: sedang menunggu kredensial dari cloud
static bool chatBcForce = false;              // BROKERCFG_V1: ambil ulang manual (tombol "Ambil ulang") -> boleh menimpa config lama

// CHAT_BG_V1: siaga di latar hanya jalan kalau mode bukan Mati, login ada, dan tidak sedang mengubah login
static bool chatBgReady() { return chatBgMode != CHAT_BG_OFF && chatConfigured() && !chatCfgMode && !chatBcWait; }

static const char* chatBgLabel(int m) {
  static const char* L[4] = { "Mati", "Terus", "Berkala", "Hybrid" };
  return RPTR(L[(m >= 0 && m < 4) ? m : 0]);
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
static bool chatCfgFromSd() {
  if (!sdReady || !SD_MMC.exists("/chat.cfg")) return false;
  File f = SD_MMC.open("/chat.cfg", FILE_READ);
  if (!f) return false;
  String h = "", u = "", w = "", n = "";
  while (f.available()) {
    String l = f.readStringUntil('\n');
    l.trim();
    if (l.startsWith("host="))      h = l.substring(5);
    else if (l.startsWith("user=")) u = l.substring(5);
    else if (l.startsWith("pass=")) w = l.substring(5);
    else if (l.startsWith("name=")) n = l.substring(5);
  }
  f.close();
  h.trim(); u.trim(); w.trim(); n.trim();
  if (!h.length() || !u.length() || !w.length()) return false;
  chatHost = h; chatUser = u; chatPass = w;
  if (n.length()) chatName = n;
  return true;
}

// host bersih: tanpa skema & tanpa "/" / ":port" (port selalu 8883 TLS)
static String chatCleanHost() {
  String h = chatHost;
  h.trim();
  int i = h.indexOf("://");
  if (i >= 0) h = h.substring(i + 3);
  int sl = h.indexOf('/');
  if (sl >= 0) h = h.substring(0, sl);
  int co = h.indexOf(':');
  if (co >= 0) h = h.substring(0, co);
  return h;
}

static void chatSetErr(const char* m) {
  strncpy(chatErrBuf, m, sizeof(chatErrBuf) - 1);
  chatErrBuf[sizeof(chatErrBuf) - 1] = 0;
}

static void chatToast(const char* m) {
  strncpy(chatToastBuf, m, sizeof(chatToastBuf) - 1);
  chatToastBuf[sizeof(chatToastBuf) - 1] = 0;
  chatToastFlag = true;
  chatDirty = true;
}

// ---------------------------------------------------------------------
// pesan masuk (dipanggil dari callback MQTT di task jaringan)
// ---------------------------------------------------------------------
static void chatCopyAscii(char* dst, int dstSize, const char* src, int len) {
  int n = 0;
  for (int i = 0; i < len && n < dstSize - 1; i++) {
    unsigned char c = (unsigned char)src[i];
    dst[n++] = (c >= 32 && c <= 126) ? (char)c : '?';
  }
  dst[n] = 0;
}

// CHAT_DEL_V1: pembantu hapus. chatFindSeq/chatRemoveAt/chatHidAdd dipanggil dgn chatMx DIPEGANG.
static int chatFindSeq(uint32_t seq) { for (int i = 0; i < chatCount; i++) if (chatMsgs[i].seq == seq) return i; return -1; }
static void chatRemoveAt(int i) {
  memmove(chatMsgs + i, chatMsgs + i + 1, sizeof(ChatMsg) * (chatCount - i - 1));
  chatCount--; chatDirty = true;
}
static inline bool chatIsDelText(const char* t) { return strcmp(t, CHAT_DEL_MARK) == 0; }   // pesan sudah dihapus untuk semua
static bool chatIsHidden(uint32_t seq) { for (int i = 0; i < chatHidN; i++) if (chatHid[i] == seq) return true; return false; }
static void chatHidAdd(uint32_t seq) {
  if (chatIsHidden(seq)) return;
  if (chatHidN >= CHAT_HID_N) { memmove(chatHid, chatHid + 1, sizeof(uint32_t) * (CHAT_HID_N - 1)); chatHidN = CHAT_HID_N - 1; }
  chatHid[chatHidN++] = seq;
}
static void chatHidSave() {                       // dipanggil TANPA mutex (tulis NVS)
  uint32_t tmp[CHAT_HID_N]; int n;
  xSemaphoreTake(chatMx, portMAX_DELAY); n = chatHidN; memcpy(tmp, chatHid, sizeof(uint32_t) * n); xSemaphoreGive(chatMx);
  Preferences p; if (p.begin("chat", false)) { p.putBytes("hid", tmp, n * 4); p.end(); }
}

// sisipkan urut berdasarkan seq; seq yg sudah ada diabaikan (retained dikirim ulang saat reconnect)
static void chatInsert(uint32_t seq, uint32_t ts, const char* user, int ulen, const char* text, int tlen) {
  if (!chatMx || !chatMsgs || seq == 0) return;
  xSemaphoreTake(chatMx, portMAX_DELAY);
  const int ml = (int)strlen(CHAT_DEL_MARK);                      // CHAT_DEL_V1: tombstone / pesan yg disembunyikan
  const bool tomb = (tlen >= ml && strncmp(text, CHAT_DEL_MARK, ml) == 0);
  if (chatIsHidden(seq)) {                                        // "hapus untuk saya": tetap disembunyikan
    if (seq > chatLastSeq) chatLastSeq = seq;
    xSemaphoreGive(chatMx);
    return;
  }
  if (tomb) {
    int k = chatFindSeq(seq);
    if (k >= 0) {                                                 // pesan ada -> ubah di tempat jadi "Pesan telah dihapus"
      char nm[CHAT_USER_LEN]; chatCopyAscii(nm, CHAT_USER_LEN, user, ulen);
      if (strcmp(chatMsgs[k].user, nm) == 0 && !chatIsDelText(chatMsgs[k].text)) {
        strcpy(chatMsgs[k].text, CHAT_DEL_MARK);
        chatDirty = true;
      }
      if (seq > chatLastSeq) chatLastSeq = seq;
      xSemaphoreGive(chatMx);
      return;
    }
    // pesan aslinya tidak ada di HP ini (mis. baru sambung, broker hanya menyimpan tombstone) -> sisipkan sbg bubble terhapus
  }
  bool dup = false;
  for (int i = 0; i < chatCount; i++) if (chatMsgs[i].seq == seq) { dup = true; break; }
  if (!dup) {
    int pos = chatCount;
    while (pos > 0 && chatMsgs[pos - 1].seq > seq) pos--;
    bool ok = true;
    if (chatCount >= CHAT_MAX_MSG) {
      if (pos == 0) ok = false;                     // lebih tua dari semua yg kita simpan
      else {
        memmove(chatMsgs, chatMsgs + 1, sizeof(ChatMsg) * (CHAT_MAX_MSG - 1));
        chatCount = CHAT_MAX_MSG - 1;
        pos--;
      }
    }
    if (ok) {
      memmove(chatMsgs + pos + 1, chatMsgs + pos, sizeof(ChatMsg) * (chatCount - pos));
      ChatMsg& m = chatMsgs[pos];
      m.seq = seq; m.ts = ts;
      chatCopyAscii(m.user, CHAT_USER_LEN, user, ulen);
      if (tomb) strcpy(m.text, CHAT_DEL_MARK);                    // CHAT_DEL_V1: placeholder "Pesan telah dihapus"
      else emjSanitizeBuf(m.text, CHAT_TEXT_LEN, text, tlen);     // ASCII + emoji (PUA); selain itu '?'
      m.born = (chatConn == 1) ? millis() : 0;          // riwayat (sebelum "siap") tidak dianimasikan
      if (chatConn == 1 && m.born == 0) m.born = 1;
      if (!tomb && chatOutState != 0 && strcmp(chatOutName, m.user) == 0 && strcmp(chatOutText, m.text) == 0) chatOutState = 0;   // pesan kita sudah kembali dari broker
      if (strcmp(chatPeerName, m.user) == 0) chatPeerTypeUntil = 0;   // pengirimnya sudah kirim pesan -> titik-titik hilang
      chatCount++;
      if (seq > chatLastSeq) chatLastSeq = seq;
      chatDirty = true;
      if (seq > chatNotifRef) {                                  // CHAT_BG_V1
        if (seq > chatNotifMax) chatNotifMax = seq;
        if (!tomb && !chatNotifBaseline && !chatViewing && strcmp(m.user, chatName.c_str()) != 0) {   // tombstone tidak memicu notifikasi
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
    }
  }
  xSemaphoreGive(chatMx);
}

// payload "<seq>|<ts>|<nama>|<pesan>" -- pesan boleh mengandung '|'
static void chatOnPayload(const char* payload, unsigned int len) {
  char buf[420];                                  // emoji di kabel 4 byte (di firmware 3 byte)
  if (len == 0 || len >= sizeof(buf)) return;
  memcpy(buf, payload, len);
  buf[len] = 0;
  char* p1 = strchr(buf, '|');
  char* p2 = p1 ? strchr(p1 + 1, '|') : nullptr;
  char* p3 = p2 ? strchr(p2 + 1, '|') : nullptr;
  if (!p1 || !p2 || !p3) return;
  uint32_t seq = (uint32_t)strtoul(buf, NULL, 10);
  uint32_t ts  = (uint32_t)strtoul(p1 + 1, NULL, 10);
  chatInsert(seq, ts, p2 + 1, (int)(p3 - (p2 + 1)), p3 + 1, (int)strlen(p3 + 1));
}

static void chatOnTyping(const char* payload, unsigned int len) {
  if (!chatMx || len == 0 || len > 60) return;
  char nm[CHAT_USER_LEN];
  chatCopyAscii(nm, sizeof(nm), payload, (int)len);
  xSemaphoreTake(chatMx, portMAX_DELAY);
  strncpy(chatPeerName, nm, sizeof(chatPeerName) - 1);
  chatPeerName[sizeof(chatPeerName) - 1] = 0;
  chatPeerTypeUntil = millis() + CHAT_TYPE_SHOW_MS;
  if (chatPeerTypeUntil == 0) chatPeerTypeUntil = 1;
  xSemaphoreGive(chatMx);
  chatDirty = true;
}

static void chatMqttCb(char* topic, uint8_t* payload, unsigned int len) {
  if (topic && strcmp(topic, CHAT_TOPIC_TYPING) == 0) { chatOnTyping((const char*)payload, len); return; }
  chatOnPayload((const char*)payload, len);
}

// ---------------------------------------------------------------------
// task jaringan
// ---------------------------------------------------------------------
static void chatErrFromState(int st) {
  if (st == 4 || st == 5) chatSetErr(RPTR("Username/password salah"));
  else if (st == -2)      chatSetErr(RPTR("Tidak bisa menghubungi broker"));
  else if (st == 3)       chatSetErr(RPTR("Broker tidak tersedia"));
  else { char b[28]; snprintf(b, sizeof(b), "MQTT error %d", st); chatSetErr(b); }
}

// CHAT_BG_V1: apakah sesi MQTT yang sedang berjalan masih perlu dipertahankan?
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
      if (fg) { chatConn = 2; chatSetErr(RPTR("WiFi belum terhubung")); chatDirty = true; }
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
          snprintf(eb, sizeof(eb), RPTR("RAM padat: blok %uK, perlu %uK"), (unsigned)(lb / 1024), (unsigned)(CHAT_MIN_BLOCK / 1024));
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
              chatToast(RPTR("Pesan gagal terkirim"));
            }
          }
          if (ready && chatDelPending) {                // CHAT_DEL_V1: tombstone retained ke slot pesan yg dihapus
            chatDelPending = false;
            uint32_t dseq = chatDelSeq;
            if (chatLastSeq - dseq >= (uint32_t)CHAT_SLOTS) {   // slotnya sudah dipakai pesan yg lebih baru -> jangan ditimpa
              chatToast(RPTR("Pesan terlalu lama, tak bisa dihapus untuk semua"));
            } else {
              char dtopic[40];
              snprintf(dtopic, sizeof(dtopic), CHAT_TOPIC_BASE "%u", (unsigned)(dseq % CHAT_SLOTS));
              String dp = String((unsigned long)dseq) + "|" + String((unsigned long)chatDelTs) + "|" + String(chatDelName) + "|" + CHAT_DEL_MARK;
              if (!mqtt.publish(dtopic, (const uint8_t*)dp.c_str(), (unsigned int)dp.length(), true)) chatToast(RPTR("Gagal menghapus pesan"));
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
          else chatSetErr(RPTR("Koneksi ke broker terputus"));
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

static bool chatEnsureInit() {
  if (!chatMx) chatMx = xSemaphoreCreateMutex();
  if (!chatMx) return false;
  if (!chatMsgs) {
    chatMsgs = (ChatMsg*)heap_caps_calloc(CHAT_MAX_MSG, sizeof(ChatMsg), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!chatMsgs) chatMsgs = (ChatMsg*)calloc(CHAT_MAX_MSG, sizeof(ChatMsg));   // cadangan: RAM internal (~9 KB)
    if (!chatMsgs) return false;
  }
  if (!chatCfgLoaded) chatCfgLoad();
  if (!chatTask) {
    BaseType_t r = createTaskPsramStack(chatTaskFunc, "chatTask", 16384, NULL, &chatStack, &chatTCB, &chatTask, 0);
    if (r != pdPASS) { chatTask = nullptr; return false; }
  }
  return true;
}

// ---------------------------------------------------------------------
// siklus hidup app
// ---------------------------------------------------------------------
void chatEnter() {
  chatOld = false;   // LVCM_V1
  if (!chatEnsureInit()) { showToast(RPTR("RAM tidak cukup utk Chat"), 2500); return; }
  if (!chatConfigured() && chatCfgFromSd()) { chatCfgSave(); showToast(RPTR("Konfigurasi dimuat dari SD"), 2200); }
  { const char* un = devRegName();                    // CHAT_NAME_FOLLOW_V1: nama Chat = username publik yg sudah sinkron
    if (un && un[0] && devRegNameSynced() && !chatName.equals(un)) { chatName = un; chatCfgSave(); } }
  chatScroll = 0; chatUnread = 0; chatSeenSeq = chatLastSeq;   // CHAT_UI_V2
  chatCfgEdit = -1;
  chatOutState = 0; chatReplyOn = false;
  chatPeerTypeUntil = 0; chatPeerName[0] = 0; chatTypeAnim = 0.0f; chatTypeSentMs = 0; chatTypeSendReq = false;
  rpHeapEnsure(CHAT_MIN_BLOCK + 4000, 1200);   // RAM_V5: bersihkan RAM internal aktif (konteks UI) sebelum task TLS jalan
  chatBcWait = bcShouldFetch(BC_SVC_CHAT, chatHost, chatUser, chatPass) && bcRequest(BC_SVC_CHAT);   // BROKERCFG_V1
  chatCfgMode = !chatConfigured() && !chatBcWait;
  if (!chatSessionLive) chatConn = 0;          // CHAT_BG_V1: sesi latar yang masih hidup tetap "terhubung"
  chatBgMenu = false; chatMenuOn = false;
  chatErrBuf[0] = 0;
  chatActive = !chatCfgMode && !chatBcWait;
}

void chatExit() {
  chatBcWait = false; chatBcForce = false;   // BROKERCFG_V1
  chatActive = false;     // task melepas koneksi TLS sendiri (kecuali mode siaga menahannya)
  chatBgMenu = false; chatMenuOn = false;
  if (!chatSessionLive) chatConn = 0;
}

// dipanggil tiap putaran loop() (lihat apply_chat_patch.py)
static float chatEaseOut(float t) {
  if (t < 0.0f) t = 0.0f;
  if (t > 1.0f) t = 1.0f;
  float q = 1.0f - t;
  return 1.0f - q * q * q;
}

// ada orang LAIN yg sedang mengetik? (nama sama dgn kita = gema paket kita sendiri -> diabaikan)
static bool chatPeerTyping() {
  uint32_t until = chatPeerTypeUntil;
  if (until == 0 || (int32_t)(until - millis()) <= 0) return false;
  return strcmp(chatPeerName, chatName.c_str()) != 0;
}

// pesan live terbaru masih dalam animasi masuk?
static bool chatNewestAnimating() {
  if (!chatMx || !chatMsgs) return false;
  bool r = false;
  if (xSemaphoreTake(chatMx, 0) == pdTRUE) {
    if (chatCount > 0) {
      uint32_t b = chatMsgs[chatCount - 1].born;
      r = (b != 0 && (uint32_t)(millis() - b) < CHAT_ANIM_MS + 40UL);
    }
    xSemaphoreGive(chatMx);
  }
  return r;
}

void chatLoopPoll() {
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
      if (cnt > 1) t = String("Chat: ") + String(cnt) + String(RPTR(" pesan baru"));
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
  if (chatBcWait) {                         // BROKERCFG_V1: tunggu hasil ambil broker dari cloud
    const uint8_t st = bcState(BC_SVC_CHAT);
    if (st == BC_OK || st == BC_FAIL) {
      chatBcWait = false;
      String h, u, w;
      if (st == BC_OK && bcTake(BC_SVC_CHAT, h, u, w)) {
        if (chatBcForce || bcMayOverwrite(BC_SVC_CHAT, chatHost, chatUser, chatPass)) {
          chatHost = h; chatUser = u; chatPass = w;
          chatCfgSave();
          bcMarkApplied(BC_SVC_CHAT, chatHost, chatUser, chatPass);
          if (chatBcForce) showToast(RPTR("Broker diperbarui"), 1800);
        }
      } else {
        bcAck(BC_SVC_CHAT);
        if (!chatConfigured() || chatBcForce) { static char bm[40]; snprintf(bm, sizeof(bm), RPTR("Gagal ambil broker (%d)"), bcLastCode(BC_SVC_CHAT)); showToast(bm, 3200); }
      }
      chatBcForce = false;
      chatCfgMode = !chatConfigured();
      chatActive = !chatCfgMode;
      chatConn = 0;
      needRedraw = true;
    }
  }
  if (curScreen() != SCR_CHAT || chatCfgMode || !chatMsgs) { chatTypeAnim = 0.0f; return; }
  if (chatOutState == 1 && millis() - chatOutMs > 10000UL) { chatOutState = 2; needRedraw = true; }   // tak kembali dari broker
  // animasi: indikator mengetik (muncul/hilang + titik memantul) & pesan baru masuk, ~30 fps
  static unsigned long lastMs = 0;
  unsigned long now = millis();
  if (now - lastMs < 30) return;
  float dt = (float)(now - lastMs);
  if (dt > 100.0f) dt = 100.0f;
  lastMs = now;
  bool want = chatPeerTyping();
  float tgt = want ? 1.0f : 0.0f;
  bool moving = false;
  if (chatTypeAnim != tgt) {
    float step = dt / 180.0f;
    if (chatTypeAnim < tgt) { chatTypeAnim += step; if (chatTypeAnim > tgt) chatTypeAnim = tgt; }
    else                    { chatTypeAnim -= step; if (chatTypeAnim < tgt) chatTypeAnim = tgt; }
    moving = true;
  }
  if (want || moving || chatNewestAnimating()) needRedraw = true;
}

// ---------------------------------------------------------------------
// gambar
// ---------------------------------------------------------------------
static int chatWrap(const char* t, int maxCh, int* st, int* ln, int maxL) {
  // maxCh dlm "sel" 6 px: ASCII 1 sel, emoji (PUA, 3 byte) 2 sel. st/ln tetap dlm BYTE (dipakai utk memotong teks).
  int n = 0, i = 0, L = (int)strlen(t);
  while (i < L && n < maxL) {
    int j = i, cells = 0, lastSp = -1;
    while (j < L) {
      int bl = 1, cw = 1;
      if ((unsigned char)t[j] == 0xEE && j + 2 < L) { bl = 3; cw = 2; }
      if (cells + cw > maxCh) break;
      if (t[j] == ' ') lastSp = j;
      cells += cw; j += bl;
    }
    if (j >= L) { st[n] = i; ln[n] = L - i; n++; break; }
    int cut = j - i;
    if (lastSp > i && (lastSp - i) * 2 > cut) cut = lastSp - i;   // putus di spasi bila tidak terlalu jauh ke belakang
    if (cut < 1) cut = ((unsigned char)t[i] == 0xEE && i + 2 < L) ? 3 : 1;
    st[n] = i; ln[n] = cut; n++;
    i += cut;
    while (i < L && t[i] == ' ') i++;
  }
  return n;
}

// "{r:Nama:kutipan}isi" -> nama, kutipan, penunjuk ke isi. false (body = text) kalau bukan balasan.
static bool chatParseReply(const char* text, char* qn, int qnCap, char* qt, int qtCap, const char** body) {
  *body = text;
  if (strncmp(text, "{r:", 3) != 0) return false;
  const char* e = strchr(text + 3, '}');
  if (!e) return false;
  const char* col = (const char*)memchr(text + 3, ':', (size_t)(e - (text + 3)));
  if (!col) return false;
  int nl = (int)(col - (text + 3)); if (nl > qnCap - 1) nl = qnCap - 1;
  memcpy(qn, text + 3, (size_t)nl); qn[nl] = 0;
  int tl = (int)(e - (col + 1)); if (tl > qtCap - 1) tl = qtCap - 1;
  memcpy(qt, col + 1, (size_t)tl); qt[tl] = 0;
  const char* b = e + 1;
  while (*b == ' ') b++;
  *body = b;
  return true;
}

// CHAT_UI_V2: chip tanggal saat hari berganti + warna nama per pengirim
static int chatDayKey(uint32_t ts) { return ts ? (int)((ts + CHAT_TZ_SEC) / 86400UL) : -1; }
static bool chatNewDay(int idx) {
  if (chatMsgs[idx].ts == 0) return false;
  if (idx == 0) return true;
  return chatDayKey(chatMsgs[idx].ts) != chatDayKey(chatMsgs[idx - 1].ts);
}
static void chatDayLabel(uint32_t ts, char* out, int cap) {
  time_t nowT = time(nullptr);
  int today = nowT > 1700000000L ? (int)(((uint32_t)nowT + CHAT_TZ_SEC) / 86400UL) : -2;
  int k = chatDayKey(ts);
  if (k == today) snprintf(out, cap, "%s", RPTR("Hari ini"));
  else if (k == today - 1) snprintf(out, cap, "%s", RPTR("Kemarin"));
  else {
    time_t tt = (time_t)(ts + CHAT_TZ_SEC); struct tm tmv; gmtime_r(&tt, &tmv);
    snprintf(out, cap, "%02d/%02d/%04d", tmv.tm_mday, tmv.tm_mon + 1, tmv.tm_year + 1900);
  }
}
static uint16_t chatNameColor(const char* nm) {
  uint32_t h = 0;
  for (; *nm; nm++) h = h * 31 + (uint8_t)*nm;
  switch (h % 3) {
    case 0:  return T().good;
    case 1:  return T().accent2;
    default: return blend565(T().accent, T().text, 110);
  }
}

// AVATAR_NET_V1: foto pengirim (dari database) atau lingkaran berinisial bila belum ada / tak terdaftar.
static void chatSenderAv(LGFX_Sprite& s, const char* nm, int cx, int cy, int r) {
  if (avatarPeerDraw(s, nm, cx, cy, r)) return;
  uint16_t col = chatNameColor(nm);
  nyxAaCircle(s, cx, cy, r, blend565(T().bg, col, 150));
  char ini[2] = { '?', 0 };
  for (const char* c = nm; *c; c++) if (isalnum((unsigned char)*c)) { ini[0] = (char)toupper((unsigned char)*c); break; }
  s.setTextColor(T().text);
  s.setCursor(cx - 2, cy - 3); s.print(ini);
}

// Tata letak satu pesan sbg bubble. Mengembalikan tinggi slot (chip tanggal + celah + nama + bubble).
// Out: jumlah baris, panjang baris terpanjang (karakter), celah di atas, tampilkan nama?
static int chatMsgLayout(int idx, int maxCh, int* nLines, int* maxLen, int* gap, bool* showName) {
  int st[8], ln[8];
  char qn[20], qt[32]; const char* body;
  bool hq = chatParseReply(chatMsgs[idx].text, qn, sizeof(qn), qt, sizeof(qt), &body);
  if (chatIsDelText(chatMsgs[idx].text)) { hq = false; body = RPTR("Pesan telah dihapus"); }   // CHAT_DEL_V1
  int n = chatWrap(body, maxCh, st, ln, 8);
  int ml = 0;
  if (n < 1) n = 1;
  else for (int k = 0; k < n; k++) { int cl = emjCells(body + st[k], ln[k]); if (cl > ml) ml = cl; }
  if (hq) { int ql = (int)strlen(qn) + 2 + (int)strlen(qt); if (ql > maxCh) ql = maxCh; if (ql > ml) ml = ql; }
  bool nd = chatNewDay(idx);
  bool mine = strcmp(chatName.c_str(), chatMsgs[idx].user) == 0;
  bool newGroup = (idx == 0) || nd || strcmp(chatMsgs[idx].user, chatMsgs[idx - 1].user) != 0;
  bool sn = !mine && newGroup;
  int g = newGroup ? CB_GAP_NEW : CB_GAP_SAME;
  if (nLines)   *nLines = n;
  if (maxLen)   *maxLen = ml;
  if (gap)      *gap = g;
  if (showName) *showName = sn;
  return (nd ? CB_DATE_H : 0) + g + (sn ? CB_NAMEH : 0) + (hq ? CB_QUOTE_H : 0) + CB_PADT + n * CB_LINE + CB_TIMEH + CB_PADB;
}

// CHAT_LAYOUT_FIX_V1: lebar teks = sel x 6 px (ASCII 1 sel, emoji 2 sel), BUKAN s.textWidth()
static int chatTW(const char* t) { return emjCells(t, (int)strlen(t)) * 6; }

static void chatPrintCentered(LGFX_Sprite& s, int x, int w, int y, const char* t) {
  s.setCursor(x + (w - chatTW(t)) / 2, y);
  s.print(t);
}

static const char* chatCfgLabel(int i) {
  static const char* L[4] = { "Broker (host MQTT, port TLS 8883)", "Username MQTT", "Password MQTT", "Nama kamu" };
  return L[i];
}

static String* chatCfgField(int i) {
  return i == 0 ? &chatHost : (i == 1 ? &chatUser : (i == 2 ? &chatPass : &chatName));
}

static void chatDrawCfg(LGFX_Sprite& s) {
  s.setTextColor(T().accent); s.setCursor(8, 26); s.print(RPTR("Chat - Pengaturan"));
  if (chatCfgEdit >= 0) {                       // tampilan mengetik: satu field, di atas keyboard
    s.setTextColor(T().subtext); s.setCursor(10, 50); s.print(chatCfgLabel(chatCfgEdit));
    iosRR(s, 6, 62, SCR_W - 12, 22, 5, T().surface);
    String v = *chatCfgField(chatCfgEdit);
    int maxC = (SCR_W - 28) / 6;
    if ((int)v.length() > maxC - 1) v = String("..") + emjTail(v, maxC - 3);
    v += "_";
    s.setTextColor(T().text); s.setCursor(12, 69); s.print(v.c_str());
    s.setTextColor(T().subtext); s.setCursor(10, 92); s.print(RPTR("Ketuk area di atas keyboard = selesai"));
    return;
  }
  for (int i = 0; i < 4; i++) {
    int ly = 44 + i * 28;
    s.setTextColor(T().subtext); s.setCursor(10, ly); s.print(chatCfgLabel(i));
    iosRR(s, 6, ly + 9, SCR_W - 12, 17, 5, T().surface);
    String v;
    if (i == 2) { for (size_t k = 0; k < chatPass.length(); k++) v += '*'; }
    else v = *chatCfgField(i);
    int maxC = (SCR_W - 28) / 6;
    if ((int)v.length() > maxC) v = String("..") + emjTail(v, maxC - 2);
    s.setTextColor(v.length() ? T().text : T().subtext);
    s.setCursor(12, ly + 14); s.print(v.length() ? v.c_str() : RPTR("ketuk untuk mengisi..."));
  }
  int by = 44 + 4 * 28 + 2;
  bool sdCfg = sdReady && SD_MMC.exists("/chat.cfg");
  int saveW = sdCfg ? (SCR_W - 12) * 6 / 10 : (SCR_W - 12);
  iosRR(s, 6, by, saveW, 22, 7, T().accent);
  s.setTextColor(T().bg); chatPrintCentered(s, 6, saveW, by + 7, RPTR("Simpan & sambung"));
  if (sdCfg) {
    int bx = 6 + saveW + 4, bw = SCR_W - 6 - bx;
    iosRR(s, bx, by, bw, 22, 7, T().surface2);
    s.setTextColor(T().accent); chatPrintCentered(s, bx, bw, by + 7, RPTR("Muat SD"));
  }
}

// CHAT_BG_V1: menu "Siaga di latar" (ditumpuk di atas area pesan)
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

// CHAT_DEL_V1: menu tahan-bubble
#define CHAT_MM_W   150
#define CHAT_MM_RH  26
static int chatMenuRows() { return chatMenuDelMsg ? 1 : (chatMenuAll ? 3 : 2); }   // pesan terhapus: hanya "Hapus untuk saya"
static void chatMenuGeom(int* px, int* py, int* pw, int* ph) {
  *pw = CHAT_MM_W; *ph = chatMenuRows() * CHAT_MM_RH + 8;
  int x = chatMenuX - *pw / 2; if (x > SCR_W - *pw - 6) x = SCR_W - *pw - 6; if (x < 6) x = 6;
  int y = chatMenuY - *ph / 2, lo = CHAT_TOP + 2, hi = backY() - *ph - 30; if (y > hi) y = hi; if (y < lo) y = lo;
  *px = x; *py = y;
}
static void chatDrawMsgMenu(LGFX_Sprite& s) {
  int px, py, pw, ph; chatMenuGeom(&px, &py, &pw, &ph);
  const char* L[3] = { RPTR("Balas"), RPTR("Hapus untuk saya"), RPTR("Hapus untuk semua") };
  iosRR(s, px, py, pw, ph, 8, T().surface);
  for (int i = 0; i < chatMenuRows(); i++) {
    int ry = py + 4 + i * CHAT_MM_RH;
    const int li = chatMenuDelMsg ? 1 : i;
    s.setTextColor(li == 0 ? (uint16_t)T().text : (uint16_t)T().danger);
    s.setCursor(px + 12, ry + 9); s.print(L[li]);
    if (i < chatMenuRows() - 1) s.drawFastHLine(px + 8, ry + CHAT_MM_RH - 1, pw - 16, T().divider);
  }
}
static void chatReplyFromSeq(uint32_t seq) {       // isi bar "Membalas ..." (sebelumnya langsung di handler tahan-bubble)
  if (xSemaphoreTake(chatMx, pdMS_TO_TICKS(100)) != pdTRUE) return;
  int mi = chatFindSeq(seq);
  if (mi >= 0) {
    char qn[20], qt[32]; const char* body;
    const char* who = chatMsgs[mi].user;
    if (chatParseReply(chatMsgs[mi].text, qn, sizeof(qn), qt, sizeof(qt), &body)) { /* body = isi tanpa kutipan lama */ }
    strncpy(chatReplyName, who, sizeof(chatReplyName) - 1); chatReplyName[sizeof(chatReplyName) - 1] = 0;
    for (char* q = chatReplyName; *q; q++) if (*q == ':' || *q == '}' || *q == '{') *q = '_';
    strncpy(chatReplyQuote, body, sizeof(chatReplyQuote) - 1); chatReplyQuote[sizeof(chatReplyQuote) - 1] = 0;
    emjCutZ(chatReplyQuote, (int)sizeof(chatReplyQuote) - 1);   // jangan simpan emoji terpotong
    for (char* q = chatReplyQuote; *q; q++) if (*q == '}' || *q == '{' || *q == '|') *q = ' ';
    chatReplyOn = true;
  }
  xSemaphoreGive(chatMx);
}
static void chatMenuTouch(int x, int y) {
  int px, py, pw, ph; chatMenuGeom(&px, &py, &pw, &ph);
  chatMenuOn = false; needRedraw = true;
  if (x < px || x > px + pw || y < py + 4 || y > py + ph) return;      // ketuk di luar = tutup
  int i = (y - py - 4) / CHAT_MM_RH;
  if (i < 0 || i >= chatMenuRows()) return;
  if (chatMenuDelMsg) i = 1;                                            // satu-satunya baris = hapus untuk saya
  uint32_t seq = chatMenuSeq;
  if (i == 0) { chatReplyFromSeq(seq); vibTap(); return; }
  if (i == 1) {                                                         // hapus untuk saya
    xSemaphoreTake(chatMx, portMAX_DELAY);
    int k = chatFindSeq(seq); if (k >= 0) chatRemoveAt(k);
    chatHidAdd(seq);
    xSemaphoreGive(chatMx);
    chatHidSave();
    showToast(RPTR("Pesan dihapus"), 1400); vibTap(); return;
  }
  if (chatConn != 1) { showToast(RPTR("Belum tersambung ke broker"), 1800); return; }   // hapus untuk semua
  if (chatDelPending) { showToast(RPTR("Tunggu pesan sebelumnya..."), 1400); return; }
  xSemaphoreTake(chatMx, portMAX_DELAY);
  int k = chatFindSeq(seq);
  if (k >= 0) {
    chatDelTs = chatMsgs[k].ts; strncpy(chatDelName, chatMsgs[k].user, sizeof(chatDelName) - 1); chatDelName[sizeof(chatDelName) - 1] = 0;
    chatDelSeq = seq;
    strcpy(chatMsgs[k].text, CHAT_DEL_MARK); chatDirty = true;           // tampilkan "Pesan telah dihapus" (bukan hilang)
  }
  xSemaphoreGive(chatMx);
  if (k >= 0) { chatDelPending = true; showToast(RPTR("Pesan dihapus"), 1400); vibTap(); }
}

void drawChat(LGFX_Sprite& s) {
  if (chatLvOn() && lvtCompose(s, SCR_CHAT)) return;   // LVCM_V1
  glassBackdrop(s); drawStatusBar(s);
  s.setTextWrap(false); s.setTextSize(1);
  if (chatToastFlag) { chatToastFlag = false; showToast(chatToastBuf, 2200); }

  if (!chatMsgs) {
    s.setTextColor(T().danger); s.setCursor(10, 60); s.print(RPTR("RAM tidak cukup untuk Chat."));
    drawBack(s); drawToast(s);
    return;
  }
  if (chatCfgMode) {
    chatDrawCfg(s);
    if (kbVisible) drawKb(s); else drawBack(s);
    drawToast(s);
    return;
  }

  // ---- header ----
  if (uiGlassOn) drawFrostCard(s, 2, 21, SCR_W - 4, 24, 12, T().surface, 224);   // GLASS_APPS_V1
  s.setTextColor(T().accent); s.setCursor(8, 26); s.print("Chat");
  uint16_t dot = (chatConn == 1) ? (uint16_t)T().good : ((chatConn == 2) ? (uint16_t)T().danger : (uint16_t)T().subtext);
  nyxAaCircle(s, 46, 30, 3, dot);
  String stt = (chatConn == 1) ? String(RPTR("terhubung")) : ((chatConn == 2) ? String(chatErrBuf) : String("menyambung..."));
  int maxSt = (SCR_W - 54 - 84 - 44) / 6;        // CHAT_BG_V1: sisakan ruang chip Siaga
  if ((int)stt.length() > maxSt) stt = stt.substring(0, maxSt > 2 ? maxSt - 2 : maxSt) + "..";
  s.setTextColor(T().subtext); s.setCursor(54, 26); s.print(stt.c_str());
  iosRR(s, SCR_W - 78, 24, 74, 18, 9, T().surface2);
  s.setTextColor(chatBcWait ? (uint16_t)T().subtext : (uint16_t)T().accent); chatPrintCentered(s, SCR_W - 78, 74, 29, RPTR("Ambil ulang"));
  iosRR(s, SCR_W - 78 - 44, 24, 40, 18, 9, T().surface2);          // CHAT_BG_V1: chip Siaga (aksen = aktif)
  s.setTextColor(chatBgMode != CHAT_BG_OFF ? (uint16_t)T().accent : (uint16_t)T().subtext);
  chatPrintCentered(s, SCR_W - 78 - 44, 40, 29, RPTR("Siaga"));
  s.drawFastHLine(0, CHAT_TOP - 1, SCR_W, T().divider);

  // ---- area pesan (bubble) ----
  int inputY = (kbVisible ? kbY() : backY()) - 26;
  int top = CHAT_TOP, bot = inputY - 4 - (chatReplyOn ? 18 : 0), areaH = bot - top;
  chatHitN = 0;
  int maxBW = SCR_W * 3 / 4;
  int maxCh = (maxBW - 2 * CB_PADX) / 6;
  if (areaH > 10 && chatMx && xSemaphoreTake(chatMx, pdMS_TO_TICKS(30)) == pdTRUE) {
    // CHAT_UI_V2: pesan baru masuk saat user menggulir ke atas -> posisi baca dijaga (daftar tidak melompat),
    // jumlahnya dihitung utk lencana di tombol "ke pesan terbaru"
    {
      int newN = 0, newH = 0;
      for (int i = chatCount - 1; i >= 0 && chatMsgs[i].seq > chatSeenSeq; i--) { newN++; newH += chatMsgLayout(i, maxCh, 0, 0, 0, 0); }
      if (chatSeenSeq != 0 && newN > 0 && chatScroll > 24) { chatScroll += newH; chatUnread += newN; }
      chatSeenSeq = chatLastSeq;
      if (chatScroll <= 24) chatUnread = 0;
    }
    int typeSlot = (int)lroundf((float)CB_TYPE_H * chatEaseOut(chatTypeAnim));
    // bubble "sedang dikirim / gagal" milik kita: slot tambahan paling bawah di atas indikator mengetik
    int outN = 0, outMl = 0, outH = 0, outGap = CB_GAP_NEW;
    if (chatOutState != 0) {
      int ost[8], oln[8];
      char oqn[20], oqt[32]; const char* obody;
      chatParseReply(chatOutText, oqn, sizeof(oqn), oqt, sizeof(oqt), &obody);
      outN = chatWrap(obody, maxCh, ost, oln, 8);
      if (outN < 1) outN = 1;
      else for (int k = 0; k < outN; k++) { int cl = emjCells(obody + ost[k], oln[k]); if (cl > outMl) outMl = cl; }
      if (chatCount > 0 && strcmp(chatMsgs[chatCount - 1].user, chatName.c_str()) == 0) outGap = CB_GAP_SAME;
      outH = outGap + CB_PADT + outN * CB_LINE + CB_TIMEH + CB_PADB;
    }
    int total = typeSlot + outH;
    for (int i = 0; i < chatCount; i++) total += chatMsgLayout(i, maxCh, 0, 0, 0, 0);
    int maxScroll = total > areaH ? total - areaH : 0;
    if (chatScroll > maxScroll) chatScroll = maxScroll;
    if (chatScroll < 0) chatScroll = 0;

    // pesan live baru: seluruh daftar "didorong naik" halus (digeser turun sebesar tinggi pesan lalu
    // mengendap ke 0), bubble barunya meluncur masuk dari tepi kanan/kiri. Hanya kalau user di dasar.
    int pushOff = 0, newX = 0;
    if (chatCount > 0 && chatScroll == 0) {
      uint32_t b0 = chatMsgs[chatCount - 1].born;
      uint32_t age = (b0 != 0) ? (uint32_t)(millis() - b0) : 0xFFFFFFFFUL;
      if (age < CHAT_ANIM_MS) {
        float e = chatEaseOut((float)age / (float)CHAT_ANIM_MS);
        int hNew = chatMsgLayout(chatCount - 1, maxCh, 0, 0, 0, 0);
        pushOff = (int)lroundf((float)hNew * (1.0f - e));
        newX = (int)lroundf(28.0f * (1.0f - e));
      }
    }

    s.setClipRect(0, top, SCR_W, areaH);
    int y = bot + chatScroll + pushOff;

    // indikator "sedang mengetik": bubble kecil dgn 3 titik memantul, meluncur naik dari bawah
    if (typeSlot > 4) {
      int bx = 6 + CB_AV_COL, by = y - CB_TYPE_H + 3 + (CB_TYPE_H - typeSlot);
      nyxAaRR(s, bx, by, 46, 20, 9, T().surface2);
      s.fillRect(bx, by + 11, 9, 9, T().surface2);
      float ph = (float)millis() / 170.0f;
      for (int k = 0; k < 3; k++) {
        float bn = sinf(ph - (float)k * 0.9f);
        if (bn < 0.0f) bn = 0.0f;
        int dy = (int)lroundf(3.0f * bn);
        uint16_t dc = blend565(T().subtext, T().text, (uint8_t)(255.0f * bn));
        nyxAaCircle(s, bx + 14 + k * 10, by + 10 - dy, 3, dc);
      }
      char who[CHAT_USER_LEN + 12];
      snprintf(who, sizeof(who), RPTR("%s mengetik"), chatPeerName[0] ? chatPeerName : RPTR("Seseorang"));
      s.setTextColor(T().subtext);
      s.setCursor(bx + 46 + 6, by + 6); s.print(who);
    }
    y -= typeSlot;

    if (outH > 0) {
      y -= outH;
      uint8_t os = chatOutState;
      int minW = (os == 2) ? 29 * 6 : 11 * 6;   // CHAT_LAYOUT_FIX_V1: "Gagal - ketuk utk kirim ulang" = 29 karakter
      int bw = (outMl * 6 > minW ? outMl * 6 : minW) + 2 * CB_PADX;
      int bh = CB_PADT + outN * CB_LINE + CB_TIMEH + CB_PADB;
      int bx = SCR_W - 6 - bw, by = y + outGap;
      uint16_t bc = (os == 2) ? blend565(T().surface2, T().danger, 150) : blend565(T().accent, T().bg, 90);   // pucat = belum terkirim
      cuBubble(s, bx, by, bw, bh, bc, true, true);
      if (os == 2) nyxAaRRRing(s, bx, by, bw, bh, 9, T().danger);
      int ost[8], oln[8];
      char oqn2[20], oqt2[32]; const char* obody2;
      chatParseReply(chatOutText, oqn2, sizeof(oqn2), oqt2, sizeof(oqt2), &obody2);
      int nn = chatWrap(obody2, maxCh, ost, oln, 8);
      s.setTextColor(T().bg);
      for (int k = 0; k < nn; k++) {
        char line[64];
        int L = oln[k] < (int)sizeof(line) - 1 ? oln[k] : (int)sizeof(line) - 1;
        memcpy(line, obody2 + ost[k], L); line[L] = 0;
        s.setCursor(bx + CB_PADX, by + CB_PADT + k * CB_LINE); s.print(line);
      }
      const char* st = (os == 2) ? RPTR("Gagal - ketuk utk kirim ulang") : RPTR("Mengirim...");
      s.setTextColor(os == 2 ? (uint16_t)T().danger : blend565(T().bg, T().accent, 90));
      s.setCursor(bx + bw - CB_PADX - chatTW(st), by + CB_PADT + outN * CB_LINE); s.print(st);
      chatOutX = bx; chatOutY = by; chatOutW = bw; chatOutH = bh;
    } else { chatOutW = 0; chatOutH = 0; }

    for (int i = chatCount - 1; i >= 0; i--) {
      int n, ml, gap; bool showName;
      int h = chatMsgLayout(i, maxCh, &n, &ml, &gap, &showName);
      y -= h;
      if (y + h <= top) break;
      if (y >= bot) continue;
      bool mine = (strcmp(chatName.c_str(), chatMsgs[i].user) == 0);
      bool nd = chatNewDay(i);
      int dh = nd ? CB_DATE_H : 0;
      int minIn = mine ? 42 : 30;
      int bw = (ml * 6 > minIn ? ml * 6 : minIn) + 2 * CB_PADX;
      char qn[20], qt[32]; const char* body;
      bool hq = chatParseReply(chatMsgs[i].text, qn, sizeof(qn), qt, sizeof(qt), &body);
      const bool isDel = chatIsDelText(chatMsgs[i].text);
      if (isDel) { hq = false; body = RPTR("Pesan telah dihapus"); }   // CHAT_DEL_V1
      int qo = hq ? CB_QUOTE_H : 0;
      int bh = qo + CB_PADT + n * CB_LINE + CB_TIMEH + CB_PADB;
      int bx = mine ? (SCR_W - 6 - bw) : (6 + CB_AV_COL);
      if (i == chatCount - 1) bx += mine ? newX : -newX;
      int by = y + dh + gap + (showName ? CB_NAMEH : 0);
      uint16_t bc = mine ? (uint16_t)T().accent : (uint16_t)T().surface2;
      uint16_t tc = mine ? (uint16_t)T().bg : (uint16_t)T().text;
      if (isDel) tc = mine ? blend565(T().bg, T().accent, 90) : (uint16_t)T().subtext;   // teks redup utk pesan terhapus
      // ekor bubble hanya di pesan TERAKHIR satu kelompok; pesan beruntun dari orang yang sama jadi kotak bulat penuh
      bool lastInGroup = (i == chatCount - 1) ? !(mine && outH > 0)
                                              : (strcmp(chatMsgs[i + 1].user, chatMsgs[i].user) != 0 || chatNewDay(i + 1));
      if (nd) {                                          // chip tanggal di tengah
        char dl[16]; chatDayLabel(chatMsgs[i].ts, dl, sizeof(dl));
        int dw = chatTW(dl) + 16, dx = (SCR_W - dw) / 2;
        nyxAaRR(s, dx, y + 2, dw, 12, 6, T().surface2);
        s.setTextColor(T().subtext); s.setCursor(dx + 8, y + 4); s.print(dl);
      }
      if (showName) {
        s.setTextColor(chatNameColor(chatMsgs[i].user));
        s.setCursor(bx + 4, y + dh + gap); s.print(chatMsgs[i].user);
        if (creatorNameIs(chatMsgs[i].user)) creatorDrawBadge(s, bx + 4 + chatTW(chatMsgs[i].user) + 8, y + dh + gap + 4, 5);   // CREATOR_NET_V1
      }
      cuBubble(s, bx, by, bw, bh, bc, mine, lastInGroup);
      if (!mine && lastInGroup) chatSenderAv(s, chatMsgs[i].user, 6 + CB_AV_R, by + bh - CB_AV_R, CB_AV_R);   // AVATAR_NET_V1: foto di pesan terakhir kelompok
      if (hq) {                                          // kotak kutipan balasan
        uint16_t qbg = mine ? blend565(T().accent, T().bg, 70) : blend565(T().surface2, T().bg, 70);
        nyxAaRR(s, bx + 5, by + 4, bw - 10, CB_QUOTE_H - 3, 4, qbg);
        s.fillRect(bx + 5, by + 4, 2, CB_QUOTE_H - 3, mine ? (uint16_t)T().bg : (uint16_t)T().accent);
        char ql[60]; int qmax = (bw - 10 - 8) / 6;
        snprintf(ql, sizeof(ql), "%s: %s", qn, qt);
        if ((int)strlen(ql) > qmax && qmax > 3) { emjCutZ(ql, qmax - 2); strcat(ql, ".."); }
        s.setTextColor(mine ? (uint16_t)T().bg : (uint16_t)T().subtext);
        s.setCursor(bx + 10, by + 8); s.print(ql);
      }
      if (chatHitN < 24) { chatHitR[chatHitN][0] = bx; chatHitR[chatHitN][1] = by; chatHitR[chatHitN][2] = bw; chatHitR[chatHitN][3] = bh; chatHitIdx[chatHitN] = i; chatHitN++; }
      int st[8], ln[8];
      int nn = chatWrap(body, maxCh, st, ln, 8);
      s.setTextColor(tc);
      for (int k = 0; k < nn; k++) {
        char line[64];
        int L = ln[k] < (int)sizeof(line) - 1 ? ln[k] : (int)sizeof(line) - 1;
        memcpy(line, body + st[k], L); line[L] = 0;
        s.setCursor(bx + CB_PADX, by + CB_PADT + qo + k * CB_LINE); s.print(line);
      }
      char hm[8];
      if (chatMsgs[i].ts > 0) {
        time_t tt = (time_t)(chatMsgs[i].ts + CHAT_TZ_SEC);
        struct tm tmv; gmtime_r(&tt, &tmv);
        snprintf(hm, sizeof(hm), "%02d:%02d", tmv.tm_hour, tmv.tm_min);
      } else snprintf(hm, sizeof(hm), "--:--");
      s.setTextColor(mine ? blend565(T().bg, T().accent, 90) : (uint16_t)T().subtext);
      s.setCursor(bx + bw - CB_PADX - chatTW(hm), by + CB_PADT + qo + n * CB_LINE); s.print(hm);
      if (mine) {                                       // tanda terkirim: sudah diterima broker (pesan kembali dari langganan)
        int kx = bx + bw - CB_PADX - chatTW(hm) - 11, ky = by + CB_PADT + qo + n * CB_LINE + 3;
        uint16_t kc = blend565(T().bg, T().accent, 60);
        s.drawLine(kx, ky + 2, kx + 2, ky + 4, kc); s.drawLine(kx + 2, ky + 4, kx + 7, ky - 1, kc);
      }
    }
    if (chatCount == 0) {                                // layar kosong: ikon gelembung + ajakan
      int cx = SCR_W / 2, cy = top + areaH / 2 - 16;
      if (cy < top + 16) cy = top + 16;
      nyxAaRR(s, cx - 18, cy - 13, 36, 24, 9, T().surface2);
      s.fillRect(cx - 18, cy + 2, 9, 9, T().surface2);
      for (int k = 0; k < 3; k++) nyxAaCircle(s, cx - 9 + k * 9, cy - 1, 2, blend565(T().subtext, T().text, 140));
      s.setTextColor(T().subtext);
      chatPrintCentered(s, 0, SCR_W, cy + 20, chatConn == 1 ? RPTR("Belum ada pesan") : RPTR("Menunggu koneksi..."));
      if (chatConn == 1 && areaH > 60) chatPrintCentered(s, 0, SCR_W, cy + 32, RPTR("Tulis yang pertama!"));
    }
    s.clearClipRect();
    if (chatScroll > 40) cuToBottomBtn(s, SCR_W - 18, bot - 14, chatUnread);   // ke pesan terbaru (+ jumlah belum dibaca)
    xSemaphoreGive(chatMx);
  }

  if (chatReplyOn) {                                      // bar "Membalas ..." di atas kotak input
    int ry = inputY - 18;
    nyxAaRR(s, 4, ry, SCR_W - 8, 16, 5, T().surface2);
    s.fillRect(8, ry + 3, 2, 10, T().accent);
    char rl[72]; int rmax = (SCR_W - 52) / 6; if (rmax > 70) rmax = 70;
    snprintf(rl, sizeof(rl), RPTR("Membalas %s: %s"), chatReplyName, chatReplyQuote);
    if ((int)strlen(rl) > rmax && rmax > 3) { emjCutZ(rl, rmax - 2); strcat(rl, ".."); }
    s.setTextColor(T().subtext); s.setCursor(14, ry + 4); s.print(rl);
    s.setTextColor(T().danger); s.setCursor(SCR_W - 18, ry + 4); s.print("x");
  }
  // ---- baris input ----
  int boxW = SCR_W - 4 - 62;
  glassRR(s, 4, inputY, boxW, 22, 11, T().surface);
  bool typing = kbVisible && kbTarget == &chatInput;
  int remain = 200 - (int)chatInput.length();
  bool showCnt = chatInput.length() >= 150;                // sisa karakter muncul saat mendekati batas 200
  String shown = chatInput;
  int maxIn = (boxW - 20 - (showCnt ? 24 : 0)) / 6;
  if ((int)shown.length() > maxIn) shown = String("..") + emjTail(shown, maxIn - 2);
  if (typing) shown += "_";
  s.setTextColor(chatInput.length() || typing ? T().text : T().subtext);
  s.setCursor(12, inputY + 7); s.print(shown.length() ? shown.c_str() : RPTR("Ketik pesan..."));
  if (showCnt) {
    char cb[12]; snprintf(cb, sizeof(cb), "%d", remain < 0 ? 0 : remain);
    s.setTextColor(remain < 20 ? (uint16_t)T().danger : (uint16_t)T().subtext);
    s.setCursor(4 + boxW - 8 - chatTW(cb), inputY + 7); s.print(cb);
  }
  bool canSend = chatInput.length() > 0 && !chatSendPending && chatConn == 1;
  cuSendBtn(s, SCR_W - 56, inputY, 52, 22, canSend, chatSendPending, RPTR("Kirim"));
  if (chatBgMenu) chatDrawBgMenu(s);                                // CHAT_BG_V1
  if (chatMenuOn) chatDrawMsgMenu(s);                               // CHAT_DEL_V1

  if (kbVisible) drawKb(s); else drawBack(s);
  drawToast(s);
}

// ---------------------------------------------------------------------
// sentuhan
// ---------------------------------------------------------------------
static void chatStartTyping(String* target) {
  kbTarget = target;
  kbVisible = true;
  kbMode = KB_LOWER;
  needRedraw = true;
}

// dipanggil tiap isi kotak input berubah (diketik/dihapus): minta task jaringan kirim paket "mengetik"
static void chatNoteTyping() {
  if (chatConn != 1 || chatName.length() == 0 || chatInput.length() == 0) return;
  uint32_t now = millis();
  if (chatTypeSentMs != 0 && now - chatTypeSentMs < CHAT_TYPE_SEND_GAP) return;
  chatTypeSentMs = now;
  strncpy(chatTypeNameBuf, chatName.c_str(), sizeof(chatTypeNameBuf) - 1);
  chatTypeNameBuf[sizeof(chatTypeNameBuf) - 1] = 0;
  chatTypeSendReq = true;
}

static void chatDoSend() {
  String t = chatInput;
  t.trim();
  if (!t.length()) return;
  if (chatConn != 1) { showToast(RPTR("Belum tersambung ke broker"), 1800); return; }
  if (chatSendPending) { showToast(RPTR("Tunggu pesan sebelumnya..."), 1400); return; }
  t.replace("|", "/");                       // '|' dipakai sbg pemisah payload
  if (chatReplyOn) {                         // balasan: awali dgn "{r:Nama:kutipan}"
    String pf = String("{r:") + chatReplyName + ":" + chatReplyQuote + "}";
    pf.replace("|", "/");
    int room = 200 - (int)pf.length();
    if (room < 10) { pf = ""; room = 200; }
    if ((int)t.length() > room) t = emjHead(t, room);
    t = pf + t;
    chatReplyOn = false;
  }
  if (t.length() > 200) t = emjHead(t, 200);
  xSemaphoreTake(chatMx, portMAX_DELAY);
  chatSendQ = chatName + "\n" + t;
  emjSanitizeBuf(chatOutText, CHAT_TEXT_LEN, t.c_str(), (int)t.length());     // salinan yg sudah disanitasi = persis yg nanti kembali
  chatCopyAscii(chatOutName, CHAT_USER_LEN, chatName.c_str(), (int)chatName.length());
  chatOutState = 1; chatOutMs = millis();
  xSemaphoreGive(chatMx);
  chatSendPending = true;
  chatInput = "";
  chatScroll = 0;
  needRedraw = true;
}

// DI_CARD_V1: kirim pesan dari kartu Dynamic Island tanpa membuka Chat. true = pesan masuk antrean kirim.
bool chatSendText(const String& txt) {
  String keep = chatInput; bool kr = chatReplyOn;
  chatInput = txt; chatReplyOn = false;
  chatDoSend();
  bool ok = (chatInput.length() == 0);
  chatInput = keep; chatReplyOn = kr;
  return ok;
}

// ketuk bubble "Gagal" -> kirim ulang
static void chatResend() {
  if (chatOutState != 2) return;
  if (chatConn != 1) { showToast(RPTR("Belum tersambung ke broker"), 1800); return; }
  if (chatSendPending) { showToast(RPTR("Tunggu pesan sebelumnya..."), 1400); return; }
  xSemaphoreTake(chatMx, portMAX_DELAY);
  chatSendQ = String(chatOutName) + "\n" + String(chatOutText);
  xSemaphoreGive(chatMx);
  chatSendPending = true;
  chatOutState = 1; chatOutMs = millis();
  needRedraw = true;
}

// Tombol header "Ambil ulang": minta kredensial baru dari Supabase. Config lama TIDAK dihapus dulu,
// jadi kalau gagal (WiFi/RAM/server) Chat tetap memakai config yang sudah ada.
static void chatRefetch() {
  if (WiFi.status() != WL_CONNECTED) { showToast(RPTR("WiFi belum tersambung"), 2000); return; }
  if (!bcRequest(BC_SVC_CHAT)) { showToast(RPTR("Tidak bisa mulai ambil broker"), 2200); return; }
  chatBcForce = true;
  chatBcWait = true;
  chatActive = false;                           // putuskan sesi lama selagi menunggu
  chatConn = 0;
  showToast(RPTR("Mengambil broker..."), 1500);
  needRedraw = true;
}

static void chatCfgFinish() {
  chatCfgSave();
  chatCfgMode = !chatConfigured();
  chatActive = !chatCfgMode;
  chatConn = 0;
  needRedraw = true;
}

void chatTouch(int x, int y, bool held, bool isNew) {
  if (lvtUse() && chatLvOn()) return;   // LVCM_V1
  static int dragY = 0;
  static bool dragging = false;
  if (!chatMsgs) { if (isNew && isBack(x, y)) navBack(); return; }

  if (kbVisible) {
    if (!isNew) return;
    if (chatReplyOn && !chatCfgMode && x >= SCR_W - 30 && y >= kbY() - 26 - 20 && y < kbY() - 26 - 2) { chatReplyOn = false; needRedraw = true; return; }
    if (y < kbY() - 2) { kbVisible = false; kbTarget = nullptr; chatCfgEdit = -1; }
    else {
      size_t before = chatInput.length();
      kbTouch(x, y);
      if (!chatCfgMode && chatInput.length() != before) chatNoteTyping();
    }
    needRedraw = true;
    return;
  }

  if (chatCfgMode) {
    if (!isNew) return;
    if (isBack(x, y)) { if (chatConfigured()) chatCfgSave(); navBack(); return; }
    for (int i = 0; i < 4; i++) {
      int ly = 44 + i * 28;
      if (y >= ly + 7 && y <= ly + 27) {
        chatActive = false;                       // hentikan sesi selagi kredensial diubah
        chatCfgEdit = i;
        chatStartTyping(chatCfgField(i));
        return;
      }
    }
    int by = 44 + 4 * 28 + 2;
    if (y >= by && y <= by + 22) {
      bool sdCfg = sdReady && SD_MMC.exists("/chat.cfg");
      int saveW = sdCfg ? (SCR_W - 12) * 6 / 10 : (SCR_W - 12);
      if (x >= 6 && x <= 6 + saveW) {
        if (!chatConfigured()) { showToast(RPTR("Isi broker, username & password dulu"), 2200); return; }
        chatCfgFinish();
      } else if (sdCfg && x > 6 + saveW) {
        if (chatCfgFromSd()) { chatCfgSave(); showToast(RPTR("Dimuat dari /chat.cfg"), 1800); }
        else showToast(RPTR("/chat.cfg tidak valid (butuh host=, user=, pass=)"), 2800);
        needRedraw = true;
      }
    }
    return;
  }

  int inputY = backY() - 26;
  int top = CHAT_TOP, bot = inputY - 4 - (chatReplyOn ? 18 : 0);
  static unsigned long lpStart = 0; static int lpX = 0, lpY = 0; static bool lpFired = false;
  if (isNew) {
    dragging = false;
    lpStart = millis(); lpX = x; lpY = y; lpFired = false;
    if (chatMenuOn) { chatMenuTouch(x, y); return; }                        // CHAT_DEL_V1
    if (chatBgMenu && !isBack(x, y)) { chatBgMenuTouch(x, y); return; }   // CHAT_BG_V1
    if (x >= SCR_W - 78 - 44 && x < SCR_W - 78 - 2 && y >= 24 && y <= 42) { chatBgMenu = true; needRedraw = true; return; }
    if (chatReplyOn && x >= SCR_W - 30 && y >= inputY - 20 && y < inputY - 2) { chatReplyOn = false; needRedraw = true; return; }
    if (isBack(x, y)) { navBack(); return; }
    if (chatScroll > 40 && abs(x - (SCR_W - 18)) <= 14 && abs(y - (bot - 14)) <= 14) {   // CHAT_UI_V2: ke pesan terbaru
      chatScroll = 0; chatUnread = 0; vibTap(); needRedraw = true; return;
    }
    if (x >= SCR_W - 78 && x <= SCR_W - 4 && y >= 24 && y <= 42) {
      if (!chatBcWait) chatRefetch();
      return;
    }
    if (y >= inputY && y <= inputY + 22) {
      if (x >= SCR_W - 56) chatDoSend();
      else chatStartTyping(&chatInput);
      return;
    }
    if (chatOutState == 2 && x >= chatOutX && x <= chatOutX + chatOutW && y >= chatOutY && y <= chatOutY + chatOutH) { chatResend(); return; }
    if (y >= top && y <= bot) { dragging = true; dragY = y; }
  } else if (held && dragging) {
    if (!lpFired && abs(x - lpX) < 8 && abs(y - lpY) < 8 && millis() - lpStart > 450UL) {   // tahan bubble = menu Balas / Hapus
      lpFired = true;
      for (int k = 0; k < chatHitN; k++) {
        if (x >= chatHitR[k][0] && x <= chatHitR[k][0] + chatHitR[k][2] && y >= chatHitR[k][1] && y <= chatHitR[k][1] + chatHitR[k][3]) {
          int mi = chatHitIdx[k];
          if (xSemaphoreTake(chatMx, pdMS_TO_TICKS(30)) == pdTRUE) {
            if (mi >= 0 && mi < chatCount) {
              chatMenuSeq = chatMsgs[mi].seq;
              chatMenuOwn = (strcmp(chatMsgs[mi].user, chatName.c_str()) == 0);
              chatMenuDelMsg = chatIsDelText(chatMsgs[mi].text);
              chatMenuAll = chatMenuOwn && !chatMenuDelMsg && chatLastSeq >= chatMenuSeq && (chatLastSeq - chatMenuSeq) < (uint32_t)CHAT_SLOTS;   // slot lama sudah ditimpa pesan baru
              chatMenuX = x; chatMenuY = y; chatMenuOn = true;
            }
            xSemaphoreGive(chatMx);
            vibTap(); dragging = false; needRedraw = true;
          }
          break;
        }
      }
      if (!dragging) return;
    }
    int dy = y - dragY;
    if (dy != 0) { chatScroll += dy; if (chatScroll < 0) chatScroll = 0; dragY = y; needRedraw = true; }
  }
}

#!/usr/bin/env python3
# apply_webview_s3.py (WEB_S3_V1): sisi ESP32-S3 untuk program `webview` di Luckfox, dan tombol "Web uji" pindah
# dari app Minecraft ke app Browser. Jalankan dari root repo (setelah apply_webview_phone.py):
#   python3 apply_webview_s3.py
# Mengubah:
#   firmware/phone/doom_renphone.ino          S3 menjawab frame 'U' dari Luckfox: unduh halaman (WiFi, HTTP/HTTPS) ke PSRAM,
#                                             kirim potongan lewat frame INPUT (splweb.h); webLfxStart(url) menggantikan mcWebStart;
#                                             tombol "Web (uji)" dihapus dari layar Minecraft
#   firmware/phone/browser_renphone.ino       chip ke-5 "Web uji": membuka halaman yang sedang tampil (atau halaman uji lokal) di Luckfox
#   firmware/spi_link/luckfox/updater.sh      baris 1 file WEB boleh berupa alamat http(s):// -> webview -u <alamat>
#   firmware/spi_link/webview/webview.c       batas tunggu jawaban S3 15 dtk -> 30 dtk (unduhan HTTPS bisa lambat)
#   tests/webview/test_launch.sh              uji peluncuran dengan alamat (diterima / ditolak)
#   firmware/spi_link/webview/README.md, docs/features/browser.md
import sys

TAG = "WEB_S3_V1"


def patch(path, pairs, marker=TAG):
    s = open(path, encoding="utf-8").read()
    if marker in s:
        print("lewati (sudah dipatch):", path)
        return
    for old, new in pairs:
        n = s.count(old)
        if n != 1:
            sys.exit("GAGAL %s: potongan ditemukan %d kali (harus 1):\n%s" % (path, n, old[:200]))
        s = s.replace(old, new)
    open(path, "w", encoding="utf-8").write(s)
    print("ok:", path)


def between(s, a, b):
    i = s.find(a)
    j = s.find(b)
    if i < 0 or j < 0 or j < i or s.count(a) != 1 or s.count(b) != 1:
        sys.exit("GAGAL: penanda tidak ditemukan satu kali:\n%s\n%s" % (a[:120], b[:120]))
    return i, j


# ---------------------------------------------------------------------------------------------------------------------
# Sisi S3: blok yang disisipkan sebelum doomLfxArm
# ---------------------------------------------------------------------------------------------------------------------
S3_BLOCK = r'''// WEB_S3_V1 -- sisi S3 untuk program `webview` di Luckfox (protokol: splweb.h, identik di dua sisi).
// Luckfox mengirim frame 'U' (GET <url> / ACK); S3 mengunduh halaman lewat WiFi ke PSRAM di task sendiri, lalu menempelkan
// satu potongan (<= 3800 byte) di ekor tiap frame INPUT. Semua keadaan protokol (lfxWebTx, lfxWebJob, ...) hanya disentuh dari
// task Doom/LFX (loop frame); task unduh hanya mengisi job miliknya. Hanya aktif selama layar main menjalankan webview (lfxWebOn).
#include "splweb.h"
#define LFX_WEB_CAP   (700u * 1024u)           // lebih kecil dari batas bawaan webview (-maxkb 768): halaman lebih besar dipotong
enum { LJ_RUN = 0, LJ_DONE = 1, LJ_ORPHAN = 2 };
struct LfxWebJob {
  uint8_t* buf; uint32_t len; uint16_t id; uint8_t status; bool taken;
  volatile uint8_t st;                          // LJ_*: yang membebaskan job = pihak yang terakhir menyentuhnya (lihat lfxWebJobDrop)
  char url[WEB_URLMAX + 1];
};
static bool          lfxWebOn = false;
static web_tx_t      lfxWebTx;
static LfxWebJob*    lfxWebJob = nullptr;      // permintaan sekarang (milik loop sampai dilepas)
static volatile bool lfxWebTaskRun = false;
static volatile uint32_t lfxWebTaskEnd = 0;    // millis() saat task unduh terakhir selesai (TCB statis perlu waktu dibersihkan)
static bool          lfxWebHaveLast = false;
static uint16_t      lfxWebLastId = 0;         // id GET terakhir yang sudah ditangani: GET yang diulang Luckfox diabaikan
static bool          lfxWebPend = false;
static uint16_t      lfxWebPendId = 0;
static char          lfxWebPendUrl[WEB_URLMAX + 1];
static TaskHandle_t  lfxWebTaskH = NULL;
static StackType_t*  lfxWebStack = nullptr;
static StaticTask_t* lfxWebTCB = nullptr;

static void lfxWebJobFree(LfxWebJob* j){ if(!j) return; if(j->buf) heap_caps_free(j->buf); heap_caps_free(j); }
// Dilepas dari sisi loop. Task unduh yang masih jalan membebaskan job-nya sendiri begitu selesai (tidak ada yang menunggu).
static void lfxWebJobDrop(LfxWebJob* j){
  if(!j) return;
  if(__atomic_exchange_n(&j->st, (uint8_t)LJ_ORPHAN, __ATOMIC_ACQ_REL) == LJ_DONE) lfxWebJobFree(j);
}

// Penampung unduhan: menulis langsung ke buffer job. Kembalian < panjang membuat HTTPClient berhenti (halaman dipotong).
class LfxWebSink : public Stream {
 public:
  LfxWebJob* j = nullptr;
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* p, size_t n) override {
    if(__atomic_load_n(&j->st, __ATOMIC_ACQUIRE) == LJ_ORPHAN) return 0;     // dibatalkan (pindah halaman / keluar)
    const uint32_t room = LFX_WEB_CAP - j->len;
    const size_t k = n < room ? n : room;
    if(k){ memcpy(j->buf + j->len, p, k); j->len += (uint32_t)k; }
    return k;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
};

static void lfxWebTaskFunc(void* arg){
  LfxWebJob* j = (LfxWebJob*)arg;
  uint8_t st = WS_NET;
  if(WiFi.status() == WL_CONNECTED){
    nasaWaitForHeap();                                          // beri RAM internal waktu lega sebelum TLS (pola app Browser/Cuaca)
    WiFiClientSecure sc; WiFiClient pc;                         // dibuat SEBELUM http supaya hidup lebih lama dari HTTPClient
    HTTPClient http; http.setTimeout(10000); http.setConnectTimeout(10000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent("Mozilla/5.0 (RenPhone; ESP32-S3) TextBrowser/1.0");
    http.addHeader("Accept", "text/html,text/plain;q=0.9,*/*;q=0.5");
    http.addHeader("Accept-Language", "id,en;q=0.8");
    bool began = false;
    if(!strncasecmp(j->url, "https://", 8)){ sc.setInsecure(); sc.setTimeout(10000); began = http.begin(sc, j->url); }
    else if(!strncasecmp(j->url, "http://", 7)){ pc.setTimeout(10000); began = http.begin(pc, j->url); }
    if(began){
      const int code = http.GET();
      if(code == HTTP_CODE_OK){
        LfxWebSink sink; sink.j = j;
        http.writeToStream(&sink);                              // chunked dan tanpa Content-Length ditangani HTTPClient
        st = j->len ? WS_OK : WS_NET;                           // sampai batas LFX_WEB_CAP: halaman terpotong tetap ditampilkan
      } else if(code > 0) st = WS_HTTP;
      http.end();
    }
  }
  j->status = st;
  if(__atomic_exchange_n(&j->st, (uint8_t)LJ_DONE, __ATOMIC_ACQ_REL) == LJ_ORPHAN) lfxWebJobFree(j);   // tidak boleh menyentuh j lagi
  lfxWebTaskEnd = millis();
  lfxWebTaskRun = false;
  lfxWebTaskH = NULL;
  vTaskDelete(NULL);
}

static void lfxWebStartJob(uint16_t id, const char* url){
  LfxWebJob* j = (LfxWebJob*)heap_caps_calloc(1, sizeof(LfxWebJob), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if(j) j->buf = (uint8_t*)heap_caps_malloc(LFX_WEB_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if(!j || !j->buf || !nasaHeapReadyForTask()){ lfxWebJobFree(j); web_tx_fail(&lfxWebTx, id, WS_BUSY); return; }
  j->id = id; strlcpy(j->url, url, sizeof j->url);
  lfxWebJob = j; lfxWebTaskRun = true;
  if(createTaskPsramStack(lfxWebTaskFunc, "lfxWeb", 16384, j, &lfxWebStack, &lfxWebTCB, &lfxWebTaskH, 0) != pdPASS){
    lfxWebTaskRun = false; lfxWebJob = nullptr; lfxWebJobFree(j);
    web_tx_fail(&lfxWebTx, id, WS_BUSY);
  }
}
static void lfxWebTryStart(){                                   // satu unduhan pada satu waktu (TLS berat di RAM internal)
  if(!lfxWebPend || lfxWebTaskRun || millis() - lfxWebTaskEnd < 80) return;
  lfxWebPend = false;
  lfxWebStartJob(lfxWebPendId, lfxWebPendUrl);
}
// Dipanggil tiap kali satu transaksi INPUT dipasang: ambil hasil unduhan yang baru selesai, lepas memori setelah terkirim semua.
static void lfxWebPoll(){
  LfxWebJob* j = lfxWebJob;
  if(j && !j->taken && __atomic_load_n(&j->st, __ATOMIC_ACQUIRE) == LJ_DONE){
    j->taken = true;
    if(j->status == WS_OK && j->len) web_tx_begin(&lfxWebTx, j->buf, j->len, j->id);
    else web_tx_fail(&lfxWebTx, j->id, j->status ? j->status : (uint8_t)WS_NET);
  }
  if(j && j->taken && !lfxWebTx.active){ lfxWebJobDrop(j); lfxWebJob = nullptr; }
  lfxWebTryStart();
}
// Frame 'U' dari Luckfox (payload p, panjang len).
static void lfxWebRequest(const uint8_t* p, uint16_t len){
  web_req_t r;
  if(!web_parse_req(p, len, &r)) return;
  if(r.op == WOP_ACK){ web_tx_ack(&lfxWebTx, r.id, r.ack); return; }
  if(r.op == WOP_CANCEL){ if(lfxWebHaveLast && r.id == lfxWebLastId){ lfxWebTx.active = 0; lfxWebPend = false; } return; }
  if(r.op != WOP_GET) return;
  if(lfxWebHaveLast && r.id == lfxWebLastId) return;            // Luckfox mengulang GET sampai potongan pertama tiba
  lfxWebHaveLast = true; lfxWebLastId = r.id;
  lfxWebTx.active = 0;                                          // permintaan lama (bila ada) dibatalkan
  lfxWebJobDrop(lfxWebJob); lfxWebJob = nullptr;
  lfxWebPend = false;
  char url[WEB_URLMAX + 1]; memcpy(url, r.url, r.urllen); url[r.urllen] = 0;
  if(strncasecmp(url, "http://", 7) && strncasecmp(url, "https://", 8)){ web_tx_fail(&lfxWebTx, r.id, WS_NET); return; }
  if(!wifiConnected){ web_tx_fail(&lfxWebTx, r.id, WS_NET); return; }
  lfxWebPend = true; lfxWebPendId = r.id; strlcpy(lfxWebPendUrl, url, sizeof lfxWebPendUrl);
  lfxWebTryStart();
}
static void lfxWebStop(){
  lfxWebOn = false; lfxWebTx.active = 0; lfxWebPend = false; lfxWebHaveLast = false;
  lfxWebJobDrop(lfxWebJob); lfxWebJob = nullptr;
}

'''

ARM_OLD = '''    sl_seal(lfxDtx, SL_T_INPUT, 0, ++seq, 0, 22);
    memset(&t, 0, sizeof t);'''
ARM_NEW = '''    uint16_t wl = 0;   // ''' + TAG + r''': satu potongan halaman web di ekor frame INPUT (Luckfox lama hanya membaca 22 byte pertama)
    if(lfxWebOn){ lfxWebPoll(); wl = web_tx_next(&lfxWebTx, lfxDtx + SL_HDR); }
    sl_seal(lfxDtx, SL_T_INPUT, 0, ++seq, 0, wl ? wl : 22);
    memset(&t, 0, sizeof t);'''

RX_OLD = '''      if(ropen == SL_OK && emuSys == 3 && h.type == 'S' && h.len >= 8){   // VID_PANEL_V2: posisi & durasi'''
RX_NEW = '''      if(ropen == SL_OK && h.type == SL_T_WREQ){ if(lfxWebOn) lfxWebRequest(rxf + SL_HDR, h.len); tLast = millis(); continue; }   // ''' + TAG + r'''
''' + RX_OLD

STOP_OLD = '''  if(locked) xSemaphoreGiveRecursive(lfxMux);
  doomLfxMode = false;'''
STOP_NEW = '''  if(locked) xSemaphoreGiveRecursive(lfxMux);
  lfxWebStop();   // ''' + TAG + r'''
  doomLfxMode = false;'''

MCSTART_OLD = '''static void mcStart(){
  if(!mcReady){ showToast("Jalankan Update Luckfox dulu"); return; }
  emuRom[0] = 0; emuSys = 4;'''
MCSTART_NEW = '''static void mcStart(){
  if(!mcReady){ showToast("Jalankan Update Luckfox dulu"); return; }
  lfxWebOn = false;   // ''' + TAG + r'''
  emuRom[0] = 0; emuSys = 4;'''

WEB_COMMENT_OLD_START = '// WEB_PHONE_V1: tombol "Web (uji)" -- menjalankan program `webview` di Luckfox'
WEB_COMMENT_NEW = '''// WEB_PHONE_V1 + WEB_S3_V1: "Web uji" -- menjalankan program `webview` di Luckfox lewat jalur yang sama dengan Minecraft.
// Tombolnya sekarang ada di app Browser (chip "Web uji"), bukan di layar Minecraft. Halaman uji lokal /.web/test.html ditulis bila
// belum ada. /.update/WEB (sekali pakai) berisi baris 1 = alamat http(s):// (updater.sh: webview -u) atau .web/test.html (webview -f);
// updater.sh menjalankan webview, bukan mc. Halaman internet diunduh oleh S3 (lfxWeb*, di atas doomLfxArm).
'''

WEBSTART_NEW = r'''static bool webLfxUrlOk(const char* u){   // harus sama dengan filter di updater.sh (karakter URL aman, huruf kecil pada skema)
  const size_t n = strlen(u);
  if(n < 8 || n > 1000) return false;
  if(strncmp(u, "http://", 7) && strncmp(u, "https://", 8)) return false;
  for(size_t i = 0; i < n; i++){
    const char c = u[i];
    if(!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("._~:/?#@!$&()*+,;=%-", c))) return false;
  }
  return true;
}
// url kosong/NULL = halaman uji lokal. true = layar main dibuka (webview jalan di Luckfox).
bool webLfxStart(const char* url){
  if(!(sdReady && lfxSD.ping() && lfxSD.exists("/.update/web.ok"))){ showToast("Jalankan Update Luckfox dulu"); return false; }
  const bool useUrl = url && url[0];
  if(useUrl && !webLfxUrlOk(url)){ showToast("Alamat tidak didukung"); vibWarn(); return false; }
  if(useUrl && !wifiConnected){ showToast("WiFi belum terhubung"); vibWarn(); return false; }
  lfxWebStop();
  if(!useUrl){
    lfxSD.mkdir("/.web");
    if(!lfxSD.exists("/.web/test.html")){
      File h = lfxSD.open("/.web/test.html", "w");
      if(!h){ showToast("Gagal menulis halaman uji"); return false; }
      h.print(MC_WEB_HTML); h.close();
    }
  }
  lfxSD.mkdir("/.update"); lfxSD.remove("/.update/WEB.tmp");
  File w = lfxSD.open("/.update/WEB.tmp", "w");
  if(!w){ showToast("Gagal menghubungi Luckfox"); return false; }
  w.print(useUrl ? url : ".web/test.html"); w.print("\n"); w.close();
  if(!lfxSD.rename("/.update/WEB.tmp", "/.update/WEB")){ showToast("Gagal menghubungi Luckfox"); return false; }
  lfxWebOn = true;                                   // tautan di halaman (termasuk halaman uji) dibuka lewat S3
  emuRom[0] = 0; emuSys = 4;
  vibTap();
  navPush(SCR_DOOM);
  return true;
}

'''

DRAWMC_OLD = '''  const int wx = mcWebX();   // WEB_PHONE_V1
  s.fillRoundRect(16, dy, wx - 20, 30, 8, T().surface);
  s.fillRoundRect(wx, dy, SCR_W - 16 - wx, 30, 8, T().surface);
  s.setTextSize(1); s.setTextColor(T().text);
  { const char* t = mcDetail ? "Detail: Tajam" : "Detail: Ringan"; s.setCursor(16 + (wx - 20 - s.textWidth(t)) / 2, dy + 11); s.print(t); }
  { const char* t = "Web (uji)"; s.setCursor(wx + (SCR_W - 16 - wx - s.textWidth(t)) / 2, dy + 11); s.print(t); }
'''
DRAWMC_NEW = '''  s.fillRoundRect(16, dy, SCR_W - 32, 30, 8, T().surface);   // ''' + TAG + r''': tombol Web uji pindah ke app Browser
  s.setTextSize(1); s.setTextColor(T().text);
  { const char* t = mcDetail ? "Detail: Tajam (berat)" : "Detail: Ringan (cepat)"; s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, dy + 11); s.print(t); }
'''
MCTOUCH_OLD = '''    if(mcDX >= mcWebX() - 2){ mcWebStart(); return; }   // WEB_PHONE_V1
'''

# ---------------------------------------------------------------------------------------------------------------------
# Browser
# ---------------------------------------------------------------------------------------------------------------------
BRW_INC_OLD = '#include "browser_core.h"\n'
BRW_INC_NEW = BRW_INC_OLD + r'''
// ''' + TAG + r''': chip ke-5 "Web uji" (hanya Accretion v3): membuka halaman yang sedang tampil di program `webview` di Luckfox;
// tanpa halaman, membuka halaman uji lokal. Fungsinya ada di doom_renphone.ino.
#if RP_LFX_LINK
#define BRW_NCHIPS 5
bool webLfxStart(const char* url);
static const uint8_t BRW_CHIP_WT[BRW_NCHIPS] = { 2, 4, 6, 4, 4 };   // lebar relatif: "<", Muat, Tautan N, Atas, Web uji
#else
#define BRW_NCHIPS 4
static const uint8_t BRW_CHIP_WT[BRW_NCHIPS] = { 1, 1, 1, 1 };
#endif
'''

BRW_GEO_OLD = '''static int  brwChipX(int i) { int w = (SCR_W - 16 - 3 * 6) / 4; return 8 + i * (w + 6); }
static int  brwChipW()      { return (SCR_W - 16 - 3 * 6) / 4; }
static int  brwChipAt(int x, int y) {
  if (y < BRW_CHIP_Y - 2 || y >= BRW_CHIP_Y + BRW_CHIP_H + 3) return -1;
  for (int i = 0; i < 4; i++) if (x >= brwChipX(i) && x < brwChipX(i) + brwChipW()) return i;
  return -1;
}'''
BRW_GEO_NEW = '''static int  brwChipW(int i) { int sum = 0; for (int k = 0; k < BRW_NCHIPS; k++) sum += BRW_CHIP_WT[k]; return (SCR_W - 16 - (BRW_NCHIPS - 1) * 6) * BRW_CHIP_WT[i] / sum; }
static int  brwChipX(int i) { int x = 8; for (int k = 0; k < i; k++) x += brwChipW(k) + 6; return x; }
static int  brwChipAt(int x, int y) {
  if (y < BRW_CHIP_Y - 2 || y >= BRW_CHIP_Y + BRW_CHIP_H + 3) return -1;
  for (int i = 0; i < BRW_NCHIPS; i++) if (x >= brwChipX(i) && x < brwChipX(i) + brwChipW(i)) return i;
  return -1;
}'''

BRW_DRAW_OLD = '''  const char* lab[4] = { "<", RPTR("Muat"), lk, RPTR("Atas") };
  bool on[4] = { brwHistN > 1, brwUrl[0] != 0, brwLinkN > 0, brwLnN > 0 };
  int cw = brwChipW();
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  for (int i = 0; i < 4; i++) {
    int x = brwChipX(i);'''
BRW_DRAW_NEW = '''  const char* lab[BRW_NCHIPS] = { "<", RPTR("Muat"), lk, RPTR("Atas")
#if RP_LFX_LINK
    , RPTR("Web uji")
#endif
  };
  bool on[BRW_NCHIPS] = { brwHistN > 1, brwUrl[0] != 0, brwLinkN > 0, brwLnN > 0
#if RP_LFX_LINK
    , true
#endif
  };
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  for (int i = 0; i < BRW_NCHIPS; i++) {
    int x = brwChipX(i), cw = brwChipW(i);'''

BRW_TOUCH_OLD = '''    else if (chip == 3) { brwScroll = 0; brwMode = 0; needRedraw = true; }
'''
BRW_TOUCH_NEW = BRW_TOUCH_OLD + '''#if RP_LFX_LINK
    else if (chip == 4) { webLfxStart(brwUrl[0] ? brwUrl : ""); }   // ''' + TAG + r'''
#endif
'''

# ---------------------------------------------------------------------------------------------------------------------
# Luckfox updater.sh
# ---------------------------------------------------------------------------------------------------------------------
UPD = "firmware/spi_link/luckfox/updater.sh"
UPD_PAIRS = [
    ('  d=$ROOT/.bin/mc; wt=\n',
     '  d=$ROOT/.bin/mc; wt=; wu=   # ' + TAG + '\n'),
    ('''    case "$ww" in .web/*..*|.web/*/*) ww= ;; .web/*.html|.web/*.htm) ;; *) ww= ;; esac
    [ -n "$ww" ] || ww=.web/test.html
    if [ -f "$ROOT/.bin/webview" ]; then d=$ROOT/.bin/webview; wt=$ww; fi
''',
     '''    # ''' + TAG + ''': baris 1 boleh berupa alamat http(s):// (dari app Browser di HP): webview dijalankan dengan -u dan S3 yang mengunduh.
    # Hanya karakter URL aman yang diterima; alamat selalu dipakai sebagai SATU argumen berkutip (tidak pernah lewat eval).
    case "$ww" in http://*|https://*) if [ "${#ww}" -le 1000 ] && printf %s "$ww" | grep -Eq '^https?://[A-Za-z0-9._~:/?#@!$&()*+,;=%-]+$'; then wu=$ww; fi; ww= ;; esac
    case "$ww" in .web/*..*|.web/*/*) ww= ;; .web/*.html|.web/*.htm) ;; *) ww= ;; esac
    [ -n "$ww" ] || [ -n "$wu" ] || ww=.web/test.html
    if [ -f "$ROOT/.bin/webview" ]; then d=$ROOT/.bin/webview; wt=$ww; else wu=; fi
'''),
    ('''  if [ -n "$wt" ]; then
    ( cd "$ROOT" && exec "$x" -f "$wt" -hs "$hs" ${sp:+-spihz $sp} ) >>"$LOG" 2>&1 &
  else''',
     '''  if [ -n "$wu" ]; then   # ''' + TAG + '''
    ( cd "$ROOT" && exec "$x" -u "$wu" -hs "$hs" ${sp:+-spihz $sp} ) >>"$LOG" 2>&1 &
  elif [ -n "$wt" ]; then
    ( cd "$ROOT" && exec "$x" -f "$wt" -hs "$hs" ${sp:+-spihz $sp} ) >>"$LOG" 2>&1 &
  else'''),
]

TEST_OLD = '''sleep 2; echo "../../etc/passwd" >"$UP/WEB"; echo 2 >"$UP/MC"; waitcall "^webview -f .web/test.html -hs 54"
'''
TEST_NEW = TEST_OLD + '''# ''' + TAG + ''': baris 1 = alamat http(s):// -> webview -u (satu argumen); alamat dengan karakter berbahaya ditolak -> halaman uji
waitn() { n=0; while [ $n -lt 12 ] && [ "$(grep -c "$1" "$T/calls")" -lt "$2" ]; do sleep 1; n=$((n+1)); done; [ "$(grep -c "$1" "$T/calls")" -ge "$2" ] || die "kurang dari $2 panggilan: $1"; }
sleep 3; echo "https://situs.test/a?b=1&c=2" >"$UP/WEB"; echo 2 >"$UP/MC"; waitcall "^webview -u https://situs.test/a?b=1&c=2 -hs 54"
[ ! -f "$UP/WEB" ] || die "WEB tidak dihapus setelah alamat dipakai"
B=$(grep -c "^webview -f .web/test.html" "$T/calls")
sleep 3; printf 'https://x.test/`id`\\n' >"$UP/WEB"; echo 2 >"$UP/MC"; waitn "^webview -f .web/test.html" $((B+1))
grep -q "^webview -u https://x.test" "$T/calls" && die "alamat berbahaya diteruskan ke webview"
B=$(grep -c "^webview -f .web/test.html" "$T/calls")
sleep 3; printf 'https://x.test/a b\\n' >"$UP/WEB"; echo 2 >"$UP/MC"; waitn "^webview -f .web/test.html" $((B+1))
'''

WV = "firmware/spi_link/webview/webview.c"
WV_PAIRS = [
    ('g_rx.got == 0 && t0 - t_req > 15.0) {', 'g_rx.got == 0 && t0 - t_req > 30.0) {   // ' + TAG + ': unduhan HTTPS di S3 bisa lebih dari 15 dtk\n      '),
]

README = "firmware/spi_link/webview/README.md"
README_PAIRS = [
    ("| Sisi S3: unduh HTTPS + jawab frame `'U'` + layar aplikasi (`emuSys = 5`) | **belum ditulis** |",
     "| Sisi S3 (WEB_S3_V1): unduh HTTP/HTTPS ke PSRAM + jawab frame `'U'`, memakai layar main Minecraft (`emuSys = 4`) | ditulis, **belum dicoba di perangkat** |"),
    ("2. Buka app Minecraft, ketuk **Web (uji)** di kanan baris Detail. HP menulis halaman uji `/.web/test.html` bila belum ada, lalu menjalankan `webview`.",
     "2. Buka app **Browser**, muat halaman (atau biarkan kosong), lalu ketuk chip **Web uji**. Halaman yang sedang tampil dibuka di `webview` (S3 mengunduhnya lewat WiFi); tanpa halaman, HP menulis halaman uji `/.web/test.html` bila belum ada dan membukanya. Tautan di halaman dibuka lewat S3 juga."),
    ("| LOM | buka tautan terpilih (butuh sisi S3, belum ada) |", "| LOM | buka tautan terpilih (lewat S3) |"),
    ("| TAR | kembali (butuh sisi S3) |", "| TAR | kembali (riwayat 16 halaman) |"),
]

DOCS_BRW = "docs/features/browser.md"
DOCS_BRW_APPEND = '''
## Web uji on the Luckfox (Accretion v3 only)

The fifth chip, **Web uji**, opens the page that is currently shown in the `webview` program running on the Luckfox (the text browser is drawn by the Luckfox and streamed to the screen over the SPI link, like Doom and Minecraft). With no page loaded it opens a local test page. The ESP32-S3 downloads every page over WiFi (HTTP/HTTPS, up to 700 KB, longer pages are cut) and hands it to the Luckfox; links inside the page are opened the same way.

Needs: *Update Luckfox* done once (installs `webview`), WiFi connected. Back leaves the page like leaving Minecraft. Only addresses made of plain URL characters are accepted. (Marker `WEB_S3_V1`.)
'''


def main():
    DM = "firmware/phone/doom_renphone.ino"
    s = open(DM, encoding="utf-8").read()
    if TAG in s:
        print("lewati (sudah dipatch):", DM)
    else:
        a = "// LFX_PIPE_V1: memasang satu transaksi (rx = buffer terima). Dipisah dari doomLfxXfer"
        if s.count(a) != 1:
            sys.exit("GAGAL %s: penanda doomLfxArm ditemukan %d kali" % (DM, s.count(a)))
        s = s.replace(a, S3_BLOCK + a)
        for old, new in [(ARM_OLD, ARM_NEW), (RX_OLD, RX_NEW), (STOP_OLD, STOP_NEW), (MCSTART_OLD, MCSTART_NEW),
                         (DRAWMC_OLD, DRAWMC_NEW), (MCTOUCH_OLD, "")]:
            n = s.count(old)
            if n != 1:
                sys.exit("GAGAL %s: potongan ditemukan %d kali (harus 1):\n%s" % (DM, n, old[:200]))
            s = s.replace(old, new)
        i, j = between(s, WEB_COMMENT_OLD_START, "static const char MC_WEB_HTML[] =")
        s = s[:i] + WEB_COMMENT_NEW + s[j:]
        i, j = between(s, "static int mcWebX(){", "void drawMc(LGFX_Sprite& s){")
        s = s[:i] + WEBSTART_NEW + s[j:]
        for dead in ("mcWebX", "mcWebStart"):
            if dead in s:
                sys.exit("GAGAL %s: sisa %s" % (DM, dead))
        open(DM, "w", encoding="utf-8").write(s)
        print("ok:", DM)

    patch("firmware/phone/browser_renphone.ino", [
        (BRW_INC_OLD, BRW_INC_NEW), (BRW_GEO_OLD, BRW_GEO_NEW), (BRW_DRAW_OLD, BRW_DRAW_NEW), (BRW_TOUCH_OLD, BRW_TOUCH_NEW),
    ])
    patch(UPD, UPD_PAIRS)
    patch("tests/webview/test_launch.sh", [(TEST_OLD, TEST_NEW)])
    patch(WV, WV_PAIRS)
    patch(README, README_PAIRS, marker="WEB_S3_V1")
    d = open(DOCS_BRW, encoding="utf-8").read()
    if TAG in d:
        print("lewati (sudah dipatch):", DOCS_BRW)
    else:
        open(DOCS_BRW, "w", encoding="utf-8").write(d.rstrip("\n") + "\n" + DOCS_BRW_APPEND)
        print("ok:", DOCS_BRW)


if __name__ == "__main__":
    main()

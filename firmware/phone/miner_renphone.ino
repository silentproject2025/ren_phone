// =====================================================================
// miner_renphone.ino -- app BTC MINER (solo "lottery" mining, SCR_MINER)   // MINER_APP_V1
// =====================================================================
// * Menambang Bitcoin lewat Stratum v1 (TCP biasa) di ESP32-S3: SHA256d perangkat lunak, puluhan kH/s.
//   Itu SANGAT kecil dibanding jaringan Bitcoin; peluang menemukan satu blok praktis nol. App ini untuk
//   seru-seruan (lihat "terbaik" / best difficulty naik), bukan untuk menghasilkan uang.
// * Hanya jalan selagi app terbuka. Keluar dari app = berhenti. Jeda otomatis jika chip > 80 C
//   (lanjut di bawah 70 C), berhenti jika baterai <= 10 %.
// * Alamat BTC (dipakai sebagai nama worker) diisi lewat keyboard layar, disimpan di NVS "mnr".
//   Pool: public-pool.io Solo :3333 (default) dan PPLNS :13333 (alamat resmi), solo.ckpool.org, pool.nerdminer.io.
//   Catatan: solo.ckpool.org tidak cocok untuk share kesulitan rendah (hampir tidak pernah ada share).
// * Inti (SHA256d, parser Stratum, header) ada di miner_core.h (teruji di PC: tests/miner/run.sh).
// Dipasang ke phone.ino lewat tools/patches/apply_miner_app.py (enum SCR_MINER, apps[], ikon 'm').
// ATURAN PROYEK: fungsi publik hanya bertipe primitif / LGFX_Sprite& (bug prototype arduino-cli).
// =====================================================================
#define MN_BSS EXT_RAM_BSS_ATTR      // buffer besar di PSRAM
#define MN_HOT IRAM_ATTR             // MINER_DUCO_FAST_V1: loop hash DUCO di RAM internal
#include "miner_core.h"

#define MNR_POOLS      5
#define MNR_DUCO_IDX   4             // indeks pool Duino-Coin (protokol berbeda dari Stratum)
#define MNR_BATCH      4096
#define MNR_T_PAUSE    80.0f
#define MNR_T_RESUME   70.0f
#define MNR_BATT_MIN   10
#define MNR_SILENT_MS  240000UL      // pool diam selama ini -> sambung ulang

// Alamat resmi Public Pool (web.public-pool.io > Connection): Solo V1 = 3333, PPLNS V1 = 13333.
static const char* const MNR_HOST[MNR_POOLS]  = { "public-pool.io", "public-pool.io", "solo.ckpool.org", "pool.nerdminer.io", "" };
static const uint16_t    MNR_PORT[MNR_POOLS]  = { 3333, 13333, 3333, 3333, 0 };
static const char* const MNR_SHORT[MNR_POOLS] = { "public solo", "public PPLNS", "solo.ckpool", "nerdminer.io", "Duino-Coin" };
static const uint8_t     MNR_DUTY[3]          = { 35, 65, 100 };

static String   mnrAddr, mnrDuUser, mnrDuKey;        // alamat BTC | username + miner key Duino-Coin
static uint8_t  mnrEditFld = 0;                      // 0 = alamat/username, 1 = miner key Duino-Coin
static uint8_t  mnrPool = 0, mnrDuty = 2;
static uint8_t  mnrMode = 0;                         // 0 utama, 1 edit alamat (keyboard)
static bool     mnrLoaded = false;
static bool     mnrIsDuco() { return mnrPool == MNR_DUCO_IDX; }
static bool     mnrCredOk() { return mnrIsDuco() ? mnDucoNameOk(mnrDuUser.c_str()) : mnAddrOk(mnrAddr.c_str()); }

static TaskHandle_t  mnrTaskHandle = NULL;
static StackType_t*  mnrTaskStack = nullptr;
static StaticTask_t* mnrTaskTCB = nullptr;
static volatile bool mnrStop = true;
// status untuk UI
static volatile uint8_t  mnrSt = 0;                  // 0 berhenti, 1 konek, 2 tunggu job, 3 menambang, 4 jeda panas, 5 galat
static volatile uint8_t  mnrErr = 0;                 // 1 WiFi, 2 DNS, 3 konek, 4 alamat ditolak, 5 memori, 6 baterai, 7 terputus
static volatile float    mnrRate = 0;                // H/s
static volatile uint32_t mnrKH = 0;                  // total hash / 1000
static volatile uint32_t mnrAcc = 0, mnrRej = 0;
static volatile float    mnrBest = 0, mnrPoolDiff = 0;
static volatile uint32_t mnrJobs = 0;
static volatile unsigned long mnrT0 = 0;
static unsigned long mnrLastDraw = 0;
static char mnrLog[3][72];                           // 3 pesan non-notify terakhir dari pool (diagnosa)

static MnJob mnrJob  EXT_RAM_BSS_ATTR;
static MnJob mnrJobN EXT_RAM_BSS_ATTR;
static char  mnrBuf[20000] EXT_RAM_BSS_ATTR;         // satu baris JSON dari pool (notify PPLNS bisa panjang)

static void mnrLoad() {
  if (mnrLoaded) return;
  Preferences p;
  if (p.begin("mnr", true)) {
    mnrAddr = p.getString("addr", "");
    mnrDuUser = p.getString("duuser", ""); mnrDuKey = p.getString("dukey", "");
    uint8_t pl = p.getUChar("pool", 0), du = p.getUChar("duty", 2);
    p.end();
    if (pl < MNR_POOLS) mnrPool = pl;
    if (du < 3) mnrDuty = du;
  }
  mnrLoaded = true;
}
static void mnrSave() {
  Preferences p;
  if (!p.begin("mnr", false)) return;
  p.putString("addr", mnrAddr);
  p.putString("duuser", mnrDuUser);
  p.putString("dukey", mnrDuKey);
  p.putUChar("pool", mnrPool);
  p.putUChar("duty", mnrDuty);
  p.end();
}

// tidur yang bisa dibatalkan (ms)
static void mnrSleep(uint32_t ms) {
  while (ms > 0 && !mnrStop) { uint32_t d = ms > 100 ? 100 : ms; vTaskDelay(pdMS_TO_TICKS(d)); ms -= d; }
}

static void mnrSend(WiFiClient& c, const char* s) { c.print(s); c.print('\n'); }

// ---------------------------------------------------------------------
// Task: sambung -> subscribe/authorize -> tambang
// ---------------------------------------------------------------------
static void mnrTaskFunc(void* parameter) {
  (void)parameter;
  char user[96];
  snprintf(user, sizeof(user), "%s.renphone", mnrAddr.c_str());
  while (!mnrStop) {
    mnrSt = 1; mnrErr = 0;
    if (WiFi.status() != WL_CONNECTED) { mnrErr = 1; mnrSt = 5; mnrSleep(3000); continue; }
    IPAddress ip;
    if (WiFi.hostByName(MNR_HOST[mnrPool], ip) != 1) { mnrErr = 2; mnrSt = 5; mnrSleep(5000); continue; }
    WiFiClient cl; cl.setTimeout(5);
    if (!cl.connect(ip, MNR_PORT[mnrPool], 8000)) { mnrErr = 3; mnrSt = 5; mnrSleep(5000); continue; }

    char msg[256];
    memset(mnrLog, 0, sizeof(mnrLog));
    mnrSend(cl, "{\"id\":1,\"method\":\"mining.subscribe\",\"params\":[\"renphone/1.0\"]}");
    mnrSend(cl, "{\"id\":3,\"method\":\"mining.suggest_difficulty\",\"params\":[0.0002]}");   // sebelum authorize (urutan NerdMiner)
    snprintf(msg, sizeof(msg), "{\"id\":2,\"method\":\"mining.authorize\",\"params\":[\"%s\",\"x\"]}", user);
    mnrSend(cl, msg);

    bool haveSub = false, haveJob = false;
    uint8_t en1[MN_MAX_EN1]; int en1n = 0, en2n = 4;
    uint32_t en2ctr = 0; uint64_t nonce = 0;
    double diff = 1.0;
    uint8_t hdr[80]; memset(hdr, 0, sizeof(hdr));
    MnCtx ctx; memset(&ctx, 0, sizeof(ctx)); ctx.bestTop64 = ~0ULL;
    mnCtxInit(&ctx, hdr, diff);                      // hdr belum terisi; diisi ulang saat job datang
    int bl = 0;
    unsigned long lastRx = millis(), tRate = millis();
    uint32_t hRate = 0, hRem = 0;
    uint32_t submitId = 10;
    bool hot = false;

    while (!mnrStop && cl.connected()) {
      // ---- baca pesan pool ----
      int av = cl.available();
      while (av > 0 && !mnrStop) {
        char ch[256];
        int n = cl.read((uint8_t*)ch, av > (int)sizeof(ch) ? (int)sizeof(ch) : av);
        if (n <= 0) break;
        av -= n; lastRx = millis();
        for (int i = 0; i < n; i++) {
          if (ch[i] == '\n') {
            mnrBuf[bl] = 0;
            if (bl > 2) {
              if (!mnHasMethod(mnrBuf, "mining.notify")) {      // simpan pesan non-notify untuk layar
                memmove(mnrLog[0], mnrLog[1], sizeof(mnrLog[0]) * 2);          // geser: terbaru di indeks 2
                int k = 0; for (int q = 0; q < bl && k < (int)sizeof(mnrLog[2]) - 1; q++) { char c2 = mnrBuf[q]; if (c2 >= 32 && c2 < 127) mnrLog[2][k++] = c2; }
                mnrLog[2][k] = 0;
              }
              if (mnrBuf[0] == '{') {
                int id = mnMsgId(mnrBuf);
                if (mnHasMethod(mnrBuf, "mining.notify")) {
                  if (mnParseNotify(mnrBuf, &mnrJobN) && haveSub) {
                    memcpy(&mnrJob, &mnrJobN, sizeof(MnJob));
                    en2ctr = 0; nonce = 0;
                    uint8_t e2[MN_MAX_EN2]; for (int k = 0; k < en2n; k++) e2[k] = (uint8_t)(en2ctr >> (8 * k));
                    if (mnBuildHeader(&mnrJob, en1, en1n, e2, en2n, hdr)) {
                      uint64_t keep = ctx.bestTop64;
                      mnCtxInit(&ctx, hdr, diff); ctx.bestTop64 = keep;
                      haveJob = true; mnrJobs++;
                      if (mnrSt != 4) mnrSt = 3;
                    }
                  }
                } else if (mnHasMethod(mnrBuf, "mining.set_difficulty")) {
                  double d;
                  if (mnParseDifficulty(mnrBuf, &d)) { diff = d; mnCtxSetDiff(&ctx, diff); mnrPoolDiff = (float)d; }
                } else if (id == 1) {
                  if (mnParseSubscribe(mnrBuf, en1, &en1n, &en2n)) { haveSub = true; if (!haveJob) mnrSt = 2; }
                } else if (id == 2) {
                  if (!mnResultTrue(mnrBuf)) { mnrErr = 4; mnrSt = 5; mnrStop = true; }
                } else if (id >= 10) {
                  if (mnResultTrue(mnrBuf)) mnrAcc++; else mnrRej++;
                }
              }
            }
            bl = 0;
          } else if (bl < (int)sizeof(mnrBuf) - 1) mnrBuf[bl++] = ch[i];
          else bl = 0;                               // baris kepanjangan: buang
        }
      }
      if (mnrStop) break;
      if (millis() - lastRx > MNR_SILENT_MS) break;

      if (!(haveSub && haveJob)) { vTaskDelay(pdMS_TO_TICKS(30)); continue; }

      // ---- pelindung panas & baterai ----
      float tc = temperatureRead();
      if (battPercent <= MNR_BATT_MIN) { mnrErr = 6; mnrSt = 5; mnrStop = true; break; }
      if (tc >= MNR_T_PAUSE) hot = true; else if (tc <= MNR_T_RESUME) hot = false;
      if (hot) { mnrSt = 4; mnrRate = 0; vTaskDelay(pdMS_TO_TICKS(500)); continue; }
      mnrSt = 3;

      // ---- tambang satu batch ----
      unsigned long t0 = millis();
      uint32_t found = 0;
      uint32_t cnt = MNR_BATCH;
      if (nonce + cnt > 0x100000000ULL) cnt = (uint32_t)(0x100000000ULL - nonce);
      bool hit = mnScan(&ctx, (uint32_t)nonce, cnt, &found);
      nonce += cnt;
      hRate += cnt; hRem += cnt;
      if (hRem >= 1000) { mnrKH += hRem / 1000; hRem %= 1000; }
      mnrBest = (float)mnBestDiff(ctx.bestTop64);

      if (hit) {
        uint8_t e2[MN_MAX_EN2]; char e2h[2 * MN_MAX_EN2 + 1];
        for (int k = 0; k < en2n; k++) e2[k] = (uint8_t)(en2ctr >> (8 * k));
        mnHexEncode(e2, (size_t)en2n, e2h);
        snprintf(msg, sizeof(msg),
          "{\"id\":%u,\"method\":\"mining.submit\",\"params\":[\"%s\",\"%s\",\"%s\",\"%08x\",\"%08x\"]}",
          (unsigned)submitId++, user, mnrJob.id, e2h, (unsigned)mnrJob.ntime, (unsigned)found);
        mnrSend(cl, msg);
        nonce = (uint64_t)found + 1;                  // lanjut setelah nonce yang ketemu
      }
      if (nonce >= 0x100000000ULL) {                  // ruang nonce habis -> extranonce2 berikutnya
        en2ctr++; nonce = 0;
        uint8_t e2[MN_MAX_EN2]; for (int k = 0; k < en2n; k++) e2[k] = (uint8_t)(en2ctr >> (8 * k));
        if (mnBuildHeader(&mnrJob, en1, en1n, e2, en2n, hdr)) {
          uint64_t keep = ctx.bestTop64;
          mnCtxInit(&ctx, hdr, diff); ctx.bestTop64 = keep;
        }
      }
      unsigned long now = millis();
      if (now - tRate >= 1000) {
        float r = (float)hRate * 1000.0f / (float)(now - tRate);
        mnrRate = (mnrRate <= 0) ? r : (mnrRate * 0.5f + r * 0.5f);
        hRate = 0; tRate = now;
      }
      // ---- atur beban (Hemat/Sedang/Penuh) ----
      uint8_t du = MNR_DUTY[mnrDuty < 3 ? mnrDuty : 2];
      uint32_t el = (uint32_t)(millis() - t0);
      uint32_t slp = (du >= 100) ? 0 : (uint32_t)((uint64_t)el * (100 - du) / du);
      vTaskDelay(slp > 0 ? pdMS_TO_TICKS(slp) : 1);
    }
    cl.stop();
    if (!mnrStop) { mnrErr = 7; mnrSt = 5; mnrSleep(3000); }   // putus: ulangi
  }
  mnrRate = 0;
  if (mnrErr != 4 && mnrErr != 6) mnrSt = 0;      // galat fatal tetap tampil; selain itu kembali ke Berhenti
  mnrTaskHandle = NULL;
  vTaskDelete(NULL);
}

// ---------------------------------------------------------------------
// Task Duino-Coin: getPool -> JOB -> cari nonce SHA1 -> kirim -> GOOD/BAD
// ---------------------------------------------------------------------
static int mnrReadLine(WiFiClient& c, char* buf, int cap, uint32_t timeoutMs) {
  int n = 0; unsigned long t0 = millis();
  while (!mnrStop && millis() - t0 < timeoutMs) {
    if (c.available() > 0) {
      int ch = c.read();
      if (ch < 0) continue;
      if (ch == '\n') { buf[n] = 0; return n; }
      if (ch != '\r' && n < cap - 1) buf[n++] = (char)ch;
    } else if (!c.connected()) break;
    else vTaskDelay(pdMS_TO_TICKS(5));
  }
  buf[n] = 0;
  return -1;
}
static void mnrLogLine(const char* t) {
  memmove(mnrLog[0], mnrLog[1], sizeof(mnrLog[0]) * 2);
  int k = 0; for (int q = 0; t[q] && k < (int)sizeof(mnrLog[2]) - 1; q++) { char c2 = t[q]; if (c2 >= 32 && c2 < 127) mnrLog[2][k++] = c2; }
  mnrLog[2][k] = 0;
}

// ---- DUCO dua core (MINER_DUCO_DUAL_V1) ----
// Satu koneksi, satu miner di wallet: core 1 ikut memindai rentang nonce job yang SAMA,
// batch dibagi bergantian lewat penghitung atomik. Hanya aktif saat Beban 100%.
// Hashrate yang dilaporkan = total hash kedua core / waktu (angka asli, bukan tebakan).
static MnDuco            mnrDj;                       // job bersama (RAM internal, dibaca kedua core)
static volatile uint32_t mnrDjMax = 0;                // nonce maks job ini
static volatile uint32_t mnrDjNext = 0;               // indeks batch berikutnya (atomik)
static volatile uint32_t mnrDjGen = 0;                // nomor job; helper mulai saat berubah
static volatile bool     mnrDjOn = false;             // job sedang dipindai
static volatile bool     mnrDjHit = false;
static volatile uint32_t mnrDjFound = 0;
static volatile uint32_t mnrDjHelpH = 0;             // hash yang dikerjakan helper (job ini)
static volatile bool     mnrDjBusy = false;           // helper sedang di dalam job
static TaskHandle_t      mnrHelpHandle = NULL;

static inline uint32_t mnrDjTake() { return __atomic_fetch_add((uint32_t*)&mnrDjNext, 1u, __ATOMIC_SEQ_CST); }

// Pindai SATU batch dari job bersama. Mengembalikan jumlah hash (0 = rentang habis / selesai).
static uint32_t mnrDjWork() {
  if (!mnrDjOn || mnrDjHit || mnrStop) return 0;
  __sync_synchronize();                                 // lihat isi mnrDj terbaru sebelum memindai
  uint64_t n0 = (uint64_t)mnrDjTake() * MNR_BATCH;
  if (n0 > mnrDjMax) return 0;
  uint32_t cnt = MNR_BATCH;
  if (n0 + cnt > (uint64_t)mnrDjMax + 1) cnt = (uint32_t)((uint64_t)mnrDjMax + 1 - n0);
  uint32_t f = 0;
  if (mnDucoScan(&mnrDj, (uint32_t)n0, cnt, &f)) { mnrDjFound = f; __sync_synchronize(); mnrDjHit = true; }
  return cnt;
}

static void mnrHelpTaskFunc(void* parameter) {
  (void)parameter;
  uint32_t seen = mnrDjGen;
  while (!mnrStop) {
    if (mnrDjGen == seen || !mnrDjOn) { vTaskDelay(pdMS_TO_TICKS(2)); continue; }
    mnrDjBusy = true;                                   // tandai sibuk DULU, baru cek ulang (pasangan dgn mnrDjOn=false di core 0)
    __sync_synchronize();
    if (!mnrDjOn) { mnrDjBusy = false; continue; }
    seen = mnrDjGen;
    while (mnrDjOn && !mnrDjHit && !mnrStop) {
      uint32_t h = mnrDjWork();
      if (h == 0) break;
      mnrDjHelpH += h;
      vTaskDelay(1);                                  // beri giliran ke UI & idle task di core 1 (watchdog)
    }
    mnrDjBusy = false;
  }
  mnrHelpHandle = NULL;
  vTaskDelete(NULL);
}

static void mnrDucoTaskFunc(void* parameter) {
  (void)parameter;
  static MnDuco duJob EXT_RAM_BSS_ATTR;
  char user[40], key[48];
  strlcpy(user, mnrDuUser.c_str(), sizeof(user));
  strlcpy(key, mnrDuKey.c_str(), sizeof(key));
  if (!key[0]) strlcpy(key, "None", sizeof(key));
  while (!mnrStop) {
    mnrSt = 1; mnrErr = 0;
    if (WiFi.status() != WL_CONNECTED) { mnrErr = 1; mnrSt = 5; mnrSleep(3000); continue; }
    // ---- 1. minta node dari server.duinocoin.com/getPool ----
    char host[48] = ""; long port = 0;
    {
      nasaWaitForHeap();
      WiFiClientSecure sc; sc.setInsecure(); sc.setTimeout(10000);
      HTTPClient http; http.setTimeout(10000); http.setConnectTimeout(10000);
      if (http.begin(sc, "https://server.duinocoin.com/getPool")) {
        http.setUserAgent("AccretionPhone-ESP32S3");
        int code = http.GET();
        if (code == HTTP_CODE_OK) {
          String body = rpHttpBody(http, 4096);
          if (!mnJsonStr(body.c_str(), "ip", host, sizeof(host)) || !mnJsonInt(body.c_str(), "port", &port)) host[0] = 0;
          mnrLogLine(body.c_str());
        } else { char eb[24]; snprintf(eb, sizeof(eb), "getPool HTTP %d", code); mnrLogLine(eb); }
        http.end();
      }
    }
    if (!host[0] || port <= 0 || port > 65535) { mnrErr = 2; mnrSt = 5; mnrSleep(6000); continue; }
    WiFiClient cl; cl.setTimeout(5);
    if (!cl.connect(host, (uint16_t)port, 8000)) { mnrErr = 3; mnrSt = 5; mnrSleep(5000); continue; }
    char ln[160];
    if (mnrReadLine(cl, ln, sizeof(ln), 6000) < 0) { cl.stop(); mnrErr = 7; mnrSt = 5; mnrSleep(3000); continue; }   // versi server (mis. "3.0")
    mnrLogLine(ln);
    mnrSt = 2;
    unsigned long tRate = millis(); uint32_t hRate = 0, hRem = 0;
    bool hot = false;

    while (!mnrStop && cl.connected()) {
      // ---- pelindung panas & baterai ----
      float tc = temperatureRead();
      if (battPercent <= MNR_BATT_MIN) { mnrErr = 6; mnrSt = 5; mnrStop = true; break; }
      if (tc >= MNR_T_PAUSE) hot = true; else if (tc <= MNR_T_RESUME) hot = false;
      if (hot) { mnrSt = 4; mnrRate = 0; vTaskDelay(pdMS_TO_TICKS(500)); continue; }

      // ---- 2. minta job ----
      char req[120];
      snprintf(req, sizeof(req), "JOB,%s,ESP32,%s\n", user, key);
      cl.print(req);
      if (mnrReadLine(cl, ln, sizeof(ln), 10000) < 0) break;
      uint32_t diff = 0;
      if (!mnDucoParseJob(ln, &duJob, &diff)) {
        mnrLogLine(ln);
        if (strncmp(ln, "BAD", 3) == 0 || strstr(ln, "ey") != NULL) { mnrErr = 4; mnrSt = 5; mnrStop = true; break; }   // ditolak (user / key)
        mnrSleep(2000); continue;
      }
      mnrPoolDiff = (float)diff; mnrJobs++;
      mnrSt = 3;

      // ---- 3. cari nonce di [0, diff*100] (dua core saat Beban 100%) ----
      uint32_t maxN = diff * 100u;
      uint32_t found = 0; bool hit = false;
      uint64_t jobHashes = 0;
      unsigned long jobT0 = millis();
      bool dual = (mnrDuty >= 2) && (mnrHelpHandle != NULL);
      memcpy(&mnrDj, &duJob, sizeof(mnrDj));
      mnrDjMax = maxN; mnrDjNext = 0; mnrDjHit = false; mnrDjFound = 0; mnrDjHelpH = 0;
      __sync_synchronize();                             // job lengkap dulu, baru dinyalakan
      mnrDjOn = true;
      if (dual) mnrDjGen = mnrDjGen + 1;               // bangunkan helper di core 1
      uint32_t helpSeen = 0;
      while (!mnrDjHit && !mnrStop) {
        unsigned long t0 = millis();
        uint32_t cnt = mnrDjWork();
        if (cnt == 0) break;                            // rentang habis
        jobHashes += cnt;
        uint32_t hNow = mnrDjHelpH; uint32_t hAdd = hNow - helpSeen; helpSeen = hNow;
        uint32_t all = cnt + hAdd;
        hRate += all; hRem += all;
        if (hRem >= 1000) { mnrKH += hRem / 1000; hRem %= 1000; }
        unsigned long now = millis();
        if (now - tRate >= 1000) {
          float r = (float)hRate * 1000.0f / (float)(now - tRate);
          mnrRate = (mnrRate <= 0) ? r : (mnrRate * 0.5f + r * 0.5f);
          hRate = 0; tRate = now;
        }
        uint8_t du = MNR_DUTY[mnrDuty < 3 ? mnrDuty : 2];
        uint32_t el = (uint32_t)(millis() - t0);
        uint32_t slp = (du >= 100) ? 0 : (uint32_t)((uint64_t)el * (100 - du) / du);
        vTaskDelay(slp > 0 ? pdMS_TO_TICKS(slp) : 1);
      }
      mnrDjOn = false;
      __sync_synchronize();
      { unsigned long w0 = millis(); while (mnrDjBusy && millis() - w0 < 2000) vTaskDelay(1); }   // tunggu helper keluar dari job
      { uint32_t hNow = mnrDjHelpH; uint32_t hAdd = hNow - helpSeen; hRate += hAdd; hRem += hAdd; }
      jobHashes += mnrDjHelpH;
      hit = mnrDjHit; found = mnrDjFound;
      if (mnrStop) break;
      if (!hit) continue;                                   // tidak ada nonce: minta job baru

      // ---- 4. kirim hasil ----
      float el_s = (float)(millis() - jobT0) / 1000.0f; if (el_s < 0.001f) el_s = 0.001f;
      float hr = (float)jobHashes / el_s;                   // total hash nyata (kedua core) / waktu
      snprintf(req, sizeof(req), "%u,%.2f,Accretion Phone ESP32-S3 Miner,AccretionPhone\n", (unsigned)found, (double)hr);
      cl.print(req);
      if (mnrReadLine(cl, ln, sizeof(ln), 10000) < 0) break;
      mnrLogLine(ln);
      if (strncmp(ln, "GOOD", 4) == 0 || strncmp(ln, "BLOCK", 5) == 0) { mnrAcc++; if ((float)diff > mnrBest) mnrBest = (float)diff; }
      else mnrRej++;
    }
    cl.stop();
    if (!mnrStop) { mnrErr = 7; mnrSt = 5; mnrSleep(3000); }
  }
  mnrRate = 0;
  if (mnrErr != 4 && mnrErr != 6) mnrSt = 0;
  mnrTaskHandle = NULL;
  vTaskDelete(NULL);
}

static void mnrStart() {
  mnrLoad();
  if (mnrTaskHandle != NULL || mnrHelpHandle != NULL) return;
  if (!mnrCredOk()) { showToast(mnrIsDuco() ? RPTR("Isi username dulu") : RPTR("Isi alamat BTC dulu")); vibWarn(); return; }
  if (!wifiConnected) { showToast(RPTR("WiFi belum terhubung")); vibWarn(); return; }
  if (!nasaHeapReadyForTask()) { showToast(RPTR("Memori belum cukup")); vibWarn(); return; }
  mnrStop = false; mnrErr = 0; mnrSt = 1; mnrRate = 0; mnrKH = 0; mnrAcc = 0; mnrRej = 0;
  mnrBest = 0; mnrPoolDiff = 0; mnrJobs = 0; mnrT0 = millis();
  BaseType_t res = createTaskPsramStackPrio(mnrIsDuco() ? mnrDucoTaskFunc : mnrTaskFunc, "mnrTask", 16384, NULL, &mnrTaskStack, &mnrTaskTCB, &mnrTaskHandle, 0, 1);
  if (res != pdPASS) { mnrStop = true; mnrTaskHandle = NULL; mnrErr = 5; mnrSt = 5; }
  else if (mnrIsDuco()) {                                    // MINER_DUCO_DUAL_V1: helper di core 1, stack kecil di RAM internal
    mnrDjOn = false; mnrDjBusy = false;
    if (xTaskCreatePinnedToCore(mnrHelpTaskFunc, "mnrHelp", 4096, NULL, 1, &mnrHelpHandle, 1) != pdPASS) mnrHelpHandle = NULL;   // gagal: tetap satu core
  }
  needRedraw = true;
}
static void mnrHalt() { mnrStop = true; }

// dipanggil tiap putaran loop dari featuresLoopPoll()
void mnrPoll() {
  if (mnrTaskHandle != NULL && curScreen() != SCR_MINER) mnrStop = true;   // jaga-jaga: keluar app = berhenti
  if (curScreen() != SCR_MINER) return;
  if (mnrTaskHandle != NULL && millis() - mnrLastDraw > 1000UL) { mnrLastDraw = millis(); needRedraw = true; }
}

// ---------------------------------------------------------------------
// Gambar
// ---------------------------------------------------------------------
static const char* mnrStatusText(uint16_t* col) {
  *col = T().subtext;
  switch (mnrSt) {
    case 1: return RPTR("Menyambung...");
    case 2: return RPTR("Menunggu job...");
    case 3: *col = T().good; return RPTR("Menambang");
    case 4: *col = T().accent; return RPTR("Jeda: panas");
    case 5:
      *col = T().danger;
      switch (mnrErr) {
        case 1: return RPTR("WiFi belum terhubung");
        case 2: return RPTR("DNS gagal");
        case 3: return RPTR("Gagal konek");
        case 4: return RPTR("Alamat ditolak pool");
        case 5: return RPTR("Memori belum cukup");
        case 6: return RPTR("Baterai rendah");
        default: return RPTR("Terputus, ulang...");
      }
    default: return RPTR("Berhenti");
  }
}

static void mnrShortAddr(char* out, size_t cap) {
  const char* a = mnrIsDuco() ? mnrDuUser.c_str() : mnrAddr.c_str(); size_t n = strlen(a);
  if (n == 0) { strlcpy(out, mnrIsDuco() ? RPTR("Isi username") : RPTR("Isi alamat"), cap); return; }
  if (n <= 12) { strlcpy(out, a, cap); return; }
  snprintf(out, cap, "%.5s..%s", a, a + n - 4);
}

// tata letak (dipakai gambar & sentuh)
static int mnrPx() { return 8; }
static int mnrPy() { return 60; }
static int mnrPw() { return SCR_W - 16; }
static int mnrPh() { return SCR_H - 60 - 18; }
static int mnrPillW() { return (mnrPw() - 24) / 3; }
static int mnrPillX(int i) { return mnrPx() + 8 + i * (mnrPillW() + 4); }
static int mnrPillY() { return mnrPy() + mnrPh() - 30; }
static int mnrBtnW() { return 56; }
static int mnrBtnX() { return SCR_W - 10 - mnrBtnW(); }

static void mnrStat(LGFX_Sprite& s, int x, int y, int w, const char* label, const char* val, uint16_t vc) {
  s.setTextColor(T().subtext); s.setCursor(x, y); s.print(label);
  s.setTextColor(vc); s.setCursor(x + w - (int)s.textWidth(val), y); s.print(val);
}

static void drawMnrMain(LGFX_Sprite& s) {
  drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  iosTitle(s, 10, 26, mnrIsDuco() ? RPTR("DUCO Miner") : RPTR("BTC Miner"));   // judul ikut pool yang dipilih
  bool run = (mnrTaskHandle != NULL && !mnrStop);
  nyxAaRR(s, mnrBtnX(), 29, mnrBtnW(), 20, 10, run ? T().danger : T().accent);
  s.setTextColor(T().bg);
  const char* g = (mnrTaskHandle != NULL && mnrStop) ? "..." : (run ? RPTR("Stop") : RPTR("Mulai"));
  s.setCursor(mnrBtnX() + (mnrBtnW() - (int)s.textWidth(g)) / 2, 35); s.print(g);

  const int px = mnrPx(), py = mnrPy(), pw = mnrPw(), ph = mnrPh();
  drawGlassPanel(s, px, py, pw, ph, 14, T().surface, 190);

  // laju hash besar + status
  char rb[24]; mnFmtRate((double)mnrRate, rb, sizeof(rb));
  s.setTextSize(2); s.setTextColor(run ? T().text : T().subtext);
  s.setCursor(px + 12, py + 8); s.print(rb);
  s.setTextSize(1);
  uint16_t sc; const char* st = mnrStatusText(&sc);
  s.setTextColor(sc); s.setCursor(px + pw - 12 - (int)s.textWidth(st), py + 12); s.print(st);

  // statistik 2 kolom
  const int cw = (pw - 36) / 2, x1 = px + 12, x2 = px + 24 + cw;
  int y = py + 34; const int dy = 14;
  char a[32], b[32];
  snprintf(a, sizeof(a), "%u / %u", (unsigned)mnrAcc, (unsigned)mnrRej);
  mnrStat(s, x1, y, cw, RPTR("Share"), a, T().text);
  unsigned long up = (mnrTaskHandle != NULL) ? (millis() - mnrT0) / 1000UL : 0;
  if (up >= 3600) snprintf(b, sizeof(b), "%luj %02lum", up / 3600, (up / 60) % 60); else snprintf(b, sizeof(b), "%02lu:%02lu", up / 60, up % 60);
  mnrStat(s, x2, y, cw, RPTR("Waktu"), b, T().text);
  y += dy;
  mnFmtDiff((double)mnrBest, a, sizeof(a));
  mnrStat(s, x1, y, cw, RPTR("Terbaik"), a, T().accent);
  float tc = temperatureRead();
  snprintf(b, sizeof(b), "%.0f C", (double)tc);
  mnrStat(s, x2, y, cw, RPTR("Suhu"), b, tc >= MNR_T_PAUSE ? T().danger : T().text);
  y += dy;
  mnFmtDiff((double)mnrPoolDiff, a, sizeof(a));
  mnrStat(s, x1, y, cw, RPTR("Diff pool"), a, T().text);
  uint32_t kh = mnrKH;
  if (kh >= 1000000UL) snprintf(b, sizeof(b), "%.2f G", (double)kh / 1e6); else if (kh >= 1000UL) snprintf(b, sizeof(b), "%.1f M", (double)kh / 1e3); else snprintf(b, sizeof(b), "%u K", (unsigned)kh);
  mnrStat(s, x2, y, cw, RPTR("Hash"), b, T().text);

  // pesan pool terakhir (diagnosa), dipotong sesuai lebar
  if (mnrLog[2][0]) {
    int mc = (pw - 24) / 6; if (mc > 70) mc = 70;
    s.setTextColor(T().subtext); s.setCursor(px + 12, y + 20); s.print("Pool:");
    for (int i = 0; i < 3; i++) {
      if (!mnrLog[i][0]) continue;
      char lm[72]; strlcpy(lm, mnrLog[i], sizeof(lm)); lm[mc] = 0;
      s.setTextColor(T().text); s.setCursor(px + 12, y + 32 + i * 11); s.print(lm);
    }
  }

  // pil pengaturan: alamat | pool | beban
  char pa[24]; mnrShortAddr(pa, sizeof(pa));
  char pm[16]; snprintf(pm, sizeof(pm), "%d%%", (int)MNR_DUTY[mnrDuty < 3 ? mnrDuty : 2]);
  const char* pt[3] = { pa, MNR_SHORT[mnrPool], pm };
  const char* lb[3] = { mnrIsDuco() ? RPTR("User") : RPTR("Alamat"), "Pool", RPTR("Beban") };
  for (int i = 0; i < 3; i++) {
    int bx = mnrPillX(i), by = mnrPillY();
    s.setTextColor(T().subtext); s.setCursor(bx + 2, by - 11); s.print(lb[i]);
    nyxAaRR(s, bx, by, mnrPillW(), 22, 10, blend565(T().bg, T().text, 28));
    s.setTextColor((i == 0 && !mnrCredOk()) ? T().danger : T().text);
    s.setCursor(bx + (mnrPillW() - (int)s.textWidth(pt[i])) / 2, by + 7); s.print(pt[i]);
  }
}

static String* mnrEditTarget() {
  if (mnrEditFld == 1) return &mnrDuKey;
  return mnrIsDuco() ? &mnrDuUser : &mnrAddr;
}
static bool mnrKbOn() { return kbVisible && kbTarget == mnrEditTarget(); }
static void mnrOpenKb() { kbTarget = mnrEditTarget(); kbVisible = true; kbMode = KB_LOWER; }

static void drawMnrEdit(LGFX_Sprite& s) {
  bool kbOn = mnrKbOn();
  drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  int bx = 10, bw = SCR_W - 10 - mnrBtnW() - 4 - bx;
  nyxAaRR(s, bx, 29, bw, 20, 10, blend565(T().bg, T().text, 28));
  char q[72]; strlcpy(q, mnrEditTarget()->c_str(), sizeof(q));
  char disp[72]; strlcpy(disp, q, sizeof(disp));
  if (mnrEditFld == 1) for (int k = 0; disp[k]; k++) disp[k] = '*';       // miner key disamarkan
  int maxc = (bw - 20) / 6;
  int ql = (int)strlen(disp);
  const char* shown = (ql > maxc && maxc > 0) ? disp + (ql - maxc) : disp;   // tampilkan ujung belakang
  const char* ph = (mnrEditFld == 1) ? RPTR("Miner key (boleh kosong)")
                 : (mnrIsDuco() ? RPTR("Username Duino-Coin") : RPTR("Alamat BTC (bc1... / 1... / 3...)"));
  s.setTextColor(q[0] ? T().text : T().subtext);
  s.setCursor(bx + 10, 35); s.print(q[0] ? shown : ph);
  if (kbOn && q[0]) { int cx = bx + 11 + (int)s.textWidth(shown); if (cx < bx + bw - 8) s.fillRect(cx, 33, 1, 12, T().accent); }
  nyxAaRR(s, mnrBtnX(), 29, mnrBtnW(), 20, 10, T().accent);
  s.setTextColor(T().bg);
  const char* g = (mnrIsDuco() && mnrEditFld == 0) ? RPTR("Lanjut") : "OK";
  s.setCursor(mnrBtnX() + (mnrBtnW() - (int)s.textWidth(g)) / 2, 35); s.print(g);
  bool bad = false;
  if (mnrEditFld == 0 && q[0]) bad = mnrIsDuco() ? !mnDucoNameOk(q) : !mnAddrOk(q);
  if (bad) { s.setTextColor(T().danger); s.setCursor(12, 62); s.print(mnrIsDuco() ? RPTR("Username belum valid") : RPTR("Alamat belum valid")); }
  if (kbOn) drawKb(s);
}

void drawMnr(LGFX_Sprite& s) {
  mnrLoad();
  if (wallpaperReady) wallpaperImg.pushSprite(&s, 0, 0); else iosBackdrop(s);
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  if (mnrMode == 1) drawMnrEdit(s); else drawMnrMain(s);
  if (mnrMode == 0) {
    s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
    const char* ft = mnrIsDuco() ? RPTR("Duino-Coin: koin hobi, nilainya sangat kecil") : RPTR("Solo mining: peluang menang sangat kecil");
    s.setTextColor(T().subtext);
    s.setCursor((SCR_W - (int)s.textWidth(ft)) / 2, SCR_H - 12); s.print(ft);
  }
  drawBack(s); drawToast(s);
}

static void mnrCloseKb() { if (kbVisible && (kbTarget == &mnrAddr || kbTarget == &mnrDuUser || kbTarget == &mnrDuKey)) { kbVisible = false; kbTarget = nullptr; } }

// OK: Duino-Coin lanjut dari username ke miner key; selain itu simpan dan tutup
static void mnrFinishEdit() {
  mnrCloseKb();
  mnrAddr.trim(); mnrDuUser.trim(); mnrDuKey.trim();
  if (mnrIsDuco() && mnrEditFld == 0) { mnrEditFld = 1; mnrOpenKb(); return; }
  mnrEditFld = 0; mnrSave(); mnrMode = 0;
}

void mnrEnter() {
  mnrLoad();
  mnrMode = 0; mnrEditFld = 0; mnrLastDraw = 0;
  needRedraw = true;
}
void mnrExit() {
  mnrCloseKb();
  mnrMode = 0; mnrEditFld = 0;
  mnrHalt();                                  // keluar app = berhenti menambang
}

void mnrTouch(int x, int y, bool held, bool isNew) {
  (void)held;
  if (!isNew) return;
  bool kbOn = mnrKbOn();
  if (kbOn && y >= kbY() - 2) { kbTouch(x, y); needRedraw = true; return; }
  if (isBack(x, y)) {
    if (mnrMode == 1) { mnrCloseKb(); mnrAddr.trim(); mnrDuUser.trim(); mnrDuKey.trim(); mnrEditFld = 0; mnrSave(); mnrMode = 0; needRedraw = true; }
    else navBack();
    return;
  }
  if (mnrMode == 1) {
    if (y >= 22 && y < 56 && x >= mnrBtnX()) { vibTap(); mnrFinishEdit(); needRedraw = true; return; }
    if (y >= 22 && y < 56) { mnrOpenKb(); needRedraw = true; return; }
    return;
  }
  if (y >= 22 && y < 56 && x >= mnrBtnX()) {              // Mulai / Stop
    vibTap();
    if (mnrTaskHandle != NULL) mnrHalt(); else mnrStart();
    needRedraw = true; return;
  }
  const int py = mnrPillY();
  if (y >= py - 12 && y < py + 24) {
    for (int i = 0; i < 3; i++) {
      if (x >= mnrPillX(i) && x < mnrPillX(i) + mnrPillW()) {
        vibTap();
        if (i == 0) {                                        // alamat / username: buka keyboard (bukan saat menambang)
          if (mnrTaskHandle != NULL) { showToast(RPTR("Stop dulu")); vibWarn(); }
          else { mnrMode = 1; mnrEditFld = 0; mnrOpenKb(); }
        } else if (i == 1) {                                 // pool
          if (mnrTaskHandle != NULL) { showToast(RPTR("Stop dulu")); vibWarn(); }
          else { mnrPool = (uint8_t)((mnrPool + 1) % MNR_POOLS); mnrSave(); }
        } else {                                             // beban (berlaku langsung)
          mnrDuty = (uint8_t)((mnrDuty + 1) % 3); mnrSave();
        }
        needRedraw = true; return;
      }
    }
  }
}

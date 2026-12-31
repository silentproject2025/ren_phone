// =====================================================================
// creators_renphone.ino -- lencana kreator yang diverifikasi server (CREATOR_NET_V1)
// =====================================================================
// Server menyimpan daftar username kreator (supabase/creator.sql). Perangkat mengambil daftar kecil itu
// (maks 8 nama) sesekali, menyimpannya di NVS, lalu Chat dan Telepon menggambar lencana di samping nama / foto yg cocok.
// Ikon lencana = simbol RP_CREATOR_SYM dari icon pack yg sedang aktif (sama dgn lencana di About Phone).
// Tanpa RP_REG_URL (devreg_conf.h) = mati total, tanpa trafik. Satu permintaan kecil tiap ~6 jam saat WiFi nyala.
// Batas kepercayaan: sama dgn foto profil (dicocokkan lewat username). Pesan Chat tidak ditandatangani, jadi firmware
// yg dimodifikasi tetap bisa menulis nama orang lain; firmware resmi menolak memakai nama kreator (lihat chatCfgSave).
// =====================================================================
#include <Preferences.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include "devreg_conf.h"
#include "creator_conf.h"
#include "creator_core.h"

bool smEnsureContig(uint32_t need);

#define CRN_REFRESH_MS  (6UL * 3600UL * 1000UL)
#define CRN_RETRY_MS    (5UL * 60UL * 1000UL)
#define CRN_MIN_UPTIME  90000UL         // setelah devreg (45 dtk) agar dua handshake TLS tidak bertumpuk
#define CRN_MIN_BLOCK   22000           // blok internal terbesar utk handshake TLS (sama dgn devreg)

static char          crnNames[CRN_MAX][CRN_NAME_LEN] EXT_RAM_BSS_ATTR;
static int           crnN = 0;
static bool          crnLoaded = false;
static volatile bool crnBusy = false;
static unsigned long crnNextMs = 0;
static portMUX_TYPE  crnMux = portMUX_INITIALIZER_UNLOCKED;

static void crnLoad() {
  if (crnLoaded) return;
  crnLoaded = true;
  Preferences p;
  if (p.begin("creators", true)) {
    String s = p.getString("names", "");
    p.end();
    char tmp[CRN_MAX][CRN_NAME_LEN];
    int n = creator::split(s.c_str(), tmp, CRN_MAX);
    taskENTER_CRITICAL(&crnMux);
    memcpy(crnNames, tmp, sizeof(crnNames)); crnN = n;
    taskEXIT_CRITICAL(&crnMux);
  }
}

// true bila `nm` (username) ada di daftar kreator dari server. Murah: <= 8 perbandingan.
bool creatorNameIs(const char* nm) {
  if (!nm || !nm[0]) return false;
  crnLoad();
  bool hit = false;
  taskENTER_CRITICAL(&crnMux);
  for (int i = 0; i < crnN; i++) if (creator::eqCi(crnNames[i], nm)) { hit = true; break; }
  taskEXIT_CRITICAL(&crnMux);
  return hit;
}

// lencana bulat beraksen + ikon dari pack aktif. (cx, cy) = titik tengah, r = jari-jari.
void creatorDrawBadge(LGFX_Sprite& s, int cx, int cy, int r) {
  nyxAaCircle(s, cx, cy, r, T().accent);
  int ir = (r * 7) / 10; if (ir < 4) ir = 4;
  nyxIconDraw(s, RP_CREATOR_SYM, cx, cy, ir, T().bg);
}

static void crnTask(void*) {
  bool ok = false;
  {
    WiFiClientSecure net; net.setInsecure(); net.setTimeout(10);
    HTTPClient http; http.setTimeout(10000); http.setConnectTimeout(10000);
    String url = String(RP_REG_URL) + "/rest/v1/rpc/get_creators";
    if (http.begin(net, url)) {
      http.addHeader("Content-Type", "application/json");
      http.addHeader("apikey", RP_REG_KEY);
      if (strncmp(RP_REG_KEY, "sb_", 3) != 0) http.addHeader("Authorization", String("Bearer ") + RP_REG_KEY);
      int code = http.POST((uint8_t*)"{}", 2);
      if (code >= 200 && code < 300) {
        String r = rpHttpBody(http, 2048);
        char tmp[CRN_MAX][CRN_NAME_LEN];
        int n = creator::parseJson(r.c_str(), tmp, CRN_MAX);
        if (n >= 0) {                                  // -1 = balasan bukan array string: abaikan, daftar lama tetap
          taskENTER_CRITICAL(&crnMux);
          memcpy(crnNames, tmp, sizeof(crnNames)); crnN = n;
          taskEXIT_CRITICAL(&crnMux);
          char line[CRN_MAX * CRN_NAME_LEN + 2];
          creator::join(tmp, n, line, sizeof(line));
          Preferences p;
          if (p.begin("creators", false)) { p.putString("names", line); p.end(); }
          ok = true;
        }
      }
      Serial.printf("[creators] get_creators -> %d (%s), %d nama\n", code, ok ? "OK" : "gagal", crnN);
      http.end();
    }
  }
  crnNextMs = millis() + (ok ? CRN_REFRESH_MS : CRN_RETRY_MS);
  crnBusy = false;
  vTaskDelete(NULL);
}

// dipanggil dari loop() (phone.ino) tepat setelah devRegTick()
void creatorNetTick() {
  if (sizeof(RP_REG_URL) <= 1) return;                 // tak dikonfigurasi = mati total
  if (crnBusy) return;
  const unsigned long now = millis();
  if (now < CRN_MIN_UPTIME) return;
  if ((int32_t)(crnNextMs - now) > 0) return;
  if (WiFi.status() != WL_CONNECTED) return;
  if (!smEnsureContig(CRN_MIN_BLOCK)) { crnNextMs = now + 30000UL; return; }   // RAM sempit: coba lagi nanti
  crnBusy = true;
  if (!rpBgBoleh(10240) || xTaskCreatePinnedToCore(crnTask, "creators", 10240, NULL, 1, NULL, 0) != pdPASS) { crnBusy = false; crnNextMs = now + 30000UL; }
}

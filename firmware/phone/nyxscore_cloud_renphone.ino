// =====================================================================
// nyxscore_cloud_renphone.ino -- NYXSCORE_CLOUD_V1: kirim hasil Nyx Score ke Supabase.
//
// Kapan   : otomatis setiap benchmark Nyx Score SELESAI (nscFinish di about_renphone.ino). Run yang
//           dihentikan di tengah tidak dikirim.
// Isi     : id anonim perangkat (sama dgn devreg), versi firmware, profil library, MHz, skor total,
//           5 sub-skor dan 5 nilai mentah. Tanpa IP, SSID, atau data pribadi.
// Cara    : HTTPS POST ke /rest/v1/rpc/submit_nyx_score di task terpisah sekali jalan, jadi UI tidak
//           tersendat. Belum ada WiFi / RAM sempit -> dicoba lagi tiap 60 dtk (maks 4x, atau kedaluwarsa
//           setelah 10 menit). Skor terbaru menggantikan yang masih menunggu.
// Mati    : RP_REG_URL kosong (devreg_conf.h) atau -DNSC_CLOUD_OFF -> semua fungsi no-op.
// Skema   : supabase/nyx_scores.sql
// =====================================================================
#include "devreg_conf.h"
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <esp_heap_caps.h>

// Urutan kompilasi .ino = alfabet: definisikan ulang IDENTIK dgn devreg_renphone.ino (redefinisi identik legal).
#define RP_STR2(x) #x
#define RP_STR(x)  RP_STR2(x)
#ifndef RP_VERSION
#define RP_VERSION dev
#endif

bool        smEnsureContig(uint32_t need);   // avatar_renphone.ino / sysmem
const char* devRegId();                      // devreg_renphone.ino

#define NSCC_RETRY_MS        60000UL
#define NSCC_MAX_FAILS       4
#define NSCC_EXPIRE_MS       600000UL
#define NSCC_MIN_INT_BLOCK   22000            // blok internal terbesar utk handshake TLS (sama dgn devreg)

struct NsccJob {
  uint32_t total, sc[5], raw[5];
  uint16_t mhz;
  char     profil[24];
};
static NsccJob       nccJob EXT_RAM_BSS_ATTR, nccSend EXT_RAM_BSS_ATTR;
static volatile bool nccPending = false, nccBusy = false;
static volatile uint32_t nccSeq = 0;
static uint32_t      nccSentSeq = 0;
static uint8_t       nccFails = 0;
static unsigned long nccNextMs = 0, nccQueuedMs = 0;

// Dipanggil dari nscFinish() (about_renphone.ino). sc/raw = 5 elemen: CPU, FPU, RAM, PSRAM, GFX.
void nscCloudQueue(uint32_t total, const uint32_t* sc, const uint32_t* raw, uint16_t mhz, const char* profil) {
#ifdef NSC_CLOUD_OFF
  return;
#endif
  if (sizeof(RP_REG_URL) <= 1) return;
  if (total == 0) return;
  nccJob.total = total; nccJob.mhz = mhz;
  for (int i = 0; i < 5; i++) { nccJob.sc[i] = sc[i]; nccJob.raw[i] = raw[i]; }
  // profil masuk JSON tanpa escape -> saring ke huruf/angka/-/_/.
  int n = 0;
  if (profil) for (const char* p = profil; *p && n < (int)sizeof(nccJob.profil) - 1; p++) {
    char c = *p;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') nccJob.profil[n++] = c;
  }
  nccJob.profil[n] = 0;
  nccSeq++;
  nccFails = 0; nccNextMs = 0; nccQueuedMs = millis();
  nccPending = true;
}

static void nccTask(void*) {
  const NsccJob& j = nccSend;
  char body[560];
  snprintf(body, sizeof(body),
    "{\"p_device_id\":\"%s\",\"p_fw_version\":\"%s\",\"p_profil\":\"%s\",\"p_mhz\":%u,\"p_total\":%u,"
    "\"p_cpu\":%u,\"p_fpu\":%u,\"p_ram\":%u,\"p_psram\":%u,\"p_gfx\":%u,"
    "\"p_cpu_raw\":%u,\"p_fpu_raw\":%u,\"p_ram_raw\":%u,\"p_psram_raw\":%u,\"p_gfx_raw\":%u}",
    devRegId(), RP_STR(RP_VERSION), j.profil, (unsigned)j.mhz, (unsigned)j.total,
    (unsigned)j.sc[0], (unsigned)j.sc[1], (unsigned)j.sc[2], (unsigned)j.sc[3], (unsigned)j.sc[4],
    (unsigned)j.raw[0], (unsigned)j.raw[1], (unsigned)j.raw[2], (unsigned)j.raw[3], (unsigned)j.raw[4]);

  bool ok = false;
  {
    WiFiClientSecure net; net.setInsecure(); net.setTimeout(10);   // sama spt modul lain; payload tdk sensitif
    HTTPClient http; http.setTimeout(10000); http.setConnectTimeout(10000);
    String url = String(RP_REG_URL) + "/rest/v1/rpc/submit_nyx_score";
    if (http.begin(net, url)) {
      http.addHeader("Content-Type", "application/json");
      http.addHeader("apikey", RP_REG_KEY);
      // Kunci baru "sb_publishable_..." BUKAN JWT: cukup header apikey. Kunci lama (anon JWT) butuh Bearer juga.
      if (strncmp(RP_REG_KEY, "sb_", 3) != 0) http.addHeader("Authorization", String("Bearer ") + RP_REG_KEY);
      int code = http.POST((uint8_t*)body, strlen(body));
      ok = (code >= 200 && code < 300);
      Serial.printf("[NYX-SCORE-CLOUD] submit_nyx_score -> %d (%s)\n", code, ok ? "OK" : HTTPClient::errorToString(code).c_str());
      http.end();
    }
  }

  if (ok) {
    if (nccSeq == nccSentSeq) nccPending = false;     // tak ada skor lebih baru yg menunggu
    nccFails = 0; nccNextMs = 0;
  } else {
    nccFails++;
    nccNextMs = millis() + NSCC_RETRY_MS;
    if (nccFails >= NSCC_MAX_FAILS && nccSeq == nccSentSeq) nccPending = false;
  }
  nccBusy = false;
  vTaskDelete(NULL);
}

// Dipanggil dari loop() (phone.ino) tepat setelah devRegTick().
void nscCloudTick() {
  if (sizeof(RP_REG_URL) <= 1) return;
  if (!nccPending || nccBusy) return;
  const unsigned long now = millis();
  if ((int32_t)(nccNextMs - now) > 0) return;
  if ((unsigned long)(now - nccQueuedMs) > NSCC_EXPIRE_MS) { nccPending = false; return; }
  if (WiFi.status() != WL_CONNECTED) return;
  if (!smEnsureContig(NSCC_MIN_INT_BLOCK)) { nccNextMs = now + 15000UL; return; }
  nccSend = nccJob; nccSentSeq = nccSeq;
  nccBusy = true;
  if (!rpBgBoleh(10240) || xTaskCreatePinnedToCore(nccTask, "nyxscc", 10240, NULL, 1, NULL, 0) != pdPASS) {
    nccBusy = false; nccNextMs = now + 15000UL;
  }
}

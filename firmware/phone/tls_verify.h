// tls_verify.h -- TLS_VERIFY_V1: verifikasi sertifikat server (CA bundle bawaan core) dengan kebijakan yang bisa diuji di PC.
// Mode (NVS "sec"/"tlsv", default RP_TLS_DEFAULT_MODE):
//   0 OFF    : seperti dulu (setInsecure)
//   1 AUTO   : verifikasi bila jam sudah benar DAN bundle ada; kalau tidak, turun ke setInsecure (dicatat di Serial)
//   2 STRICT : verifikasi, atau TOLAK koneksi bila jam/bundle belum siap
// BELUM DICOMPILE / DITES DI BOARD. Simbol bundle dibuat weak: bila core tidak menyertakannya, hasilnya "bundle tidak ada"
// (bukan error link) dan AUTO tetap berjalan seperti sebelumnya.
#pragma once
#include <stdint.h>
#include <stddef.h>

#ifndef RP_TLS_DEFAULT_MODE
#define RP_TLS_DEFAULT_MODE 1
#endif
#define RP_TLS_OFF 0
#define RP_TLS_AUTO 1
#define RP_TLS_STRICT 2
#define RP_TLS_ACT_INSECURE 0
#define RP_TLS_ACT_VERIFY 1
#define RP_TLS_ACT_REFUSE 2
#define RP_TLS_CLOCK_MIN 1700000000UL   // jam < ini = belum disinkronkan NTP

static inline int rpTlsClampMode(int m) { return (m < RP_TLS_OFF || m > RP_TLS_STRICT) ? RP_TLS_DEFAULT_MODE : m; }

// Kebijakan murni (diuji di PC).
static inline int rpTlsDecide(int mode, bool clockOk, bool bundleOk) {
  mode = rpTlsClampMode(mode);
  if (mode == RP_TLS_OFF) return RP_TLS_ACT_INSECURE;
  if (clockOk && bundleOk) return RP_TLS_ACT_VERIFY;
  return mode == RP_TLS_STRICT ? RP_TLS_ACT_REFUSE : RP_TLS_ACT_INSECURE;
}
// mbedTLS: MBEDTLS_ERR_X509_CERT_VERIFY_FAILED = -0x2700
static inline bool rpTlsErrIsCert(int e) { return e == -0x2700; }

#ifdef ARDUINO
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <time.h>
extern const uint8_t rpCaBundleStart[] asm("_binary_x509_crt_bundle_start") __attribute__((weak));
extern const uint8_t rpCaBundleEnd[]   asm("_binary_x509_crt_bundle_end")   __attribute__((weak));

static int rpTlsModeCache = -1;
static int rpTlsMode() {
  if (rpTlsModeCache < 0) {
    Preferences p; int m = RP_TLS_DEFAULT_MODE;
    if (p.begin("sec", true)) { m = p.getUChar("tlsv", (uint8_t)RP_TLS_DEFAULT_MODE); p.end(); }
    rpTlsModeCache = rpTlsClampMode(m);
  }
  return rpTlsModeCache;
}
static void rpTlsSetMode(int m) {
  m = rpTlsClampMode(m); rpTlsModeCache = m;
  Preferences p; if (p.begin("sec", false)) { p.putUChar("tlsv", (uint8_t)m); p.end(); }
}
static bool rpTlsBundleOk() { return &rpCaBundleStart[0] != nullptr && &rpCaBundleEnd[0] != nullptr && rpCaBundleEnd > rpCaBundleStart; }
static bool rpTlsClockOk() { return (unsigned long)time(nullptr) > RP_TLS_CLOCK_MIN; }

// Pasang mode TLS ke klien SEBELUM connect()/http.begin(). false = TOLAK (mode STRICT, jam/bundle belum siap).
static bool rpTlsApply(WiFiClientSecure& c) {
  bool clk = rpTlsClockOk(), bun = rpTlsBundleOk();
  int act = rpTlsDecide(rpTlsMode(), clk, bun);
  Serial.printf("[tls] mode=%d jam=%d bundle=%d -> %s\n", rpTlsMode(), (int)clk, (int)bun,
                act == RP_TLS_ACT_VERIFY ? "VERIFY" : act == RP_TLS_ACT_REFUSE ? "REFUSE" : "INSECURE");
  if (act == RP_TLS_ACT_VERIFY) { c.setCACertBundle(rpCaBundleStart, (size_t)(rpCaBundleEnd - rpCaBundleStart)); return true; }
  if (act == RP_TLS_ACT_INSECURE) { c.setInsecure(); return true; }
  return false;
}
// Pesan galat yang ramah setelah connect() gagal.
static const char* rpTlsConnErr(WiFiClientSecure& c, const char* dflt) {
  char buf[96]; int e = c.lastError(buf, sizeof(buf));
  if (rpTlsErrIsCert(e)) return "Sertifikat server tidak valid";
  return dflt;
}
#endif

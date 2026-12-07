// tls_verify.h -- TLS_VERIFY_V2: verifikasi sertifikat server dengan root CA Google (GTS R1/R3/R4, ±3 KB) lewat setCACert().
// V1 memakai CA bundle penuh bawaan core dan membuat vaTask crash (RAM internal tinggal ±40-50 KB); V2 tidak memakai bundle.
// Mode (NVS "sec"/"tlsv", default RP_TLS_DEFAULT_MODE):
//   0 OFF    : seperti dulu (setInsecure)
//   1 AUTO   : verifikasi bila jam sudah benar DAN CA tersedia; kalau tidak, turun ke setInsecure (dicatat di Serial)
//   2 STRICT : verifikasi, atau TOLAK koneksi bila jam belum siap
// BELUM DITES DI BOARD.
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
static inline int rpTlsDecide(int mode, bool clockOk, bool caOk) {
  mode = rpTlsClampMode(mode);
  if (mode == RP_TLS_OFF) return RP_TLS_ACT_INSECURE;
  if (clockOk && caOk) return RP_TLS_ACT_VERIFY;
  return mode == RP_TLS_STRICT ? RP_TLS_ACT_REFUSE : RP_TLS_ACT_INSECURE;
}
// mbedTLS: MBEDTLS_ERR_X509_CERT_VERIFY_FAILED = -0x2700
static inline bool rpTlsErrIsCert(int e) { return e == -0x2700; }

#ifdef ARDUINO
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <time.h>
// Root CA Google (Mozilla CA store). Cocok untuk generativelanguage.googleapis.com. Jangan pakai untuk host non-Google.
static const char RP_GOOGLE_ROOTS[] =
  // GTS_Root_R1
  "-----BEGIN CERTIFICATE-----\n"
  "MIIFVzCCAz+gAwIBAgINAgPlk28xsBNJiGuiFzANBgkqhkiG9w0BAQwFADBHMQsw\n"
  "CQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEU\n"
  "MBIGA1UEAxMLR1RTIFJvb3QgUjEwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAw\n"
  "MDAwWjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZp\n"
  "Y2VzIExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjEwggIiMA0GCSqGSIb3DQEBAQUA\n"
  "A4ICDwAwggIKAoICAQC2EQKLHuOhd5s73L+UPreVp0A8of2C+X0yBoJx9vaMf/vo\n"
  "27xqLpeXo4xL+Sv2sfnOhB2x+cWX3u+58qPpvBKJXqeqUqv4IyfLpLGcY9vXmX7w\n"
  "Cl7raKb0xlpHDU0QM+NOsROjyBhsS+z8CZDfnWQpJSMHobTSPS5g4M/SCYe7zUjw\n"
  "TcLCeoiKu7rPWRnWr4+wB7CeMfGCwcDfLqZtbBkOtdh+JhpFAz2weaSUKK0Pfybl\n"
  "qAj+lug8aJRT7oM6iCsVlgmy4HqMLnXWnOunVmSPlk9orj2XwoSPwLxAwAtcvfaH\n"
  "szVsrBhQf4TgTM2S0yDpM7xSma8ytSmzJSq0SPly4cpk9+aCEI3oncKKiPo4Zor8\n"
  "Y/kB+Xj9e1x3+naH+uzfsQ55lVe0vSbv1gHR6xYKu44LtcXFilWr06zqkUspzBmk\n"
  "MiVOKvFlRNACzqrOSbTqn3yDsEB750Orp2yjj32JgfpMpf/VjsPOS+C12LOORc92\n"
  "wO1AK/1TD7Cn1TsNsYqiA94xrcx36m97PtbfkSIS5r762DL8EGMUUXLeXdYWk70p\n"
  "aDPvOmbsB4om3xPXV2V4J95eSRQAogB/mqghtqmxlbCluQ0WEdrHbEg8QOB+DVrN\n"
  "VjzRlwW5y0vtOUucxD/SVRNuJLDWcfr0wbrM7Rv1/oFB2ACYPTrIrnqYNxgFlQID\n"
  "AQABo0IwQDAOBgNVHQ8BAf8EBAMCAYYwDwYDVR0TAQH/BAUwAwEB/zAdBgNVHQ4E\n"
  "FgQU5K8rJnEaK0gnhS9SZizv8IkTcT4wDQYJKoZIhvcNAQEMBQADggIBAJ+qQibb\n"
  "C5u+/x6Wki4+omVKapi6Ist9wTrYggoGxval3sBOh2Z5ofmmWJyq+bXmYOfg6LEe\n"
  "QkEzCzc9zolwFcq1JKjPa7XSQCGYzyI0zzvFIoTgxQ6KfF2I5DUkzps+GlQebtuy\n"
  "h6f88/qBVRRiClmpIgUxPoLW7ttXNLwzldMXG+gnoot7TiYaelpkttGsN/H9oPM4\n"
  "7HLwEXWdyzRSjeZ2axfG34arJ45JK3VmgRAhpuo+9K4l/3wV3s6MJT/KYnAK9y8J\n"
  "ZgfIPxz88NtFMN9iiMG1D53Dn0reWVlHxYciNuaCp+0KueIHoI17eko8cdLiA6Ef\n"
  "MgfdG+RCzgwARWGAtQsgWSl4vflVy2PFPEz0tv/bal8xa5meLMFrUKTX5hgUvYU/\n"
  "Z6tGn6D/Qqc6f1zLXbBwHSs09dR2CQzreExZBfMzQsNhFRAbd03OIozUhfJFfbdT\n"
  "6u9AWpQKXCBfTkBdYiJ23//OYb2MI3jSNwLgjt7RETeJ9r/tSQdirpLsQBqvFAnZ\n"
  "0E6yove+7u7Y/9waLd64NnHi/Hm3lCXRSHNboTXns5lndcEZOitHTtNCjv0xyBZm\n"
  "2tIMPNuzjsmhDYAPexZ3FL//2wmUspO8IFgV6dtxQ/PeEMMA3KgqlbbC1j+Qa3bb\n"
  "bP6MvPJwNQzcmRk13NfIRmPVNnGuV/u3gm3c\n"
  "-----END CERTIFICATE-----\n"
  // GTS_Root_R3
  "-----BEGIN CERTIFICATE-----\n"
  "MIICCTCCAY6gAwIBAgINAgPluILrIPglJ209ZjAKBggqhkjOPQQDAzBHMQswCQYD\n"
  "VQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEUMBIG\n"
  "A1UEAxMLR1RTIFJvb3QgUjMwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAwMDAw\n"
  "WjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2Vz\n"
  "IExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjMwdjAQBgcqhkjOPQIBBgUrgQQAIgNi\n"
  "AAQfTzOHMymKoYTey8chWEGJ6ladK0uFxh1MJ7x/JlFyb+Kf1qPKzEUURout736G\n"
  "jOyxfi//qXGdGIRFBEFVbivqJn+7kAHjSxm65FSWRQmx1WyRRK2EE46ajA2ADDL2\n"
  "4CejQjBAMA4GA1UdDwEB/wQEAwIBhjAPBgNVHRMBAf8EBTADAQH/MB0GA1UdDgQW\n"
  "BBTB8Sa6oC2uhYHP0/EqEr24Cmf9vDAKBggqhkjOPQQDAwNpADBmAjEA9uEglRR7\n"
  "VKOQFhG/hMjqb2sXnh5GmCCbn9MN2azTL818+FsuVbu/3ZL3pAzcMeGiAjEA/Jdm\n"
  "ZuVDFhOD3cffL74UOO0BzrEXGhF16b0DjyZ+hOXJYKaV11RZt+cRLInUue4X\n"
  "-----END CERTIFICATE-----\n"
  // GTS_Root_R4
  "-----BEGIN CERTIFICATE-----\n"
  "MIICCTCCAY6gAwIBAgINAgPlwGjvYxqccpBQUjAKBggqhkjOPQQDAzBHMQswCQYD\n"
  "VQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEUMBIG\n"
  "A1UEAxMLR1RTIFJvb3QgUjQwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAwMDAw\n"
  "WjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2Vz\n"
  "IExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjQwdjAQBgcqhkjOPQIBBgUrgQQAIgNi\n"
  "AATzdHOnaItgrkO4NcWBMHtLSZ37wWHO5t5GvWvVYRg1rkDdc/eJkTBa6zzuhXyi\n"
  "QHY7qca4R9gq55KRanPpsXI5nymfopjTX15YhmUPoYRlBtHci8nHc8iMai/lxKvR\n"
  "HYqjQjBAMA4GA1UdDwEB/wQEAwIBhjAPBgNVHRMBAf8EBTADAQH/MB0GA1UdDgQW\n"
  "BBSATNbrdP9JNqPV2Py1PsVq8JQdjDAKBggqhkjOPQQDAwNpADBmAjEA6ED/g94D\n"
  "9J+uHXqnLrmvT/aDHQ4thQEd0dlq7A/Cr8deVl5c1RxYIigL9zC2L7F8AjEA8GE8\n"
  "p/SgguMh1YQdc4acLa/KNJvxn7kjNuK8YAOdgLOaVsjh4rsUecrNIdSUtUlD\n"
  "-----END CERTIFICATE-----\n";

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
static bool rpTlsClockOk() { return (unsigned long)time(nullptr) > RP_TLS_CLOCK_MIN; }

// Pasang mode TLS ke klien SEBELUM connect()/http.begin(). ca = PEM root CA (default: root Google).
// false = TOLAK (mode STRICT, jam belum siap).
static bool rpTlsApply(WiFiClientSecure& c, const char* ca = RP_GOOGLE_ROOTS) {
  bool clk = rpTlsClockOk(), has = (ca != nullptr);
  int act = rpTlsDecide(rpTlsMode(), clk, has);
  Serial.printf("[tls] mode=%d jam=%d ca=%d -> %s\n", rpTlsMode(), (int)clk, (int)has,
                act == RP_TLS_ACT_VERIFY ? "VERIFY" : act == RP_TLS_ACT_REFUSE ? "REFUSE" : "INSECURE");
  if (act == RP_TLS_ACT_VERIFY) { c.setCACert(ca); return true; }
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

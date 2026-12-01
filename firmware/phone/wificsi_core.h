// =====================================================================
// wificsi_core.h -- inti app "WiFi CSI" (pemrosesan sinyal)   // WCSI_V1
// =====================================================================
// C++ murni, TANPA Arduino/ESP-IDF, supaya bisa dites di PC (tests/wificsi/run.sh).
//
// Isi:
//   * wcsiParse()          buffer CSI mentah (pasangan int8 imag,real) -> amplitudo + fase 52 subcarrier LLTF
//   * wcsiPhaseSanitize()  unwrap + buang kemiringan linier (offset waktu/CFO) dari fase
//   * WcsiEngine           bin 100 ms, skor gerak, kalibrasi, ambang adaptif, napas (Goertzel 0.10-0.50 Hz),
//                          status Kosong / Gerak / Diam, filter paket (kelas PHY dominan + loncatan amplitudo)
//   * wcsiColorMap()       skala warna untuk waterfall (RGB565)
//
// Urutan subcarrier LLTF 20 MHz pada ESP32-S3: indeks 0..31 = +0..+31, indeks 32..63 = -32..-1.
// Subcarrier terpakai (52): -26..-1 dan +1..+26. Urutan tampilan: -26 ... -1, +1 ... +26.
// =====================================================================
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>

#define WCSI_NSC        52        // subcarrier terpakai
#define WCSI_BIN_MS     100       // satu bin = 100 ms (10 Hz)
#define WCSI_BINS       300       // riwayat 30 s
#define WCSI_MW         20        // jendela gerak = 2 s
#define WCSI_BR_N       41        // titik spektrum napas: 0.10 .. 0.50 Hz, langkah 0.01
#define WCSI_BR_MAXSUB  16        // subcarrier terbaik yang dijumlahkan
#define WCSI_CAL_BINS   150       // kalibrasi 15 s
#define WCSI_STILL_NEED 200       // 20 s diam sebelum napas dihitung
#define WCSI_RAW_LEN    128       // byte LLTF (64 subcarrier x 2)

enum WcsiState { WCSI_ST_NODATA = 0, WCSI_ST_ANALYZE, WCSI_ST_EMPTY, WCSI_ST_MOTION, WCSI_ST_SETTLE, WCSI_ST_STILL };

// ---------------------------------------------------------------------
// Antrean paket mentah (satu penulis = callback WiFi, satu pembaca = loop utama)
// ---------------------------------------------------------------------
struct WcsiRaw {
  uint32_t ms;
  int8_t   rssi, noise;
  uint8_t  sig, cwb, ch, firstInv;
  uint16_t len;
  int8_t   buf[WCSI_RAW_LEN];
};

// ---------------------------------------------------------------------
// Parse buffer CSI -> amplitudo & fase (urutan tampilan)
// ---------------------------------------------------------------------
static inline int wcsiIdx(int k) { return k < 26 ? 38 + k : k - 25; }   // k tampilan (0..51) -> indeks buffer (1..26, 38..63)

// Mengembalikan jumlah subcarrier valid (52) atau 0 kalau buffer terlalu pendek / kosong.
static inline int wcsiParse(const int8_t* buf, int len, bool firstInvalid, float* amp, float* ph) {
  if (!buf || len < WCSI_RAW_LEN) return 0;
  float total = 0;
  for (int k = 0; k < WCSI_NSC; k++) {
    int i = wcsiIdx(k);
    float im = (float)buf[2 * i], re = (float)buf[2 * i + 1];
    amp[k] = sqrtf(re * re + im * im);
    ph[k]  = atan2f(im, re);
    total += amp[k];
  }
  if (firstInvalid) {                    // 4 byte pertama tidak valid -> indeks 0 dan 1 (k = 26 adalah indeks 1)
    amp[26] = amp[27]; ph[26] = ph[27];
  }
  return total > 1.0f ? WCSI_NSC : 0;
}

// Unwrap fase lalu buang garis lurus a*k+b (kemiringan = offset waktu sampling, konstanta = CFO/fase acak).
static inline void wcsiPhaseSanitize(float* ph) {
  const float PI_ = 3.14159265358979f;
  for (int k = 1; k < WCSI_NSC; k++) {
    float d = ph[k] - ph[k - 1];
    while (d >  PI_) { ph[k] -= 2 * PI_; d -= 2 * PI_; }
    while (d < -PI_) { ph[k] += 2 * PI_; d += 2 * PI_; }
  }
  float sx = 0, sy = 0, sxx = 0, sxy = 0, n = (float)WCSI_NSC;
  for (int k = 0; k < WCSI_NSC; k++) { sx += k; sy += ph[k]; sxx += (float)k * k; sxy += (float)k * ph[k]; }
  float den = n * sxx - sx * sx;
  float a = den != 0 ? (n * sxy - sx * sy) / den : 0, b = (sy - a * sx) / n;
  for (int k = 0; k < WCSI_NSC; k++) ph[k] -= a * k + b;
}

// ---------------------------------------------------------------------
// Skala warna waterfall: 0 = biru tua .. 1 = merah (RGB565)
// ---------------------------------------------------------------------
static inline uint16_t wcsiColorMap(float t) {
  if (!(t > 0)) t = 0;
  if (t > 1) t = 1;
  static const uint8_t st[6][3] = { {0, 0, 96}, {0, 64, 255}, {0, 220, 220}, {0, 220, 60}, {255, 230, 0}, {255, 40, 0} };
  float f = t * 5.0f; int i = (int)f; if (i > 4) i = 4;
  float u = f - (float)i;
  int r = (int)(st[i][0] + (st[i + 1][0] - st[i][0]) * u);
  int g = (int)(st[i][1] + (st[i + 1][1] - st[i][1]) * u);
  int b = (int)(st[i][2] + (st[i + 1][2] - st[i][2]) * u);
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// ---------------------------------------------------------------------
// Mesin deteksi
// ---------------------------------------------------------------------
struct WcsiEngine {
  float* ring = nullptr;                 // WCSI_BINS * WCSI_NSC float (diberikan pemanggil, taruh di PSRAM)

  // --- pengaturan (disimpan per router oleh app) ---
  int   sens    = 3;                     // 1..5
  float calBase = 0;                     // 0 = belum dikalibrasi

  // --- keluaran untuk UI ---
  float ampNow[WCSI_NSC];                // amplitudo terbaru (halus)
  float envMax[WCSI_NSC], envMin[WCSI_NSC];
  float phNow[WCSI_NSC];                 // fase sanitasi terbaru
  float phAvg[WCSI_NSC];                 // fase sanitasi, rata-rata bergerak
  float spec[WCSI_BR_N];                 // spektrum napas ternormalisasi 0..1
  float score = 0, thr = 0.04f;          // skor gerak & ambang
  float breathBpm = 0, breathQ = 0;
  bool  breathValid = false;
  int   state = WCSI_ST_NODATA;
  float rate = 0;                        // paket diterima per detik
  float rssiAvg = 0, noiseAvg = 0;
  uint32_t nAccepted = 0, nDropped = 0, nTotal = 0;
  uint8_t domClass = 0;
  int   head = 0, count = 0;             // ring bin
  int   stillBins = 0;
  bool  calibrating = false, calibrated = false;
  int   calDone = 0;
  float histScore[WCSI_BINS];            // riwayat skor gerak (untuk grafik)
  int   histN = 0;                       // jumlah isi riwayat (maks WCSI_BINS)

  // --- internal ---
  float acc[WCSI_NSC]; int accN = 0;
  float lastBin[WCSI_NSC];
  uint32_t binStart = 0; bool binInit = false;
  float runMean = 0; int runN = 0;       // untuk filter loncatan
  float clsCnt[4] = {0, 0, 0, 0};
  uint32_t clsT = 0;
  uint32_t rateT0 = 0; int rateCnt = 0;
  float calSum = 0, calSum2 = 0; int calN = 0;
  float noiseEma = 0, noiseCal = 0;
  uint32_t lastMotionMs = 0; bool everMotion = false;
  int brTick = 0, brOk = 0, brBad = 0;
  float bpmHist[3] = {0, 0, 0}; int bpmN = 0;
  float tmpX[WCSI_BINS];                 // buffer kerja napas

  void init(float* ringMem) {
    ring = ringMem;
    reset();
  }

  void reset() {
    if (ring) memset(ring, 0, sizeof(float) * WCSI_BINS * WCSI_NSC);
    head = 0; count = 0; accN = 0; binInit = false; stillBins = 0; histN = 0;
    for (int k = 0; k < WCSI_NSC; k++) { ampNow[k] = 0; envMax[k] = 0; envMin[k] = 1e9f; phNow[k] = 0; phAvg[k] = 0; lastBin[k] = 0; acc[k] = 0; }
    for (int i = 0; i < WCSI_BR_N; i++) spec[i] = 0;
    for (int i = 0; i < WCSI_BINS; i++) histScore[i] = 0;
    score = 0; breathBpm = 0; breathQ = 0; breathValid = false; state = WCSI_ST_NODATA;
    rate = 0; rssiAvg = 0; noiseAvg = 0; nAccepted = nDropped = nTotal = 0;
    runMean = 0; runN = 0; clsT = 0; rateT0 = 0; rateCnt = 0;
    for (int i = 0; i < 4; i++) clsCnt[i] = 0;
    calibrating = false; calDone = 0; calSum = calSum2 = 0; calN = 0;
    noiseEma = noiseCal; lastMotionMs = 0; everMotion = false; brTick = brOk = brBad = 0; bpmN = 0;
    calibrated = calBase > 0;
    updateThreshold();
  }

  // --- kalibrasi / sensitivitas ---
  void calibStart()  { calibrating = true; calDone = 0; calSum = calSum2 = 0; calN = 0; }
  void calibCancel() { calibrating = false; }
  float calibProgress() const { return calibrating ? (float)calDone / (float)WCSI_CAL_BINS : (calibrated ? 1.0f : 0.0f); }
  void setSens(int s) { sens = s < 1 ? 1 : (s > 5 ? 5 : s); updateThreshold(); }
  void setCalBase(float b) { calBase = b; calibrated = b > 0; noiseCal = b > 0 ? b / 2.0f : 0; noiseEma = noiseCal; updateThreshold(); }

  void updateThreshold() {
    static const float mul[5] = { 1.5f, 1.25f, 1.0f, 0.85f, 0.7f };
    float base = calBase > 0 ? calBase : 0.04f;
    if (calBase > 0 && noiseCal > 0 && noiseEma > 0) {
      float r = noiseEma / noiseCal; if (r < 0.6f) r = 0.6f; if (r > 3.0f) r = 3.0f;
      base *= r;
    }
    thr = base * mul[sens - 1];
  }

  // --- paket masuk ---
  // amp/ph: hasil wcsiParse (ph BELUM disanitasi). Mengembalikan true kalau paket dipakai.
  bool pushPacket(const float* amp, const float* ph, uint8_t sigClass, int rssi, int noise, uint32_t nowMs) {
    nTotal++;
    if (sigClass > 3) sigClass = 3;
    tick(nowMs);
    // kelas PHY dominan (peluruhan tiap 2 s)
    if ((int32_t)(nowMs - clsT) >= 2000) { for (int i = 0; i < 4; i++) clsCnt[i] *= 0.5f; clsT = nowMs; }
    clsCnt[sigClass] += 1.0f;
    int best = 0; for (int i = 1; i < 4; i++) if (clsCnt[i] > clsCnt[best]) best = i;
    domClass = (uint8_t)best;
    if (sigClass != domClass) { nDropped++; return false; }
    float m = 0; for (int k = 0; k < WCSI_NSC; k++) m += amp[k]; m /= WCSI_NSC;
    if (runN >= 20 && runMean > 0.5f) {                       // buang paket 'glitch' (rata-rata melompat > 40%)
      float d = (m - runMean) / runMean; if (d < 0) d = -d;
      if (d > 0.4f) { nDropped++; return false; }
    }
    runMean = runN == 0 ? m : runMean + 0.05f * (m - runMean);
    if (runN < 100000) runN++;

    if (!binInit) { binStart = nowMs; binInit = true; rateT0 = nowMs; }
    for (int k = 0; k < WCSI_NSC; k++) {
      acc[k] += amp[k];
      ampNow[k] = ampNow[k] == 0 ? amp[k] : ampNow[k] + 0.5f * (amp[k] - ampNow[k]);
      if (amp[k] > envMax[k]) envMax[k] = amp[k];
      if (amp[k] < envMin[k]) envMin[k] = amp[k];
    }
    accN++;
    float p2[WCSI_NSC]; memcpy(p2, ph, sizeof(p2)); wcsiPhaseSanitize(p2);
    for (int k = 0; k < WCSI_NSC; k++) { phNow[k] = p2[k]; phAvg[k] = phAvg[k] + 0.15f * (p2[k] - phAvg[k]); }
    rssiAvg  = rssiAvg  == 0 ? (float)rssi  : rssiAvg  + 0.05f * ((float)rssi  - rssiAvg);
    noiseAvg = noiseAvg == 0 ? (float)noise : noiseAvg + 0.05f * ((float)noise - noiseAvg);
    nAccepted++; rateCnt++;
    return true;
  }

  // dipanggil sering (dari loop) supaya bin tetap berjalan walau tanpa paket
  void tick(uint32_t nowMs) {
    if (!binInit) return;
    if ((int32_t)(nowMs - rateT0) >= 1000) {                 // selisih bertanda: paket di antrean boleh sedikit lebih tua
      rate = (float)rateCnt * 1000.0f / (float)(nowMs - rateT0);
      rateCnt = 0; rateT0 = nowMs;
    }
    if ((int32_t)(nowMs - binStart) > 3000) {                           // jeda panjang: sinkron ulang
      binStart = nowMs; accN = 0; for (int k = 0; k < WCSI_NSC; k++) acc[k] = 0;
      stillBins = 0;
      return;
    }
    while ((int32_t)(nowMs - binStart) >= WCSI_BIN_MS) { finalizeBin(); binStart += WCSI_BIN_MS; }
  }

  const float* binAt(int back) const {                       // 0 = terbaru
    int idx = head - 1 - back; while (idx < 0) idx += WCSI_BINS;
    return ring + (size_t)idx * WCSI_NSC;
  }

  void finalizeBin() {
    float* dst = ring + (size_t)head * WCSI_NSC;
    if (accN > 0) { for (int k = 0; k < WCSI_NSC; k++) { dst[k] = acc[k] / accN; lastBin[k] = dst[k]; } }
    else          { for (int k = 0; k < WCSI_NSC; k++) dst[k] = lastBin[k]; }
    for (int k = 0; k < WCSI_NSC; k++) {                     // envelope: tarik ke nilai sekarang (tau ~ 3 s)
      envMax[k] -= (envMax[k] - ampNow[k]) * 0.03f;
      envMin[k] += (ampNow[k] - envMin[k]) * 0.03f;
      acc[k] = 0;
    }
    accN = 0;
    head = (head + 1) % WCSI_BINS; if (count < WCSI_BINS) count++;
    analyze();
  }

  // --- analisis tiap bin ---
  void analyze() {
    if (count >= WCSI_MW) {
      float cv[WCSI_NSC]; int nc = 0;
      for (int k = 0; k < WCSI_NSC; k++) {
        float mean = 0; for (int b = 0; b < WCSI_MW; b++) mean += binAt(b)[k]; mean /= WCSI_MW;
        if (mean < 3.0f) continue;                            // subcarrier terlalu lemah
        // RMS selisih antar-bin (bukan simpangan baku): gerak itu cepat, napas lambat -> napas tidak ikut terhitung gerak
        float var = 0; for (int b = 0; b < WCSI_MW - 1; b++) { float d = binAt(b)[k] - binAt(b + 1)[k]; var += d * d; }
        cv[nc++] = sqrtf(var / (WCSI_MW - 1)) / mean;
      }
      if (nc >= 8) {
        for (int i = 1; i < nc; i++) { float v = cv[i]; int j = i - 1; while (j >= 0 && cv[j] < v) { cv[j + 1] = cv[j]; j--; } cv[j + 1] = v; }   // urut turun
        int h = nc / 2; float s = 0; for (int i = 0; i < h; i++) s += cv[i]; s /= (float)h;
        score = score == 0 ? s : score + 0.35f * (s - score);
      }
    }
    if (histN < WCSI_BINS) histN++;
    memmove(histScore, histScore + 1, sizeof(float) * (WCSI_BINS - 1));
    histScore[WCSI_BINS - 1] = score;

    uint32_t nowMs = binStart + WCSI_BIN_MS;
    if (calibrating) {
      if (count >= WCSI_MW + 5) { calSum += score; calSum2 += score * score; calN++; }
      calDone++;
      if (calDone >= WCSI_CAL_BINS) {
        calibrating = false;
        if (calN > 10) {
          float mu = calSum / calN, var = calSum2 / calN - mu * mu; if (var < 0) var = 0;
          float sd = sqrtf(var);
          float b = mu + 4.0f * sd; if (b < mu * 1.5f) b = mu * 1.5f; if (b < 1e-4f) b = 1e-4f;
          calBase = b; calibrated = true; noiseCal = mu; noiseEma = mu;
        }
      }
    }
    updateThreshold();

    bool lowRate = rate < 5.0f;
    bool moving = !lowRate && !calibrating && score > thr;
    if (lowRate) { stillBins = 0; }
    else if (moving) { stillBins = 0; lastMotionMs = nowMs; everMotion = true; }
    else if (stillBins < 100000) stillBins++;

    if (!lowRate && !moving && stillBins > 100 && calibrated) {     // ambang ikut kebisingan ruangan
      noiseEma += 0.002f * (score - noiseEma);
    }

    if (++brTick >= 30) { brTick = 0; computeBreath(); }

    if (lowRate)                          state = WCSI_ST_NODATA;
    else if (moving)                      state = WCSI_ST_MOTION;
    else if (stillBins < WCSI_STILL_NEED) state = everMotion ? WCSI_ST_SETTLE : WCSI_ST_ANALYZE;
    else                                  state = breathValid ? WCSI_ST_STILL : WCSI_ST_EMPTY;
  }

  // --- napas: spektrum 0.10-0.50 Hz dari subcarrier paling bervariasi ---
  void computeBreath() {
    if (stillBins < WCSI_STILL_NEED || rate < 15.0f || count < WCSI_STILL_NEED) { breathValid = false; breathBpm = 0; breathQ = 0; brOk = brBad = 0; bpmN = 0; return; }
    int N = stillBins < count ? stillBins : count; if (N > WCSI_BINS) N = WCSI_BINS;
    const float PI_ = 3.14159265358979f;
    // pilih subcarrier berdasar varians relatif
    float vs[WCSI_NSC]; int ord[WCSI_NSC]; int nv = 0;
    for (int k = 0; k < WCSI_NSC; k++) {
      float mean = 0; for (int b = 0; b < N; b++) mean += binAt(b)[k]; mean /= N;
      if (mean < 3.0f) { continue; }
      float var = 0; for (int b = 0; b < N; b++) { float d = binAt(b)[k] / mean - 1.0f; var += d * d; }
      vs[nv] = var / N; ord[nv] = k; nv++;
    }
    if (nv < 8) { breathValid = false; return; }
    int use = nv < WCSI_BR_MAXSUB ? nv : WCSI_BR_MAXSUB;
    for (int i = 0; i < use; i++) {                           // seleksi parsial: ambil varians terbesar
      int bi = i; for (int j = i + 1; j < nv; j++) if (vs[j] > vs[bi]) bi = j;
      float tv = vs[i]; vs[i] = vs[bi]; vs[bi] = tv; int to = ord[i]; ord[i] = ord[bi]; ord[bi] = to;
    }
    float pw[WCSI_BR_N]; for (int i = 0; i < WCSI_BR_N; i++) pw[i] = 0;
    float coef[WCSI_BR_N]; for (int i = 0; i < WCSI_BR_N; i++) coef[i] = 2.0f * cosf(2.0f * PI_ * (0.10f + 0.01f * i) / 10.0f);
    for (int u = 0; u < use; u++) {
      int k = ord[u];
      float mean = 0; for (int b = 0; b < N; b++) mean += binAt(N - 1 - b)[k]; mean /= N;   // b = 0 tertua
      // normalisasi + buang tren linier
      float sx = 0, sy = 0, sxx = 0, sxy = 0;
      for (int b = 0; b < N; b++) { float y = binAt(N - 1 - b)[k] / mean - 1.0f; tmpX[b] = y; sx += b; sy += y; sxx += (float)b * b; sxy += (float)b * y; }
      float den = N * sxx - sx * sx, a = den != 0 ? (N * sxy - sx * sy) / den : 0, c = (sy - a * sx) / N;
      for (int b = 0; b < N; b++) {
        float w = 0.5f - 0.5f * cosf(2.0f * PI_ * b / (N - 1));
        tmpX[b] = (tmpX[b] - (a * b + c)) * w;
      }
      for (int i = 0; i < WCSI_BR_N; i++) {
        float s1 = 0, s2 = 0, cf = coef[i];
        for (int b = 0; b < N; b++) { float s0 = tmpX[b] + cf * s1 - s2; s2 = s1; s1 = s0; }
        pw[i] += s1 * s1 + s2 * s2 - cf * s1 * s2;
      }
    }
    int pk = 0; float sum = 0;
    for (int i = 0; i < WCSI_BR_N; i++) { sum += pw[i]; if (pw[i] > pw[pk]) pk = i; }
    float avg = sum / WCSI_BR_N;
    float mx = pw[pk] > 0 ? pw[pk] : 1.0f;
    for (int i = 0; i < WCSI_BR_N; i++) spec[i] = pw[i] / mx;
    float q = avg > 0 ? pw[pk] / avg : 0;
    float fpk = 0.10f + 0.01f * pk;
    if (pk > 0 && pk < WCSI_BR_N - 1) {                       // interpolasi parabola
      float y0 = pw[pk - 1], y1 = pw[pk], y2 = pw[pk + 1], dn = y0 - 2 * y1 + y2;
      if (dn != 0) { float d = 0.5f * (y0 - y2) / dn; if (d > -1 && d < 1) fpk += 0.01f * d; }
    }
    bool ok = (pk > 0 && pk < WCSI_BR_N - 1) && q >= 2.5f;
    breathQ = q;
    if (ok) {
      brOk++; brBad = 0;
      bpmHist[bpmN % 3] = fpk * 60.0f; bpmN++;
      int n = bpmN < 3 ? bpmN : 3; float a = 0; for (int i = 0; i < n; i++) a += bpmHist[i];
      breathBpm = a / n;
      if (brOk >= 2) breathValid = true;
    } else {
      brBad++; brOk = 0;
      if (brBad >= 3) { breathValid = false; breathBpm = 0; bpmN = 0; }
    }
  }
};

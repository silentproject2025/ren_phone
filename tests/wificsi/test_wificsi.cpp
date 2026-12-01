// Tes PC wificsi_core.h dengan sinyal sintetis.  Jalankan: sh tests/wificsi/run.sh
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include "wificsi_core.h"

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("GAGAL: "); printf(__VA_ARGS__); printf("\n"); fails++; } else { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static float rnd() { return (float)rand() / (float)RAND_MAX * 2.0f - 1.0f; }   // -1..1
static float gauss() { float s = 0; for (int i = 0; i < 6; i++) s += rnd(); return s / 2.449f; } // sd ~ 1

static float ringMem[WCSI_BINS * WCSI_NSC];
static WcsiEngine E;

// Simulasi: amplitudo dasar per subcarrier, modulasi napas / gerak, noise relatif.
struct Sim { float base[WCSI_NSC]; Sim() { for (int k = 0; k < WCSI_NSC; k++) base[k] = 20.0f + 10.0f * sinf(k * 0.3f); } };

static void run(Sim& sm, uint32_t& t, float secs, float hz, float breathF, float breathAmp, float moveAmp, float noise, int sig = 0) {
  float ph = 0, mv = 0;
  int n = (int)(secs * hz);
  for (int i = 0; i < n; i++) {
    t += (uint32_t)(1000.0f / hz);
    float tt = (float)(t) / 1000.0f;
    mv += 0.3f * (gauss() - mv * 0.1f);
    float amp[WCSI_NSC], p[WCSI_NSC];
    for (int k = 0; k < WCSI_NSC; k++) {
      float sens = 0.5f + 0.5f * sinf(k * 0.7f + 1.0f);          // subcarrier berbeda peka berbeda
      float m = 1.0f + breathAmp * sens * sinf(6.2831853f * breathF * tt) + moveAmp * mv * sens + noise * gauss();
      amp[k] = sm.base[k] * m;
      p[k] = 0.1f * k + 0.3f * sinf(k * 0.2f) + 0.05f * gauss();
    }
    (void)ph;
    E.pushPacket(amp, p, (uint8_t)sig, -55, -95, t);
    E.tick(t);
  }
}

int main() {
  srand(7);
  // --- parse: buffer sintetis ---
  {
    int8_t b[128]; memset(b, 0, sizeof(b));
    for (int i = 0; i < 64; i++) { b[2 * i] = (int8_t)(i % 7); b[2 * i + 1] = (int8_t)(10 + i % 5); }
    b[2 * 3] = 0; b[2 * 3 + 1] = 12;             // indeks 3 -> k = 28 (idx 3 = k 28)
    float a[WCSI_NSC], p[WCSI_NSC];
    int n = wcsiParse(b, 128, false, a, p);
    CHECK(n == WCSI_NSC, "parse 52 subcarrier valid");
    CHECK(fabsf(a[28] - 12.0f) < 1e-3f, "amplitudo subcarrier idx 3 = 12 (dapat %.2f)", a[28]);
    CHECK(wcsiParse(b, 64, false, a, p) == 0, "buffer pendek ditolak");
    int8_t z[128]; memset(z, 0, sizeof(z));
    CHECK(wcsiParse(z, 128, false, a, p) == 0, "buffer kosong ditolak");
  }
  // --- sanitasi fase: garis lurus + fase konstan hilang ---
  {
    float ph[WCSI_NSC];
    for (int k = 0; k < WCSI_NSC; k++) { float v = 0.37f * k + 1.2f; ph[k] = atan2f(sinf(v), cosf(v)); }   // sudah di-wrap
    wcsiPhaseSanitize(ph);
    float mx = 0; for (int k = 0; k < WCSI_NSC; k++) if (fabsf(ph[k]) > mx) mx = fabsf(ph[k]);
    CHECK(mx < 1e-3f, "fase linier -> 0 setelah sanitasi (maks %.5f)", mx);
  }
  // --- peta warna ---
  CHECK(wcsiColorMap(-1) == wcsiColorMap(0) && wcsiColorMap(2) == wcsiColorMap(1), "peta warna di-clamp");
  CHECK(wcsiColorMap(0.2f) != wcsiColorMap(0.8f), "peta warna berbeda");

  // --- ruang kosong: noise saja -> kalibrasi -> kosong ---
  Sim sm; E.init(ringMem); uint32_t t = 1000;
  run(sm, t, 6, 50, 0, 0, 0, 0.01f);
  E.calibStart();
  run(sm, t, 16, 50, 0, 0, 0, 0.01f);
  CHECK(!E.calibrating && E.calibrated, "kalibrasi selesai (base=%.4f)", E.calBase);
  CHECK(E.rate > 40 && E.rate < 60, "rate ~50 pkt/s (dapat %.1f)", E.rate);
  run(sm, t, 30, 50, 0, 0, 0, 0.01f);
  CHECK(E.state == WCSI_ST_EMPTY, "ruang kosong -> KOSONG (state=%d score=%.4f thr=%.4f q=%.2f)", E.state, E.score, E.thr, E.breathQ);
  CHECK(!E.breathValid, "tanpa orang, napas tidak valid");

  // --- gerak ---
  run(sm, t, 6, 50, 0, 0, 0.08f, 0.01f);
  CHECK(E.state == WCSI_ST_MOTION, "ada gerak -> GERAK (score=%.4f thr=%.4f)", E.score, E.thr);
  // --- baru berhenti bergerak ---
  run(sm, t, 5, 50, 0.25f, 0.03f, 0, 0.01f);
  CHECK(E.state == WCSI_ST_SETTLE, "baru gerak -> MENUNGGU TENANG (state=%d)", E.state);
  // --- napas 0.25 Hz = 15 bpm ---
  run(sm, t, 60, 50, 0.25f, 0.03f, 0, 0.01f);
  CHECK(E.state == WCSI_ST_STILL, "orang diam bernapas -> ADA ORANG (state=%d, q=%.2f)", E.state, E.breathQ);
  CHECK(fabsf(E.breathBpm - 15.0f) < 1.5f, "napas ~15 bpm (dapat %.2f)", E.breathBpm);
  // --- napas 0.40 Hz = 24 bpm ---
  run(sm, t, 6, 50, 0, 0, 0.08f, 0.01f);
  run(sm, t, 70, 50, 0.40f, 0.03f, 0, 0.01f);
  CHECK(E.breathValid && fabsf(E.breathBpm - 24.0f) < 1.5f, "napas ~24 bpm (dapat %.2f valid=%d)", E.breathBpm, (int)E.breathValid);

  // --- sensitivitas: makin tinggi, ambang makin rendah ---
  E.setSens(1); float t1 = E.thr; E.setSens(5); float t5 = E.thr;
  CHECK(t5 < t1, "sens 5 punya ambang lebih rendah dari sens 1 (%.4f < %.4f)", t5, t1);

  // --- paket kelas PHY lain & glitch dibuang ---
  {
    uint32_t drop0 = E.nDropped;
    float amp[WCSI_NSC], p[WCSI_NSC]; for (int k = 0; k < WCSI_NSC; k++) { amp[k] = sm.base[k]; p[k] = 0; }
    t += 20; bool r1 = E.pushPacket(amp, p, 1, -55, -95, t);      // kelas HT, dominan legacy
    for (int k = 0; k < WCSI_NSC; k++) amp[k] = sm.base[k] * 3.0f;
    t += 20; bool r2 = E.pushPacket(amp, p, 0, -55, -95, t);      // loncatan 3x
    CHECK(!r1 && !r2 && E.nDropped == drop0 + 2, "paket kelas lain & glitch dibuang");
  }
  // --- laju paket rendah -> NODATA ---
  run(sm, t, 8, 2, 0, 0, 0, 0.01f);
  CHECK(E.state == WCSI_ST_NODATA, "paket < 5/s -> TIDAK ADA DATA (rate=%.1f)", E.rate);

  // --- simpan/pulihkan kalibrasi ---
  {
    float b = E.calBase; E.setCalBase(0); CHECK(!E.calibrated, "reset kalibrasi"); E.setCalBase(b); CHECK(E.calibrated && fabsf(E.calBase - b) < 1e-9f, "pulihkan kalibrasi");
  }

  printf(fails ? "\n%d TES GAGAL\n" : "\nSEMUA TES LULUS\n", fails);
  return fails ? 1 : 0;
}

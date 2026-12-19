/* nyxww -- wake word openWakeWord (mel + embedding + head) tanpa dependensi, buat Luckfox (Cortex-A7)
 * Input: PCM 16 kHz mono int16. Skor 0..1 keluar tiap 80 ms (1280 sampel). */
#ifndef NYXWW_H
#define NYXWW_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct nyxww nyxww_t;
nyxww_t* nyxww_open(const char* path);          /* baca nyxww.bin; NULL kalau gagal */
void     nyxww_close(nyxww_t* w);
void     nyxww_reset(nyxww_t* w);                /* kosongkan penyangga (mis. setelah mic dipakai app lain) */
/* Masukkan n sampel. Tiap 1280 sampel terkumpul -> 1 skor ditulis ke scores[] (maks maxs).
 * Return jumlah skor baru. Skor baru valid (>=0) setelah penyangga terisi (~1,5 dtk pertama dikembalikan -1). */
int      nyxww_feed(nyxww_t* w, const int16_t* pcm, int n, float* scores, int maxs);
long     nyxww_macs_per_chunk(const nyxww_t* w); /* info: perkiraan MAC per 80 ms */
void     nyxww_prof(const nyxww_t* w,double* mel_ms,double* emb_ms,double* head_ms,long* steps); /* NYXWW_FFT_V1: total ms per tahap */
int      nyxww_uses_fft(const nyxww_t* w);
int      nyxww_uses_npu(const nyxww_t* w);   /* NYXWW_NPU_V1: 1 = embedding di NPU */
#ifdef __cplusplus
}
#endif
#endif

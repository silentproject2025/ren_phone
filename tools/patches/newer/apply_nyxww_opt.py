#!/usr/bin/env python3
"""apply_nyxww_opt.py -- optimasi kecil nyxww.c (hasil sama, bukan perkiraan):
 1. mel: filterbank hanya menjumlah bin tak-nol tiap mel (rentang dicari dari data melw saat dimuat; nol di luar rentang dilewati,
    urutan penjumlahan k tetap naik).
 2. NPU: sentinel 0x55 + sync keluaran + hitung nz/sentinel dipindah ke mode debug. Aktif saat uji-diri (cosine) dan bila
    NYXWW_DEBUG=1; jalur produksi (aliran) tanpa itu. Nilai keluaran tidak dipakai jalur aliran.
 3. profil lebih rinci: waktu FFT+daya vs filterbank+log per langkah, dicetak saat nyxww_close.
Butuh perm + conv + fuse + inc. Idempoten (NYXWW_OPT). Hanya mengubah nyxww.c. Jalankan dari ~/ren_phone."""
import os, sys
C = "firmware/spi_link/luckfox/nyxww.c"

def edit(t, o, n, w):
    if t.count(o) != 1:
        sys.exit("GAGAL: '%s' ditemukan %d kali. Tak ada yang diubah." % (w, t.count(o)))
    return t.replace(o, n)

if not os.path.isfile(C):
    sys.exit("GAGAL: %s tak ada (jalankan dari ~/ren_phone)" % C)
t = open(C, encoding="utf-8").read()
for m in ("NYXWW_PERM", "NYXWW_CONV", "NYXWW_FUSE", "NYXWW_INC"):
    if m not in t:
        sys.exit("GAGAL: terapkan patch perm, conv, fuse, inc dulu (%s tak ada)." % m)
if "NYXWW_OPT" in t:
    sys.exit("SUDAH DITERAPKAN (NYXWW_OPT). Tak ada yang diubah.")

# --- 1. rentang bin tak-nol per mel ---
t = edit(t,
 "  float *wr, *wi, *melw;           /* [nbin][nfft], [nbin][nfft], [nbin][nmel] */\n",
 "  float *wr, *wi, *melw;           /* [nbin][nfft], [nbin][nfft], [nbin][nmel] */\n"
 "  int mlo[32], mhi[32];            /* NYXWW_OPT: rentang bin tak-nol tiap mel: [mlo,mhi) */\n",
 "struct nyxww")

t = edit(t,
 "  fft_init(w);   /* NYXWW_FFT_V1 */\n",
 "  fft_init(w);   /* NYXWW_FFT_V1 */\n"
 "  { /* NYXWW_OPT: rentang bin tak-nol tiap mel; nol di luar rentang dilewati (jumlah sama, urutan k tetap naik) */\n"
 "    long nzc=0; for(int m=0;m<NMEL;m++){ int lo=w->nbin,hi=0;\n"
 "      for(int k=0;k<w->nbin;k++) if(w->melw[(size_t)k*NMEL+m]!=0.0f){ if(k<lo) lo=k; hi=k+1; }\n"
 "      if(hi<=lo){ lo=0; hi=0; } w->mlo[m]=lo; w->mhi[m]=hi; nzc+=hi-lo; }\n"
 "    fprintf(stderr,\"nyxww: filterbank mel: %ld dari %d bin dihitung per frame\\n\",nzc,w->nbin*NMEL); }\n",
 "open")

t = edit(t,
 "      float v=0; for(int k=0;k<w->nbin;k++) v+=pw[k]*w->melw[(size_t)k*NMEL+m];\n",
 "      float v=0; for(int k=w->mlo[m];k<w->mhi[m];k++) v+=pw[k]*w->melw[(size_t)k*NMEL+m];   /* NYXWW_OPT */\n",
 "filterbank")

# --- 3. profil rinci di mel_chunk ---
t = edit(t,
 "static double nyx_ms(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec*1e3+t.tv_nsec/1e6; }\n",
 "static double nyx_ms(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec*1e3+t.tv_nsec/1e6; }\n"
 "static double pf_fft=0, pf_mfb=0; static long pf_n=0;   /* NYXWW_OPT: profil rinci mel */\n",
 "nyx_ms")
t = edit(t,
 "  float mx=-1e30f; float pwa[NF][257];\n",
 "  float mx=-1e30f; float pwa[NF][257]; double pf0=nyx_ms();\n",
 "mel awal")
t = edit(t,
 "  for(int fr=0;fr<NF;fr++){\n    const float* pw=pwa[fr];\n",
 "  double pf1=nyx_ms();\n  for(int fr=0;fr<NF;fr++){\n    const float* pw=pwa[fr];\n",
 "mel tengah")
t = edit(t,
 "  float lo=mx-80.0f;\n",
 "  pf_fft+=pf1-pf0; pf_mfb+=nyx_ms()-pf1; pf_n++;\n  float lo=mx-80.0f;\n",
 "mel akhir")
t = edit(t,
 "void nyxww_close(nyxww_t* w){ if(!w) return;\n",
 "void nyxww_close(nyxww_t* w){ if(!w) return;\n"
 "  if(pf_n>0&&w->psteps>0) fprintf(stderr,\"nyxww: profil mel per langkah: FFT+daya %.2f ms | filterbank+log %.2f ms\\n\",pf_fft/(double)pf_n,pf_mfb/(double)pf_n);   /* NYXWW_OPT */\n",
 "close")

# --- 2. sentinel/diagnostik hanya mode debug ---
t = edit(t,
 "static long h24_us=0; static int h24_sent=0;   /* NYXWW_H24E */\n",
 "static long h24_us=0; static int h24_sent=0;   /* NYXWW_H24E */\n"
 "static int h24_dbg=1;   /* NYXWW_OPT: 1 = sentinel + diagnostik keluaran tiap run (uji-diri/probe, atau NYXWW_DEBUG=1); 0 = jalur produksi */\n",
 "h24_dbg")
t = edit(t,
 "  { size_t osz=w->nout.size_with_stride?(size_t)w->nout.size_with_stride:(size_t)EMBD; memset(w->nomem->virt_addr,0x55,osz);",
 "  if(h24_dbg){ size_t osz=w->nout.size_with_stride?(size_t)w->nout.size_with_stride:(size_t)EMBD; memset(w->nomem->virt_addr,0x55,osz);",
 "sentinel")
t = edit(t,
 "  { const int8_t* o=(const int8_t*)w->nomem->virt_addr; h24_nz=0;",
 "  if(h24_dbg){ const int8_t* o=(const int8_t*)w->nomem->virt_addr; h24_nz=0;",
 "diagnostik")
t = edit(t,
 "  w->nostr=1; double worst=2.0,sum=0;\n",
 "  w->nostr=1; double worst=2.0,sum=0; h24_dbg=1;   /* NYXWW_OPT: uji-diri selalu dengan diagnostik penuh */\n",
 "accept awal")
t = edit(t,
 "  double us=-1.0;\n  if(worst>-0.5){ struct timespec t0,t1; float e[EMBD];",
 "  { const char* dg=getenv(\"NYXWW_DEBUG\"); h24_dbg=(dg&&*dg=='1'); }   /* NYXWW_OPT: waktu & aliran = jalur produksi */\n"
 "  double us=-1.0;\n  if(worst>-0.5){ struct timespec t0,t1; float e[EMBD];",
 "accept waktu")

open(C, "w", encoding="utf-8").write(t)
print("OK: nyxww.c dipatch (NYXWW_OPT).")

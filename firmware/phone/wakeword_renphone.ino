// =====================================================================
// WAKE WORD -- "Hei Nyx"  [NYXWW_LFX_V1: bisa juga model hey_nyx di Luckfox, lihat bagian bertanda itu] (BARU v115, permintaan user: "Bisa kita buat
// hp ini ada machine learning nya" -> "Wake word coba")
// =====================================================================
// Ide: HP dengerin terus lewat mic INMP441 (task terpisah, core 0). Begitu
// user ngucapin KATA KUNCI-nya sendiri, HP getar lalu buka AI Chat & langsung
// mulai merekam (micStartRecording) -- tinggal ngomong perintahnya.
//
// KENAPA BUKAN NEURAL NET? Model wake word custom ("Hei Nyx") butuh ribuan
// sampel suara + training di PC, dan ESP-SR/WakeNet bawaan Espressif cuma
// punya kata kunci preset ("Hi ESP", dll) -- kata kunci custom-nya berbayar.
// Jadi pakai ML ala "personal wake word": user REKAM SENDIRI 4x ucapan
// kata kuncinya di HP, HP belajar dari 4 contoh itu (template), tanpa
// training di laptop, tanpa internet, tanpa library tambahan:
//   1. Suara 16kHz -> frame 32ms (hop 16ms) -> log-mel 24 band -> DCT
//      -> 12 koefisien MFCC per frame  (fitur suara standar ASR)
//   2. VAD energi adaptif motong 1 ucapan (0.25-1.5 detik) dari hening
//   3. MFCC ucapan dinormalisasi (CMN) lalu dicocokkan ke 4 template
//      pakai DTW (Dynamic Time Warping) -- toleran beda kecepatan ngomong
//   4. Skor = rata2 2 jarak terkecil; <= ambang -> TERDETEKSI. Ambang
//      dikalibrasi otomatis dari sebaran jarak antar 4 rekaman + slider
//      "Sensitivitas" di app.
// KETERBATASAN JUJUR: ini kenal SUARA & KATA user sendiri (speaker-dependent),
// bukan kenal "siapa pun yg bilang Hei Nyx". Di ruang bising / kata mirip bisa
// salah picu atau meleset -- makanya ada app "Wake Word" buat ngetes skor
// live & nyetel sensitivitas. Nanti bisa di-upgrade ke model TFLite Micro
// tanpa ngubah alur app/UI di bawah ini (cukup ganti wwHandleUtt()).
//
// Baterai: mic + DSP jalan terus selagi aktif (opt-in, default MATI).
// Mic dipakai gantian dgn dictation AI Chat & app Mic Level -- lihat
// wwMicBusy() & wakeYieldMic(), hook-nya di micStartRecording()/micLvlEnter().
// File I/O (simpan template) SENGAJA cuma dari loop() (wakeLoopPoll), bukan
// dari task ini, krn task ini stack-nya di PSRAM (aman utk flash write cuma
// dari task stack internal).
// =====================================================================

// ---- Akselerasi FFT lewat ESP-DSP (instruksi SIMD/vektor ESP32-S3) ----
// Kalau header ESP-DSP gak ada di core, otomatis pakai FFT software lama.
#if defined(__has_include)
#  if __has_include("dsps_fft2r.h")
#    include "dsps_fft2r.h"
#    define WW_HAVE_DSP 1
#  endif
#endif
#ifndef WW_HAVE_DSP
#  define WW_HAVE_DSP 0
#endif
static float* wwFc = nullptr;      // buffer FFT complex interleaved (re,im), align 16 byte
static bool   wwUseDsp = false;    // true = FFT jalan lewat ESP-DSP (SIMD S3)

#define WW_SR 16000
#define WW_HOP 256          // 16ms -- ukuran 1 blok baca I2S
#define WW_WIN 512          // 32ms -- jendela FFT
#define WW_NMEL 24
#define WW_NCEP 12          // c1..c12
#define WW_MAXF 96          // maks frame 1 ucapan (~1.5 detik)
#define WW_MINF 16          // min frame 1 ucapan (~0.25 detik)
#define WW_MAXW 48          // lebar maks 1 filter mel (bin)
#define WW_MAXTPL 5
#define WW_ENROLL_N 4
#define WW_PRE 5            // frame pre-roll sebelum onset
#define WW_HANG 14          // frame hening (~220ms) penutup ucapan
#define WK_FILE "/wake_tpl.bin"
#define WK_MAGIC 0x31574B57UL

// Semua tabel & buffer kerja digabung 1 blok, dialokasi di PSRAM sekali
// (wakeBegin) -- biar SRAM internal yg udah mepet gak kepotong ~16KB
// permanen walau fitur ini gak dipakai.
struct WwBuf {
  float ham[WW_WIN];
  float cosT[WW_WIN/2], sinT[WW_WIN/2];
  uint16_t rev[WW_WIN];
  int melLo[WW_NMEL], melN[WW_NMEL];
  float melW[WW_NMEL][WW_MAXW];
  float dct[WW_NCEP][WW_NMEL];
  float dc[WW_WIN];
  float fre[WW_WIN], fim[WW_WIN];
  float ring[8][WW_NCEP];
  float ringE[8];
};
static WwBuf* wwB = nullptr;

// ---- state bersama (task <-> loop/UI) ----
volatile bool wkEnabled = false;
volatile int  wkSensIdx = 2;
static const float WK_SENS_MUL[5] = {0.80f,0.90f,1.00f,1.12f,1.25f};
static const char* WK_SENS_NAME[5] = {"Ketat+","Ketat","Sedang","Longgar","Longgar+"};

static float* wkTplMem = nullptr;           // WW_MAXTPL*WW_MAXF*WW_NCEP float
EXT_RAM_BSS_ATTR static float* wkTpl[WW_MAXTPL];
EXT_RAM_BSS_ATTR static int    wkTplLen[WW_MAXTPL];
volatile int  wkTplCount = 0;
static float  wkThrBase = 0.0f;
static float* wkUtt = nullptr;              // buffer 1 ucapan (WW_MAXF*WW_NCEP)

static TaskHandle_t wkTaskHandle = NULL;
static StackType_t* wkTaskStack = nullptr;
static StaticTask_t* wkTaskTCB = nullptr;

volatile bool wkHolding = false;            // true = task ini lg megang micI2S
volatile unsigned long wkYieldUntil = 0;    // sampai kapan mic "dipinjem" pemakai lain
volatile float wkLevel = 0.0f;              // 0..1, buat bar level di app
volatile float wkLastScore = -1.0f;
volatile bool  wkFired = false;
volatile int   wkFireCount = 0;
volatile unsigned long wkLastFireMs = 0;
volatile bool  wkSavePending = false;
volatile int   wkEnrollStep = 0;            // 0=tdk merekam, 1..N=nunggu rekaman ke-n
volatile int   wkEnrollMsg = 0;             // 0 -, 1 ok, 2 kependekan, 3 gak mirip, 4 panjang beda jauh
volatile unsigned long wkEnrollMsgMs = 0;
static int    wkEnrollGot = 0;
static float  wkEnrollRef = 0.0f;
static unsigned long wkCooldownUntil = 0;
static unsigned long wkLastPollDrawMs = 0;

// ---------------------------------------------------------------------
// NYXWW_LFX_V1 -- mode Luckfox: model hey_nyx (openWakeWord, 3 model: mel + embedding + head) jalan di Luckfox.
// Task mic di sini hanya mengubah suara jadi blok 80 ms (1280 sampel, 16 kHz) di ring; loop() mengirimnya lewat link SPI
// (FS_WWFEED, balasan langsung berisi skor langkah sebelumnya) dan memicu aksi yang sama dengan wake word DTW.
// Aktif otomatis bila Luckfox menjawab FS_WWFEED dengan OK (butuh nyxww.bin di folder layanan Luckfox); kalau tidak,
// jalur DTW lama (4 rekaman) tetap dipakai. Skor di mode ini 0..1, SEMAKIN TINGGI SEMAKIN MIRIP (kebalikan DTW).
// ---------------------------------------------------------------------
#if RP_LFX_LINK
#define WW_LFX 1
#else
#define WW_LFX 0
#endif
#define WW_LFX_BLK  1280
#define WW_LFX_RING 8
#ifndef WW_LFX_GAIN
#define WW_LFX_GAIN 3.0f          // penguat digital sebelum dikirim (INMP441 pelan); ubah bila skor "hey nyx" kecil terus
#endif
static const float WK_LFX_THR[5] = {0.80f,0.65f,0.45f,0.33f,0.22f};   // WW_LOOSE_V1 (dulu 0.85/0.70/0.55/0.40/0.28) |   // batas skor per Sensitivitas (Ketat+ .. Longgar+)
volatile bool wkLfx = false;               // true = wake word dijalankan di Luckfox
static bool wkLfxPref = false;             // terakhir kali aktif memakai mode Luckfox (disimpan di NVS)
static int16_t* wkLfxRing = nullptr;       // WW_LFX_RING blok, dialokasi di PSRAM
static volatile int wkLfxW = 0, wkLfxR = 0; // penulis = task mic, pembaca = loop() (counter berjalan, indeks = counter % RING)
static int16_t wkLfxAcc[WW_LFX_BLK] EXT_RAM_BSS_ATTR; static int wkLfxAccN = 0;
static float wkLfxDcx = 0.0f, wkLfxDcy = 0.0f;
static volatile bool wkLfxResetReq = true; // minta Luckfox mengosongkan penyangga di blok berikutnya
static unsigned long wkLfxProbeMs = 0;
static uint32_t wkLfxSteps = 0; static int wkLfxHit = 0, wkLfxFail = 0;

// ---------------------------------------------------------------------
// WW_LIVE_CAPTURE_V1 -- rekaman penyangga. Begitu kata kunci terdengar dan sambungan Gemini Live BELUM siap
// (TLS 1-3 dtk), task mic ini terus merekam ke PSRAM (16 kHz mono, skala sama dgn mic Suara AI, maks 6 dtk).
// voiceai_renphone.ino mengirimnya begitu sesi siap, jadi perintah yang diucapkan sambil menunggu tidak hilang.
// Begin dari loop utama; Count/Stop/Buf dari task Live.
// ---------------------------------------------------------------------
#define WK_CAP_MAX (16000 * 6)
static int16_t* wkCapBuf = nullptr;
static volatile int  wkCapN = 0;
static volatile bool wkCapOn = false;
void wakeCaptureBegin() {
  if (!wkCapBuf) wkCapBuf = (int16_t*)heap_caps_malloc((size_t)WK_CAP_MAX * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!wkCapBuf) return;                  // PSRAM habis: sesi tetap jalan, hanya tanpa penyangga
  wkCapN = 0; wkCapOn = true;
}
int  wakeCaptureCount() { return wkCapN; }
void wakeCaptureStop()  { wkCapOn = false; }
bool wakeCaptureOn()    { return wkCapOn; }
int16_t* wakeCaptureBuf() { return wkCapBuf; }
float wakeLevel()       { return wkLevel; }
static void wwCapFeed(const int32_t* raw) {   // 256 frame I2S (stereo 32-bit) -> int16 mono
  int n = wkCapN;
  for (int i = 0; i < WW_HOP && n < WK_CAP_MAX; i++) wkCapBuf[n++] = (int16_t)(raw[i * 2] >> MIC_SAMPLE_SHIFT);
  wkCapN = n;
  if (n >= WK_CAP_MAX) wkCapOn = false;
}

// ---------------------------------------------------------------------
// DSP
// ---------------------------------------------------------------------
static float wwHz2Mel(float f){ return 2595.0f*log10f(1.0f+f/700.0f); }
static float wwMel2Hz(float m){ return 700.0f*(powf(10.0f,m/2595.0f)-1.0f); }

static void wwInitTables(){
  WwBuf* b = wwB;
  for(int n=0;n<WW_WIN;n++) b->ham[n]=0.54f-0.46f*cosf(2.0f*(float)PI*n/(WW_WIN-1));
  for(int k=0;k<WW_WIN/2;k++){
    float a=2.0f*(float)PI*k/WW_WIN;
    b->cosT[k]=cosf(a); b->sinT[k]=-sinf(a);
  }
  int bits=0; while((1<<bits)<WW_WIN) bits++;
  for(int i=0;i<WW_WIN;i++){
    int r=0; for(int q=0;q<bits;q++) if(i&(1<<q)) r|=1<<(bits-1-q);
    b->rev[i]=(uint16_t)r;
  }
  float mlo=wwHz2Mel(100.0f), mhi=wwHz2Mel(7600.0f);
  float pts[WW_NMEL+2];
  for(int i=0;i<WW_NMEL+2;i++){
    float hz=wwMel2Hz(mlo+(mhi-mlo)*i/(WW_NMEL+1));
    pts[i]=hz*WW_WIN/(float)WW_SR;
  }
  for(int m=0;m<WW_NMEL;m++){
    float l=pts[m], c=pts[m+1], r=pts[m+2];
    int lo=(int)ceilf(l), hi=(int)floorf(r);
    if(lo<1) lo=1;
    if(hi>WW_WIN/2-1) hi=WW_WIN/2-1;
    int n=hi-lo+1;
    if(n<1){ n=1; hi=lo; }
    if(n>WW_MAXW){ n=WW_MAXW; hi=lo+n-1; }
    b->melLo[m]=lo; b->melN[m]=n;
    for(int j=0;j<n;j++){
      float bin=(float)(lo+j), w;
      if(bin<=c) w=(c>l)?(bin-l)/(c-l):0.0f; else w=(r>c)?(r-bin)/(r-c):0.0f;
      if(w<0.0f) w=0.0f;
      b->melW[m][j]=w;
    }
  }
  float sc=sqrtf(2.0f/WW_NMEL);
  for(int k=0;k<WW_NCEP;k++)
    for(int n=0;n<WW_NMEL;n++)
      b->dct[k][n]=sc*cosf((float)PI*(k+1)*(n+0.5f)/WW_NMEL);
}

static void wwFFT(float* re,float* im){
  WwBuf* b = wwB;
  for(int i=0;i<WW_WIN;i++){
    int j=b->rev[i];
    if(j>i){ float t=re[i]; re[i]=re[j]; re[j]=t; t=im[i]; im[i]=im[j]; im[j]=t; }
  }
  for(int len=2; len<=WW_WIN; len<<=1){
    int half=len>>1, step=WW_WIN/len;
    for(int i=0;i<WW_WIN;i+=len){
      for(int k=0;k<half;k++){
        float wr=b->cosT[k*step], wi=b->sinT[k*step];
        int a=i+k, q=a+half;
        float tr=re[q]*wr-im[q]*wi;
        float ti=re[q]*wi+im[q]*wr;
        re[q]=re[a]-tr; im[q]=im[a]-ti;
        re[a]+=tr;      im[a]+=ti;
      }
    }
  }
}

// b->dc = 512 sampel DC-blocked -> cep[12] MFCC; return log-energi frame (dB relatif).
static float wwFrame(float* cep){
  WwBuf* b = wwB;
  const float* dc = b->dc;
  double es=0;
  for(int n=0;n<WW_WIN;n++) es+=(double)dc[n]*dc[n];
  float logE=10.0f*log10f((float)(es/WW_WIN)+1.0f);
#if WW_HAVE_DSP
  if(wwUseDsp){
    for(int n=0;n<WW_WIN;n++){
      float x=(n>0)?dc[n]-0.97f*dc[n-1]:dc[n]; // pre-emphasis
      wwFc[2*n]=x*b->ham[n]; wwFc[2*n+1]=0.0f;
    }
    dsps_fft2r_fc32(wwFc,WW_WIN);              // radix-2, hasil urutan bit-reversed
    for(int k=0;k<WW_WIN/2;k++){               // urutkan balik pakai tabel rev[] yg sudah ada
      int r=b->rev[k];
      b->fre[k]=wwFc[2*r]; b->fim[k]=wwFc[2*r+1];
    }
  } else
#endif
  {
    for(int n=0;n<WW_WIN;n++){
      float x=(n>0)?dc[n]-0.97f*dc[n-1]:dc[n]; // pre-emphasis
      b->fre[n]=x*b->ham[n]; b->fim[n]=0.0f;
    }
    wwFFT(b->fre,b->fim);
  }
  float lm[WW_NMEL];
  for(int m=0;m<WW_NMEL;m++){
    float e=0; const float* w=b->melW[m]; int lo=b->melLo[m], n=b->melN[m];
    for(int j=0;j<n;j++){ int k=lo+j; e+=w[j]*(b->fre[k]*b->fre[k]+b->fim[k]*b->fim[k]); }
    lm[m]=logf(e+1.0f);
  }
  for(int k=0;k<WW_NCEP;k++){
    float s=0; for(int n=0;n<WW_NMEL;n++) s+=b->dct[k][n]*lm[n];
    cep[k]=s;
  }
  return logE;
}

static void wwCmn(float* f,int n){
  if(n<=0) return;
  for(int k=0;k<WW_NCEP;k++){
    float s=0; for(int i=0;i<n;i++) s+=f[i*WW_NCEP+k];
    s/=(float)n; for(int i=0;i<n;i++) f[i*WW_NCEP+k]-=s;
  }
}

// DTW dgn pita Sakoe-Chiba; return jarak rata2 per langkah, 1e9 kalau panjang timpang.
static float wwDtw(const float* a,int n,const float* b,int m){
  if(n<=0||m<=0) return 1e9f;
  float ratio=(float)n/(float)m;
  if(ratio<0.5f||ratio>2.0f) return 1e9f;
  int mx=(n>m)?n:m;
  int band=(int)(0.35f*mx); if(band<10) band=10;
  const float INF=1e30f;
  float rowA[WW_MAXF+2], rowB[WW_MAXF+2];
  float* prev=rowA; float* cur=rowB;
  for(int j=0;j<=m;j++) prev[j]=INF;
  prev[0]=0.0f;
  for(int i=1;i<=n;i++){
    for(int j=0;j<=m;j++) cur[j]=INF;
    int center=(int)((float)i*m/n);
    int j0=center-band; if(j0<1) j0=1;
    int j1=center+band; if(j1>m) j1=m;
    const float* av=a+(i-1)*WW_NCEP;
    for(int j=j0;j<=j1;j++){
      const float* bv=b+(j-1)*WW_NCEP;
      float d2=0; for(int k=0;k<WW_NCEP;k++){ float t=av[k]-bv[k]; d2+=t*t; }
      float best=prev[j-1];
      if(prev[j]<best) best=prev[j];
      if(cur[j-1]<best) best=cur[j-1];
      cur[j]=best+sqrtf(d2);
    }
    float* t=prev; prev=cur; cur=t;
  }
  float res=prev[m];
  if(res>=INF*0.5f) return 1e9f;
  return res/(float)(n+m);
}

// ---------------------------------------------------------------------
// Penanganan 1 ucapan (dipanggil dari task, wkUtt sudah berisi n frame)
// ---------------------------------------------------------------------
static float wwThreshold(){
  int si=wkSensIdx; if(si<0||si>4) si=2;
  return wkThrBase*WK_SENS_MUL[si];
}

static void wwEnrollFinish(){
  // statistik jarak antar semua pasangan template -> ambang dasar
  float sum=0,sum2=0; int c=0;
  for(int i=0;i<WW_ENROLL_N;i++) for(int j=i+1;j<WW_ENROLL_N;j++){
    float d=wwDtw(wkTpl[i],wkTplLen[i],wkTpl[j],wkTplLen[j]);
    if(d>1e8f) d=0; // gak mungkin (sudah dicek per-sampel), jaga2
    sum+=d; sum2+=d*d; c++;
  }
  float mean=(c>0)?sum/c:1.0f;
  float var=(c>0)?sum2/c-mean*mean:0.0f; if(var<0) var=0;
  float sd=sqrtf(var);
  float thr=mean+1.2f*sd;
  if(thr<1.15f*mean) thr=1.15f*mean;
  if(thr<0.5f) thr=0.5f;
  wkThrBase=thr;
  wkTplCount=WW_ENROLL_N;
  wkEnrollStep=0;
  wkEnabled=true;
  wkEnrollMsg=5; wkEnrollMsgMs=millis();
  wkCooldownUntil=millis()+2500;
  wkSavePending=true;
}

static void wwHandleUtt(int n){
  wwCmn(wkUtt,n);
  if(wkEnrollStep>0){
    int idx=wkEnrollGot;
    if(n<WW_MINF+2){ wkEnrollMsg=2; wkEnrollMsgMs=millis(); return; }
    if(idx>=1){
      float sum=0; int bad=0;
      for(int j=0;j<idx;j++){
        float d=wwDtw(wkUtt,n,wkTpl[j],wkTplLen[j]);
        if(d>1e8f) bad++; else sum+=d;
      }
      if(bad>0){ wkEnrollMsg=4; wkEnrollMsgMs=millis(); return; }
      float avg=sum/idx;
      if(idx>=2 && wkEnrollRef>0.0f && avg>2.5f*wkEnrollRef){ wkEnrollMsg=3; wkEnrollMsgMs=millis(); return; }
      wkEnrollRef = (idx==1)? avg : (wkEnrollRef*(idx-1)+avg)/idx;
    }
    memcpy(wkTpl[idx],wkUtt,(size_t)n*WW_NCEP*sizeof(float));
    wkTplLen[idx]=n;
    wkEnrollGot=idx+1;
    if(wkEnrollGot>=WW_ENROLL_N){ wwEnrollFinish(); }
    else { wkEnrollStep=wkEnrollGot+1; wkEnrollMsg=1; wkEnrollMsgMs=millis(); }
    return;
  }
  int k=wkTplCount;
  if(k<=0) return;
  float d[WW_MAXTPL];
  for(int i=0;i<k;i++) d[i]=wwDtw(wkUtt,n,wkTpl[i],wkTplLen[i]);
  for(int i=0;i<k;i++) for(int j=i+1;j<k;j++) if(d[j]<d[i]){ float t=d[i]; d[i]=d[j]; d[j]=t; }
  float score=(k>=3)?(d[0]+d[1])*0.5f:d[0];
  if(score>1e8f) return; // panjang timpang total: bukan kata kunci
  wkLastScore=score;
  if(score<=wwThreshold() && millis()>wkCooldownUntil){
    wkCooldownUntil=millis()+2500;
    wkLastFireMs=millis();
    wkFireCount=wkFireCount+1;
    wkFired=true;
  }
}

// ---------------------------------------------------------------------
// Task pendengar
// ---------------------------------------------------------------------
static bool wwMicBusy(){
  if(micRecording||micTranscribing||micTaskHandle!=NULL) return true; // dictation AI Chat
  if(millis()<wkYieldUntil) return true;                               // dipinjem sesaat
#if RP_CODEC_ES8311
  if(rpSpkBusy()) return true;   // ES3C35P_AUDIO_V1: speaker & mic berbagi BCLK/WS lewat ES8311 -> mic dilepas selama speaker dipakai
#endif
  Screen sc=curScreen();
  return (sc==SCR_NES||sc==SCR_DOOM);               // NES/DOOM: hemat CPU
}

#if WW_LFX
// 256 sampel I2S (stereo 32-bit) -> DC-block -> penguat -> akumulasi blok 1280 sampel int16 untuk Luckfox.
static void wwLfxFeedRaw(const int32_t* raw){
  double es=0;
  for(int i=0;i<WW_HOP;i++){
    float x=(float)(int16_t)(raw[i*2]>>MIC_SAMPLE_SHIFT);
    float y=x-wkLfxDcx+0.995f*wkLfxDcy; wkLfxDcx=x; wkLfxDcy=y;
    es+=(double)y*y;
    float g=y*WW_LFX_GAIN; if(g>32767.0f) g=32767.0f; if(g<-32768.0f) g=-32768.0f;
    wkLfxAcc[wkLfxAccN++]=(int16_t)g;
    if(wkLfxAccN==WW_LFX_BLK){
      wkLfxAccN=0;
      int wv=wkLfxW;
      if(wkLfxRing && wv-wkLfxR<WW_LFX_RING){      // penuh -> buang blok baru (loop() sedang tertahan)
        memcpy(wkLfxRing+(size_t)(wv%WW_LFX_RING)*WW_LFX_BLK,wkLfxAcc,sizeof(wkLfxAcc));
        wkLfxW=wv+1;
      }
    }
  }
  float logE=10.0f*log10f((float)(es/WW_HOP)+1.0f);
  wkLevel=constrain((logE-25.0f)/35.0f,0.0f,1.0f);   // skala sama dengan jalur DTW
}
#endif

static void wakeTaskFunc(void* param){
  (void)param;
  int32_t raw[WW_HOP*2];
  enum { S_IDLE, S_SPEECH, S_LOCK };
  int st=S_IDLE;
  float nf=40.0f; int nfInit=0; float nfStart=40.0f;
  int cntOn=0, hang=0, lockQuiet=0, uttLen=0, ringPos=0, ringCnt=0;
  float maxE=0.0f, dcx=0.0f, dcy=0.0f;

  for(;;){
    bool want = (wkEnrollStep>0) || (wkEnabled && (wkTplCount>0 || wkLfx));   // NYXWW_LFX_V1
    if(!want || wwMicBusy()){
      if(wkHolding){ micReleaseI2S(); wkHolding=false; }
      wkLevel=0.0f;
#if WW_LFX
      wkLfxAccN=0; wkLfxResetReq=true;      // NYXWW_LFX_V1: audio terputus -> Luckfox mulai dari penyangga bersih
#endif
      st=S_IDLE; cntOn=0; ringCnt=0; nfInit=0;
      vTaskDelay(pdMS_TO_TICKS(60));
      continue;
    }
    if(!wkHolding){
      micEnsureI2S();
      if(!micI2SReady){ vTaskDelay(pdMS_TO_TICKS(200)); continue; }   // WW_I2S_GUARD_V1: mic ditolak (speaker/TTS pegang I2S) -> jangan baca channel mati
      wkHolding=true;
      st=S_IDLE; cntOn=0; ringCnt=0; nfInit=0; dcx=0; dcy=0;
      memset(wwB->dc,0,sizeof(wwB->dc));
    }
    if(!micI2SReady){ wkHolding=false; vTaskDelay(pdMS_TO_TICKS(30)); continue; }   // WW_I2S_GUARD_V1: mic dilepas pemakai lain
    size_t got=0;
    while(got<sizeof(raw)){
      size_t r=micI2S.readBytes((char*)raw+got,sizeof(raw)-got);
      if(r==0) break;
      got+=r;
    }
    static uint32_t wkLastGood=0;   // WW_STALL_V1
    if(got>=sizeof(raw)) wkLastGood=millis();
    if(got<sizeof(raw)){
      if(millis()-wkLastGood>1500){ micReleaseI2S(); wkHolding=false; wkLastGood=millis(); Serial.println("[wake] mic macet >1,5 dtk -> buka ulang"); }   // WW_STALL_V1
      vTaskDelay(pdMS_TO_TICKS(2)); continue;
    }
    if(wkCapOn && wkCapBuf) wwCapFeed(raw);   // WW_LIVE_CAPTURE_V1

#if WW_LFX
    if(wkLfx && wkEnrollStep==0){ wwLfxFeedRaw(raw); continue; }   // NYXWW_LFX_V1: deteksi dikerjakan Luckfox
#endif
    memmove(wwB->dc,wwB->dc+WW_HOP,WW_HOP*sizeof(float));
    for(int i=0;i<WW_HOP;i++){
      int16_t s16=(int16_t)(raw[i*2]>>MIC_SAMPLE_SHIFT);
      float x=(float)s16; float y=x-dcx+0.995f*dcy; dcx=x; dcy=y;
      wwB->dc[WW_HOP+i]=y;
    }
    float cep[WW_NCEP];
    float e=wwFrame(cep);
    wkLevel=constrain((e-25.0f)/35.0f,0.0f,1.0f); // ~25dB (sunyi) .. ~60dB (ngomong dekat)

    memcpy(wwB->ring[ringPos],cep,sizeof(cep)); wwB->ringE[ringPos]=e;
    ringPos=(ringPos+1)&7; if(ringCnt<8) ringCnt++;

    if(nfInit<25){ // kalibrasi lantai noise di ~0.4 detik pertama
      nf=(nfInit==0)?e:nf*0.8f+e*0.2f; nfInit++;
      if(nf>60.0f) nf=60.0f;
      continue;
    }

    if(st==S_IDLE){
      // lantai absolut 30dB: INMP441 dgn MIC_SAMPLE_SHIFT=16 amplitudonya kecil
      // (ngomong sejengkal ~35-50dB), jadi patokan utama tetap RELATIF thd noise (nf+10dB).
      if(e>nf+10.0f && e>30.0f) cntOn++;
      else {
        cntOn=0;
        if(e<nf) nf=nf*0.9f+e*0.1f; else nf=nf*0.995f+e*0.005f;
        if(nf>60.0f) nf=60.0f;
        if(nf<20.0f) nf=20.0f;
      }
      if(cntOn>=3){
        int take=cntOn+WW_PRE; if(take>ringCnt) take=ringCnt; if(take>8) take=8;
        uttLen=0; maxE=0.0f;
        for(int q=take;q>=1;q--){
          int idx=(ringPos-q)&7;
          memcpy(wkUtt+uttLen*WW_NCEP,wwB->ring[idx],sizeof(cep));
          if(wwB->ringE[idx]>maxE) maxE=wwB->ringE[idx];
          uttLen++;
        }
        nfStart=nf; hang=0; st=S_SPEECH;
      }
    } else if(st==S_SPEECH){
      if(uttLen<WW_MAXF){
        memcpy(wkUtt+uttLen*WW_NCEP,cep,sizeof(cep)); uttLen++;
        if(e>maxE) maxE=e;
        if(e<nfStart+6.0f) hang++; else hang=0;
        if(hang>=WW_HANG){
          int keep=uttLen-hang+2; if(keep<1) keep=1;
          if(keep>=WW_MINF && maxE>nfStart+12.0f) wwHandleUtt(keep);
          st=S_IDLE; cntOn=0;
        }
      } else { st=S_LOCK; lockQuiet=0; } // kepanjangan = kalimat, bukan kata kunci
    } else { // S_LOCK: tunggu hening dulu
      if(e<nf+6.0f) lockQuiet++; else lockQuiet=0;
      if(lockQuiet>=12){ st=S_IDLE; cntOn=0; }
    }
  }
}

// ---------------------------------------------------------------------
// Penyimpanan
// ---------------------------------------------------------------------
static fs::FS* wwFs(){
  if(ffatReady) return &FFat;
  if(sdReady) return &SD_MMC;
  return nullptr;
}

static void wakePrefsSave(){
  Preferences p; p.begin("wake",false);
  p.putBool("en",wkEnabled); p.putInt("sens",wkSensIdx);
  p.putBool("lfx",wkLfx||wkLfxPref);   // NYXWW_LFX_V1
  p.end();
}
static void wakePrefsLoad(){
  Preferences p; p.begin("wake",true);
  wkEnabled=p.getBool("en",false); wkSensIdx=p.getInt("sens",2);
  wkLfxPref=p.getBool("lfx",false);    // NYXWW_LFX_V1
  p.end();
  if(wkSensIdx<0||wkSensIdx>4) wkSensIdx=2;
}

static void wakeSaveTemplates(){
  fs::FS* fsp=wwFs();
  if(!fsp||wkTplCount<=0) return;
  File f=fsp->open(WK_FILE,FILE_WRITE);
  if(!f) return;
  uint32_t magic=WK_MAGIC; uint8_t cnt=(uint8_t)wkTplCount, nc=WW_NCEP; uint16_t pad=0;
  float thr=wkThrBase;
  f.write((const uint8_t*)&magic,4); f.write(&cnt,1); f.write(&nc,1);
  f.write((const uint8_t*)&pad,2); f.write((const uint8_t*)&thr,4);
  for(int i=0;i<cnt;i++){
    uint16_t L=(uint16_t)wkTplLen[i];
    f.write((const uint8_t*)&L,2);
    f.write((const uint8_t*)wkTpl[i],(size_t)L*WW_NCEP*sizeof(float));
  }
  f.close();
}

static void wakeLoadTemplates(){
  wkTplCount=0;
  fs::FS* fsp=wwFs();
  if(!fsp||!wkTplMem||!fsp->exists(WK_FILE)) return;
  File f=fsp->open(WK_FILE,FILE_READ);
  if(!f) return;
  uint32_t magic=0; uint8_t cnt=0, nc=0; uint16_t pad=0; float thr=0;
  bool ok = f.read((uint8_t*)&magic,4)==4 && f.read(&cnt,1)==1 && f.read(&nc,1)==1
         && f.read((uint8_t*)&pad,2)==2 && f.read((uint8_t*)&thr,4)==4;
  if(!ok || magic!=WK_MAGIC || nc!=WW_NCEP || cnt==0 || cnt>WW_MAXTPL || !(thr>0.0f)){ f.close(); return; }
  int loaded=0;
  for(int i=0;i<cnt;i++){
    uint16_t L=0;
    if(f.read((uint8_t*)&L,2)!=2 || L<WW_MINF || L>WW_MAXF) break;
    size_t bytes=(size_t)L*WW_NCEP*sizeof(float);
    if(f.read((uint8_t*)wkTpl[i],bytes)!=bytes) break;
    wkTplLen[i]=L; loaded++;
  }
  f.close();
  if(loaded==cnt){ wkThrBase=thr; wkTplCount=loaded; }
}

// ---------------------------------------------------------------------
// API ke luar (dipanggil dari phone.ino & UI)
// ---------------------------------------------------------------------
static void wakeEnsureTask(){
  if(wkTaskHandle||!wwB||!wkTplMem||!wkUtt) return;
  BaseType_t res=createTaskPsramStackPrio(wakeTaskFunc,"wakeTask",12288,NULL,&wkTaskStack,&wkTaskTCB,&wkTaskHandle,0,2);
  if(res!=pdPASS){ wkTaskHandle=NULL; showToast(RPTR("Gagal mulai wake word")); vibError(); }
}

void wakeBegin(){
  size_t tplBytes=(size_t)WW_MAXTPL*WW_MAXF*WW_NCEP*sizeof(float);
  uint32_t caps=MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT;
  wwB=(WwBuf*)heap_caps_malloc(sizeof(WwBuf),caps);
  wkTplMem=(float*)heap_caps_malloc(tplBytes,caps);
  wkUtt=(float*)heap_caps_malloc((size_t)WW_MAXF*WW_NCEP*sizeof(float),caps);
  if(!wwB||!wkTplMem||!wkUtt){
    if(wwB){ heap_caps_free(wwB); wwB=nullptr; }
    if(wkTplMem){ heap_caps_free(wkTplMem); wkTplMem=nullptr; }
    if(wkUtt){ heap_caps_free(wkUtt); wkUtt=nullptr; }
    Serial.println("[Wake] PSRAM tidak cukup, wake word dimatikan");
    return;
  }
  memset(wwB,0,sizeof(WwBuf));
  for(int i=0;i<WW_MAXTPL;i++){ wkTpl[i]=wkTplMem+(size_t)i*WW_MAXF*WW_NCEP; wkTplLen[i]=0; }
  wwInitTables();
#if WW_HAVE_DSP
  // Buffer FFT 4KB: usahakan di SRAM internal (jauh lebih cepat drpd PSRAM buat FFT),
  // fallback ke PSRAM kalau internal gak cukup. Wajib align 16 byte utk kode SIMD S3.
  wwFc=(float*)heap_caps_aligned_alloc(16,(size_t)WW_WIN*2*sizeof(float),MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
  if(!wwFc) wwFc=(float*)heap_caps_aligned_alloc(16,(size_t)WW_WIN*2*sizeof(float),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  if(wwFc && dsps_fft2r_init_fc32(NULL,WW_WIN)==ESP_OK){
    wwUseDsp=true;
    Serial.println("[Wake] FFT: ESP-DSP (SIMD ESP32-S3)");
  } else {
    if(wwFc){ heap_caps_free(wwFc); wwFc=nullptr; }
    Serial.println("[Wake] ESP-DSP gagal init, pakai FFT software");
  }
#else
  Serial.println("[Wake] ESP-DSP tidak ada di core, pakai FFT software");
#endif
  wakePrefsLoad();
  wakeLoadTemplates();
#if WW_LFX
  wkLfxRing=(int16_t*)heap_caps_malloc((size_t)WW_LFX_RING*WW_LFX_BLK*sizeof(int16_t),caps);
  if(!wkLfxRing) wkLfxPref=false;
#else
  wkLfxPref=false;
#endif
  if(wkTplCount==0 && !wkLfxPref) wkEnabled=false;   // NYXWW_LFX_V1: tanpa rekaman DTW tetap aktif bila terakhir memakai Luckfox
  if(wkEnabled) wakeEnsureTask();
}

#if WW_LFX
// NYXWW_LFX_V1: tanya Luckfox apakah model hey_nyx tersedia (nyxww.bin). true = mode Luckfox aktif.
static bool wwLfxProbe(){
  float sc; uint32_t st;
  int s=lfxSD.wwFeed(nullptr,true,&sc,&st);
  if(s!=FS_OK) return false;
  wkLfx=true; wkLfxResetReq=true; wkLfxFail=0; wkLfxHit=0; wkLfxSteps=st; wkLfxPref=true;
  return true;
}

// Dipanggil tiap loop(). Murah bila tidak ada kerjaan.
static void wakeLfxPump(){
  unsigned long now=millis();
  if(!wkEnabled) return;
  if(!wkLfx){
    if(now-wkLfxProbeMs>=8000){ wkLfxProbeMs=now; wwLfxProbe(); }   // Luckfox belum menyala / model belum ada: coba lagi nanti
    return;
  }
  if(wkLfxResetReq && wkLfxW-wkLfxR>1) wkLfxR=wkLfxW-1;    // setelah putus mic: buang audio lama, sisakan blok terbaru
  for(int budget=2; budget>0 && wkLfxR!=wkLfxW; budget--){
    int r=wkLfxR;
    float sc=-1.0f; uint32_t st=0;
    int rc=lfxSD.wwFeed(wkLfxRing+(size_t)(r%WW_LFX_RING)*WW_LFX_BLK,wkLfxResetReq,&sc,&st);
    if(rc==FS_OK){
      wkLfxResetReq=false; wkLfxR=r+1; wkLfxFail=0;
      if(st!=wkLfxSteps){
        wkLfxSteps=st;
        if(sc>=0.0f){
          wkLastScore=sc;
          int si=wkSensIdx; if(si<0||si>4) si=2;
          {   // WW_LOOSE_V1: 2 dari 3 langkah terakhir di atas batas, ATAU satu langkah kuat (batas+0,20)
            static uint8_t wkHist=0;
            const bool above = sc>=WK_LFX_THR[si];
            wkHist = (uint8_t)(((wkHist<<1) | (above?1:0)) & 7);
            const int cnt = (wkHist&1) + ((wkHist>>1)&1) + ((wkHist>>2)&1);
            const bool strong = sc >= WK_LFX_THR[si] + 0.20f;
            if(above && (cnt>=2 || strong) && millis()>wkCooldownUntil){
              wkCooldownUntil=millis()+2500; wkLastFireMs=millis(); wkFireCount=wkFireCount+1; wkFired=true; wkLfxHit=0; wkHist=0;
            }
          }
        }
      }
    } else if(rc==FS_ELINK){                       // link sibuk (mis. DOOM) atau putus: coba lagi, jangan menumpuk
      if(++wkLfxFail>60){ wkLfxFail=0; wkLfxR=wkLfxW; wkLfxResetReq=true; }
      break;
    } else {                                      // FS_ENOENT / FS_EBADOP: model hilang atau daemon lama -> kembali ke DTW
      wkLfx=false; wkLfxProbeMs=now; wkLfxPref=false;
      break;
    }
  }
}
#endif

// Dipanggil pemakai mic lain SEBELUM mereka megang micI2S.
void wakeYieldMic(uint32_t holdMs){
  wkYieldUntil=millis()+holdMs;
  unsigned long t0=millis();
  while(wkHolding && millis()-t0<450) delay(4);
}

// WW_LIVE_OVERLAY_V1: pemakai mic lain SUDAH melepas micI2S -> wake word boleh mengambilnya lagi sekarang (tanpa menunggu holdMs habis).
void wakeResumeMic(){ wkYieldUntil=0; }

void wakeSetEnabled(bool on){
#if WW_LFX
  if(on && wkTplCount<=0 && !wkLfx && wkLfxRing) wwLfxProbe();   // NYXWW_LFX_V1: model hey_nyx di Luckfox cukup tanpa rekaman
#endif
  if(on && wkTplCount<=0 && !wkLfx){ showToast(RPTR("Rekam kata kunci, atau taruh nyxww.bin di Luckfox")); vibWarn(); return; }
  if(on && !wkTplMem){ showToast(RPTR("RAM tidak cukup")); vibError(); return; }
  wkEnabled=on;
  wakePrefsSave();
  if(on) wakeEnsureTask();
  showToast(on?RPTR("Wake word aktif"):RPTR("Wake word mati"));
}

void wakeStartEnroll(){
  if(!wwB||!wkTplMem){ showToast(RPTR("RAM tidak cukup")); vibError(); return; }
  wkEnrollGot=0; wkEnrollRef=0.0f; wkEnrollMsg=0;
  wkTplCount=0;
  wkEnrollStep=1;
  wakeEnsureTask();
}

void wakeCancelEnroll(){
  if(wkEnrollStep>0){
    wkEnrollStep=0;
    wakeLoadTemplates();
    if(wkTplCount==0) wkEnabled=false;
  }
}

// WW_LIVE_OVERLAY_V1: kata kunci terdengar -> panel overlay + Gemini Live (tanpa membuka app AI Chat). Gagal (tanpa API key / WiFi) = jalur lama.
#ifndef WW_LIVE_OVERLAY
#define WW_LIVE_OVERLAY 1
#endif
#ifndef WW_LIVE_FALLBACK
#define WW_LIVE_FALLBACK 0
#endif
static void wakeOnFired(){
  vibSuccess();
  if(curScreen()==SCR_WAKE){ return; } // mode uji: cukup kedip di layar app
  if(locked){ showToast(RPTR("Terdeteksi! Buka kunci dulu ya")); return; }
  if(appSwitcherOpen||controlCenterOpen||notifShadeOpen||diMenuOpen){ showToast(RPTR("Terdeteksi!")); return; }
  homeAodWake();
#if WW_LIVE_OVERLAY
  if(vaOvWake()) return;   // WW_LIVE_OVERLAY_V1
  // WW_LIVE_NOFALLBACK_V1: overlay GAGAL mulai -> bilang kenapa (toast + Serial), JANGAN diam-diam membuka AI Chat.
  // Dulu jatuh ke AI Chat tanpa petunjuk, jadi kelihatannya overlay "tidak jalan". Cara lama: -DWW_LIVE_FALLBACK=1.
  Serial.printf("[WakeOv] overlay tidak mulai: %s\n", vaOvWhy());
#if !WW_LIVE_FALLBACK
  showToast(vaOvWhy(), 2600); vibError();
  return;
#endif
#endif
  if(curScreen()!=SCR_AICHAT) navPush(SCR_AICHAT);
  micStartRecording();
}

// Dipanggil TIAP loop() -- murah kalau gak ada kerjaan.
void wakeLoopPoll(){
#if WW_LFX
  wakeLfxPump();   // NYXWW_LFX_V1
#endif
  vaOvLoopPoll();   // WW_LIVE_OVERLAY_V1: siklus overlay + sambungan Live siaga (voiceai_renphone.ino)
  if(wkSavePending){
    wkSavePending=false;
    wakeSaveTemplates(); wakePrefsSave();
    if(!wwFs()) showToast(RPTR("Tanpa SD/FFat, kata kunci hilang pas restart"));
    else showToast(RPTR("Kata kunci tersimpan"));
    vibSuccess();
  }
  if(wkFired){ wkFired=false; wakeOnFired(); }
  if(curScreen()==SCR_WAKE && millis()-wkLastPollDrawMs>66){
    wkLastPollDrawMs=millis(); needRedraw=true;
  }
}

// ---------------------------------------------------------------------
// APP: WAKE WORD (UI)
// ---------------------------------------------------------------------
void wakeEnter(){ }
void wakeExit(){ wakeCancelEnroll(); }

void drawWake(LGFX_Sprite& s){
  appBg(s); drawStatusBar(s);
  s.setTextColor(T().accent); s.setTextSize(1); s.setCursor(8,26); s.print("Wake Word");

  bool enrolling = wkEnrollStep>0;
  const char* st; uint16_t sc;
  if(enrolling){ st=RPTR("Merekam kata kunci"); sc=T().accent2; }
  else if(wkTplCount<=0 && !wkLfx){ st=RPTR("Belum ada kata kunci"); sc=T().subtext; }   // NYXWW_LFX_V1
  else if(!wkEnabled){ st=RPTR("Mati"); sc=T().subtext; }
  else if(!wkHolding){ st=RPTR("Dijeda"); sc=T().accent; }
  else { st=RPTR("Mendengarkan"); sc=T().good; }
  { int tw=s.textWidth(st);
    s.setTextColor(sc); s.setCursor(SCR_W-8-tw,26); s.print(st);
    nyxAaCircle(s, SCR_W-8-tw-8,30,3,sc); }

  int cardX=14, cardY=42, cardW=SCR_W-28, cardH=62;
  iosRR(s,cardX,cardY,cardW,cardH,8,T().surface);
  int barX=cardX+8, barW=cardW-16;

  // ---- bar level suara ----
  s.setTextColor(T().subtext); s.setCursor(barX,cardY+6); s.print(RPTR("Suara"));
  nyxAaRR(s, barX,cardY+17,barW,8,4,T().surface2);
  int lw=(int)(barW*wkLevel); if(lw<0) lw=0; if(lw>barW) lw=barW;
  if(lw>3) nyxAaRR(s, barX,cardY+17,lw,8,4,enrolling?T().accent2:T().accent);

  // ---- skor & ambang ----
  bool fired = (millis()-wkLastFireMs)<1200 && wkLastFireMs>0;
  float thr=wwThreshold();
  float score=wkLastScore;
  char sb[40];
  if(fired){ strcpy(sb,RPTR("TERDETEKSI!")); s.setTextColor(T().good); }
  else if(wkLfx && score>=0.0f){ int si=wkSensIdx; if(si<0||si>4) si=2; snprintf(sb,sizeof(sb),RPTR("Skor %.2f  /  batas %.2f"),score,WK_LFX_THR[si]); s.setTextColor(T().subtext); }   // NYXWW_LFX_V1 (tinggi = mirip)
  else if(score>=0.0f && wkTplCount>0){ snprintf(sb,sizeof(sb),RPTR("Skor %.1f  /  batas %.1f"),score,thr); s.setTextColor(T().subtext); }
  else { strcpy(sb,RPTR("Skor: -")); s.setTextColor(T().subtext); }
  s.setCursor(barX,cardY+32); s.print(sb);
  nyxAaRR(s, barX,cardY+44,barW,8,4,T().surface2);
  if(wkLfx && score>=0.0f){   // NYXWW_LFX_V1: bar 0..1, penanda di batas
    int si=wkSensIdx; if(si<0||si>4) si=2; float tl=WK_LFX_THR[si];
    float r=score; if(r>1.0f) r=1.0f; int sw=(int)(barW*r);
    if(sw>3) nyxAaRR(s, barX,cardY+44,sw,8,4,(score>=tl)?T().good:T().danger);
    s.fillRect(barX+(int)(barW*tl)-1,cardY+42,2,12,T().text);
  } else if(score>=0.0f && wkTplCount>0 && thr>0.0f){
    float r=score/(2.0f*thr); if(r>1.0f) r=1.0f;
    int sw=(int)(barW*r);
    if(sw>3) nyxAaRR(s, barX,cardY+44,sw,8,4,(score<=thr)?T().good:T().danger);
    s.fillRect(barX+barW/2-1,cardY+42,2,12,T().text); // penanda ambang
  }
  if(fired) nyxAaRRRing(s, cardX,cardY,cardW,cardH,8,T().good);

  if(enrolling){
    int step=wkEnrollStep; if(step>WW_ENROLL_N) step=WW_ENROLL_N;
    s.setTextColor(T().text); s.setTextSize(2);
    const char* pr=RPTR("Ucapkan kata kunci");
    int pw=s.textWidth(pr); s.setCursor(SCR_W/2-pw/2,118); s.print(pr);
    s.setTextSize(1);
    char eb[24]; snprintf(eb,sizeof(eb),RPTR("Rekaman %d dari %d"),step,WW_ENROLL_N);
    s.setTextColor(T().accent2); int ew=s.textWidth(eb); s.setCursor(SCR_W/2-ew/2,142); s.print(eb);
    for(int i=0;i<WW_ENROLL_N;i++){
      int cx=SCR_W/2-((WW_ENROLL_N-1)*24)/2+i*24;
      if(i<wkEnrollGot) nyxAaCircle(s, cx,162,6,T().good);
      else nyxAaCircleRing(s, cx,162,6,T().divider);
    }
    const char* msg=""; uint16_t mc=T().subtext;
    if(millis()-wkEnrollMsgMs<2500){
      if(wkEnrollMsg==1){ msg=RPTR("Bagus! Ulangi sekali lagi"); mc=T().good; }
      else if(wkEnrollMsg==2){ msg=RPTR("Kependekan, ucapkan lebih jelas"); mc=T().danger; }
      else if(wkEnrollMsg==3){ msg=RPTR("Kurang mirip, ulangi ya"); mc=T().danger; }
      else if(wkEnrollMsg==4){ msg=RPTR("Panjangnya beda jauh, ulangi"); mc=T().danger; }
    }
    if(msg[0]){ s.setTextColor(mc); int mw=s.textWidth(msg); s.setCursor(SCR_W/2-mw/2,178); s.print(msg); }
    iosRR(s,110,190,100,22,8,T().surface2);
    s.setTextColor(T().subtext); { int bw=s.textWidth(RPTR("Batal")); s.setCursor(160-bw/2,197); s.print(RPTR("Batal")); }
  } else {
    char ib[48];
    if(wkLfx) snprintf(ib,sizeof(ib),RPTR("Terdeteksi %dx  |  model hey_nyx di Luckfox"),(int)wkFireCount);   // NYXWW_LFX_V1
    else snprintf(ib,sizeof(ib),RPTR("Terdeteksi %dx  |  %d sampel tersimpan"),(int)wkFireCount,(int)wkTplCount);
    s.setTextColor(T().subtext); s.setCursor(14,110); s.print(ib);

    iosRR(s,14,126,140,30,8, wkEnabled?T().danger:T().accent);
    s.setTextColor(T().bg);
    { const char* l=wkEnabled?RPTR("Matikan"):RPTR("Aktifkan"); int w=s.textWidth(l); s.setCursor(14+70-w/2,137); s.print(l); }
    iosRR(s,160,126,146,30,8,T().surface2);
    s.setTextColor(T().accent);
    { const char* l=(wkTplCount>0)?RPTR("Rekam ulang"):RPTR("Rekam kata kunci"); int w=s.textWidth(l); s.setCursor(160+73-w/2,137); s.print(l); }

    s.setTextColor(T().subtext); s.setCursor(14,172); s.print(RPTR("Sensitivitas"));
    iosRR(s,150,164,26,24,7,T().surface2);
    s.setTextColor(T().accent); { int w=s.textWidth("<"); s.setCursor(163-w/2,172); s.print("<"); }
    iosRR(s,180,164,90,24,7,T().surface);
    int si=wkSensIdx; if(si<0||si>4) si=2;
    s.setTextColor(T().text); { int w=s.textWidth(WK_SENS_NAME[si]); s.setCursor(225-w/2,172); s.print(WK_SENS_NAME[si]); }
    iosRR(s,274,164,26,24,7,T().surface2);
    s.setTextColor(T().accent); { int w=s.textWidth(">"); s.setCursor(287-w/2,172); s.print(">"); }

    s.setTextColor(T().subtext);
    s.setCursor(14,194); s.print(RPTR("Ucapkan kata kunci-mu, tunggu getar: HP buka"));
    s.setCursor(14,204); s.print(RPTR("AI Chat & langsung merekam perintahmu."));
  }

  drawBack(s); drawToast(s);
}

void wakeTouch(int x,int y,bool held,bool isNew){
  (void)held;
  if(!isNew) return;
  if(isBack(x,y)){ navBack(); return; }
  if(wkEnrollStep>0){
    if(x>=110&&x<=210&&y>=190&&y<=212){ wakeCancelEnroll(); showToast(RPTR("Dibatalkan")); needRedraw=true; }
    return;
  }
  if(y>=126&&y<=156){
    if(x>=14&&x<=154){ wakeSetEnabled(!wkEnabled); needRedraw=true; return; }
    if(x>=160&&x<=306){ wakeStartEnroll(); needRedraw=true; return; }
  }
  if(y>=164&&y<=188){
    if(x>=150&&x<=176){ wkSensIdx=(wkSensIdx+4)%5; wakePrefsSave(); needRedraw=true; return; }
    if(x>=274&&x<=300){ wkSensIdx=(wkSensIdx+1)%5; wakePrefsSave(); needRedraw=true; return; }
  }
}

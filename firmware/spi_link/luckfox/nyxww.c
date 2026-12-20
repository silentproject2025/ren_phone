#include "nyxww.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>   // NYXWW_FFT_V1
#ifdef NYXWW_RKNN   /* NYXWW_NPU_V1 */
#include "rknn_api.h"
#include <fcntl.h>
#include <unistd.h>
/* librknnmrt.a (uClibc) memanggil drmOpen/drmClose milik libdrm yang tak ada di toolchain; pengganti minimal yang sama
 * dengan di wpprep (galai_npu.h). */
int drmOpen(const char* a,const char* b){ (void)a; (void)b; return open("/dev/dri/card0",O_RDWR|O_CLOEXEC); }
int drmClose(int fd){ return close(fd); }
#endif

enum { T_CONV=1, T_ACT, T_POOL, T_GEMM, T_LNORM, T_RELU, T_SIGM, T_FLAT };
#define CH 1280          /* sampel per langkah (80 ms) */
#define CTX 480          /* konteks sebelumnya (3*160) */
#define NF  8            /* frame mel per langkah */
#define MELH 76          /* jendela embedding (frame) */
#define NMEL 32
#define EMBD 96
#define NEMB 16

typedef struct { int type; int a[8]; float f[2]; const float *w, *b; int n; } layer_t;
struct nyxww {
  int nfft, nbin, hop, nmel;
  float *wr, *wi, *melw;           /* [nbin][nfft], [nbin][nfft], [nbin][nmel] */
  int mlo[32], mhi[32];            /* NYXWW_OPT: rentang bin tak-nol tiap mel: [mlo,mhi) */
  layer_t *emb; int nemb;
  layer_t *head; int nhead;
  void* blob;
  int16_t raw[CH+CTX];             /* sampel terakhir */
  int rawn;                        /* jumlah sampel baru terkumpul dlm blok berjalan */
  int16_t tail[CTX];               /* konteks */
  float melbuf[MELH][NMEL];
  float embuf[NEMB][EMBD];
  int   nembuilt;                  /* jumlah embedding sejak reset */
  int   nmelframes;
  float *scrA, *scrB;              /* scratch aktivasi embedding (jalur referensi/jendela penuh) */
  size_t scrN;
  struct stage* st;                /* jalur streaming ber-cache */
  float silence_emb[EMBD];
  long macs;
  /* NYXWW_FFT_V1 */
  int use_fft; float win[512]; float tcos[256], tsin[256]; uint16_t brev[512];
  double pm, pe, ph; long psteps;      /* total ms per tahap (mel, embedding, head) */
#ifdef NYXWW_RKNN   /* NYXWW_NPU_V1 */
  int npu_ok; int h24; int nilay, nostr, nzc;   /* NYXWW_PERM: h24=1 -> model H24 */ rknn_context nctx; rknn_tensor_attr nin, nout; rknn_tensor_mem *nimem, *nomem; uint8_t* nbuf;
#endif
};
struct stage { int type, ci, win, co, wout, kh, sh, cnt, nq; float* q; float* tmp; const layer_t* l; };

static const uint8_t* rd; static const uint8_t* rdend; static int rdbad;
static uint32_t ru32(void){ uint32_t v=0; if(rd+4>rdend){rdbad=1;return 0;} memcpy(&v,rd,4); rd+=4; return v; }
static int32_t  ri32(void){ return (int32_t)ru32(); }
static const float* rf(size_t n){ const float* p=(const float*)rd; if(rd+n*4>rdend){rdbad=1;return NULL;} rd+=n*4; return p; }
static float rf1(void){ const float* p=rf(1); return p?*p:0; }

static void load_layers(layer_t** out,int* nout){
  int n=(int)ru32(); layer_t* L=(layer_t*)calloc((size_t)n,sizeof(layer_t));
  for(int i=0;i<n&&!rdbad;i++){
    layer_t* l=&L[i]; l->type=(int)ru32();
    switch(l->type){
      case T_CONV: for(int k=0;k<8;k++) l->a[k]=ri32();
        l->w=rf((size_t)l->a[0]*l->a[1]*l->a[2]*l->a[3]); l->b=rf((size_t)l->a[0]); break;
      case T_ACT: l->f[0]=rf1(); l->f[1]=rf1(); break;
      case T_POOL: for(int k=0;k<4;k++) l->a[k]=ri32(); break;
      case T_GEMM: l->a[0]=ri32(); l->a[1]=ri32(); l->w=rf((size_t)l->a[0]*l->a[1]); l->b=rf((size_t)l->a[0]); break;
      case T_LNORM: l->f[0]=rf1(); l->n=(int)ru32(); l->w=rf((size_t)l->n); l->b=rf((size_t)l->n); break;
      case T_RELU: case T_SIGM: case T_FLAT: break;
      default: rdbad=1;
    }
  }
  *out=L; *nout=n;
}

/* NYXWW_FFT_V1: jendela diambil dari bobot STFT baris k=0 (wr[0][n] = window[n]); FFT dipakai HANYA bila bobot lain
 * terbukti = window*cos / window*sin (tanda wi bebas, daya tak terpengaruh). Kalau tidak cocok -> DFT lama. */
static double nyx_ms(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec*1e3+t.tv_nsec/1e6; }
static double pf_fft=0, pf_mfb=0; static long pf_n=0;   /* NYXWW_OPT: profil rinci mel */
static void fft_init(nyxww_t* w){
  w->use_fft=0;
  if(w->nfft!=512||w->nbin!=257) return;
  float amax=0; for(int n=0;n<512;n++){ w->win[n]=w->wr[n]; float a=fabsf(w->wr[n]); if(a>amax) amax=a; }
  if(!(amax>0)) return;
  float tol=1e-3f*amax;
  for(int n=0;n<512;n++) if(fabsf(w->wi[n])>tol) return;           /* wi[0] harus 0 */
  static const int ks[6]={1,2,37,128,255,256};
  double dot=0; { const float* b=w->wi+512; for(int n=0;n<512;n++) dot+=(double)b[n]*w->win[n]*sin(2.0*M_PI*n/512.0); }
  float sg=(dot>=0)?1.0f:-1.0f;
  for(int q=0;q<6;q++){ int k=ks[q]; const float *a=w->wr+(size_t)k*512,*b=w->wi+(size_t)k*512;
    for(int n=0;n<512;n++){ double ph=2.0*M_PI*(double)((k*n)&511)/512.0;
      if(fabs(a[n]-w->win[n]*cos(ph))>tol) return;
      if(fabs(b[n]-sg*w->win[n]*sin(ph))>tol) return; } }
  for(int i=0;i<256;i++){ w->tcos[i]=(float)cos(2.0*M_PI*i/512.0); w->tsin[i]=(float)(-sin(2.0*M_PI*i/512.0)); }
  for(int i=0;i<512;i++){ int r=0; for(int b=0;b<9;b++) if(i&(1<<b)) r|=1<<(8-b); w->brev[i]=(uint16_t)r; }
  w->use_fft=1;
}
static void fft512(const nyxww_t* w,float* re,float* im){
  for(int i=0;i<512;i++){ int j=w->brev[i]; if(j>i){ float t=re[i];re[i]=re[j];re[j]=t; t=im[i];im[i]=im[j];im[j]=t; } }
  for(int len=2;len<=512;len<<=1){ int h=len>>1, st=512/len;
    for(int i=0;i<512;i+=len) for(int j=0;j<h;j++){
      float cr=w->tcos[j*st], ci=w->tsin[j*st]; int p=i+j,q=p+h;
      float tr=re[q]*cr-im[q]*ci, ti=re[q]*ci+im[q]*cr;
      re[q]=re[p]-tr; im[q]=im[p]-ti; re[p]+=tr; im[p]+=ti; } }
}
void nyxww_prof(const nyxww_t* w,double* mel,double* emb,double* head,long* steps){ *mel=w->pm; *emb=w->pe; *head=w->ph; *steps=w->psteps; }
int  nyxww_uses_fft(const nyxww_t* w){ return w->use_fft; }

#ifdef NYXWW_RKNN   /* NYXWW_NPU_V1 */
static int  npu_try(nyxww_t* w,const char* path);
static void npu_free(nyxww_t* w);
#endif
static void prefill_silence(nyxww_t* w);
nyxww_t* nyxww_open(const char* path){
  FILE* f=fopen(path,"rb"); if(!f) return NULL;
  fseek(f,0,SEEK_END); long sz=ftell(f); fseek(f,0,SEEK_SET);
  void* blob=malloc((size_t)sz); if(!blob||fread(blob,1,(size_t)sz,f)!=(size_t)sz){ fclose(f); free(blob); return NULL; }
  fclose(f);
  nyxww_t* w=(nyxww_t*)calloc(1,sizeof(*w)); w->blob=blob;
  rd=(const uint8_t*)blob; rdend=rd+sz; rdbad=0;
  if(memcmp(rd,"NYXW",4)){ free(blob); free(w); return NULL; } rd+=4;
  if(ru32()!=1){ free(blob); free(w); return NULL; }
  w->nbin=(int)ru32(); w->nfft=(int)ru32(); w->hop=(int)ru32(); w->nmel=(int)ru32();
  w->wr=(float*)rf((size_t)w->nbin*w->nfft); w->wi=(float*)rf((size_t)w->nbin*w->nfft); w->melw=(float*)rf((size_t)w->nbin*w->nmel);
  load_layers(&w->emb,&w->nemb); load_layers(&w->head,&w->nhead);
  if(rdbad||w->nmel!=NMEL||w->nfft!=512||w->hop!=160){ free(w->emb); free(w->head); free(blob); free(w); return NULL; }
  { /* siapkan stage streaming */
    w->st=(struct stage*)calloc((size_t)w->nemb,sizeof(struct stage)); int C=1,W=NMEL; long mac=0;
    for(int i=0;i<w->nemb;i++){ struct stage* s=&w->st[i]; const layer_t* l=&w->emb[i]; s->type=l->type; s->l=l; s->ci=C; s->win=W; s->kh=1; s->sh=1;
      if(l->type==T_CONV){ s->kh=l->a[2]; s->co=l->a[0]; s->wout=W+l->a[5]+l->a[7]-l->a[3]+1; if(l->a[4]||l->a[6]){ free(w->st); free(w->emb); free(w->head); free(blob); free(w); return NULL; } /* pad waktu harus 0 */
        mac+=(long)s->co*s->wout*C*l->a[2]*l->a[3]; C=s->co; W=s->wout; }
      else if(l->type==T_POOL){ s->kh=l->a[0]; s->sh=l->a[2]; s->co=C; s->wout=(W-l->a[1])/l->a[3]+1; W=s->wout; }
      else { s->co=C; s->wout=W; }
      s->nq=0; s->q=(float*)calloc((size_t)(s->kh>0?s->kh:1)*s->ci*s->win,sizeof(float)); s->tmp=(float*)malloc(sizeof(float)*(size_t)(s->co>s->ci?s->co:s->ci)*(s->wout>s->win?s->wout:s->win));
    }
    w->macs=mac; if(C!=EMBD||W!=1){ free(w->emb); free(w->head); free(blob); free(w); return NULL; }
  }
  w->scrN=(size_t)24*MELH*NMEL;     /* aktivasi terbesar: 24 kanal x 76 x 32 */
  w->scrA=(float*)malloc(w->scrN*sizeof(float)); w->scrB=(float*)malloc(w->scrN*sizeof(float));
  fft_init(w);   /* NYXWW_FFT_V1 */
  { /* NYXWW_OPT: rentang bin tak-nol tiap mel; nol di luar rentang dilewati (jumlah sama, urutan k tetap naik) */
    long nzc=0; for(int m=0;m<NMEL;m++){ int lo=w->nbin,hi=0;
      for(int k=0;k<w->nbin;k++) if(w->melw[(size_t)k*NMEL+m]!=0.0f){ if(k<lo) lo=k; hi=k+1; }
      if(hi<=lo){ lo=0; hi=0; } w->mlo[m]=lo; w->mhi[m]=hi; nzc+=hi-lo; }
    fprintf(stderr,"nyxww: filterbank mel: %ld dari %d bin dihitung per frame\n",nzc,w->nbin*NMEL); }
  nyxww_reset(w);
#ifdef NYXWW_RKNN   /* NYXWW_NPU_V1: model NPU = <folder nyxww.bin>/nyxww_emb.rknn (tak ada -> CPU) */
  { char np[1024]; const char* sl=strrchr(path,'/'); size_t dl=sl?(size_t)(sl-path)+1:0;
    if(dl+16<sizeof np){ memcpy(np,path,dl); strcpy(np+dl,"nyxww_emb.rknn"); npu_try(w,np); } }
#endif
  fprintf(stderr,"nyxww: mel %s, embedding %s\n",w->use_fft?"FFT":"DFT",nyxww_uses_npu(w)?"NPU":"CPU");
  return w;
}
void nyxww_close(nyxww_t* w){ if(!w) return;
  if(pf_n>0&&w->psteps>0) fprintf(stderr,"nyxww: profil mel per langkah: FFT+daya %.2f ms | filterbank+log %.2f ms\n",pf_fft/(double)pf_n,pf_mfb/(double)pf_n);   /* NYXWW_OPT */
#ifdef NYXWW_RKNN
  npu_free(w);
#endif
  for(int i=0;i<w->nemb;i++){ free(w->st[i].q); free(w->st[i].tmp); } free(w->st); free(w->scrA); free(w->scrB); free(w->emb); free(w->head); free(w->blob); free(w); }
void nyxww_reset(nyxww_t* w){
  w->rawn=0; memset(w->tail,0,sizeof(w->tail)); memset(w->raw,0,sizeof(w->raw));
  w->nmelframes=0; prefill_silence(w);
}

/* ---- mel: 1760 sampel -> 8 frame x 32 ---- */
static void mel_chunk(nyxww_t* w,const float* x,float out[NF][NMEL]){
  float mx=-1e30f; float pwa[NF][257]; double pf0=nyx_ms();
  if(w->use_fft){   /* NYXWW_FFT_V1: dua frame nyata dalam satu FFT kompleks (z = x1 + j*x2) */
    for(int fr=0;fr<NF;fr+=2){
      const float *s1=x+fr*160,*s2=x+(fr+1)*160; float zr[512],zi[512];
      for(int n=0;n<512;n++){ zr[n]=s1[n]*w->win[n]; zi[n]=s2[n]*w->win[n]; }
      fft512(w,zr,zi);
      for(int k=0;k<257;k++){ int nk=(512-k)&511;
        float ar=0.5f*(zr[k]+zr[nk]), ai=0.5f*(zi[k]-zi[nk]);
        float br=0.5f*(zi[k]+zi[nk]), bi=-0.5f*(zr[k]-zr[nk]);
        pwa[fr][k]=ar*ar+ai*ai; pwa[fr+1][k]=br*br+bi*bi; }
    }
  } else {
    for(int fr=0;fr<NF;fr++){
      const float* s=x+fr*160;
      for(int k=0;k<w->nbin;k++){
        const float *a=w->wr+(size_t)k*512,*b=w->wi+(size_t)k*512; float re=0,im=0;
        for(int n=0;n<512;n++){ re+=a[n]*s[n]; im+=b[n]*s[n]; }
        pwa[fr][k]=re*re+im*im;
      }
    }
  }
  double pf1=nyx_ms();
  for(int fr=0;fr<NF;fr++){
    const float* pw=pwa[fr];
    for(int m=0;m<NMEL;m++){
      float v=0; for(int k=w->mlo[m];k<w->mhi[m];k++) v+=pw[k]*w->melw[(size_t)k*NMEL+m];   /* NYXWW_OPT */
      if(v<1.0000000133514320e-10f) v=1.0000000133514320e-10f;
      v=logf(v)*10.0f/2.3025851249694824f;
      out[fr][m]=v; if(v>mx) mx=v;
    }
  }
  pf_fft+=pf1-pf0; pf_mfb+=nyx_ms()-pf1; pf_n++;
  float lo=mx-80.0f;
  for(int fr=0;fr<NF;fr++) for(int m=0;m<NMEL;m++){ float v=out[fr][m]; if(v<lo) v=lo; out[fr][m]=v/10.0f+2.0f; }
}

/* ---- embedding: 76x32 -> 96 ---- */
static void conv(const layer_t* l,const float* in,int ci,int H,int W,float* out,int* oH,int* oW){
  int co=l->a[0],kh=l->a[2],kw=l->a[3],pt=l->a[4],pl=l->a[5],pb=l->a[6],pr=l->a[7];
  int OH=H+pt+pb-kh+1, OW=W+pl+pr-kw+1;
  for(int o=0;o<co;o++){
    float* op=out+(size_t)o*OH*OW; float bv=l->b[o];
    for(int i=0;i<OH*OW;i++) op[i]=bv;
    for(int c=0;c<ci;c++){
      const float* ip=in+(size_t)c*H*W; const float* wp=l->w+(((size_t)o*ci+c)*kh)*kw;
      for(int dy=0;dy<kh;dy++) for(int dx=0;dx<kw;dx++){
        float wv=wp[dy*kw+dx];
        for(int y=0;y<OH;y++){
          int iy=y+dy-pt; if(iy<0||iy>=H) continue;
          int x0=pl-dx; if(x0<0) x0=0; int x1=W+pl-dx; if(x1>OW) x1=OW;   /* x di [x0,x1): ix=x+dx-pl dlm [0,W) */
          const float* ir=ip+(size_t)iy*W+(x0+dx-pl); float* orow=op+(size_t)y*OW+x0;
          for(int x=0;x<x1-x0;x++) orow[x]+=wv*ir[x];
        }
      }
    }
  }
  *oH=OH; *oW=OW;
}
static void pool(const layer_t* l,const float* in,int C,int H,int W,float* out,int* oH,int* oW){
  int kh=l->a[0],kw=l->a[1],sh=l->a[2],sw=l->a[3];
  int OH=(H-kh)/sh+1, OW=(W-kw)/sw+1;
  for(int c=0;c<C;c++) for(int y=0;y<OH;y++) for(int x=0;x<OW;x++){
    float m=-1e30f;
    for(int dy=0;dy<kh;dy++) for(int dx=0;dx<kw;dx++){ float v=in[((size_t)c*H+y*sh+dy)*W+x*sw+dx]; if(v>m) m=v; }
    out[((size_t)c*OH+y)*OW+x]=m;
  }
  *oH=OH; *oW=OW;
}
static __attribute__((unused)) void embed(nyxww_t* w,float* out96){   /* jalur jendela penuh: hanya untuk verifikasi (-DNYXWW_CHECK_FULL) */
  float *a=w->scrA,*b=w->scrB; int C=1,H=MELH,W=NMEL;
  memcpy(a,w->melbuf,sizeof(float)*MELH*NMEL);
  for(int i=0;i<w->nemb;i++){
    const layer_t* l=&w->emb[i]; int oH=H,oW=W;
    if(l->type==T_CONV){ conv(l,a,C,H,W,b,&oH,&oW); C=l->a[0]; H=oH; W=oW; float* t=a;a=b;b=t; }
    else if(l->type==T_ACT){ size_t n=(size_t)C*H*W; float al=l->f[0],fl=l->f[1]; for(size_t k=0;k<n;k++){ float v=a[k]; if(v<0) v*=al; if(v<fl) v=fl; a[k]=v; } }
    else if(l->type==T_POOL){ pool(l,a,C,H,W,b,&oH,&oW); H=oH; W=oW; float* t=a;a=b;b=t; }
  }
  /* sisa: C=96,H=1,W=1 */
  for(int k=0;k<EMBD;k++) out96[k]=a[k];
}

/* ---- NYXWW_NPU_V1 / NYXWW_NPU_FIX1: embedding di NPU. Masukan = jendela mel 76x32 (sama dgn embed()), keluaran 96 float (dikuantisasi INT8 di NPU). ---- */
#ifdef NYXWW_RKNN
static void npu_free(nyxww_t* w){
  if(w->nimem){ rknn_destroy_mem(w->nctx,w->nimem); w->nimem=NULL; }
  if(w->nomem){ rknn_destroy_mem(w->nctx,w->nomem); w->nomem=NULL; }
  if(w->nctx){ rknn_destroy(w->nctx); w->nctx=0; }
  free(w->nbuf); w->nbuf=NULL; w->npu_ok=0;
}
static void npu_mkmel(nyxww_t* w,int t){      /* NYXWW_NPU_FIX4: jendela uji-diri buatan (rentang ~2..11.5 seperti mel asli) */
  for(int y=0;y<MELH;y++) for(int x=0;x<NMEL;x++)
    w->melbuf[y][x]=7.5f+2.5f*sinf(0.21f*y+0.37f*x+1.3f*t)+1.5f*sinf(0.11f*x*(t+1)-0.05f*y)-1.5f*(float)x/NMEL;
}
static void npu_fill(nyxww_t* w,const float* mel){   /* NYXWW_NPU_FIX4: tata letak masukan = w->nilay (dipilih uji-diri) */
  const rknn_tensor_attr* a=&w->nin; const float inv=1.0f/a->scale; const int zp=(int)a->zp, un=(a->type==RKNN_TENSOR_UINT8);
  const int lo=un?0:-128, hi=un?255:127; uint8_t* d=(uint8_t*)w->nimem->virt_addr;
  const size_t tot=a->size_with_stride?(size_t)a->size_with_stride:(size_t)a->n_elems;
  int C2=(a->n_dims==5&&a->dims[4]>0)?(int)a->dims[4]:16, Cp=(int)(tot/NMEL); if(Cp<MELH) Cp=MELH;
  const int wsn=(a->w_stride>NMEL)?(int)a->w_stride:NMEL;   /* NYXWW_NPU_FIX5 */
  int zq=zp<lo?lo:(zp>hi?hi:zp); memset(d,(uint8_t)zq,tot);          /* kanal sisa = nol riil */
  for(int y=0;y<MELH;y++) for(int x=0;x<NMEL;x++){
    size_t off;
    switch(w->nilay){
      case 0:  off=((size_t)(y/C2)*NMEL+(size_t)x)*C2+(size_t)(y%C2); break;   /* NC1HWC2: C1=ceil(76/C2), H=32, W=1 */
      case 1:  off=(size_t)x*Cp+(size_t)y; break;                              /* NHWC, kanal dipadatkan (80) */
      case 2:  off=(size_t)x*MELH+(size_t)y; break;                            /* NHWC polos 76 */
      case 4:  off=(size_t)y*wsn+(size_t)x; break;                             /* 1 kanal, H=76, W=32, w_stride native (model tanpa Reshape) */
      default: off=(size_t)y*NMEL+(size_t)x; break;                            /* 1 kanal, H=76, W=32 */
    }
    int q=(int)lrintf(mel[y*NMEL+x]*inv)+zp; if(q<lo) q=lo; if(q>hi) q=hi;
    if(off<tot) d[off]=(uint8_t)q;
  }
}
static int npu_embed_api(nyxww_t* w,float* e){   /* NYXWW_API: API umum, runtime yang mengurus kuantisasi/tata letak/cache */
  rknn_input in; memset(&in,0,sizeof in);
  in.index=0; in.type=RKNN_TENSOR_FLOAT32; in.fmt=RKNN_TENSOR_NHWC; in.size=(uint32_t)(sizeof(float)*MELH*NMEL); in.buf=&w->melbuf[0][0]; in.pass_through=0;
  if(rknn_inputs_set(w->nctx,1,&in)<0) return 0;
  if(rknn_run(w->nctx,NULL)<0) return 0;
  rknn_output out; memset(&out,0,sizeof out); out.index=0; out.want_float=1;
  if(rknn_outputs_get(w->nctx,1,&out,NULL)<0) return 0;
  int ok=(out.buf&&out.size>=sizeof(float)*EMBD);
  if(ok) memcpy(e,out.buf,sizeof(float)*EMBD);
  rknn_outputs_release(w->nctx,1,&out);
  return ok;
}
static int h24_embed(nyxww_t* w,float* e);   /* NYXWW_PERM */
static int npu_embed(nyxww_t* w,float* e){      /* 1 = ok */
  if(w->h24) return h24_embed(w,e);   /* NYXWW_PERM */
  if(!w->nzc) return npu_embed_api(w,e);
  npu_fill(w,&w->melbuf[0][0]);
  rknn_mem_sync(w->nctx,w->nimem,RKNN_MEMORY_SYNC_TO_DEVICE);
  if(rknn_run(w->nctx,NULL)<0) return 0;
  rknn_mem_sync(w->nctx,w->nomem,RKNN_MEMORY_SYNC_FROM_DEVICE);
  const int8_t* o=(const int8_t*)w->nomem->virt_addr; const float sc=w->nout.scale; const int zp=(int)w->nout.zp;
  const size_t osz=w->nout.size_with_stride?(size_t)w->nout.size_with_stride:(size_t)EMBD; const size_t st=w->nostr>0?(size_t)w->nostr:1;
  for(int k=0;k<EMBD;k++){ size_t i=(size_t)k*st; int v=(i<osz)?(int)o[i]:zp; e[k]=(float)(v-zp)*sc; }
  return 1;
}
#pragma weak rknn_create_mem2
static void npu_decode(nyxww_t* w,float* e){      /* NYXWW_VARIANTS */
  const int8_t* o=(const int8_t*)w->nomem->virt_addr; const float sc=w->nout.scale; const int zp=(int)w->nout.zp;
  const size_t osz=w->nout.size_with_stride?(size_t)w->nout.size_with_stride:(size_t)EMBD; const size_t st=w->nostr>0?(size_t)w->nostr:1;
  for(int k=0;k<EMBD;k++){ size_t i=(size_t)k*st; int v=(i<osz)?(int)o[i]:zp; e[k]=(float)(v-zp)*sc; }
}
static int npu_embed_v(nyxww_t* w,float* e,int v,rknn_tensor_mem* ni2,rknn_tensor_mem* no2){
  rknn_tensor_mem* ni=w->nimem; rknn_tensor_mem* no=w->nomem; static uint8_t stage[1<<16];
  if(v==5){ w->nimem=ni2; w->nomem=no2; }
  const size_t tot=w->nin.size_with_stride?(size_t)w->nin.size_with_stride:(size_t)w->nin.n_elems;
  if(v==4){ void* p=w->nimem->virt_addr; w->nimem->virt_addr=stage; npu_fill(w,&w->melbuf[0][0]); w->nimem->virt_addr=p; memcpy(p,stage,tot); }
  else npu_fill(w,&w->melbuf[0][0]);
  if(v!=2) rknn_mem_sync(w->nctx,w->nimem,RKNN_MEMORY_SYNC_TO_DEVICE);
  if(v==3) rknn_set_io_mem(w->nctx,w->nimem,&w->nin);
  if(v==6) usleep(20000);
  int rc=rknn_run(w->nctx,NULL);
  if(v==1&&rc>=0) rc=rknn_run(w->nctx,NULL);
  if(rc>=0){ if(v!=2) rknn_mem_sync(w->nctx,w->nomem,RKNN_MEMORY_SYNC_FROM_DEVICE); npu_decode(w,e); }
  w->nimem=ni; w->nomem=no; return rc>=0;
}
static void npu_variants(nyxww_t* w,float ec[3][EMBD]){
  static const char* nm[7]={"baseline","run dua kali","tanpa sync","set_io_mem tiap run","salin sekali (memcpy)","memori non-cacheable","tunda 20ms"};
  w->nilay=4; w->nostr=1;
  rknn_tensor_mem* ni2=NULL; rknn_tensor_mem* no2=NULL;
  if(rknn_create_mem2){ ni2=rknn_create_mem2(w->nctx,w->nin.size_with_stride,RKNN_FLAG_MEMORY_NON_CACHEABLE); no2=rknn_create_mem2(w->nctx,w->nout.size_with_stride,RKNN_FLAG_MEMORY_NON_CACHEABLE); }
  for(int v=0;v<7;v++){
    if(v==5){ if(!ni2||!no2){ fprintf(stderr,"nyxww: varian %d %s: create_mem2 tak tersedia\n",v,nm[v]); continue; }
      rknn_set_io_mem(w->nctx,ni2,&w->nin); rknn_set_io_mem(w->nctx,no2,&w->nout); }
    else { rknn_set_io_mem(w->nctx,w->nimem,&w->nin); rknn_set_io_mem(w->nctx,w->nomem,&w->nout); }
    double cs[3];
    for(int t=0;t<3;t++){
      float en[EMBD]; npu_mkmel(w,t);
      if(!npu_embed_v(w,en,v,ni2,no2)){ cs[t]=-1.0; continue; }
      double dt=0,na=0,nb=0; for(int k=0;k<EMBD;k++){ dt+=(double)ec[t][k]*en[k]; na+=(double)ec[t][k]*ec[t][k]; nb+=(double)en[k]*en[k]; }
      cs[t]=dt/(sqrt(na*nb)+1e-12);
    }
    fprintf(stderr,"nyxww: varian %d %-22s cosine t0=%.4f t1=%.4f t2=%.4f\n",v,nm[v],cs[0],cs[1],cs[2]);
  }
}
static void npu_sweep_one(nyxww_t* w,const char* nm,size_t tot){      /* NYXWW_SWEEP */
  for(int rep=0;rep<2;rep++){
    rknn_mem_sync(w->nctx,w->nimem,RKNN_MEMORY_SYNC_TO_DEVICE);
    int rr=rknn_run(w->nctx,NULL); rknn_mem_sync(w->nctx,w->nomem,RKNN_MEMORY_SYNC_FROM_DEVICE);
    const int8_t* o=(const int8_t*)w->nomem->virt_addr;
    fprintf(stderr,"nyxww: SWEEP %s #%d rr=%d o=",nm,rep,rr); for(int k=0;k<12;k++) fprintf(stderr,"%d ",(int)o[k]); fprintf(stderr,"\n");
  }
  (void)tot;
}
/* NYXWW_RAMP: pola unik per piksel; kalau checksum keluaran sama untuk semua pola = NPU mengabaikan masukan */
static long npu_ramp_run(nyxww_t* w,const char* nm){
  rknn_mem_sync(w->nctx,w->nimem,RKNN_MEMORY_SYNC_TO_DEVICE);
  int rr=rknn_run(w->nctx,NULL); rknn_mem_sync(w->nctx,w->nomem,RKNN_MEMORY_SYNC_FROM_DEVICE);
  const int8_t* o=(const int8_t*)w->nomem->virt_addr; long cs=0;
  for(int k=0;k<EMBD;k++) cs+=(long)o[k]*(k+1);
  fprintf(stderr,"nyxww: RAMP %-10s rr=%d cs=%ld o=",nm,rr,cs); for(int k=0;k<8;k++) fprintf(stderr,"%d ",(int)o[k]); fprintf(stderr,"\n");
  return cs;
}
static void npu_ramp(nyxww_t* w){
  const size_t tot=w->nin.size_with_stride?(size_t)w->nin.size_with_stride:(size_t)w->nin.n_elems;
  const int wsn=(w->nin.w_stride>NMEL)?(int)w->nin.w_stride:NMEL; uint8_t* d=(uint8_t*)w->nimem->virt_addr; long cs[7]; int n=0;
  fprintf(stderr,"nyxww: RAMP mulai tot=%u wsn=%d in: virt=%p fd=%d size=%u flags=%u | out: virt=%p fd=%d size=%u flags=%u\n",(unsigned)tot,wsn,
    (void*)w->nimem->virt_addr,(int)w->nimem->fd,(unsigned)w->nimem->size,(unsigned)w->nimem->flags,
    (void*)w->nomem->virt_addr,(int)w->nomem->fd,(unsigned)w->nomem->size,(unsigned)w->nomem->flags);
  for(int p=0;p<7;p++){
    static const char* nm[7]={"rampA","rampB(+1)","rampC(1px)","nol","px(0,0)","px(75,31)","acak"}; unsigned lcg=12345u;
    memset(d,0,tot);
    for(int y=0;y<MELH;y++) for(int x=0;x<NMEL;x++){ int v=0; size_t off=(size_t)y*wsn+(size_t)x;
      switch(p){ case 0: v=(y*7+x*3)&0x7F; break; case 1: v=((y*7+x*3)+1)&0x7F; break;
        case 2: v=(y*7+x*3)&0x7F; if(y==38&&x==16) v=120; break; case 3: v=0; break;
        case 4: v=(y==0&&x==0)?100:0; break; case 5: v=(y==75&&x==31)?100:0; break;
        default: lcg=lcg*1664525u+1013904223u; v=(int)((lcg>>16)&0xFF)-128; break; }
      d[off]=(uint8_t)v; }
    if(p==0) fprintf(stderr,"nyxww: RAMP baca-balik masukan[0..7]=%d %d %d %d %d %d %d %d\n",(int)(int8_t)d[0],(int)(int8_t)d[1],(int)(int8_t)d[2],(int)(int8_t)d[3],(int)(int8_t)d[4],(int)(int8_t)d[5],(int)(int8_t)d[6],(int)(int8_t)d[7]);
    cs[n++]=npu_ramp_run(w,nm[p]);
  }
  { int same=0; for(int i=1;i<7;i++) if(i!=3&&i!=4&&i!=5&&cs[i]==cs[0]) same++;
    int dist=0; for(int i=0;i<7;i++){ int dup=0; for(int j=0;j<i;j++) if(cs[j]==cs[i]) dup=1; if(!dup) dist++; }
    fprintf(stderr,"nyxww: RAMP ringkas: %d checksum berbeda dari 7 pola%s\n",dist,(dist<=2)?" -> MASUKAN DIABAIKAN NPU":" -> masukan terbaca"); (void)same; }
}
/* NYXWW_CMP: CPU vs NPU pada jendela mel dari audio sintetis (mirip kalibrasi) lewat mel_chunk yang dipakai aliran nyata */
static float cmp_u(unsigned* s){ *s=*s*1664525u+1013904223u; return (float)((*s>>8)&0xFFFFFF)/16777216.0f; }
static double cmp_cos(const float* a,const float* b){ double d=0,na=0,nb=0; for(int k=0;k<EMBD;k++){ d+=(double)a[k]*b[k]; na+=(double)a[k]*a[k]; nb+=(double)b[k]*b[k]; } return d/(sqrt(na*nb)+1e-12); }
static void npu_cmp(nyxww_t* w){
  enum { NS=6, NA=1280*10+480+512 };
  static float aud[NA]; static float win[80][NMEL]; static float ec[NS][EMBD], en[2][NS][EMBD];
  static const int lay[2]={4,1};
  for(int s=0;s<NS;s++){
    unsigned st=1000u+(unsigned)s*77u;
    float f0b=90.f+120.f*cmp_u(&st), fm=2.f+3.f*cmp_u(&st), amp=powf(10.f,2.5f+1.8f*cmp_u(&st))*0.3f, nz=powf(10.f,1.f+2.5f*cmp_u(&st));
    double ph=0;
    for(int i=0;i<NA;i++){ double t=i/16000.0; ph+=6.283185307*(f0b+20.0*sin(6.283185307*0.7*t))/16000.0;
      double sg=0; for(int k=1;k<20;k++) sg+=sin(k*ph)/k;
      double e=sin(6.283185307*fm*t); if(e<0) e=0; e*=e;
      float u1=cmp_u(&st)+1e-7f,u2=cmp_u(&st); float g=sqrtf(-2.f*logf(u1))*cosf(6.2831853f*u2);
      aud[i]=(float)(amp*sg*e)+nz*g; }
    for(int c=0;c<10;c++) mel_chunk(w,aud+(size_t)c*1280,&win[c*8]);
    memcpy(w->melbuf,&win[4][0],sizeof(float)*MELH*NMEL);
    float mn=1e9f,mx=-1e9f; for(int y=0;y<MELH;y++) for(int x=0;x<NMEL;x++){ float v=w->melbuf[y][x]; if(v<mn) mn=v; if(v>mx) mx=v; }
    embed(w,ec[s]);
    for(int l=0;l<2;l++){ w->nilay=lay[l]; w->nostr=1; if(!npu_embed(w,en[l][s])) memset(en[l][s],0,sizeof en[l][s]); }
    fprintf(stderr,"nyxww: CMP s%d mel[%.1f..%.1f] cosCPU-NPU lay4=%.4f lay1=%.4f\n",s,mn,mx,cmp_cos(ec[s],en[0][s]),cmp_cos(ec[s],en[1][s]));
    if(s==0) fprintf(stderr,"nyxww: CMP s0 CPU=[%.1f %.1f %.1f %.1f] NPU4=[%.1f %.1f %.1f %.1f]\n",ec[0][0],ec[0][1],ec[0][2],ec[0][3],en[0][0][0],en[0][0][1],en[0][0][2],en[0][0][3]);
  }
  { double bc=0,bn=0; int m=0; for(int i=0;i<NS;i++) for(int j=i+1;j<NS;j++){ bc+=cmp_cos(ec[i],ec[j]); bn+=cmp_cos(en[0][i],en[0][j]); m++; }
    fprintf(stderr,"nyxww: CMP dasar: rata2 cos antar-jendela CPU=%.4f NPU(lay4)=%.4f\n",bc/m,bn/m); }
}
static void npu_sweep(nyxww_t* w){
  const size_t tot=w->nin.size_with_stride?(size_t)w->nin.size_with_stride:(size_t)w->nin.n_elems;
  const int wsn=(w->nin.w_stride>NMEL)?(int)w->nin.w_stride:NMEL; uint8_t* d=(uint8_t*)w->nimem->virt_addr; char nm[48];
  fprintf(stderr,"nyxww: SWEEP mulai tot=%u wsn=%d zp_in=%d scale_in=%.6f zp_out=%d scale_out=%.6f\n",(unsigned)tot,wsn,(int)w->nin.zp,(double)w->nin.scale,(int)w->nout.zp,(double)w->nout.scale);
  for(int c=-128;c<=127;c+=8){ memset(d,(uint8_t)c,tot); snprintf(nm,sizeof nm,"konstan%d",c); npu_sweep_one(w,nm,tot); }
  memset(d,(uint8_t)127,tot); snprintf(nm,sizeof nm,"konstan127"); npu_sweep_one(w,nm,tot);
  static const int a[4]={100,0,100,0}, b[4]={0,100,0,100};
  for(int p=0;p<4;p++){
    memset(d,0,tot);
    for(int y=0;y<MELH;y++) for(int x=0;x<NMEL;x++){
      int top=(p<2)?(y<MELH/2):(x<NMEL/2);   /* p0,p1: atas/bawah ; p2,p3: kiri/kanan */
      d[(size_t)y*(size_t)wsn+(size_t)x]=(uint8_t)(top?a[p]:b[p]);
    }
    snprintf(nm,sizeof nm,"%s%s",(p<2)?"baris":"kolom",(p&1)?"_balik":""); npu_sweep_one(w,nm,tot);
  }
}
/* NYXWW_H24: hybrid. Layer 1 (konv 1->24, 3x3, LeakyRelu 0.2, batas bawah -0.4) dihitung CPU; sisa model di NPU (masukan 24 kanal 74x32). Uji: NYXWW_H24=1 */
static const float h24_w[24][9]={
  {-0.37210387f,-0.231535241f,-0.235642999f,0.660972595f,0.616113424f,1.38231122f,0.164972201f,-1.97316957f,-0.0119178304f},
  {-0.16457507f,1.8504349f,0.61939168f,-0.0980576575f,0.704855084f,0.0708566308f,0.239515454f,-2.43645692f,-0.785963953f},
  {0.36569643f,0.436253756f,-0.0263406932f,0.239496931f,0.0169685706f,0.529821157f,-1.18651175f,-0.374228537f,-0.00115600275f},
  {-0.0774820819f,-2.48323202f,2.64894867f,-0.0756117925f,-0.237791479f,-0.197214514f,-0.335775256f,3.29955602f,-2.54139781f},
  {0.506901085f,-0.0846368521f,-0.373405814f,0.953796506f,0.40335685f,-1.61843586f,-1.48815906f,-0.752108395f,2.45269179f},
  {0.133170858f,-0.106504984f,-0.636082351f,-0.675563097f,-1.29203594f,3.69445395f,0.288175762f,0.0431323685f,-1.44874644f},
  {1.08099544f,-0.576034188f,-0.347980648f,1.69838214f,-0.469829947f,-0.377069682f,-0.792773962f,-0.86330086f,0.647611797f},
  {-0.706985533f,3.44796395f,-1.8067472f,-0.104056433f,-0.261103421f,-0.316787332f,0.248196334f,-2.61288166f,2.11240125f},
  {0.74274987f,-0.281752378f,-0.669538796f,0.461695611f,0.262506157f,-0.365986854f,-2.1412437f,3.05217409f,-1.06060433f},
  {-0.236285493f,0.157343045f,0.0903512761f,-0.825781047f,-0.0371498019f,0.935851157f,-0.495157629f,0.192276642f,0.218551859f},
  {-0.752224505f,1.35142851f,1.11592412f,0.28965959f,-1.30547357f,-0.42699191f,0.256485134f,-0.275926918f,-0.252880394f},
  {-0.234885633f,-0.13868162f,-0.0262906514f,-0.132654831f,0.211817026f,-0.520343125f,-0.0540053472f,-1.68974292f,2.58478713f},
  {-1.51468873f,1.23260915f,-0.170103431f,-0.982541025f,2.04673576f,-0.882271051f,1.75454569f,-0.765604258f,-0.71868223f},
  {0.276863456f,-0.13678892f,-0.0356235802f,0.82077384f,-0.0312000867f,-1.0470767f,0.211530253f,-0.0301299691f,-0.0283483341f},
  {-0.710384011f,-0.333904386f,-1.08459044f,2.21321821f,-0.295091033f,2.13808179f,-1.94361186f,0.689685047f,-0.673403382f},
  {-0.159452498f,0.167161688f,-0.0266295616f,-0.92078054f,0.712309718f,-0.349808097f,-1.74694371f,4.4201684f,-2.09602547f},
  {0.0502222553f,-1.75942612f,-0.436005771f,-0.499675423f,3.32567739f,0.878468513f,0.414596945f,-1.43225884f,-0.541598856f},
  {0.572438538f,-0.106432885f,0.0614082105f,-2.63821292f,0.810260952f,-0.0218181517f,2.46469522f,-1.17073178f,0.0283926949f},
  {0.129624531f,1.63875246f,0.00568360556f,0.156154737f,-1.06253183f,-0.379401892f,-0.25968349f,0.275228679f,-0.503826857f},
  {0.0987316966f,-1.61492383f,-0.713162363f,0.160196751f,-0.75743705f,-0.000661888043f,-0.302644789f,2.31050515f,0.819396019f},
  {-0.12166433f,0.231899574f,-0.113610037f,-1.53703845f,1.14925027f,-0.694129646f,-0.604667902f,0.82089138f,0.869069159f},
  {-0.0427421369f,-0.0877552181f,0.143867522f,1.44131744f,-1.15675735f,0.708649337f,0.612608612f,-0.815158427f,-0.804029763f},
  {-0.518123209f,-0.604417503f,0.0416406579f,-0.50266391f,0.0296420529f,-0.825918317f,1.92087817f,0.528843343f,-0.0698812231f},
  {-0.17340517f,-0.154389903f,0.407510102f,-0.0462597273f,-0.944358468f,0.418849111f,0.951062918f,-0.804753006f,0.345744103f}
};
static const float h24_b[24]={ -1.62478375f,-0.017404139f,3.13651752f,1.32155418f,-0.211312503f,-0.833758593f,-2.10121918f,0.432749689f,-0.575299978f,-0.027107209f,0.0941752493f,-0.79160285f,-0.676786482f,0.301980823f,-1.42455518f,-1.94184911f,-0.36327228f,0.133428186f,-0.0666308701f,1.87321234f,2.20634103f,1.24096942f,0.347382784f,2.22959805f };
#define H24H 74
static void h24_conv1(const float* mel,float* out){   /* NYXWW_CONV: mel diberi bingkai nol kiri-kanan, loop dalam tanpa cabang (urutan jumlah sama = hasil sama) */
  static float pm[MELH][NMEL+2];
  for(int y=0;y<MELH;y++){ pm[y][0]=0.f; memcpy(&pm[y][1],mel+(size_t)y*NMEL,sizeof(float)*NMEL); pm[y][NMEL+1]=0.f; }
  for(int c=0;c<24;c++){
    const float* w=h24_w[c]; const float b=h24_b[c];
    for(int y=0;y<H24H;y++){
      const float* r0=pm[y]; const float* r1=pm[y+1]; const float* r2=pm[y+2]; float* o=out+((size_t)c*H24H+y)*NMEL;
      for(int x=0;x<NMEL;x++){
        float s=b;
        s+=w[0]*r0[x]; s+=w[1]*r0[x+1]; s+=w[2]*r0[x+2];
        s+=w[3]*r1[x]; s+=w[4]*r1[x+1]; s+=w[5]*r1[x+2];
        s+=w[6]*r2[x]; s+=w[7]*r2[x+1]; s+=w[8]*r2[x+2];
        if(s<0.f) s*=0.2f;   /* LeakyRelu alpha=0.2 */
        if(s<-0.4f) s=-0.4f; /* Max(., -0.4) */
        o[x]=s;
      }
    }
  }
}
static int cut_in=0, cut_full=0; static const uint8_t* cut_mem=NULL; static long cut_sz=0; static double cut_worst=-9.0; static const char* cut_name="";   /* NYXWW_CUT / NYXWW_MAXFIX */
static void h24_fill(nyxww_t* w,const float* a24,int lay){   /* lay 0=NCHW planar, 1=NHWC (kanal dipadatkan), 2=NC1HWC2 */
  const rknn_tensor_attr* a=&w->nin; const float inv=1.0f/a->scale; const int zp=(int)a->zp, un=(a->type==RKNN_TENSOR_UINT8);
  const int lo=un?0:-128, hi=un?255:127; uint8_t* d=(uint8_t*)w->nimem->virt_addr;
  const size_t tot=a->size_with_stride?(size_t)a->size_with_stride:(size_t)a->n_elems;
  const int Ws=(a->w_stride>NMEL)?(int)a->w_stride:NMEL;
  int Cp=(int)(tot/((size_t)H24H*(size_t)Ws)); if(Cp<24) Cp=24;
  int C2=(a->n_dims==5&&a->dims[4]>0)?(int)a->dims[4]:8;
  int zq=zp<lo?lo:(zp>hi?hi:zp); memset(d,(uint8_t)zq,tot);
  for(int c=0;c<24;c++) for(int y=0;y<H24H;y++) for(int x=0;x<NMEL;x++){
    size_t off;
    switch(lay){
      case 0:  off=((size_t)c*H24H+(size_t)y)*(size_t)Ws+(size_t)x; break;
      case 1:  off=((size_t)y*(size_t)Ws+(size_t)x)*(size_t)Cp+(size_t)c; break;
      default: off=((((size_t)(c/C2)*H24H+(size_t)y)*(size_t)Ws+(size_t)x)*(size_t)C2)+(size_t)(c%C2); break;
    }
    int q=(int)lrintf(a24[((size_t)c*H24H+y)*NMEL+x]*inv)+zp; if(q<lo) q=lo; if(q>hi) q=hi;
    if(off<tot) d[off]=(uint8_t)q;
  }
}
static int h24_rc=0, h24_nz=0; static int h24_raw[8];   /* NYXWW_H24D */
static long h24_us=0; static int h24_sent=0;   /* NYXWW_H24E */
static int h24_dbg=1;   /* NYXWW_OPT: 1 = sentinel + diagnostik keluaran tiap run (uji-diri/probe, atau NYXWW_DEBUG=1); 0 = jalur produksi */
static int h24_run(nyxww_t* w,float* e){
  rknn_mem_sync(w->nctx,w->nimem,RKNN_MEMORY_SYNC_TO_DEVICE);
  if(h24_dbg){ size_t osz=w->nout.size_with_stride?(size_t)w->nout.size_with_stride:(size_t)EMBD; memset(w->nomem->virt_addr,0x55,osz); rknn_mem_sync(w->nctx,w->nomem,RKNN_MEMORY_SYNC_TO_DEVICE); }   /* NYXWW_H24E: sentinel */
  struct timespec t0,t1; clock_gettime(CLOCK_MONOTONIC,&t0);
  h24_rc=rknn_run(w->nctx,NULL); clock_gettime(CLOCK_MONOTONIC,&t1); h24_us=(long)((t1.tv_sec-t0.tv_sec)*1000000L+(t1.tv_nsec-t0.tv_nsec)/1000L);
  h24_nz=-1; h24_sent=-1; for(int k=0;k<8;k++) h24_raw[k]=0;
  if(h24_rc<0) return 0;
  rknn_mem_sync(w->nctx,w->nomem,RKNN_MEMORY_SYNC_FROM_DEVICE);
  if(h24_dbg){ const int8_t* o=(const int8_t*)w->nomem->virt_addr; h24_nz=0; h24_sent=0; for(int k=0;k<EMBD;k++){ if((int)o[k]!=(int)w->nout.zp) h24_nz++; if((int)o[k]==0x55) h24_sent++; } for(int k=0;k<8;k++) h24_raw[k]=(int)o[k]; }
  npu_decode(w,e); return 1;
}
/* NYXWW_H24D: probe masukan konstan/acak; keluaran harus berubah kalau NPU memakai masukan */
static void h24_probe(nyxww_t* w){
  static const int pv[5]={-128,-126,0,64,127}; uint8_t* d=(uint8_t*)w->nimem->virt_addr; const size_t tot=(size_t)w->nin.size_with_stride; float tmp[EMBD];
  fprintf(stderr,"nyxww: H24 probe: zp keluaran=%d skala=%g\n",(int)w->nout.zp,(double)w->nout.scale);
  for(int p=0;p<6;p++){
    if(p<5) memset(d,(uint8_t)pv[p],tot); else { unsigned st=4242u; for(size_t i=0;i<tot;i++) d[i]=(uint8_t)(cmp_u(&st)*256.f); }
    int ok=h24_run(w,tmp);
    fprintf(stderr,"nyxww: H24 probe masukan=%s%d rc=%d ok=%d us=%ld sentinel=%d/96 bukan-zp=%d/96 mentah=%d %d %d %d %d %d %d %d\n",p<5?"":"acak",p<5?pv[p]:0,h24_rc,ok,h24_us,h24_sent,h24_nz,
      h24_raw[0],h24_raw[1],h24_raw[2],h24_raw[3],h24_raw[4],h24_raw[5],h24_raw[6],h24_raw[7]); }
}
static void npu_h24(nyxww_t* w){
  enum { NS=6, NA=1280*10+480+512 };
  static float aud[NA]; static float win[80][NMEL]; static float ec[NS][EMBD], eh[3][NS][EMBD]; static float a24[24*H24H*NMEL];
  const rknn_tensor_attr* a=&w->nin;
  fprintf(stderr,"nyxww: H24 masukan fmt=%d n_dims=%u dims=[%u,%u,%u,%u,%u] wstride=%u hstride=%u size=%u elem=%u zp=%d skala=%g\n",(int)a->fmt,(unsigned)a->n_dims,
    (unsigned)a->dims[0],(unsigned)a->dims[1],(unsigned)a->dims[2],(unsigned)a->dims[3],(unsigned)a->dims[4],(unsigned)a->w_stride,(unsigned)a->h_stride,
    (unsigned)a->size_with_stride,(unsigned)a->n_elems,(int)a->zp,(double)a->scale);
  if(!w->nimem||!w->nomem){ fprintf(stderr,"nyxww: H24 butuh mode zero-copy (jalankan dengan NYXWW_NPU_ZC=1)\n"); return; }
  w->nostr=1;
  h24_probe(w);   /* NYXWW_H24D */
  double csum[3]={0,0,0};   /* NYXWW_MAXFIX */
  for(int s=0;s<NS;s++){
    unsigned st=1000u+(unsigned)s*77u;
    float f0b=90.f+120.f*cmp_u(&st), fm=2.f+3.f*cmp_u(&st), amp=powf(10.f,2.5f+1.8f*cmp_u(&st))*0.3f, nz=powf(10.f,1.f+2.5f*cmp_u(&st));
    double ph=0;
    for(int i=0;i<NA;i++){ double t=i/16000.0; ph+=6.283185307*(f0b+20.0*sin(6.283185307*0.7*t))/16000.0;
      double sg=0; for(int k=1;k<20;k++) sg+=sin(k*ph)/k;
      double e=sin(6.283185307*fm*t); if(e<0) e=0; e*=e;
      float u1=cmp_u(&st)+1e-7f,u2=cmp_u(&st); float g=sqrtf(-2.f*logf(u1))*cosf(6.2831853f*u2);
      aud[i]=(float)(amp*sg*e)+nz*g; }
    for(int c=0;c<10;c++) mel_chunk(w,aud+(size_t)c*1280,&win[c*8]);
    memcpy(w->melbuf,&win[4][0],sizeof(float)*MELH*NMEL);
    embed(w,ec[s]);
    h24_conv1(&w->melbuf[0][0],a24);
    double cs[3]; int rcs[3],nzs[3];
    for(int l=0;l<3;l++){ h24_fill(w,a24,l); if(!h24_run(w,eh[l][s])) memset(eh[l][s],0,sizeof eh[l][s]); rcs[l]=h24_rc; nzs[l]=h24_nz; cs[l]=cmp_cos(ec[s],eh[l][s]); }
    fprintf(stderr,"nyxww: H24 s%d rc=%d/%d/%d bukan-zp=%d/%d/%d\n",s,rcs[0],rcs[1],rcs[2],nzs[0],nzs[1],nzs[2]);   /* NYXWW_H24D */
    fprintf(stderr,"nyxww: H24 s%d cosCPU-NPU L0=%.4f L1=%.4f L2=%.4f\n",s,cs[0],cs[1],cs[2]);
    for(int l=0;l<3;l++) csum[l]+=cs[l];
    if(s==0){ fprintf(stderr,"nyxww: H24 s0 CPU=[%.1f %.1f %.1f %.1f]\n",ec[0][0],ec[0][1],ec[0][2],ec[0][3]);
      for(int l=0;l<3;l++) fprintf(stderr,"nyxww: H24 s0 NPU L%d=[%.1f %.1f %.1f %.1f]\n",l,eh[l][0][0],eh[l][0][1],eh[l][0][2],eh[l][0][3]); }
  }
  if(cut_in) fprintf(stderr,"nyxww: CUT %s cos L0=%.2f L1=%.2f L2=%.2f\n",cut_name,csum[0]/NS,csum[1]/NS,csum[2]/NS);   /* NYXWW_MAXFIX */
  { double bc=0,bn[3]={0,0,0}; int m=0; for(int i=0;i<NS;i++) for(int j=i+1;j<NS;j++){ bc+=cmp_cos(ec[i],ec[j]); for(int l=0;l<3;l++) bn[l]+=cmp_cos(eh[l][i],eh[l][j]); m++; }
    fprintf(stderr,"nyxww: H24 dasar: antar-jendela CPU=%.4f NPU L0=%.4f L1=%.4f L2=%.4f\n",bc/m,bn[0]/m,bn[1]/m,bn[2]/m); }
}
/* NYXWW_PERM: jalur NPU permanen = H24. Lapisan 1 (konv 1->24 + LeakyRelu) di CPU; sisanya di NPU (model v_clip: Max diganti Clip).
 * Terbukti di board (tv7): cos 0.99 pada tata letak L2. Model dikenali dari masukan 24 x 74 x 32; model lain -> jalur lama. */
static int h24_pc_ok=0;   /* NYXWW_INC: cache baris keluaran konv1 (INT8, tata letak L2) berlaku */
static void h24_prep(nyxww_t* w){   /* NYXWW_FUSE + NYXWW_INC: konv1 + LeakyRelu/Max + kuantisasi + tata letak L2; baris lama dari cache */
  static float pm[MELH][NMEL+2]; static float pmel[MELH][NMEL]; static uint8_t rb[4096]; static float a24[24*H24H*NMEL];
  static uint8_t* qc=NULL; static size_t qcn=0; static size_t k_rbn=0,k_c1=0; static int k_zp=0; static float k_sc=0.f;
  const rknn_tensor_attr* a=&w->nin; const float inv=1.0f/a->scale; const int zp=(int)a->zp, un=(a->type==RKNN_TENSOR_UINT8);
  const int lo=un?0:-128, hi=un?255:127; uint8_t* d=(uint8_t*)w->nimem->virt_addr;
  const size_t tot=a->size_with_stride?(size_t)a->size_with_stride:(size_t)a->n_elems;
  const int Ws=(a->w_stride>NMEL)?(int)a->w_stride:NMEL;
  const int C2=(a->n_dims==5&&a->dims[4]>0)?(int)a->dims[4]:8;
  const size_t rbn=(size_t)Ws*(size_t)C2; const size_t C1p=(rbn>0&&rbn<=sizeof rb)?tot/((size_t)H24H*rbn):0;
  const size_t need=C1p*(size_t)H24H*rbn;
  if(C1p*(size_t)C2<24){ h24_conv1(&w->melbuf[0][0],a24); h24_fill(w,a24,2); h24_pc_ok=0; return; }   /* bentuk tak terduga: jalur lama */
  if(qcn!=need){ free(qc); qc=(uint8_t*)malloc(need); qcn=qc?need:0; h24_pc_ok=0; }
  if(!qc){ h24_conv1(&w->melbuf[0][0],a24); h24_fill(w,a24,2); return; }
  if(k_rbn!=rbn||k_c1!=C1p||k_zp!=zp||k_sc!=a->scale){ k_rbn=rbn; k_c1=C1p; k_zp=zp; k_sc=a->scale; h24_pc_ok=0; }
  const int zq=zp<lo?lo:(zp>hi?hi:zp);
  int y0=0;
  if(h24_pc_ok&&memcmp(&pmel[NF][0],&w->melbuf[0][0],sizeof(float)*NMEL*(MELH-NF))==0){   /* jendela bergeser NF frame */
    for(size_t c1=0;c1<C1p;c1++) memmove(qc+(c1*(size_t)H24H)*rbn,qc+(c1*(size_t)H24H+(size_t)NF)*rbn,(size_t)(H24H-NF)*rbn);
    y0=H24H-NF; }
  for(int y=0;y<MELH;y++){ pm[y][0]=0.f; memcpy(&pm[y][1],&w->melbuf[y][0],sizeof(float)*NMEL); pm[y][NMEL+1]=0.f; }
  for(size_t c1=0;c1<C1p;c1++) for(int y=y0;y<H24H;y++){
    memset(rb,(uint8_t)zq,rbn);
    for(int cc=0;cc<C2;cc++){ const int c=(int)c1*C2+cc; if(c>=24) break;
      const float* w9=h24_w[c]; const float b=h24_b[c]; const float* r0=pm[y]; const float* r1=pm[y+1]; const float* r2=pm[y+2];
      float sv[NMEL];
      for(int x=0;x<NMEL;x++){
        float s=b;
        s+=w9[0]*r0[x]; s+=w9[1]*r0[x+1]; s+=w9[2]*r0[x+2];
        s+=w9[3]*r1[x]; s+=w9[4]*r1[x+1]; s+=w9[5]*r1[x+2];
        s+=w9[6]*r2[x]; s+=w9[7]*r2[x+1]; s+=w9[8]*r2[x+2];
        if(s<0.f) s*=0.2f;
        if(s<-0.4f) s=-0.4f;
        sv[x]=s;
      }
      for(int x=0;x<NMEL;x++){ int q=(int)lrintf(sv[x]*inv)+zp; if(q<lo) q=lo; if(q>hi) q=hi; rb[(size_t)x*(size_t)C2+(size_t)cc]=(uint8_t)q; }
    }
    memcpy(qc+((c1*(size_t)H24H)+(size_t)y)*rbn,rb,rbn);
  }
  memcpy(d,qc,need);
  if(need<tot) memset(d+need,(uint8_t)zq,tot-need);
  memcpy(pmel,&w->melbuf[0][0],sizeof pmel); h24_pc_ok=1;
}
static int h24_embed(nyxww_t* w,float* e){
  h24_prep(w);
  return h24_run(w,e);
}
/* NYXWW_INC: waktu rata-rata (us) n kali h24_prep (emb=0) atau h24_embed (emb=1); stream=1 meniru aliran asli (mel bergeser NF frame), 0 = hitung penuh */
static double h24_tloop(nyxww_t* w,int n,int stream,int emb){
  float sv[MELH][NMEL]; float e[EMBD]; struct timespec t0,t1; double tot=0; memcpy(sv,w->melbuf,sizeof sv); h24_pc_ok=0;
  for(int i=0;i<n;i++){
    if(stream){ memmove(w->melbuf[0],w->melbuf[NF],sizeof(float)*NMEL*(MELH-NF)); for(int r=0;r<NF;r++) for(int x=0;x<NMEL;x++) w->melbuf[MELH-NF+r][x]=sv[(r*7+i)%MELH][x]+0.01f*(float)i; }
    else h24_pc_ok=0;
    clock_gettime(CLOCK_MONOTONIC,&t0); if(emb) h24_embed(w,e); else h24_prep(w); clock_gettime(CLOCK_MONOTONIC,&t1);
    tot+=(t1.tv_sec-t0.tv_sec)*1e6+(t1.tv_nsec-t0.tv_nsec)/1e3; }
  memcpy(w->melbuf,sv,sizeof sv); h24_pc_ok=0; return tot/n;
}
static int h24_accept(nyxww_t* w){
  enum { NS=4, NA=1280*10+480+512 };
  static float aud[NA]; static float win[80][NMEL]; static float ec[NS][EMBD], en[NS][EMBD];
  float bak[MELH][NMEL]; memcpy(bak,w->melbuf,sizeof bak);
  w->nostr=1; double worst=2.0,sum=0; h24_dbg=1;   /* NYXWW_OPT: uji-diri selalu dengan diagnostik penuh */
  for(int s=0;s<NS;s++){      /* suara sintetis (harmonik + modulasi + derau) lewat mel_chunk asli = mel realistis */
    unsigned st=1000u+(unsigned)s*77u;
    float f0b=90.f+120.f*cmp_u(&st), fm=2.f+3.f*cmp_u(&st), amp=powf(10.f,2.5f+1.8f*cmp_u(&st))*0.3f, nz=powf(10.f,1.f+2.5f*cmp_u(&st));
    double ph=0;
    for(int i=0;i<NA;i++){ double t=i/16000.0; ph+=6.283185307*(f0b+20.0*sin(6.283185307*0.7*t))/16000.0;
      double sg=0; for(int k=1;k<20;k++) sg+=sin(k*ph)/k;
      double e=sin(6.283185307*fm*t); if(e<0) e=0; e*=e;
      float u1=cmp_u(&st)+1e-7f,u2=cmp_u(&st); float g=sqrtf(-2.f*logf(u1))*cosf(6.2831853f*u2);
      aud[i]=(float)(amp*sg*e)+nz*g; }
    for(int c=0;c<10;c++) mel_chunk(w,aud+(size_t)c*1280,&win[c*8]);
    memcpy(w->melbuf,&win[4][0],sizeof(float)*MELH*NMEL);
    embed(w,ec[s]);
    double c=-1.0; if(h24_embed(w,en[s])) c=cmp_cos(ec[s],en[s]);
    if(c<worst) worst=c;
    sum+=c;
  }
  { const char* dg=getenv("NYXWW_DEBUG"); h24_dbg=(dg&&*dg=='1'); }   /* NYXWW_OPT: waktu & aliran = jalur produksi */
  double us=-1.0;
  if(worst>-0.5){ struct timespec t0,t1; float e[EMBD]; clock_gettime(CLOCK_MONOTONIC,&t0); (void)e; h24_tloop(w,30,1,1); clock_gettime(CLOCK_MONOTONIC,&t1);
    us=((t1.tv_sec-t0.tv_sec)*1e6+(t1.tv_nsec-t0.tv_nsec)/1e3)/30.0; }
  double uc=-1.0;   /* NYXWW_CONV: waktu konv1 saja */
  double ufull=-1.0; if(worst>-0.5){ uc=h24_tloop(w,30,1,0); ufull=h24_tloop(w,15,0,0); }
  memcpy(w->melbuf,bak,sizeof bak);
  const char* fo=getenv("NYXWW_NPU_FORCE");
  fprintf(stderr,"nyxww: uji-diri NPU H24 vs CPU: cosine rata2 %.4f terburuk %.4f (syarat terburuk >= 0.90%s)\n",sum/NS,worst,(fo&&*fo=='1')?", DIPAKSA":"");
  fprintf(stderr,"nyxww: waktu/langkah (aliran): total %.2f ms = siapkan %.2f (penuh %.2f) + NPU %.2f | rknn_run murni %.2f\n",us/1000.0,uc/1000.0,ufull/1000.0,(us-uc)/1000.0,h24_us/1000.0);
  if(worst>=0.90||(fo&&*fo=='1')) w->npu_ok=1; else { fprintf(stderr,"nyxww: NPU H24 menyimpang -> CPU\n"); npu_free(w); }
  return w->npu_ok;
}
static void cut_probe(nyxww_t* w,const char* name){
  const size_t itot=(size_t)w->nin.size_with_stride, otot=(size_t)w->nout.size_with_stride;
  uint8_t* d=(uint8_t*)w->nimem->virt_addr; uint8_t* o=(uint8_t*)w->nomem->virt_addr;
  static const int pv[4]={-128,-126,0,127}; unsigned long hs[6]; int dist=0,rcbad=0;
  for(int p=0;p<6;p++){
    if(p<4) memset(d,(uint8_t)pv[p],itot); else { unsigned st=777u+(unsigned)(p-4)*13u; for(size_t i=0;i<itot;i++) d[i]=(uint8_t)(cmp_u(&st)*256.f); }
    memset(o,0x55,otot); rknn_mem_sync(w->nctx,w->nomem,RKNN_MEMORY_SYNC_TO_DEVICE); rknn_mem_sync(w->nctx,w->nimem,RKNN_MEMORY_SYNC_TO_DEVICE);
    int rc=rknn_run(w->nctx,NULL); rknn_mem_sync(w->nctx,w->nomem,RKNN_MEMORY_SYNC_FROM_DEVICE);
    if(rc<0) rcbad++;
    unsigned long h=2166136261UL; unsigned char seen[256]; memset(seen,0,sizeof seen); int dd=0;
    for(size_t i=0;i<otot;i++){ h=(h^o[i])*16777619UL; if(!seen[o[i]]){ seen[o[i]]=1; dd++; } }
    hs[p]=h&0xFFFFFFFFUL; if(dd>dist) dist=dd;
    fprintf(stderr,"nyxww: CUTD %s p%d rc=%d hash=%08lx beda=%d\n",name,p,rc,hs[p],dd);
  }
  int same=1; for(int p=1;p<6;p++) if(hs[p]!=hs[0]) same=0;
  fprintf(stderr,"nyxww: CUT %s b=%d %s%s\n",name,dist,same?"MATI":"HIDUP",rcbad?" rc-gagal":"");
}
static void npu_cutpack(nyxww_t* w,const char* pack){
  FILE* f=fopen(pack,"rb"); if(!f){ fprintf(stderr,"nyxww: CUT paket tak ada: %s\n",pack); return; }
  fseek(f,0,SEEK_END); long n=ftell(f); fseek(f,0,SEEK_SET); uint8_t* b=(uint8_t*)malloc(n>0?(size_t)n:1);
  if(!b||n<8||fread(b,1,(size_t)n,f)!=(size_t)n||memcmp(b,"NCUT",4)){ fclose(f); free(b); fprintf(stderr,"nyxww: CUT paket rusak\n"); return; }
  fclose(f);
  uint32_t cnt; memcpy(&cnt,b+4,4); size_t pos=8; fprintf(stderr,"nyxww: CUT paket %u model\n",(unsigned)cnt);
  npu_free(w); cut_in=1;
  for(uint32_t i=0;i<cnt;i++){
    uint32_t sz; char name[25];
    if(pos+28>(size_t)n) break;
    memcpy(name,b+pos,24); name[24]=0; memcpy(&sz,b+pos+24,4); pos+=28;
    if(pos+sz>(size_t)n) break;
    cut_mem=b+pos; cut_sz=(long)sz; pos+=sz;
    cut_full=(name[0]=='f'); cut_worst=-9.0; cut_name=name;   /* NYXWW_MAXFIX: f_=model penuh 1 kanal, v_=hybrid H24, selain itu=potongan */
    { int okl=npu_try(w,"");
      if(name[0]=='f'){ if(cut_worst>-8.0) fprintf(stderr,"nyxww: CUT %s cos=%.3f%s\n",name,cut_worst,okl?" OK":""); else fprintf(stderr,"nyxww: CUT %s GAGAL dimuat\n",name); }
      else if(!okl) fprintf(stderr,"nyxww: CUT %s GAGAL dimuat\n",name);
      else if(name[0]=='v') npu_h24(w);
      else cut_probe(w,name); }
    cut_full=0;
    npu_free(w);
  }
  cut_in=0; cut_mem=NULL; free(b);
}
static int npu_try(nyxww_t* w,const char* path){
  long sz;
  if(cut_mem){ sz=cut_sz; w->nbuf=(uint8_t*)malloc(sz>0?(size_t)sz:1); if(sz<=0||!w->nbuf){ npu_free(w); return 0; } memcpy(w->nbuf,cut_mem,(size_t)sz); }   /* NYXWW_CUT: model dari paket */
  else {
  FILE* f=fopen(path,"rb"); if(!f) return 0;            /* tak ada model NPU: CPU, diam */
  fseek(f,0,SEEK_END); sz=ftell(f); fseek(f,0,SEEK_SET);
  w->nbuf=(uint8_t*)malloc(sz>0?(size_t)sz:1);
  if(sz<=0||!w->nbuf||fread(w->nbuf,1,(size_t)sz,f)!=(size_t)sz){ fclose(f); fprintf(stderr,"nyxww: model NPU tak terbaca\n"); npu_free(w); return 0; }
  fclose(f); }
  int r=rknn_init(&w->nctx,w->nbuf,(uint32_t)sz,0,NULL);
  if(r<0){ w->nctx=0; fprintf(stderr,"nyxww: rknn_init gagal (%d) -> CPU\n",r); npu_free(w); return 0; }
  rknn_input_output_num io; memset(&io,0,sizeof io);
  if(rknn_query(w->nctx,RKNN_QUERY_IN_OUT_NUM,&io,sizeof io)<0||io.n_input!=1||io.n_output!=1){ fprintf(stderr,"nyxww: model NPU harus 1 masukan 1 keluaran -> CPU\n"); npu_free(w); return 0; }
  memset(&w->nin,0,sizeof w->nin); memset(&w->nout,0,sizeof w->nout); w->h24=0;   /* NYXWW_PERM */
  w->nin.index=0; w->nout.index=0;   /* NYXWW_NPU_FIX2: atribut NATIVE seperti demo resmi RV1103/RV1106 */
  int qi=rknn_query(w->nctx,RKNN_QUERY_NATIVE_INPUT_ATTR,&w->nin,sizeof w->nin);
  if(qi<0){ memset(&w->nin,0,sizeof w->nin); qi=rknn_query(w->nctx,RKNN_QUERY_INPUT_ATTR,&w->nin,sizeof w->nin); }
  int qo=rknn_query(w->nctx,RKNN_QUERY_NATIVE_NHWC_OUTPUT_ATTR,&w->nout,sizeof w->nout);
  if(qo<0){ memset(&w->nout,0,sizeof w->nout); qo=rknn_query(w->nctx,RKNN_QUERY_OUTPUT_ATTR,&w->nout,sizeof w->nout); }
  if(qi<0||qo<0){ fprintf(stderr,"nyxww: rknn_query atribut gagal -> CPU\n"); npu_free(w); return 0; }
  fprintf(stderr,"nyxww: NPU masukan tipe=%d fmt=%d elem=%u wstride=%u zp=%d skala=%g | keluaran tipe=%d fmt=%d elem=%u zp=%d skala=%g\n",
    (int)w->nin.type,(int)w->nin.fmt,(unsigned)w->nin.n_elems,(unsigned)w->nin.w_stride,(int)w->nin.zp,(double)w->nin.scale,
    (int)w->nout.type,(int)w->nout.fmt,(unsigned)w->nout.n_elems,(int)w->nout.zp,(double)w->nout.scale);
  if((int)w->nin.n_elems<MELH*NMEL||(int)w->nout.n_elems<EMBD||(w->nin.type!=RKNN_TENSOR_INT8&&w->nin.type!=RKNN_TENSOR_UINT8)||w->nout.type!=RKNN_TENSOR_INT8||!(w->nin.scale>0)||!(w->nout.scale>0)){
    fprintf(stderr,"nyxww: bentuk/tipe model NPU tak didukung -> CPU\n"); npu_free(w); return 0; }
  if(w->nin.fmt!=RKNN_TENSOR_NCHW&&w->nin.fmt!=RKNN_TENSOR_NHWC&&w->nin.fmt!=RKNN_TENSOR_NC1HWC2) w->nin.fmt=RKNN_TENSOR_NHWC;   /* 1 kanal: tata letak NCHW = NHWC */
  fprintf(stderr,"nyxww: NPU masukan n_dims=%u dims=[%u,%u,%u,%u,%u]\n",(unsigned)w->nin.n_dims,(unsigned)w->nin.dims[0],(unsigned)w->nin.dims[1],(unsigned)w->nin.dims[2],(unsigned)w->nin.dims[3],(unsigned)w->nin.dims[4]);   /* NYXWW_NPU_FIX1 */
  { const rknn_tensor_attr* a=&w->nin; int ok=0;
    if(a->n_dims==4){ int nh=(a->fmt==RKNN_TENSOR_NHWC); int C=nh?(int)a->dims[3]:(int)a->dims[1], H=nh?(int)a->dims[1]:(int)a->dims[2], W=nh?(int)a->dims[2]:(int)a->dims[3];
      ok=(C==MELH&&H==NMEL&&W==1)||(C==1&&H==MELH&&W==NMEL); }
    else if(a->n_dims==5&&a->fmt==RKNN_TENSOR_NC1HWC2){ int cp=(int)(a->dims[1]*a->dims[4]), c2=(int)a->dims[4];   /* NYXWW_NPU_FIX3 */
      ok=(a->dims[2]==NMEL&&a->dims[3]==1&&cp>=MELH&&cp<MELH+c2)||(a->dims[2]==MELH&&a->dims[3]==NMEL&&cp>=1&&cp<=c2); }
    if(!ok){   /* NYXWW_PERM: model H24 = masukan 24 kanal x 74 x 32 (lapisan 1 di CPU) */
      int n74=0,n32=0; for(int i=0;i<(int)a->n_dims&&i<5;i++){ if((int)a->dims[i]==H24H) n74++; if((int)a->dims[i]==NMEL) n32++; }
      size_t sz=a->size_with_stride?(size_t)a->size_with_stride:(size_t)a->n_elems;
      if(n74>=1&&n32>=1&&sz>=(size_t)24*H24H*NMEL){ w->h24=1; w->nostr=1; ok=1; fprintf(stderr,"nyxww: model H24 dikenali\n"); } }
    if(!ok&&!getenv("NYXWW_H24")){ fprintf(stderr,"nyxww: tata letak masukan NPU tak dikenal -> CPU\n"); npu_free(w); return 0; } }
  fprintf(stderr,"nyxww: NPU native masukan size=%u | keluaran n_dims=%u dims=[%u,%u,%u,%u] wstride=%u size=%u\n",(unsigned)w->nin.size_with_stride,
    (unsigned)w->nout.n_dims,(unsigned)w->nout.dims[0],(unsigned)w->nout.dims[1],(unsigned)w->nout.dims[2],(unsigned)w->nout.dims[3],(unsigned)w->nout.w_stride,(unsigned)w->nout.size_with_stride);   /* NYXWW_NPU_FIX2 */
  { const char* zc=getenv("NYXWW_NPU_ZC"); w->nzc=(zc&&*zc=='1')||w->h24;   /* NYXWW_PERM: H24 wajib zero-copy */   /* NYXWW_API: coba API umum dulu */
    if(!w->nzc){ static float sv[MELH][NMEL]; float tmp[EMBD]; memcpy(sv,w->melbuf,sizeof sv); npu_mkmel(w,0);
      int okapi=npu_embed_api(w,tmp); memcpy(w->melbuf,sv,sizeof sv);
      if(!okapi){ fprintf(stderr,"nyxww: API umum NPU gagal -> zero-copy\n"); w->nzc=1; } }
    fprintf(stderr,"nyxww: NPU mode masukan=%s\n",w->nzc?"zero-copy":"API umum"); }
  if(w->nzc){
  { const char* cc=getenv("NYXWW_CACHED"); int nc=!(cc&&*cc=='1'); w->nimem=NULL; w->nomem=NULL;   /* NYXWW_NC */
    if(nc&&rknn_create_mem2){ w->nimem=rknn_create_mem2(w->nctx,w->nin.size_with_stride,RKNN_FLAG_MEMORY_NON_CACHEABLE); w->nomem=rknn_create_mem2(w->nctx,w->nout.size_with_stride,RKNN_FLAG_MEMORY_NON_CACHEABLE); }
    if(!w->nimem||!w->nomem){ nc=0; w->nimem=rknn_create_mem(w->nctx,w->nin.size_with_stride); w->nomem=rknn_create_mem(w->nctx,w->nout.size_with_stride); }
    fprintf(stderr,"nyxww: memori NPU %s\n",nc?"non-cacheable":"default"); }
  if(!w->nimem||!w->nomem||rknn_set_io_mem(w->nctx,w->nimem,&w->nin)<0||rknn_set_io_mem(w->nctx,w->nomem,&w->nout)<0){ fprintf(stderr,"nyxww: siapkan memori NPU gagal -> CPU\n"); npu_free(w); return 0; } }
  /* uji-diri NYXWW_NPU_FIX4: 3 jendela mel buatan lewat CPU dan NPU; tata letak masukan (nilay) dan langkah keluaran (nostr) dipilih yang cosine-nya terbaik */
  if(getenv("NYXWW_CUTPACK")&&!cut_in){ npu_cutpack(w,getenv("NYXWW_CUTPACK")); npu_free(w); fflush(stderr); exit(0); }   /* NYXWW_CUT */
  if(w->h24&&!cut_in&&!getenv("NYXWW_H24")) return h24_accept(w);   /* NYXWW_PERM */
  if(cut_in&&!cut_full){ w->npu_ok=0; return 1; }   /* dipanggil dari npu_cutpack: konteks + memori sudah siap */
  float bak[MELH][NMEL]; memcpy(bak,w->melbuf,sizeof bak);
  float ec[3][EMBD]; for(int t=0;t<3;t++){ npu_mkmel(w,t); embed(w,ec[t]); }
  if(getenv("NYXWW_VARIANTS")){ npu_variants(w,ec); npu_free(w); fflush(stderr); exit(0); }   /* NYXWW_VARIANTS */
  if(getenv("NYXWW_SWEEP")){ npu_sweep(w); npu_free(w); fflush(stderr); exit(0); }   /* NYXWW_SWEEP */
  if(getenv("NYXWW_RAMP")){ npu_ramp(w); npu_free(w); fflush(stderr); exit(0); }   /* NYXWW_RAMP */
  if(getenv("NYXWW_H24")&&!cut_in){ npu_h24(w); npu_free(w); fflush(stderr); exit(0); }   /* NYXWW_H24 */
  if(getenv("NYXWW_CMP")){ npu_cmp(w); npu_free(w); fflush(stderr); exit(0); }   /* NYXWW_CMP */
  static const int ils[5]={4,3,0,1,2}, oss[5]={1,16,2,4,8};
  double worst=-2.0; int bi=0,bo=1;
  for(int ii=0;ii<5;ii++) for(int oo=0;oo<5;oo++){
    w->nilay=ils[ii]; w->nostr=oss[oo]; double wc=1.0;
    for(int t=0;t<3;t++){
      float en[EMBD]; npu_mkmel(w,t);
      if(!npu_embed(w,en)){ wc=-1.0; break; }
      double dt=0,na=0,nb=0; for(int k=0;k<EMBD;k++){ dt+=(double)ec[t][k]*en[k]; na+=(double)ec[t][k]*ec[t][k]; nb+=(double)en[k]*en[k]; }
      double cs=dt/(sqrt(na*nb)+1e-12); if(cs<wc) wc=cs;
    }
    if(wc>worst){ worst=wc; bi=ils[ii]; bo=oss[oo]; }
  }
  w->nilay=bi; w->nostr=bo;
  { float en[EMBD]; npu_mkmel(w,0); int okr=npu_embed(w,en);     /* diagnosa keluaran mentah */
    const int8_t* ro=w->nomem?(const int8_t*)w->nomem->virt_addr:(const int8_t*)w->nbuf; const size_t osz=w->nomem?(size_t)w->nout.size_with_stride:0; int nz=0,bl=0; char buf[160]; buf[0]=0;
    for(size_t i=0;i<osz;i++) if((int)ro[i]!=(int)w->nout.zp){ if(nz<6) bl+=snprintf(buf+bl,sizeof buf-(size_t)bl," %u:%d",(unsigned)i,(int)ro[i]); nz++; }
    fprintf(stderr,"nyxww: NPU tata letak masukan=%d langkah keluaran=%d cosine=%.4f | keluaran mentah bukan-zp: %d dari %u (idx:nilai)%s\n",bi,bo,worst,nz,(unsigned)osz,buf);
    if(okr) fprintf(stderr,"nyxww: contoh CPU=[%.2f %.2f %.2f %.2f] NPU=[%.2f %.2f %.2f %.2f]\n",ec[0][0],ec[0][1],ec[0][2],ec[0][3],en[0],en[1],en[2],en[3]); }
  { rknn_sdk_version sv; memset(&sv,0,sizeof sv);   /* NYXWW_NPU_FIX5: diagnosa */
    if(rknn_query(w->nctx,RKNN_QUERY_SDK_VERSION,&sv,sizeof sv)==0) fprintf(stderr,"nyxww: RKNN api=%s driver=%s\n",sv.api_version,sv.drv_version);
    float en[EMBD]; struct timespec t0,t1; npu_mkmel(w,0); npu_embed(w,en);
    clock_gettime(CLOCK_MONOTONIC,&t0); for(int i=0;i<20;i++) npu_embed(w,en); clock_gettime(CLOCK_MONOTONIC,&t1);
    fprintf(stderr,"nyxww: NPU embedding rata-rata %.2f ms (isi+run+baca)\n",((t1.tv_sec-t0.tv_sec)*1e3+(t1.tv_nsec-t0.tv_nsec)/1e6)/20.0);
    if(worst<0.90&&w->nzc){ static const int pv[3]={-128,0,127};      /* probe: apakah keluaran bereaksi pada masukan ekstrem? */
      for(int pi=0;pi<3;pi++){ memset(w->nimem->virt_addr,pv[pi],(size_t)w->nin.size_with_stride); rknn_mem_sync(w->nctx,w->nimem,RKNN_MEMORY_SYNC_TO_DEVICE);
        int rr=rknn_run(w->nctx,NULL); rknn_mem_sync(w->nctx,w->nomem,RKNN_MEMORY_SYNC_FROM_DEVICE); const int8_t* ro=(const int8_t*)w->nomem->virt_addr;
        fprintf(stderr,"nyxww: probe masukan=%d run=%d keluaran[0..5]=%d %d %d %d %d %d\n",pv[pi],rr,(int)ro[0],(int)ro[1],(int)ro[2],(int)ro[3],(int)ro[4],(int)ro[5]); } } }
  if(getenv("NYXWW_LAST")){ w->nilay=4; w->nostr=1; float en[EMBD];   /* NYXWW_LAST: dump satu inferensi lalu keluar */
    npu_mkmel(w,0); npu_embed(w,en); npu_free(w); fflush(stderr); exit(0); }
  memcpy(w->melbuf,bak,sizeof bak);
  const char* fo=getenv("NYXWW_NPU_FORCE"); cut_worst=worst;   /* NYXWW_MAXFIX */
  fprintf(stderr,"nyxww: uji-diri NPU vs CPU: cosine terburuk %.4f (syarat >= 0.90%s)\n",worst,(fo&&*fo=='1')?", DIPAKSA":"");
  if(worst>=0.90||(fo&&*fo=='1')) w->npu_ok=1; else { fprintf(stderr,"nyxww: NPU menyimpang -> CPU\n"); npu_free(w); }
  return w->npu_ok;
}
int nyxww_uses_npu(const nyxww_t* w){ return w->npu_ok; }
#else
int nyxww_uses_npu(const nyxww_t* w){ (void)w; return 0; }
#endif

/* ---- embedding streaming: tiap frame mel (32) didorong lewat stage; hanya output baru yg dihitung ---- */
/* hasil dorong: return 1 dan isi out (C*W flat) kalau stage ini memancarkan frame ke stage berikut */
static int stage_push(struct stage* s,const float* in,float* out){
  const layer_t* l=s->l; int ci=s->ci,W=s->win,fs=ci*W;
  if(l->type==T_ACT){ int n=fs; float al=l->f[0],fl=l->f[1]; for(int k=0;k<n;k++){ float v=in[k]; if(v<0) v*=al; if(v<fl) v=fl; out[k]=v; } return 1; }
  /* simpan frame masuk di antrian (maks kh frame, terlama di depan) */
  if(s->nq==s->kh){ memmove(s->q,s->q+fs,sizeof(float)*(size_t)fs*(s->kh-1)); s->nq--; }
  memcpy(s->q+(size_t)s->nq*fs,in,sizeof(float)*(size_t)fs); s->nq++; s->cnt++;
  if(s->nq<s->kh) return 0;
  if(l->type==T_CONV){
    int co=s->co,kh=l->a[2],kw=l->a[3],pl=l->a[5],OW=s->wout;
    for(int o=0;o<co;o++){
      float* op=out+(size_t)o*OW; float bv=l->b[o]; for(int x=0;x<OW;x++) op[x]=bv;
      for(int c=0;c<ci;c++) for(int dy=0;dy<kh;dy++){
        const float* ip=s->q+(size_t)dy*fs+(size_t)c*W; const float* wp=l->w+((((size_t)o*ci+c)*kh)+dy)*kw;
        for(int dx=0;dx<kw;dx++){ float wv=wp[dx]; int x0=pl-dx; if(x0<0) x0=0; int x1=W+pl-dx; if(x1>OW) x1=OW;
          const float* ir=ip+(x0+dx-pl); float* orow=op+x0; for(int x=0;x<x1-x0;x++) orow[x]+=wv*ir[x]; }
      }
    }
    return 1;
  }
  if(l->type==T_POOL){
    if(((s->cnt-s->kh)%s->sh)!=0) return 0;
    int kh=l->a[0],kw=l->a[1],sw=l->a[3],OW=s->wout;
    for(int c=0;c<ci;c++) for(int x=0;x<OW;x++){ float m=-1e30f;
      for(int dy=0;dy<kh;dy++) for(int dx=0;dx<kw;dx++){ float v=s->q[(size_t)dy*fs+(size_t)c*W+x*sw+dx]; if(v>m) m=v; }
      out[(size_t)c*OW+x]=m; }
    return 1;
  }
  return 0;
}
/* dorong 1 frame mel; return 1 kalau lahir 1 embedding di out96 */
static int embed_push(nyxww_t* w,const float* mel32,float* out96){
  float bufA[24*NMEL>96*32?24*NMEL:96*32+1]; float bufB[24*NMEL>96*32?24*NMEL:96*32+1];
  const float* cur=mel32; float* dst=bufA; int emitted=1;
  for(int i=0;i<w->nemb&&emitted;i++){ emitted=stage_push(&w->st[i],cur,dst); cur=dst; dst=(dst==bufA)?bufB:bufA; }
  if(emitted){ for(int k=0;k<EMBD;k++) out96[k]=cur[k]; }
  return emitted;
}
static void prefill_silence(nyxww_t* w){
  /* sejarah awal = hening: frame mel hening = -100dB/10+2 = -8; embeddingnya dipakai utk mengisi seluruh embuf */
  float fr[NMEL]; for(int j=0;j<NMEL;j++) fr[j]=-8.0f;
  for(int i=0;i<w->nemb;i++){ w->st[i].nq=0; w->st[i].cnt=0; }
  float e[EMBD]; int got=0;
  for(int t=0;t<MELH;t++) if(embed_push(w,fr,e)) got++;
  (void)got; memcpy(w->silence_emb,e,sizeof(e));
  for(int i=0;i<NEMB;i++) memcpy(w->embuf[i],e,sizeof(e));
  for(int i=0;i<MELH;i++) for(int j=0;j<NMEL;j++) w->melbuf[i][j]=-8.0f;
  w->nembuilt=NEMB+4;   /* skor valid sejak awal */
}
static float run_head(nyxww_t* w){
  float x[NEMB*EMBD]; float t[256]; int cnt=NEMB*EMBD; float* cur=x;
  /* embuf: [0] terlama .. [15] terbaru */
  memcpy(x,w->embuf,sizeof(x));
  for(int i=0;i<w->nhead;i++){
    const layer_t* l=&w->head[i];
    if(l->type==T_GEMM){ int o=l->a[0],in=l->a[1]; float* dst=(cur==x)?t:x; if(o>256) return -1;
      for(int j=0;j<o;j++){ float s=l->b[j]; const float* wr=l->w+(size_t)j*in; for(int k=0;k<in;k++) s+=wr[k]*cur[k]; dst[j]=s; }
      cur=dst; cnt=o; }
    else if(l->type==T_LNORM){ float m=0; for(int k=0;k<cnt;k++) m+=cur[k]; m/=cnt; float v=0; for(int k=0;k<cnt;k++){ float d=cur[k]-m; v+=d*d; } v/=cnt;
      float inv=1.0f/sqrtf(v+l->f[0]); for(int k=0;k<cnt;k++) cur[k]=(cur[k]-m)*inv*l->w[k]+l->b[k]; }
    else if(l->type==T_RELU){ for(int k=0;k<cnt;k++) if(cur[k]<0) cur[k]=0; }
    else if(l->type==T_SIGM){ for(int k=0;k<cnt;k++) cur[k]=1.0f/(1.0f+expf(-cur[k])); }
  }
  return cur[0];
}

static void step(nyxww_t* w,float* score){
  /* w->tail (480 lama) + w->raw (1280 baru) -> 1760 sampel */
  float x[CH+CTX]; for(int i=0;i<CTX;i++) x[i]=w->tail[i]; for(int i=0;i<CH;i++) x[CTX+i]=w->raw[i];
  double t0=nyx_ms(); float m[NF][NMEL]; mel_chunk(w,x,m); double t1=nyx_ms();
  memmove(w->melbuf[0],w->melbuf[NF],sizeof(float)*NMEL*(MELH-NF)); memcpy(w->melbuf[MELH-NF],m,sizeof(m)); w->nmelframes+=NF;
  float e[EMBD]; int got=0;
#ifdef NYXWW_CHECK_FULL
  embed(w,e); got=1; { float e2[EMBD]; int g2=0; for(int f=0;f<NF;f++) g2+=embed_push(w,m[f],e2); float md=0; for(int k=0;k<EMBD;k++){ float d=fabsf(e2[k]-e[k]); if(d>md) md=d; } if(g2!=1||md>1e-4f){ fprintf(stderr,"BEDA g2=%d maxdiff=%g\n",g2,md); } else fprintf(stderr,"OK %g\n",md); }
#else
#ifdef NYXWW_RKNN   /* NYXWW_NPU_V1 */
  if(w->npu_ok){
    if(npu_embed(w,e)) got=1;
    else { fprintf(stderr,"nyxww: NPU gagal saat jalan -> kembali ke CPU\n"); npu_free(w); prefill_silence(w); memcpy(e,w->silence_emb,sizeof(e)); got=1; }
  } else
#endif
  for(int f=0;f<NF;f++){ float t[EMBD]; if(embed_push(w,m[f],t)){ memcpy(e,t,sizeof(e)); got++; } }
  if(got!=1){ fprintf(stderr,"nyxww: %d embedding per langkah (harusnya 1)\n",got); }
#endif
  double t2=nyx_ms();
  memmove(w->embuf[0],w->embuf[1],sizeof(float)*EMBD*(NEMB-1)); memcpy(w->embuf[NEMB-1],e,sizeof(e)); w->nembuilt++;
  memcpy(w->tail,w->raw+CH-CTX,sizeof(w->tail));
  *score=(w->nembuilt<NEMB+4)?-1.0f:run_head(w);   /* butuh penyangga terisi */
  { double t3=nyx_ms(); w->pm+=t1-t0; w->pe+=t2-t1; w->ph+=t3-t2; w->psteps++; }   /* NYXWW_FFT_V1 */
}

int nyxww_feed(nyxww_t* w,const int16_t* pcm,int n,float* scores,int maxs){
  int out=0;
  while(n>0){
    int take=CH-w->rawn; if(take>n) take=n;
    memcpy(w->raw+w->rawn,pcm,(size_t)take*2); w->rawn+=take; pcm+=take; n-=take;
    if(w->rawn==CH){ float s; step(w,&s); w->rawn=0; if(out<maxs) scores[out++]=s; }
  }
  return out;
}
long nyxww_macs_per_chunk(const nyxww_t* w){ return w->macs*(NF)/1 ; }

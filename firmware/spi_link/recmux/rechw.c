// rechw.c -- REC_HW_V2: encode H.264 dengan ENCODER VIDEO HARDWARE bawaan Luckfox (VENC di RV1103, lewat Rockchip MPI / rockit).
// Dipanggil recmux: frame mentah (tanpa header) masuk lewat stdin, aliran H.264 (Annex B) keluar ke berkas -o.
//   rechw -w 640 -h 400 -fps 30 -kbps 3072 -o out.h264 [-pix nv12|rgb] [-main] [-bgr]
//   rechw -caps          -> cetak kemampuan ("REC_HW_V2 rgb nv12"), keluar 0 (rechw V1 tidak mengenalnya: keluar 2 tanpa keluaran)
// -pix nv12 : frame = YUV420SP (w*h*3/2 byte), separuh data dibanding RGB888 -> pipa, CPU recmux, dan DMA jauh lebih ringan. Bawaan: rgb (w*h*3), seperti V1.
// V2 dibanding V1: (1) NV12, (2) profil High (CABAC + transform 8x8, lebih hemat bit; jatuh ke Main bila ditolak, atau paksa dengan -main),
//   (3) PIPELINE: 3 blok DMA bergilir + 2 frame di dalam encoder, jadi membaca/menyiapkan frame berikutnya berjalan bersamaan dengan encode hardware
//   (V1: kirim -> tunggu -> kirim, encoder dan CPU bergantian menganggur), (4) MmzFlushCache sebelum SendFrame, (5) GetStream berbatas waktu (tidak menggantung selamanya).
// Keluar: 0 = selesai, 2 = encoder tidak bisa dipakai (belum membaca stdin; recmux lalu memakai encode software), 3 = gagal di tengah jalan.
// Dibangun dinamis terhadap librockit dari SDK Luckfox (lihat workflow release-luckfox.yml); BUKAN statis seperti program lain.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include "rk_debug.h"
#include "rk_defines.h"
#include "rk_mpi_sys.h"
#include "rk_mpi_mb.h"
#include "rk_mpi_venc.h"

#define NB      3         // blok DMA bergilir
#define DEPTH   2         // frame yang boleh berada di dalam encoder (harus <= NB - 1 supaya blok yang sedang dibaca encoder tidak ditimpa)
#define GS_MS   5000      // batas tunggu satu GetStream (ms)

static int rd_full(int fd, unsigned char* b, size_t n) {       // 1 = penuh, 0 = EOF bersih di batas frame, -1 = terpotong / error
  size_t o = 0;
  while (o < n) { ssize_t r = read(fd, b + o, n - o); if (r < 0) { if (errno == EINTR) continue; return -1; } if (r == 0) return o ? -1 : 0; o += (size_t)r; }
  return 1;
}

static int make_chn(VENC_CHN_ATTR_S* at, unsigned profile) {   // kanal 0 mungkin dipakai layanan kamera bawaan; coba beberapa
  at->stVencAttr.u32Profile = profile;
  for (int c = 0; c < 4; c++) if (RK_MPI_VENC_CreateChn(c, at) == RK_SUCCESS) return c;
  return -1;
}

int main(int argc, char** argv) {
  int w = 640, h = 400, fps = 30, kbps = 3072, bgr = 0, nv12 = 0, main_only = 0; const char* out = NULL;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "-caps")) { puts("REC_HW_V2 rgb nv12"); return 0; }
    else if (!strcmp(argv[i], "-bgr")) bgr = 1;
    else if (!strcmp(argv[i], "-main")) main_only = 1;
    else if (i + 1 < argc && !strcmp(argv[i], "-pix")) { ++i; nv12 = !strcmp(argv[i], "nv12"); }
    else if (i + 1 < argc && !strcmp(argv[i], "-w")) w = atoi(argv[++i]);
    else if (i + 1 < argc && !strcmp(argv[i], "-h")) h = atoi(argv[++i]);
    else if (i + 1 < argc && !strcmp(argv[i], "-fps")) fps = atoi(argv[++i]);
    else if (i + 1 < argc && !strcmp(argv[i], "-kbps")) kbps = atoi(argv[++i]);
    else if (i + 1 < argc && !strcmp(argv[i], "-o")) out = argv[++i];
  }
  if (!out || w < 64 || h < 64 || (w & 15) || (h & 15) || fps < 1 || fps > 60 || kbps < 64) { fprintf(stderr, "rechw: argumen salah (lebar/tinggi harus kelipatan 16)\n"); return 2; }

  if (RK_MPI_SYS_Init() != RK_SUCCESS) { fprintf(stderr, "rechw: RK_MPI_SYS_Init gagal\n"); return 2; }

  VENC_CHN_ATTR_S at; memset(&at, 0, sizeof at);
  at.stVencAttr.enType = RK_VIDEO_ID_AVC;
  at.stVencAttr.enPixelFormat = nv12 ? RK_FMT_YUV420SP : RK_FMT_RGB888;
  at.stVencAttr.u32PicWidth = w; at.stVencAttr.u32PicHeight = h; at.stVencAttr.u32VirWidth = w; at.stVencAttr.u32VirHeight = h;
  at.stVencAttr.u32StreamBufCnt = 4; at.stVencAttr.u32BufSize = (RK_U32)w * h * 3 / 2;       // 4 buffer keluaran: encoder tidak macet saat 2-3 frame sedang berjalan
  at.stVencAttr.enMirror = MIRROR_NONE;
  at.stRcAttr.enRcMode = VENC_RC_MODE_H264CBR;
  at.stRcAttr.stH264Cbr.u32Gop = (RK_U32)fps * 2;
  at.stRcAttr.stH264Cbr.u32SrcFrameRateNum = fps; at.stRcAttr.stH264Cbr.u32SrcFrameRateDen = 1;
  at.stRcAttr.stH264Cbr.fr32DstFrameRateNum = fps; at.stRcAttr.stH264Cbr.fr32DstFrameRateDen = 1;
  at.stRcAttr.stH264Cbr.u32BitRate = (RK_U32)kbps;

  int chn = main_only ? -1 : make_chn(&at, H264E_PROFILE_HIGH);
  const char* prof = "High";
  if (chn < 0) { chn = make_chn(&at, H264E_PROFILE_MAIN); prof = "Main"; }
  if (chn < 0) { fprintf(stderr, "rechw: RK_MPI_VENC_CreateChn gagal (kanal 0-3 terpakai?)\n"); RK_MPI_SYS_Exit(); return 2; }
  VENC_RECV_PIC_PARAM_S rp; memset(&rp, 0, sizeof rp); rp.s32RecvPicNum = -1;
  if (RK_MPI_VENC_StartRecvFrame(chn, &rp) != RK_SUCCESS) { fprintf(stderr, "rechw: StartRecvFrame gagal\n"); RK_MPI_VENC_DestroyChn(chn); RK_MPI_SYS_Exit(); return 2; }

  const size_t fsz = nv12 ? (size_t)w * h * 3 / 2 : (size_t)w * h * 3;
  MB_POOL_CONFIG_S pc; memset(&pc, 0, sizeof pc);
  pc.u64MBSize = fsz; pc.u32MBCnt = NB; pc.enAllocType = MB_ALLOC_TYPE_DMA;
  MB_POOL pool = RK_MPI_MB_CreatePool(&pc);
  MB_BLK blk[NB]; unsigned char* dst[NB]; int nblk = 0, okm = pool != MB_INVALID_POOLID;
  for (int i = 0; i < NB; i++) { blk[i] = MB_INVALID_HANDLE; dst[i] = NULL; }
  for (; okm && nblk < NB; nblk++) {
    blk[nblk] = RK_MPI_MB_GetMB(pool, fsz, RK_TRUE);
    dst[nblk] = blk[nblk] == MB_INVALID_HANDLE ? NULL : (unsigned char*)RK_MPI_MB_Handle2VirAddr(blk[nblk]);
    if (!dst[nblk]) { okm = 0; if (blk[nblk] != MB_INVALID_HANDLE) nblk++; break; }
  }
  FILE* fo = okm ? fopen(out, "wb") : NULL;
  if (fo) setvbuf(fo, NULL, _IOFBF, 1 << 18);
  VENC_STREAM_S st; st.pstPack = (VENC_PACK_S*)malloc(sizeof(VENC_PACK_S));
  if (!okm || !fo || !st.pstPack) {
    fprintf(stderr, "rechw: memori DMA / berkas keluaran gagal\n");
    if (fo) fclose(fo);
    for (int i = 0; i < nblk; i++) if (blk[i] != MB_INVALID_HANDLE) RK_MPI_MB_ReleaseMB(blk[i]);
    if (pool != MB_INVALID_POOLID) RK_MPI_MB_DestroyPool(pool);
    RK_MPI_VENC_StopRecvFrame(chn); RK_MPI_VENC_DestroyChn(chn); RK_MPI_SYS_Exit(); free(st.pstPack); return 2;
  }
  VIDEO_FRAME_INFO_S fr[NB]; memset(fr, 0, sizeof fr);
  for (int i = 0; i < NB; i++) {
    fr[i].stVFrame.u32Width = w; fr[i].stVFrame.u32Height = h; fr[i].stVFrame.u32VirWidth = w; fr[i].stVFrame.u32VirHeight = h;
    fr[i].stVFrame.enPixelFormat = nv12 ? RK_FMT_YUV420SP : RK_FMT_RGB888; fr[i].stVFrame.u32FrameFlag = 160; fr[i].stVFrame.pMbBlk = blk[i];
  }

  int rc = 0; unsigned long n = 0, got = 0, bytes = 0;
  for (;;) {
    // frame ke-got keluar lebih dulu daripada frame berikutnya dikirim bila sudah DEPTH di dalam encoder (n - got > DEPTH setelah SendFrame)
    const int r = rd_full(0, dst[n % NB], fsz);
    if (r == 0) break;
    if (r < 0) { rc = 3; break; }
    VIDEO_FRAME_INFO_S* f = &fr[n % NB];
    if (bgr && !nv12) for (size_t i = 0; i + 2 < fsz; i += 3) { unsigned char t = dst[n % NB][i]; dst[n % NB][i] = dst[n % NB][i + 2]; dst[n % NB][i + 2] = t; }
    RK_MPI_SYS_MmzFlushCache(blk[n % NB], RK_FALSE);                  // CPU baru menulis: tulis cache ke DRAM sebelum encoder membaca
    f->stVFrame.u32TimeRef = (RK_U32)n; f->stVFrame.u64PTS = (RK_U64)n * 1000000ULL / (RK_U64)fps;
    if (RK_MPI_VENC_SendFrame(chn, f, -1) != RK_SUCCESS) { rc = 3; break; }
    n++;
    if (n - got > DEPTH) {
      if (RK_MPI_VENC_GetStream(chn, &st, GS_MS) != RK_SUCCESS) { rc = 3; break; }
      const void* p = RK_MPI_MB_Handle2VirAddr(st.pstPack->pMbBlk);
      if (p && fwrite(p, 1, st.pstPack->u32Len, fo) != st.pstPack->u32Len) rc = 3;
      bytes += st.pstPack->u32Len; got++;
      RK_MPI_VENC_ReleaseStream(chn, &st);
      if (rc) break;
    }
  }
  while (!rc && got < n) {                                            // kuras frame yang masih di dalam encoder
    if (RK_MPI_VENC_GetStream(chn, &st, GS_MS) != RK_SUCCESS) { rc = 3; break; }
    const void* p = RK_MPI_MB_Handle2VirAddr(st.pstPack->pMbBlk);
    if (p && fwrite(p, 1, st.pstPack->u32Len, fo) != st.pstPack->u32Len) rc = 3;
    bytes += st.pstPack->u32Len; got++;
    RK_MPI_VENC_ReleaseStream(chn, &st);
  }
  if (fclose(fo) != 0) rc = 3;
  for (int i = 0; i < NB; i++) RK_MPI_MB_ReleaseMB(blk[i]);
  RK_MPI_MB_DestroyPool(pool);
  RK_MPI_VENC_StopRecvFrame(chn); RK_MPI_VENC_DestroyChn(chn); free(st.pstPack); RK_MPI_SYS_Exit();
  fprintf(stderr, "rechw: %lu frame, %lu KB H.264 (VENC hardware, kanal %d, %s, %s)\n", got, bytes / 1024, chn, prof, nv12 ? "NV12" : "RGB888");
  return rc;
}

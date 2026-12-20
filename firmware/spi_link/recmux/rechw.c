// rechw.c -- REC_HW_V1: encode H.264 dengan ENCODER VIDEO HARDWARE bawaan Luckfox (VENC di RV1103, lewat Rockchip MPI / rockit).
// Dipanggil recmux: frame RGB888 mentah (lebar x tinggi x 3 byte, tanpa header) masuk lewat stdin, aliran H.264 (Annex B) keluar ke berkas -o.
// Polanya sama dengan contoh resmi Luckfox (luckfox_pico_rtsp_opencv_capture): kolam MB DMA -> RK_MPI_VENC_SendFrame -> GetStream.
//   rechw -w 640 -h 400 -fps 30 -kbps 3072 -o out.h264 [-bgr]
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

static int rd_full(int fd, unsigned char* b, size_t n) {       // 1 = penuh, 0 = EOF bersih di batas frame, -1 = terpotong / error
  size_t o = 0;
  while (o < n) { ssize_t r = read(fd, b + o, n - o); if (r < 0) { if (errno == EINTR) continue; return -1; } if (r == 0) return o ? -1 : 0; o += (size_t)r; }
  return 1;
}

int main(int argc, char** argv) {
  int w = 640, h = 400, fps = 30, kbps = 3072, bgr = 0; const char* out = NULL;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "-bgr")) bgr = 1;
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
  at.stVencAttr.enPixelFormat = RK_FMT_RGB888;
  at.stVencAttr.u32Profile = H264E_PROFILE_MAIN;
  at.stVencAttr.u32PicWidth = w; at.stVencAttr.u32PicHeight = h; at.stVencAttr.u32VirWidth = w; at.stVencAttr.u32VirHeight = h;
  at.stVencAttr.u32StreamBufCnt = 2; at.stVencAttr.u32BufSize = (RK_U32)w * h * 3 / 2;
  at.stVencAttr.enMirror = MIRROR_NONE;
  at.stRcAttr.enRcMode = VENC_RC_MODE_H264CBR;
  at.stRcAttr.stH264Cbr.u32Gop = (RK_U32)fps * 2;
  at.stRcAttr.stH264Cbr.u32SrcFrameRateNum = fps; at.stRcAttr.stH264Cbr.u32SrcFrameRateDen = 1;
  at.stRcAttr.stH264Cbr.fr32DstFrameRateNum = fps; at.stRcAttr.stH264Cbr.fr32DstFrameRateDen = 1;
  at.stRcAttr.stH264Cbr.u32BitRate = (RK_U32)kbps;

  int chn = -1;                                           // kanal 0 mungkin dipakai layanan kamera bawaan; coba beberapa
  for (int c = 0; c < 4 && chn < 0; c++) if (RK_MPI_VENC_CreateChn(c, &at) == RK_SUCCESS) chn = c;
  if (chn < 0) { fprintf(stderr, "rechw: RK_MPI_VENC_CreateChn gagal (kanal 0-3 terpakai?)\n"); RK_MPI_SYS_Exit(); return 2; }
  VENC_RECV_PIC_PARAM_S rp; memset(&rp, 0, sizeof rp); rp.s32RecvPicNum = -1;
  if (RK_MPI_VENC_StartRecvFrame(chn, &rp) != RK_SUCCESS) { fprintf(stderr, "rechw: StartRecvFrame gagal\n"); RK_MPI_VENC_DestroyChn(chn); RK_MPI_SYS_Exit(); return 2; }

  const size_t fsz = (size_t)w * h * 3;
  MB_POOL_CONFIG_S pc; memset(&pc, 0, sizeof pc);
  pc.u64MBSize = fsz; pc.u32MBCnt = 1; pc.enAllocType = MB_ALLOC_TYPE_DMA;
  MB_POOL pool = RK_MPI_MB_CreatePool(&pc);
  MB_BLK blk = pool == MB_INVALID_POOLID ? MB_INVALID_HANDLE : RK_MPI_MB_GetMB(pool, fsz, RK_TRUE);
  unsigned char* dst = blk == MB_INVALID_HANDLE ? NULL : (unsigned char*)RK_MPI_MB_Handle2VirAddr(blk);
  FILE* fo = dst ? fopen(out, "wb") : NULL;
  VENC_STREAM_S st; st.pstPack = (VENC_PACK_S*)malloc(sizeof(VENC_PACK_S));
  if (!dst || !fo || !st.pstPack) {
    fprintf(stderr, "rechw: memori DMA / berkas keluaran gagal\n");
    if (fo) fclose(fo);
    if (blk != MB_INVALID_HANDLE) RK_MPI_MB_ReleaseMB(blk);
    if (pool != MB_INVALID_POOLID) RK_MPI_MB_DestroyPool(pool);
    RK_MPI_VENC_StopRecvFrame(chn); RK_MPI_VENC_DestroyChn(chn); RK_MPI_SYS_Exit(); free(st.pstPack); return 2;
  }
  VIDEO_FRAME_INFO_S fr; memset(&fr, 0, sizeof fr);
  fr.stVFrame.u32Width = w; fr.stVFrame.u32Height = h; fr.stVFrame.u32VirWidth = w; fr.stVFrame.u32VirHeight = h;
  fr.stVFrame.enPixelFormat = RK_FMT_RGB888; fr.stVFrame.u32FrameFlag = 160; fr.stVFrame.pMbBlk = blk;

  int rc = 0; unsigned long n = 0, bytes = 0;
  for (;;) {
    const int r = rd_full(0, dst, fsz);
    if (r == 0) break;
    if (r < 0) { rc = 3; break; }
    if (bgr) for (size_t i = 0; i + 2 < fsz; i += 3) { unsigned char t = dst[i]; dst[i] = dst[i + 2]; dst[i + 2] = t; }
    fr.stVFrame.u32TimeRef = (RK_U32)n; fr.stVFrame.u64PTS = (RK_U64)n * 1000000ULL / (RK_U64)fps;
    if (RK_MPI_VENC_SendFrame(chn, &fr, -1) != RK_SUCCESS) { rc = 3; break; }
    if (RK_MPI_VENC_GetStream(chn, &st, -1) == RK_SUCCESS) {
      const void* p = RK_MPI_MB_Handle2VirAddr(st.pstPack->pMbBlk);
      if (p && fwrite(p, 1, st.pstPack->u32Len, fo) != st.pstPack->u32Len) rc = 3;
      bytes += st.pstPack->u32Len;
      RK_MPI_VENC_ReleaseStream(chn, &st);
      if (rc) break;
    } else { rc = 3; break; }
    n++;
  }
  if (fclose(fo) != 0) rc = 3;
  RK_MPI_MB_ReleaseMB(blk); RK_MPI_MB_DestroyPool(pool);
  RK_MPI_VENC_StopRecvFrame(chn); RK_MPI_VENC_DestroyChn(chn); free(st.pstPack); RK_MPI_SYS_Exit();
  fprintf(stderr, "rechw: %lu frame, %lu KB H.264 (VENC hardware, kanal %d)\n", n, bytes / 1024, chn);
  return rc;
}

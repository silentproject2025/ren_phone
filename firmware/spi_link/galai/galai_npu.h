// GALAI_V1 -- backend NPU (RV1103). Tiga pilihan saat build:
//   -DGALAI_RKNN  : NPU sungguhan, butuh rknn_api.h + librknnmrt.a (uClibc) dari SDK Rockchip. BELUM diuji di papan.
//   -DGALAI_MOCK  : pengganti utk tes di PC (kelas ditentukan dari warna rata-rata gambar).
//   (tanpa)       : tanpa NPU; wpprep tetap jalan seperti biasa dan tidak membuat label.
// Antarmuka: ga_npu_open(model) -> bool ; ga_npu_run(rgb224, &kelas, &persen) -> 0 bila beres
#pragma once
#include "galai_core.h"

#if defined(GALAI_RKNN)
#include "rknn_api.h"
#include <fcntl.h>
#include <unistd.h>
// librknnmrt.a (rknpu2, uClibc) memanggil drmOpen/drmClose milik libdrm, yang tidak ada di toolchain -> linker error.
// Pengganti minimal: hanya membuka/menutup node DRM. Dipakai rknn_device_open/close, bukan jalur inferensi utama.
extern "C" {
int drmOpen(const char*, const char*) { return open("/dev/dri/card0", O_RDWR | O_CLOEXEC); }
int drmClose(int fd) { return close(fd); }
}
static rknn_context      ga_ctx = 0;
static rknn_tensor_attr  ga_in_attr, ga_out_attr;
static rknn_tensor_mem  *ga_in_mem = NULL, *ga_out_mem = NULL;
static uint8_t*          ga_model_buf = NULL;     // dibiarkan hidup selama program jalan (aman utk runtime mikro RV1106/RV1103)

static bool ga_npu_open(const char* path) {
  size_t n = 0; ga_model_buf = read_all(path, 32u * 1024u * 1024u, &n);     // read_all: wpprep.cpp
  if (!ga_model_buf) { LOG("GALAI: model tak terbaca: %s", path); return false; }
  int ret = rknn_init(&ga_ctx, ga_model_buf, (uint32_t)n, 0, NULL);
  if (ret < 0) { LOG("GALAI: rknn_init gagal (%d)", ret); return false; }
  rknn_input_output_num io; memset(&io, 0, sizeof io);
  if (rknn_query(ga_ctx, RKNN_QUERY_IN_OUT_NUM, &io, sizeof io) < 0 || io.n_input != 1 || io.n_output != 1) { LOG("GALAI: model harus 1 masukan 1 keluaran"); return false; }
  memset(&ga_in_attr, 0, sizeof ga_in_attr);  ga_in_attr.index = 0;
  memset(&ga_out_attr, 0, sizeof ga_out_attr); ga_out_attr.index = 0;
  if (rknn_query(ga_ctx, RKNN_QUERY_INPUT_ATTR, &ga_in_attr, sizeof ga_in_attr) < 0 ||
      rknn_query(ga_ctx, RKNN_QUERY_OUTPUT_ATTR, &ga_out_attr, sizeof ga_out_attr) < 0) { LOG("GALAI: rknn_query atribut gagal"); return false; }
  if (ga_out_attr.type != RKNN_TENSOR_INT8 || (int)ga_out_attr.n_elems != GA_NCLS) { LOG("GALAI: keluaran tak terduga (tipe %d, %d elemen)", (int)ga_out_attr.type, (int)ga_out_attr.n_elems); return false; }
  ga_in_attr.type = RKNN_TENSOR_UINT8; ga_in_attr.fmt = RKNN_TENSOR_NHWC;     // gambar RGB888 apa adanya (mean/std sudah di dalam model)
  ga_in_mem  = rknn_create_mem(ga_ctx, ga_in_attr.size_with_stride);
  ga_out_mem = rknn_create_mem(ga_ctx, ga_out_attr.size_with_stride);
  if (!ga_in_mem || !ga_out_mem) { LOG("GALAI: rknn_create_mem gagal"); return false; }
  if (rknn_set_io_mem(ga_ctx, ga_in_mem, &ga_in_attr) < 0 || rknn_set_io_mem(ga_ctx, ga_out_mem, &ga_out_attr) < 0) { LOG("GALAI: rknn_set_io_mem gagal"); return false; }
  return true;
}
static int ga_npu_run(const uint8_t* rgb224, int* cls, int* pct) {
  const int ws = ga_in_attr.w_stride ? (int)ga_in_attr.w_stride : GA_IN;      // baris di memori NPU bisa lebih lebar dari 224
  if (ws == GA_IN) memcpy(ga_in_mem->virt_addr, rgb224, (size_t)GA_IN * GA_IN * 3);
  else for (int y = 0; y < GA_IN; y++) memcpy((uint8_t*)ga_in_mem->virt_addr + (size_t)y * ws * 3, rgb224 + (size_t)y * GA_IN * 3, (size_t)GA_IN * 3);
  if (rknn_run(ga_ctx, NULL) < 0) return 1;
  ga_top1((const int8_t*)ga_out_mem->virt_addr, GA_NCLS, (int)ga_out_attr.zp, ga_out_attr.scale, cls, pct);
  return 0;
}
#define GALAI_HAS_NPU 1

#elif defined(GALAI_MOCK)
static bool ga_npu_open(const char*) { return true; }
static int ga_npu_run(const uint8_t* rgb224, int* cls, int* pct) {
  uint64_t r = 0, g = 0, b = 0; const int N = GA_IN * GA_IN;
  for (int i = 0; i < N; i++) { r += rgb224[i * 3]; g += rgb224[i * 3 + 1]; b += rgb224[i * 3 + 2]; }
  *cls = (int)(((r / N) / 32) * 64 + ((g / N) / 32) * 8 + ((b / N) / 32)) % GA_NCLS;   // tes: warna -> kelas tetap
  *pct = 80; return 0;
}
#define GALAI_HAS_NPU 1

#else
static bool ga_npu_open(const char*) { return false; }
static int ga_npu_run(const uint8_t*, int*, int*) { return 1; }
#endif

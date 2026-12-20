// recmux.c -- REC_LFX_V1 / REC_HW_V2: ubah rekaman layar mentah (.nyxrec, dibuat rec.h di dalam doom/emu/mc) menjadi MP4.
//   ./recmux -r /userdata/accretion -ff ./ffmpeg [-hw ./rechw] [-sw] [-rgb] [-nolive] [-fps 30] [-x 2] [-kbps 3072] [-bgr] [-keep] [berkas.nyxrec ...]
// REC_HW_V2: bila rechw mengaku bisa NV12 (rechw -caps), frame dikirim sebagai YUV420SP (separuh byte dibanding RGB888; chroma pas 1 sampel per piksel asli,
// jadi tanpa kehilangan warna). -rgb memaksa jalur RGB888 lama.
// Tanpa berkas: semua <root>/.rec/*.nyxrec dikerjakan satu per satu. Hasil: <root>/videos/<nama>.mp4 (muncul di daftar video HP).
//
// Jalur utama = ENCODER VIDEO HARDWARE Luckfox: frame diperbesar 2x (640x400, kelipatan 16 syarat VENC), diumpankan ke `rechw`
// (RK_MPI_VENC, H.264) lewat pipa; ffmpeg hanya MENGEMAS (copy video + AAC audio) ke MP4, hampir tanpa beban CPU.
// Cadangan: bila rechw tidak ada / encoder tidak bisa dibuka / gagal, frame diencode software oleh ffmpeg (mpeg4) supaya rekaman tidak hilang.
// Dijalankan sesudah game keluar (updater.sh), prioritas terendah, satu proses pada satu waktu (flock).
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/wait.h>
#include "../accretion_doom/luckfox/recfmt.h"

#define W 320
#define H 200
static const char *root = "/userdata/accretion", *ffmpeg = "ffmpeg", *hwbin = NULL;
static int opt_fps = 30, opt_x = 2, opt_kbps = 3072, opt_sw, opt_bgr, opt_keep, opt_rgb, opt_nolive;

static void die_msg(const char* m) { fprintf(stderr, "recmux: %s\n", m); fflush(stderr); }

// ---------- pembaca rekaman
typedef struct { uint32_t t; int pal, swap, key; uint16_t palv[256]; long clen; } fhdr_t;
static uint8_t *cur, *tmpb, *encb; static long ENC_CAP = (long)W * H + (long)W * H / 64 + 64;

// 1 = frame terbaca (data mentah ada di encb), 0 = akhir (atau potongan terakhir terpotong)
static int next_frame(FILE* f, fhdr_t* h) {
  for (;;) {
    int c = fgetc(f); if (c == EOF) return 0;
    if (c == 'A') { uint8_t a[7]; if (fread(a, 1, 7, f) != 7) return 0; if (fseek(f, (long)rec_g16(a + 5) * 2, SEEK_CUR) != 0) return 0; continue; }
    if (c != 'F') return 0;
    uint8_t b[9]; if (fread(b, 1, 9, f) != 9) return 0;
    h->swap = (b[0] & REC_F_SWAP) != 0; h->key = (b[0] & REC_F_KEY) != 0; h->pal = (b[0] & REC_F_PAL) != 0;
    h->t = rec_g32(b + 1); h->clen = (long)rec_g32(b + 5);
    if (h->clen <= 0 || h->clen > ENC_CAP) return 0;
    if (h->pal) { uint8_t p[512]; if (fread(p, 1, 512, f) != 512) return 0; for (int i = 0; i < 256; i++) h->palv[i] = rec_g16(p + i * 2); }
    if (fread(encb, 1, (size_t)h->clen, f) != (size_t)h->clen) return 0;
    return 1;
  }
}

// ---------- pass 1: audio -> berkas pcm, durasi, jumlah frame
typedef struct { long frames; uint32_t t_end; int rate; long samples; } scan_t;
static int scan(const char* path, const char* pcmpath, scan_t* s) {
  FILE* f = fopen(path, "rb"); if (!f) return -1;
  uint8_t hd[REC_HDR];
  if (fread(hd, 1, REC_HDR, f) != REC_HDR || memcmp(hd, REC_MAGIC, 8) || rec_g16(hd + 8) != W || rec_g16(hd + 10) != H) { fclose(f); return -1; }
  FILE* po = NULL; memset(s, 0, sizeof *s);
  for (;;) {
    int c = fgetc(f); if (c == EOF) break;
    if (c == 'F') {
      uint8_t b[9]; if (fread(b, 1, 9, f) != 9) break;
      long cl = (long)rec_g32(b + 5), skip = cl + ((b[0] & REC_F_PAL) ? 512 : 0);
      if (cl <= 0 || cl > ENC_CAP || fseek(f, skip, SEEK_CUR) != 0) break;
      s->frames++; s->t_end = rec_g32(b + 1);
    } else if (c == 'A') {
      uint8_t a[7]; if (fread(a, 1, 7, f) != 7) break;
      const int fmt = a[0], n = rec_g16(a + 5); const int rate = fmt == 1 ? 11025 : fmt == 2 ? 22050 : 0;
      int16_t* pcm = (int16_t*)malloc((size_t)n * 2 + 2);
      if (!pcm || fread(pcm, 2, (size_t)n, f) != (size_t)n) { free(pcm); break; }
      if (rate && (!s->rate || s->rate == rate)) {
        if (!po) { po = fopen(pcmpath, "wb"); s->rate = rate; }
        if (po) {
          long start = (long)((long long)rec_g32(a + 1) * rate / 1000) - n; if (start < s->samples) start = s->samples;
          static const int16_t z[512];
          while (s->samples < start) { long k = start - s->samples; if (k > 512) k = 512; fwrite(z, 2, (size_t)k, po); s->samples += k; }
          fwrite(pcm, 2, (size_t)n, po); s->samples += n;
        }
      }
      free(pcm);
    } else break;
  }
  if (po) {
    const long want = (long)((long long)(s->t_end + 1000 / opt_fps + 1) * s->rate / 1000);
    static const int16_t z[512];
    while (s->samples < want) { long k = want - s->samples; if (k > 512) k = 512; fwrite(z, 2, (size_t)k, po); s->samples += k; }
    fclose(po);
  }
  fclose(f);
  return s->frames > 0 ? 0 : -1;
}

// ---------- pass 2: frame berpalet -> RGB888 (diperbesar sx kali, tetangga terdekat) ke fd
static int wr_all(int fd, const uint8_t* b, size_t n) { while (n) { ssize_t w = write(fd, b, n); if (w < 0) { if (errno == EINTR) continue; return -1; } b += w; n -= (size_t)w; } return 0; }

static void build_lut(const uint16_t* pal, int swap, uint8_t lut[256][3]) {
  for (int i = 0; i < 256; i++) {
    uint16_t v = pal[i]; if (swap) v = (uint16_t)(((v & 31) << 11) | (v & 0x07E0) | (v >> 11));
    const int r = v >> 11, g = (v >> 5) & 63, b = v & 31;
    lut[i][0] = (uint8_t)((r << 3) | (r >> 2)); lut[i][1] = (uint8_t)((g << 2) | (g >> 4)); lut[i][2] = (uint8_t)((b << 3) | (b >> 2));
  }
}
// fmt 0 = RGB888 diperbesar sx kali (tetangga terdekat); fmt 1 = NV12 640x400 (hanya sx == 2). Frame yang tidak berubah memakai ulang buffer jadi (tanpa hitung ulang).
static int emit_frames(const char* path, uint32_t t_end, int sx, int fmt, int outfd) {
  FILE* f = fopen(path, "rb"); if (!f) return -1;
  if (fseek(f, REC_HDR, SEEK_SET) != 0) { fclose(f); return -1; }
  const size_t ow = (size_t)W * sx, oh = (size_t)H * sx, osz = fmt ? ow * oh * 3 / 2 : ow * oh * 3;
  uint8_t* rgb = (uint8_t*)malloc(osz); uint16_t pal[256]; uint8_t lut[256][3]; int swap = 0, rc = 0;
  if (!rgb || (fmt && sx != 2)) { free(rgb); fclose(f); return -1; }
  memset(cur, 0, (size_t)W * H); memset(pal, 0, sizeof pal);
  fhdr_t nx; int have = next_frame(f, &nx), dirty = 1;
  const long nout = (long)((long long)t_end * opt_fps / 1000) + 1;
  for (long k = 0; k < nout && !rc; k++) {
    const uint32_t tk = (uint32_t)((long long)k * 1000 / opt_fps);
    while (have && nx.t <= tk) {
      if (nx.pal) memcpy(pal, nx.palv, sizeof pal);
      swap = nx.swap;
      if (nx.key) { if (rec_rle_dec(encb, nx.clen, cur, (long)W * H) != 0) { rc = -1; break; } }
      else { if (rec_rle_dec(encb, nx.clen, tmpb, (long)W * H) != 0) { rc = -1; break; } for (long i = 0; i < (long)W * H; i++) cur[i] ^= tmpb[i]; }
      dirty = 1; have = next_frame(f, &nx);
    }
    if (rc) break;
    if (dirty) {
      if (!fmt) { build_lut(pal, swap, lut);
        if (opt_bgr) for (int i = 0; i < 256; i++) { uint8_t t = lut[i][0]; lut[i][0] = lut[i][2]; lut[i][2] = t; } }
      if (fmt) rec_nv12_expand(cur, W, H, pal, swap, opt_bgr, rgb);
      else {
        for (int y = 0; y < H; y++) {
          uint8_t* o = rgb + (size_t)y * sx * ow * 3; const uint8_t* s = cur + (size_t)y * W;
          for (int x = 0; x < W; x++) for (int j = 0; j < sx; j++) { memcpy(o, lut[s[x]], 3); o += 3; }
          for (int j = 1; j < sx; j++) memcpy(rgb + ((size_t)y * sx + j) * ow * 3, rgb + (size_t)y * sx * ow * 3, ow * 3);
        }
      }
      dirty = 0;
    }
    if (wr_all(outfd, rgb, osz) != 0) rc = -1;
  }
  free(rgb); fclose(f);
  return rc;
}

// ---------- proses anak
static pid_t spawn(char* const argv[], int in_fd, int* pipe_in) {      // pipe_in != NULL: buat pipa ke stdin anak
  int p[2] = { -1, -1 };
  if (pipe_in && pipe(p) != 0) return -1;
  pid_t pid = fork();
  if (pid < 0) return -1;
  if (pid == 0) {
    if (pipe_in) { dup2(p[0], 0); close(p[0]); close(p[1]); }
    else if (in_fd >= 0) dup2(in_fd, 0);
    else { int n = open("/dev/null", O_RDONLY); if (n >= 0) dup2(n, 0); }
    execvp(argv[0], argv); _exit(127);
  }
  if (pipe_in) { close(p[0]); *pipe_in = p[1]; }
  return pid;
}
static int waitp(pid_t pid) { int st; while (waitpid(pid, &st, 0) < 0) if (errno != EINTR) return -1; return WIFEXITED(st) ? WEXITSTATUS(st) : -1; }

static const char* exec_path(const char* p, char* tmp, size_t n) {       // kartu SD (FAT) tanpa izin eksekusi: salin ke /tmp
  if (!p || access(p, F_OK) != 0) return NULL;
  if (access(p, X_OK) == 0) return p;
  snprintf(tmp, n, "/tmp/x.%s", strrchr(p, '/') ? strrchr(p, '/') + 1 : p);
  FILE* a = fopen(p, "rb"); FILE* b = a ? fopen(tmp, "wb") : NULL; if (!b) { if (a) fclose(a); return NULL; }
  char buf[8192]; size_t k; while ((k = fread(buf, 1, sizeof buf, a)) > 0) fwrite(buf, 1, k, b);
  fclose(a); fclose(b); chmod(tmp, 0755);
  return access(tmp, X_OK) == 0 ? tmp : NULL;
}

// REC_HW_V2: tanya rechw apa yang bisa dilakukannya. Bit 1 = rgb, bit 2 = nv12. rechw V1 tidak mengenal -caps: keluar 2 tanpa keluaran -> 0 (jalur RGB lama).
static int hw_caps(const char* hw) {
  char cmd[512]; snprintf(cmd, sizeof cmd, "'%s' -caps </dev/null 2>/dev/null", hw);
  FILE* p = popen(cmd, "r"); if (!p) return 0;
  char l[128] = ""; if (!fgets(l, sizeof l, p)) l[0] = 0;
  const int st = pclose(p); int c = 0;
  if (st == 0 && strstr(l, "REC_HW_V2")) { if (strstr(l, " rgb")) c |= 1; if (strstr(l, " nv12")) c |= 2; }
  return c;
}

// Mux H.264 (copy) + audio ke MP4. 0 = ok.
static int mux_hw(const char* h264, const char* pcm, int rate, double dur, const char* out) {
  char fps[16], ar[16], dd[32]; snprintf(fps, sizeof fps, "%d", opt_fps); snprintf(ar, sizeof ar, "%d", rate); snprintf(dd, sizeof dd, "%.3f", dur);
  char* a[40]; int n = 0;
  a[n++] = (char*)ffmpeg; a[n++] = "-y"; a[n++] = "-nostdin"; a[n++] = "-loglevel"; a[n++] = "error";
  a[n++] = "-f"; a[n++] = "h264"; a[n++] = "-framerate"; a[n++] = fps; a[n++] = "-i"; a[n++] = (char*)h264;
  if (pcm) { a[n++] = "-f"; a[n++] = "s16le"; a[n++] = "-ar"; a[n++] = ar; a[n++] = "-ac"; a[n++] = "1"; a[n++] = "-i"; a[n++] = (char*)pcm; }
  a[n++] = "-c:v"; a[n++] = "copy";
  if (pcm) { a[n++] = "-c:a"; a[n++] = "aac"; a[n++] = "-b:a"; a[n++] = "96k"; }
  a[n++] = "-t"; a[n++] = dd; a[n++] = "-f"; a[n++] = "mp4"; a[n++] = "-movflags"; a[n++] = "+faststart"; a[n++] = (char*)out; a[n] = NULL;
  pid_t p = spawn(a, -1, NULL); return p < 0 ? -1 : waitp(p);
}

static int convert(const char* path) {
  char base[300]; const char* sl = strrchr(path, '/'); snprintf(base, sizeof base, "%s", sl ? sl + 1 : path);
  char* dot = strrchr(base, '.'); if (dot) *dot = 0;
  char pcm[360], h264[360], tmpout[360], out[360], vdir[300];
  snprintf(vdir, sizeof vdir, "%s/videos", root); mkdir(vdir, 0777);
  snprintf(pcm, sizeof pcm, "%s/.rec/%s.pcm", root, base); snprintf(h264, sizeof h264, "%s/.rec/%s.h264", root, base);
  snprintf(tmpout, sizeof tmpout, "%s/.rec/%s.mp4.tmp", root, base); snprintf(out, sizeof out, "%s/videos/%s.mp4", root, base);

  scan_t s;
  if (scan(path, pcm, &s) != 0) { die_msg("rekaman kosong / rusak, dibuang"); unlink(pcm); { char mk[360]; snprintf(mk, sizeof mk, "%s/.rec/%s.live", root, base); unlink(mk); unlink(h264); } return opt_keep ? -1 : (unlink(path), 0); }
  const long nout = (long)((long long)s.t_end * opt_fps / 1000) + 1; const double dur = (double)nout / opt_fps;
  const char* pcmp = s.rate ? pcm : NULL;
  printf("recmux: %s -> %s (%ld frame, %.1f dtk%s)\n", path, out, s.frames, dur, pcmp ? ", dengan suara" : ""); fflush(stdout);
  int done = 0;

  // REC_LIVE_V1: rec.h sudah meng-encode H.264 selama merekam (penanda <nama>.live cocok dengan jumlah frame, fps, ukuran) -> hanya kemas dengan audio.
  if (!opt_sw && !opt_nolive && opt_x == 2) {
    char mk[360]; snprintf(mk, sizeof mk, "%s/.rec/%s.live", root, base);
    FILE* lf = fopen(mk, "r"); long lfr = 0; int lfps = 0, lw = 0, lh = 0; struct stat sb;
    if (lf) { char tag[32] = ""; if (fscanf(lf, "%31s %ld %d %d %d", tag, &lfr, &lfps, &lw, &lh) != 5 || strcmp(tag, "REC_LIVE_V1")) lfr = 0; fclose(lf); }
    if (lfr == nout && lfps == opt_fps && lw == W * 2 && lh == H * 2 && stat(h264, &sb) == 0 && sb.st_size > 0) {
      if (mux_hw(h264, pcmp, s.rate, dur, tmpout) == 0) { done = 1; printf("recmux: video sudah di-encode live (VENC H.264), hanya mengemas\n"); }
      else if (pcmp && mux_hw(h264, NULL, s.rate, dur, tmpout) == 0) { done = 1; printf("recmux: video sudah di-encode live (VENC H.264), dikemas TANPA suara (ffmpeg tidak bisa membaca PCM: perlu ffmpeg baru dengan demuxer pcm_s16le)\n"); }
      else printf("recmux: kemas hasil live gagal, encode ulang dari .nyxrec\n");
    } else if (lf) printf("recmux: hasil live tidak cocok, encode ulang dari .nyxrec\n");
    if (!done) unlink(h264);
    fflush(stdout);
  }
  char hwtmp[64] = ""; const char* hw = (opt_sw || done) ? NULL : exec_path(hwbin, hwtmp, sizeof hwtmp);
  if (hw && opt_x == 2) {                                              // 1. ENCODER HARDWARE (VENC)
    char sw_[16], sh_[16], sf[16], sk[16]; snprintf(sw_, sizeof sw_, "%d", W * 2); snprintf(sh_, sizeof sh_, "%d", H * 2); snprintf(sf, sizeof sf, "%d", opt_fps); snprintf(sk, sizeof sk, "%d", opt_kbps);
    const int nv = !opt_rgb && (hw_caps(hw) & 2);                      // REC_HW_V2: NV12 bila rechw bisa
    char* a[20]; int n = 0;
    a[n++] = (char*)hw; a[n++] = "-w"; a[n++] = sw_; a[n++] = "-h"; a[n++] = sh_; a[n++] = "-fps"; a[n++] = sf; a[n++] = "-kbps"; a[n++] = sk; a[n++] = "-o"; a[n++] = h264;
    if (nv) { a[n++] = "-pix"; a[n++] = "nv12"; }
    a[n] = NULL;
    int fd = -1; pid_t p = spawn(a, -1, &fd);
    if (p > 0) {
      const int er = emit_frames(path, s.t_end, 2, nv, fd); close(fd);
      const int rc = waitp(p);
      int mx = -99;   // REC_DIAG_V1: -99 = mux tidak dicoba
      if (er == 0 && rc == 0) { mx = mux_hw(h264, pcmp, s.rate, dur, tmpout); if (mx != 0 && pcmp) mx = mux_hw(h264, NULL, s.rate, dur, tmpout); }
      if (er == 0 && rc == 0 && mx == 0) { done = 1; printf("recmux: encoder hardware Luckfox (VENC H.264, %s)\n", nv ? "NV12" : "RGB888"); }
      else { printf("recmux: encoder hardware tidak berhasil (emit=%d rechw=%d mux=%d; 127=ffmpeg tak bisa jalan), pakai encode software\n", er, rc, mx); }
    }
    unlink(h264);
  } else if (!opt_sw && !done) printf("recmux: rechw tidak ada, pakai encode software\n");
  if (hwtmp[0]) unlink(hwtmp);
  fflush(stdout);

  for (int pass = 0; pass < 2 && !done; pass++) {                      // 2. CADANGAN: ffmpeg mpeg4 (software); putaran 2 = tanpa suara bila PCM tidak terbaca
    const char* pc = pass ? NULL : pcmp; if (pass && !pcmp) break;
    char sz[16], sc[48], fp[16], ar[16], dd[32]; snprintf(sz, sizeof sz, "%dx%d", W, H); snprintf(sc, sizeof sc, "scale=%d:%d:flags=neighbor,format=yuv420p", W * opt_x, H * opt_x);
    snprintf(fp, sizeof fp, "%d", opt_fps); snprintf(ar, sizeof ar, "%d", s.rate); snprintf(dd, sizeof dd, "%.3f", dur);
    char* a[48]; int n = 0;
    a[n++] = (char*)ffmpeg; a[n++] = "-y"; a[n++] = "-loglevel"; a[n++] = "error";
    a[n++] = "-f"; a[n++] = "rawvideo"; a[n++] = "-pixel_format"; a[n++] = "rgb24"; a[n++] = "-video_size"; a[n++] = sz; a[n++] = "-framerate"; a[n++] = fp; a[n++] = "-i"; a[n++] = "pipe:0";
    if (pc) { a[n++] = "-f"; a[n++] = "s16le"; a[n++] = "-ar"; a[n++] = ar; a[n++] = "-ac"; a[n++] = "1"; a[n++] = "-i"; a[n++] = pcm; }
    a[n++] = "-vf"; a[n++] = sc; a[n++] = "-c:v"; a[n++] = "mpeg4"; a[n++] = "-q:v"; a[n++] = "4"; a[n++] = "-g"; a[n++] = "60";
    if (pc) { a[n++] = "-c:a"; a[n++] = "aac"; a[n++] = "-b:a"; a[n++] = "96k"; }
    a[n++] = "-t"; a[n++] = dd; a[n++] = "-f"; a[n++] = "mp4"; a[n++] = "-movflags"; a[n++] = "+faststart"; a[n++] = tmpout; a[n] = NULL;
    int fd = -1; pid_t p = spawn(a, -1, &fd);
    if (p > 0) { const int er = emit_frames(path, s.t_end, 1, 0, fd); close(fd); const int rc = waitp(p); done = (er == 0 && rc == 0); if (!done) printf("recmux: encode software gagal (emit=%d ffmpeg=%d)\n", er, rc); if (done) printf("recmux: encode software (ffmpeg mpeg4)%s\n", pc ? "" : ", TANPA suara (ffmpeg tidak bisa membaca PCM: perlu ffmpeg baru dengan demuxer pcm_s16le)"); }
  }
  unlink(pcm);
  { char mk[360]; snprintf(mk, sizeof mk, "%s/.rec/%s.live", root, base); unlink(mk); unlink(h264); }
  if (done && rename(tmpout, out) == 0) { if (!opt_keep) unlink(path); printf("recmux: selesai %s\n", out); fflush(stdout); return 0; }
  if (done) printf("recmux: rename gagal: %s\n", strerror(errno));   // REC_DIAG_V1
  unlink(tmpout);
  die_msg("konversi gagal, berkas .nyxrec disimpan (coba lagi nanti)");
  return -1;
}

static int cmp(const void* a, const void* b) { return strcmp(*(char* const*)a, *(char* const*)b); }

int main(int argc, char** argv) {
  signal(SIGPIPE, SIG_IGN);
  int first = argc;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "-sw")) opt_sw = 1; else if (!strcmp(argv[i], "-bgr")) opt_bgr = 1; else if (!strcmp(argv[i], "-rgb")) opt_rgb = 1; else if (!strcmp(argv[i], "-nolive")) opt_nolive = 1; else if (!strcmp(argv[i], "-keep")) opt_keep = 1;
    else if (i + 1 < argc && !strcmp(argv[i], "-r")) root = argv[++i];
    else if (i + 1 < argc && !strcmp(argv[i], "-ff")) ffmpeg = argv[++i];
    else if (i + 1 < argc && !strcmp(argv[i], "-hw")) hwbin = argv[++i];
    else if (i + 1 < argc && !strcmp(argv[i], "-fps")) opt_fps = atoi(argv[++i]);
    else if (i + 1 < argc && !strcmp(argv[i], "-x")) opt_x = atoi(argv[++i]);
    else if (i + 1 < argc && !strcmp(argv[i], "-kbps")) opt_kbps = atoi(argv[++i]);
    else { first = i; break; }
  }
  if (opt_fps < 1 || opt_fps > 60 || opt_x < 1 || opt_x > 4) { die_msg("argumen salah"); return 1; }
  nice(19);
  char dir[300], lk[320]; snprintf(dir, sizeof dir, "%s/.rec", root); mkdir(dir, 0777); snprintf(lk, sizeof lk, "%s/.lock", dir);
  int lfd = open(lk, O_RDWR | O_CREAT, 0666);
  if (lfd >= 0 && flock(lfd, first < argc ? LOCK_EX : (LOCK_EX | LOCK_NB)) != 0) { printf("recmux: sudah ada proses lain\n"); return 0; }   // REC_NOW_V1: berkas disebut eksplisit = antre di belakang yang sedang jalan
  cur = (uint8_t*)malloc((size_t)W * H); tmpb = (uint8_t*)malloc((size_t)W * H); encb = (uint8_t*)malloc((size_t)ENC_CAP);
  if (!cur || !tmpb || !encb) { die_msg("RAM kurang"); return 1; }

  char** list = NULL; int nl = 0;
  if (first < argc) { for (int i = first; i < argc; i++) { list = (char**)realloc(list, sizeof(char*) * (size_t)(nl + 1)); list[nl++] = strdup(argv[i]); } }
  else {
    DIR* d = opendir(dir);
    for (struct dirent* e; d && (e = readdir(d)); ) {
      const size_t l = strlen(e->d_name);
      if (l > 7 && !strcmp(e->d_name + l - 7, ".nyxrec") && e->d_name[0] != '.') { char p[400]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name); list = (char**)realloc(list, sizeof(char*) * (size_t)(nl + 1)); list[nl++] = strdup(p); }
    }
    if (d) closedir(d);
  }
  if (nl) qsort(list, (size_t)nl, sizeof(char*), cmp);
  int bad = 0; for (int i = 0; i < nl; i++) if (convert(list[i]) != 0) bad++;
  return bad ? 1 : 0;
}

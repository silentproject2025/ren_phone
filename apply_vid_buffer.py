#!/usr/bin/env python3
# VID_BUF_V1: pemutar video Luckfox mengumpulkan frame di buffer RAM besar dulu, baru mengirimnya rata ke layar.
# Jalankan dari root repo ren_phone:  python3 apply_vid_buffer.py
# Semua edit diperiksa dulu; kalau ada yang tidak cocok, tidak ada file yang diubah.
import sys, os

F = "firmware/spi_link/vid/vid.c"
R = "firmware/spi_link/vid/README.md"
C = "CHANGELOG-accretion-v3.md"
for p in (F, R, C):
    if not os.path.isfile(p):
        sys.exit("Jalankan dari root repo ren_phone (file tidak ada: %s)." % p)

s = open(F, encoding="utf-8", newline="").read()
if "VID_BUF_V1" in s:
    sys.exit("Patch sudah terpasang.")
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n")


def sub(old, new):
    global s
    n = s.count(old)
    if n != 1:
        sys.exit("GAGAL: anchor ketemu %dx: %r\nTidak ada file yang diubah." % (n, old[:70]))
    s = s.replace(old, new)


# ---- 1. thread pengirim membawa palet sendiri (palet global sekarang dipakai thread decode) ----
sub("static uint8_t  q_pix[VF_W * VF_H], s_pix[VF_W * VF_H];",
    "static uint8_t  q_pix[VF_W * VF_H], s_pix[VF_W * VF_H];\nstatic uint16_t q_pal[256], s_pal[256];   // VID_BUF_V1")
sub("pending = 0; memcpy(s_pix, q_pix, sizeof s_pix);",
    "pending = 0; memcpy(s_pix, q_pix, sizeof s_pix); memcpy(s_pal, q_pal, sizeof s_pal);")
sub("if (vtx_send(s_pix, pal) == 0)", "if (vtx_send(s_pix, s_pal) == 0)")
sub("static void queue_frame(void) {\n  pthread_mutex_lock(&mu);\n  memcpy(q_pix, out_pix, sizeof q_pix); pending = 1;",
    "static void queue_frame(const uint8_t* px, const uint16_t* pl) {\n  pthread_mutex_lock(&mu);\n  memcpy(q_pix, px, sizeof q_pix); memcpy(q_pal, pl, sizeof q_pal); pending = 1;")

# ---- 2. ring frame + thread decode, sebelum main() ----
RING = r'''// VID_BUF_V1: buffer besar di RAM. Thread decode membaca ffmpeg, mengubah ke 256 warna, dan menaruh frame di ring;
// pemutar menunggu ring cukup terisi, lalu mengambil satu frame per langkah waktu dan mengirimnya.
// Kalau ring kosong saat main (decode kalah cepat), pemutar berhenti, mengisi ulang, lalu lanjut (bukan melompat).
#define VB_MB_DEF  24     // batas ring (MB), dikecilkan otomatis sesuai RAM bebas; ubah dengan -bufmb
#define VB_FILL_S  20.0   // paling lama menunggu ring terisi sebelum mulai putar; ubah dengan -fill
typedef struct { uint8_t pix[VF_W * VF_H]; uint16_t pal[256]; } vslot_t;
static vslot_t* ring;
static int ring_n, r_head, r_cnt, ring_gen, req_seek, p_eof, p_stop;
static double req_pos;
static volatile unsigned p_made;
static pthread_mutex_t rmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  r_space = PTHREAD_COND_INITIALIZER;
static FILE* dec;
static const char *g_ff, *g_file;
static double g_fps;
static uint8_t held_pix[VF_W * VF_H];
static uint16_t held_pal[256];

static void* dec_thread(void* a) {
  static uint8_t buf[SRC_BYTES], turned[SRC_BYTES];
  (void)a;
  for (;;) {
    pthread_mutex_lock(&rmu);
    while (!p_stop && !req_seek && (p_eof || r_cnt >= ring_n)) pthread_cond_wait(&r_space, &rmu);
    const int sk = req_seek, g = ring_gen, stp = p_stop;
    const double sp = req_pos;
    req_seek = 0;
    pthread_mutex_unlock(&rmu);
    if (stp) break;
    if (sk) {
      if (dec) pclose(dec);
      dec = open_decoder(g_ff, g_file, sp, g_fps);
      if (!dec) { perror("ffmpeg"); pthread_mutex_lock(&rmu); if (g == ring_gen) p_eof = 1; pthread_mutex_unlock(&rmu); }
      continue;
    }
    if (!dec || fread(buf, 1, SRC_BYTES, dec) != SRC_BYTES) {
      pthread_mutex_lock(&rmu); if (g == ring_gen) p_eof = 1; pthread_mutex_unlock(&rmu);
      continue;
    }
    rotate_frame((const uint16_t*)buf, (uint16_t*)turned);
    convert(turned);
    pthread_mutex_lock(&rmu);
    if (g == ring_gen && r_cnt < ring_n) {          // g berubah = ada seek/putar saat frame ini dikerjakan: buang
      vslot_t* sl = &ring[(r_head + r_cnt) % ring_n];
      memcpy(sl->pix, out_pix, sizeof sl->pix); memcpy(sl->pal, pal, sizeof sl->pal);
      r_cnt++; p_made++;
    }
    pthread_mutex_unlock(&rmu);
  }
  return NULL;
}
static void ring_stat(int* cnt, int* eofp) {
  pthread_mutex_lock(&rmu); *cnt = r_cnt; *eofp = p_eof; pthread_mutex_unlock(&rmu);
}

int main(int argc, char** argv) {'''
sub("int main(int argc, char** argv) {", RING)

# ---- 3. opsi baris perintah ----
sub("uint32_t hz = 40000000; int hs = 54, limit = 0; double ss = 0, fps = 0;",
    "uint32_t hz = 40000000; int hs = 54, limit = 0, bufmb = VB_MB_DEF; double ss = 0, fps = 0, fillmax = VB_FILL_S;")
sub('else if (!strcmp(argv[i], "-spidev")) dev = argv[i + 1];',
    'else if (!strcmp(argv[i], "-spidev")) dev = argv[i + 1];\n'
    '    else if (!strcmp(argv[i], "-bufmb")) bufmb = atoi(argv[i + 1]);       // VID_BUF_V1\n'
    '    else if (!strcmp(argv[i], "-fill")) fillmax = atof(argv[i + 1]);')
sub("  static uint8_t buf[SRC_BYTES], turned[SRC_BYTES];\n  probe(ff, file);", "  probe(ff, file);")

# ---- 4. loop utama baru ----
a = s.index("  FILE* dec = open_decoder(ff, file, ss, fps);")
b = s.index("  if (dump) {\n    FILE* f = fopen(dump")
LOOP = r'''  // VID_BUF_V1: ring di RAM
  {
    const long need_kb = (long)vid_w * vid_h * 3 / 2 * 6 / 1024 + 6144, have_kb = mem_avail_kb();
    long bud_kb = have_kb > 0 ? have_kb - need_kb - 4096 : 8192;   // sisakan RAM untuk ffmpeg
    if (bufmb < 1) bufmb = 1;
    if (bud_kb > (long)bufmb * 1024) bud_kb = (long)bufmb * 1024;
    ring_n = (int)(bud_kb * 1024 / (long)sizeof(vslot_t));
    if (ring_n < 8) ring_n = 8;
    while (ring_n > 4 && !(ring = (vslot_t*)malloc((size_t)ring_n * sizeof(vslot_t)))) ring_n /= 2;
    if (!ring) { printf("playerr: RAM habis untuk buffer video\n"); return 2; }
    printf("buffer %d frame (%.1f MB, %.1f dtk)\n", ring_n, ring_n * (double)sizeof(vslot_t) / 1048576.0, ring_n / fps);
  }
  g_ff = ff; g_file = file; g_fps = fps; req_seek = 1; req_pos = ss;
  pthread_t pth;
  pthread_create(&pth, NULL, dec_thread, NULL);
  const double step = 1.0 / fps;
  double pos = ss, t0 = now_s(), next = t0, tlog = t0, tprog = t0, tbuf = t0, t_pause = 0, t_eof = 0;
  t_ok = t0;
  unsigned frames = 0, f0 = 0, s0 = 0, m0 = 0, prevb = 0, rebufs = 0;
  int paused = 0, eof = 0, got = 0, buffering = 1, initial = 1;
  while (!stop) {
    const unsigned b = dump ? 0 : vtx_buttons, rise = b & ~prevb; prevb = b;
    const double t = now_s();
    if (b & BTN_QUIT) break;
    if (!dump && t - t_ok > (ever_ok ? 4.0 : 25.0)) { printf("link ke S3 putus\n"); break; }
    if (rise & BTN_OK) { paused = !paused; if (paused) t_pause = t; else next += t - t_pause; }
    int seek = 0;
    if (rise & BTN_LEFT)  { pos = pos > 10 ? pos - 10 : 0; seek = 1; }
    if (rise & BTN_RIGHT) { pos += 10; seek = 1; }
    if (rise & BTN_UP)    { rot = (rot + 90) % 360; rot_save(file); seek = 1; }   // VID_ROT_V1: putar manual
    if (seek) {                                         // buang ring, thread decode membuka ulang di posisi baru
      pthread_mutex_lock(&rmu);
      r_head = 0; r_cnt = 0; p_eof = 0; ring_gen++; req_seek = 1; req_pos = pos;
      pthread_cond_signal(&r_space);
      pthread_mutex_unlock(&rmu);
      eof = 0; t_eof = 0; paused = 0; next = now_s(); buffering = 1; tbuf = next; initial = 0;
    }
    int cnt, pe;
    ring_stat(&cnt, &pe);
    if (!paused && !eof && !buffering && cnt == 0) {
      if (pe) { eof = 1; t_eof = t; printf("selesai\n"); if (dump) break; }
      else { buffering = 1; tbuf = t; rebufs++; printf("buffer habis, mengisi ulang (%u)\n", rebufs); fflush(stdout); }
    }
    if (paused || eof) {                               // tahan frame terakhir; kirim ulang supaya tombol tetap terbaca
      if (got) queue_frame(held_pix, held_pal);
      if (eof && !paused && (b & (BTN_FIRE | BTN_USE))) break;
      if (eof && !paused && t_eof > 0 && t - t_eof > 2.0) break;   // VID_POLISH_V1: keluar otomatis
      usleep(100000); continue;
    }
    if (buffering) {
      const double el = t - tbuf, rate = el > 0.3 ? cnt / el : 0;
      const int rb = (int)(fps * 8), need = initial || rb > ring_n ? ring_n : rb;   // isi ulang cukup ~8 dtk
      if (cnt >= need || pe || (dump && cnt > 0) || (cnt >= (int)(fps * 2) && rate >= fps * 1.3) || (el >= fillmax && cnt >= (int)fps)) {
        buffering = 0; initial = 0; next = now_s();
        printf("mulai putar, buffer %d frame, decode %.1f fps\n", cnt, rate); fflush(stdout);
      } else {
        if (got) queue_frame(held_pix, held_pal); else t_ok = t;   // sebelum frame pertama: jangan dianggap link putus
        if (t - tprog >= 2.0) { printf("mengisi buffer %d/%d (decode %.1f fps)\n", cnt, need, rate); fflush(stdout); tprog = t; }
        usleep(100000); continue;
      }
    }
    pthread_mutex_lock(&rmu);                           // ambil satu frame dari ring
    memcpy(held_pix, ring[r_head].pix, sizeof held_pix); memcpy(held_pal, ring[r_head].pal, sizeof held_pal);
    r_head = (r_head + 1) % ring_n; r_cnt--;
    pthread_cond_signal(&r_space);
    pthread_mutex_unlock(&rmu);
    got = 1; frames++; pos += step; next += step;
    if (!dump) queue_frame(held_pix, held_pal);
    if (dump && (int)frames >= limit) break;
    const double tn = now_s();
    if (!dump && tn - tlog >= 5.0) {
      int c2, e2; ring_stat(&c2, &e2);
      printf("%.0f dtk  putar=%.1f fps  kirim=%.1f fps  decode=%.1f fps  buffer=%d/%d  isi_ulang=%u\n", pos,
             (frames - f0) / (tn - tlog), (sent - s0) / (tn - tlog), (p_made - m0) / (tn - tlog), c2, ring_n, rebufs); fflush(stdout);
      f0 = frames; s0 = sent; m0 = p_made; tlog = tn;
    }
    const double tw = now_s();
    if (next > tw) usleep((useconds_t)((next - tw) * 1e6)); else if (tw - next > 0.5) next = tw;
  }
  pthread_mutex_lock(&rmu); p_stop = 1; pthread_cond_signal(&r_space); pthread_mutex_unlock(&rmu);
  pthread_join(pth, NULL);
  { const int st = dec ? pclose(dec) : 0;
    if (eof && st != 0) printf("peringatan: ffmpeg berhenti tidak normal (status %d), kemungkinan RAM habis\n", st); }
  free(ring);
'''
s = s[:a] + LOOP + s[b:]
sub("const uint16_t c = pal[out_pix[i]];", "const uint16_t c = held_pal[held_pix[i]];")
if "VID_BUF_V1" not in s or "queue_frame()" in s:
    sys.exit("GAGAL: hasil akhir tidak konsisten. Tidak ada file yang diubah.")

# ---- 5. README + changelog ----
r = open(R, encoding="utf-8", newline="").read()
rn = "\r\n" if "\r\n" in r else "\n"
r = r.replace("\r\n", "\n")
if "VID_BUF_V1" not in r:
    r = r.rstrip("\n") + (
        "\n\n## Buffer besar `VID_BUF_V1`\n"
        "Thread decode mengisi ring frame di RAM (64,5 KB per frame). Pemutar mulai setelah ring penuh, atau lebih awal kalau decode jelas lebih cepat\n"
        "dari fps video, atau setelah `-fill` detik (20). Kalau ring kosong saat putar, video berhenti di frame terakhir, mengisi ulang ~8 dtk, lalu lanjut\n"
        "(tidak ada lagi frame yang dilewati karena decode telat). Ukuran ring = `-bufmb` (24 MB) dikecilkan sesuai RAM bebas dikurangi kebutuhan ffmpeg.\n"
        "Log tiap 5 dtk: `putar` (frame diambil dari ring), `kirim` (frame yang benar-benar lolos SPI), `decode`, `buffer`, `isi_ulang`.\n"
        "Buffer hanya meratakan, tidak menambah kecepatan: kalau rata-rata `decode` di bawah fps video, buffer akan habis lagi dan video berhenti mengisi ulang.\n")
    open(R, "w", encoding="utf-8", newline="").write(r.replace("\n", rn))
c = open(C, encoding="utf-8", newline="").read()
cn = "\r\n" if "\r\n" in c else "\n"
c = c.replace("\r\n", "\n")
anchor = "## Unreleased\n"
if "VID_BUF_V1" not in c and c.count(anchor) == 1:
    c = c.replace(anchor, anchor + "- Changed: the Luckfox video player decodes into a large RAM ring first and sends frames at an even pace (VID_BUF_V1). It starts when the ring is full, when decoding is clearly faster than the video, or after 20 s; if the ring runs dry it pauses on the last frame and refills (about 8 s) instead of skipping frames. New options `-bufmb` and `-fill`; the 5 s log shows `putar`, `kirim`, `decode`, `buffer`, `isi_ulang`. A buffer only evens out speed, it cannot make a decoder faster than real time. Not yet tested on a device. Script: `apply_vid_buffer.py`\n", 1)
    open(C, "w", encoding="utf-8", newline="").write(c.replace("\n", cn))

open(F, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
print("OK: VID_BUF_V1 terpasang. Bangun ulang `vid`: cd firmware/spi_link/vid && make CC=... LDFLAGS=-static")

// LFXUNZIP_V1: ekstrak ZIP di Luckfox (Accretion v3). Tanpa zlib, memori tetap (+ daftar isi per entri).
// Pakai: lfxunzip -r <folder data>
//   Tugas  : <data>/.update/unzip.job = "<id>\n<zip>\n<tujuan>\n" (path relatif dari folder data)
//   Status : <data>/.update/unzip.st  = "<id> <R|D|F> <entri> <total> <ok> <dilewati> <pesan>"
// Langsung pindah ke latar belakang (-f = tetap di depan) supaya lolos dari batas 20 detik FS_EXEC.
// File lama tidak ditimpa. Tidak didukung: ZIP64, ZIP terenkripsi, metode selain stored/deflate.
#define _FILE_OFFSET_BITS 64
#define _DEFAULT_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

static char stPath[1100], stTmp[1100];
static unsigned long long jobId;
static unsigned cur, total, nOk, nSkip;
static time_t lastSt;

static void status(char st, const char *msg, int force) {
  time_t now = time(NULL);
  if (!force && now == lastSt) return;
  lastSt = now;
  FILE *f = fopen(stTmp, "w");
  if (!f) return;
  fprintf(f, "%llu %c %u %u %u %u %s\n", jobId, st, cur, total, nOk, nSkip, msg);
  if (fclose(f) == 0) rename(stTmp, stPath);
}

// ---------------------------------------------------------------- inflate aliran (RFC 1951)
static struct {
  FILE *in, *out; uint32_t left, max, done, crc, bits; int nbits; unsigned pos; jmp_buf err;
  uint8_t ib[16384]; size_t ilen, ipos; uint8_t win[32768];
} z;
static uint32_t crcTab[256];

static void crcInit(void) {
  for (uint32_t i = 0; i < 256; i++) {
    uint32_t c = i;
    for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    crcTab[i] = c;
  }
}
static int byteIn(void) {
  if (z.ipos == z.ilen) {
    size_t n = z.left < sizeof z.ib ? z.left : sizeof z.ib;
    if (!n || (z.ilen = fread(z.ib, 1, n, z.in)) == 0) longjmp(z.err, 1);
    z.left -= (uint32_t)z.ilen; z.ipos = 0;
  }
  return z.ib[z.ipos++];
}
static void flushOut(void) {
  if (!z.pos) return;
  if (z.pos > z.max - z.done) longjmp(z.err, 1);          // lebih besar dari yang diakui daftar isi (bom ZIP)
  for (unsigned i = 0; i < z.pos; i++) z.crc = crcTab[(z.crc ^ z.win[i]) & 255] ^ (z.crc >> 8);
  if (fwrite(z.win, 1, z.pos, z.out) != z.pos) longjmp(z.err, 2);
  z.done += z.pos; z.pos = 0;
  status('R', "-", 0);
}
static void put(uint8_t c) { z.win[z.pos++] = c; if (z.pos == sizeof z.win) flushOut(); }
static uint32_t bits(int need) {
  while (z.nbits < need) { z.bits |= (uint32_t)byteIn() << z.nbits; z.nbits += 8; }
  uint32_t v = z.bits & ((1u << need) - 1);
  z.bits >>= need; z.nbits -= need;
  return v;
}
typedef struct { uint16_t count[16], sym[320]; } huff_t;
static void build(huff_t *h, const uint8_t *len, int n) {
  uint16_t off[16]; int left = 1;
  memset(h->count, 0, sizeof h->count);
  for (int i = 0; i < n; i++) h->count[len[i]]++;
  h->count[0] = 0;
  for (int l = 1; l < 16; l++) { left = left * 2 - h->count[l]; if (left < 0) longjmp(z.err, 1); }
  off[1] = 0;
  for (int l = 1; l < 15; l++) off[l + 1] = off[l] + h->count[l];
  for (int i = 0; i < n; i++) if (len[i]) h->sym[off[len[i]]++] = (uint16_t)i;
}
static int decode(const huff_t *h) {
  int code = 0, first = 0, index = 0;
  for (int l = 1; l < 16; l++) {
    code |= (int)bits(1);
    int c = h->count[l];
    if (code - first < c) return h->sym[index + code - first];
    index += c; first = (first + c) << 1; code <<= 1;
  }
  longjmp(z.err, 1);
}
static void block(const huff_t *lit, const huff_t *dst) {
  static const uint16_t lb[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
  static const uint8_t  le[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
  static const uint16_t db[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
  static const uint8_t  de[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
  for (;;) {
    int s = decode(lit);
    if (s < 256) { put((uint8_t)s); continue; }
    if (s == 256) return;
    if (s > 285) longjmp(z.err, 1);
    unsigned len = lb[s - 257] + bits(le[s - 257]);
    int d = decode(dst);
    if (d > 29) longjmp(z.err, 1);
    unsigned dist = db[d] + bits(de[d]);
    if (dist > z.done + z.pos) longjmp(z.err, 1);
    while (len--) put(z.win[(z.pos - dist) & 32767]);
  }
}
static void inflateRaw(void) {
  static const uint8_t order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
  static huff_t lit, dst, cl;
  uint8_t len[320];
  int last;
  do {
    last = (int)bits(1);
    int type = (int)bits(2);
    if (type == 0) {
      z.bits = 0; z.nbits = 0;
      unsigned n = bits(16);
      if ((n ^ 0xFFFF) != bits(16)) longjmp(z.err, 1);
      while (n--) put((uint8_t)bits(8));
    } else if (type == 1) {
      for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
      build(&lit, len, 288);
      memset(len, 5, 30); build(&dst, len, 30);
      block(&lit, &dst);
    } else if (type == 2) {
      int nl = (int)bits(5) + 257, nd = (int)bits(5) + 1, nc = (int)bits(4) + 4, i = 0;
      if (nl > 286 || nd > 30) longjmp(z.err, 1);
      memset(len, 0, sizeof len);
      for (int k = 0; k < nc; k++) len[order[k]] = (uint8_t)bits(3);
      build(&cl, len, 19);
      while (i < nl + nd) {
        int s = decode(&cl), rep = 1; uint8_t v = (uint8_t)s;
        if (s == 16) { if (!i) longjmp(z.err, 1); v = len[i - 1]; rep = 3 + (int)bits(2); }
        else if (s == 17) { v = 0; rep = 3 + (int)bits(3); }
        else if (s == 18) { v = 0; rep = 11 + (int)bits(7); }
        if (i + rep > nl + nd) longjmp(z.err, 1);
        while (rep--) len[i++] = v;
      }
      build(&lit, len, nl); build(&dst, len + nl, nd);
      block(&lit, &dst);
    } else longjmp(z.err, 1);
  } while (!last);
}

// ---------------------------------------------------------------- ZIP
typedef struct { char *name; uint32_t crc, csize, usize, lho; uint16_t flag, method; } ent_t;
static uint32_t u16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t u32(const uint8_t *p) { return u16(p) | (uint32_t)u16(p + 2) << 16; }

static ent_t *readDir(FILE *f) {
  static uint8_t tail[65557];
  if (fseeko(f, 0, SEEK_END)) return NULL;
  off_t size = ftello(f);
  size_t n = size < (off_t)sizeof tail ? (size_t)size : sizeof tail;
  if (n < 22 || fseeko(f, size - (off_t)n, SEEK_SET) || fread(tail, 1, n, f) != n) return NULL;
  long i = (long)n - 22;
  while (i >= 0 && u32(tail + i) != 0x06054B50u) i--;
  if (i < 0) return NULL;
  total = u16(tail + i + 10);
  uint32_t off = u32(tail + i + 16);
  if (total == 0xFFFF || off == 0xFFFFFFFFu || fseeko(f, (off_t)off, SEEK_SET)) return NULL;   // ZIP64
  ent_t *e = calloc(total ? total : 1, sizeof *e);
  for (unsigned k = 0; e && k < total; k++) {
    uint8_t h[46];
    if (fread(h, 1, 46, f) != 46 || u32(h) != 0x02014B50u) return NULL;
    e[k].flag = (uint16_t)u16(h + 8); e[k].method = (uint16_t)u16(h + 10);
    e[k].crc = u32(h + 16); e[k].csize = u32(h + 20); e[k].usize = u32(h + 24); e[k].lho = u32(h + 42);
    unsigned nl = u16(h + 28);
    e[k].name = calloc(1, nl + 1);
    if (!e[k].name || fread(e[k].name, 1, nl, f) != nl || fseeko(f, u16(h + 30) + u16(h + 32), SEEK_CUR)) return NULL;
    if (strlen(e[k].name) != nl) e[k].name[0] = 0;        // nama berisi NUL: tolak
  }
  return e;
}
static int safeName(const char *n) {                      // sama dengan zipxSafe di HP
  if (!*n || *n == '/' || strchr(n, '\\') || strchr(n, ':')) return 0;
  for (const char *p = n; p; p = strchr(p, '/'), p = p ? p + 1 : p)
    if (p[0] == '.' && p[1] == '.' && (p[2] == '/' || !p[2])) return 0;
  return 1;
}
static void mkParents(char *path, size_t from) {
  for (char *s = strchr(path + from, '/'); s; s = strchr(s + 1, '/')) { *s = 0; mkdir(path, 0775); *s = '/'; }
}
// 0 = berhasil, 1 = dilewati, 2 = gagal menulis (penyimpanan)
static int extract(FILE *f, const ent_t *e, const char *to) {
  uint8_t h[30]; char part[1400]; struct stat sb;
  if ((e->flag & 1) || (e->method != 0 && e->method != 8) || stat(to, &sb) == 0) return 1;
  if (fseeko(f, (off_t)e->lho, SEEK_SET) || fread(h, 1, 30, f) != 30 || u32(h) != 0x04034B50u ||
      fseeko(f, u16(h + 26) + u16(h + 28), SEEK_CUR)) return 1;
  snprintf(part, sizeof part, "%s.part", to);
  int fd = open(part, O_WRONLY | O_CREAT | O_EXCL, 0664);
  if (fd < 0) return 1;                                   // nama tidak sah di FAT, dll.
  FILE *o = fdopen(fd, "wb");
  if (!o) { close(fd); unlink(part); return 2; }
  z.in = f; z.out = o; z.left = e->csize; z.max = e->usize; z.done = 0; z.crc = 0xFFFFFFFFu;
  z.bits = 0; z.nbits = 0; z.pos = 0; z.ilen = z.ipos = 0;
  int r = setjmp(z.err);
  if (!r) {
    if (e->method == 8) inflateRaw();
    else while (z.left || z.ipos < z.ilen) put((uint8_t)byteIn());
    flushOut();
    if (z.done != e->usize || (z.crc ^ 0xFFFFFFFFu) != e->crc) r = 1;
  }
  if (fclose(o) != 0) r = 2;
  if (!r && rename(part, to) != 0) r = 2;
  if (r) unlink(part);
  return r;
}

int main(int argc, char **argv) {
  const char *root = NULL; int fg = 0;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "-r") && i + 1 < argc) root = argv[++i];
    else if (!strcmp(argv[i], "-f")) fg = 1;
  }
  if (!root) { fprintf(stderr, "pakai: lfxunzip -r <folder data> [-f]\n"); return 2; }
  int lock = open("/tmp/lfxunzip.lock", O_CREAT | O_RDWR, 0600);
  if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB)) return 3;     // tugas lain masih jalan

  char job[1100], zrel[600] = "", drel[600] = "", zip[1100], dest[1100], to[1300];
  snprintf(job, sizeof job, "%s/.update/unzip.job", root);
  snprintf(stPath, sizeof stPath, "%s/.update/unzip.st", root);
  snprintf(stTmp, sizeof stTmp, "%s/.update/unzip.st.tmp", root);
  FILE *j = fopen(job, "r");
  if (!j) return 2;
  char id[32] = "";
  if (!fgets(id, sizeof id, j) || !fgets(zrel, sizeof zrel, j) || !fgets(drel, sizeof drel, j)) { fclose(j); return 2; }
  fclose(j); unlink(job);
  jobId = strtoull(id, NULL, 10);
  zrel[strcspn(zrel, "\r\n")] = 0; drel[strcspn(drel, "\r\n")] = 0;
  const char *zr = zrel + (*zrel == '/'), *dr = drel + (*drel == '/');
  if (!safeName(zr) || !safeName(dr)) { status('F', "Path tidak sah", 1); return 1; }

  if (!fg) {
    pid_t p = fork();
    if (p < 0) { status('F', "Gagal fork", 1); return 1; }
    if (p > 0) _exit(0);
    setsid();
    int nul = open("/dev/null", O_RDWR);
    if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
    if (nice(5) == -1) { /* abaikan */ }                 // splfsd (link SPI) didahulukan
  }
  crcInit();
  status('R', "-", 1);
  snprintf(zip, sizeof zip, "%s/%s", root, zr);
  snprintf(dest, sizeof dest, "%s/%s", root, dr);
  FILE *f = fopen(zip, "rb");
  ent_t *e = f ? readDir(f) : NULL;
  if (!e) { status('F', "ZIP rusak / tidak didukung", 1); return 1; }

  unsigned long long need = 0;
  for (unsigned k = 0; k < total; k++) need += e[k].usize;
  struct statvfs v;
  if (statvfs(root, &v) == 0 && need > (unsigned long long)v.f_bavail * v.f_frsize) { status('F', "Ruang tidak cukup", 1); return 1; }
  if (mkdir(dest, 0775) && errno != EEXIST) { status('F', "Gagal membuat folder", 1); return 1; }

  size_t base = strlen(dest) + 1;
  for (cur = 0; cur < total; cur++) {
    status('R', "-", 0);
    if (!safeName(e[cur].name) || snprintf(to, sizeof to, "%s/%s", dest, e[cur].name) >= (int)sizeof to) { nSkip++; continue; }
    mkParents(to, base);
    if (to[strlen(to) - 1] == '/') continue;             // entri folder
    int r = extract(f, &e[cur], to);
    if (!r) nOk++;
    else nSkip++;
    if (r == 2) { sync(); status('F', "Gagal menulis (penuh?)", 1); return 1; }
  }
  sync();
  status('D', "-", 1);
  return 0;
}

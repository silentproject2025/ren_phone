#!/usr/bin/env python3
# GAL_PROTO_FIX_V2: build Accretion v3 masih gagal ("'GalDirP' does not name a type") walau fungsi sudah `inline`.
# Sebabnya: arduino-cli membuat prototipe otomatis (tanpa `inline`) di awal sketch, sebelum typedef GalDirP/GalDirent ada.
# Perbaikan: tanda tangan fungsi pembungkus folder hanya memakai tipe bawaan (void*, const char*, int*), jadi prototipe
# otomatis tidak butuh tipe buatan sendiri. Tidak ada file baru dan tidak perlu ubah workflow.
# Menggantikan apply_gal_proto_fix.py (aman dijalankan walau yang lama sudah terpasang).
# Jalankan dari root repo ren_phone:  python3 apply_gal_proto_fix2.py
# Semua edit diperiksa dulu di memori; kalau ada yang tidak cocok, tidak ada file yang diubah.
import sys, os
F = "firmware/phone/gallery_renphone.ino"
if not os.path.isfile(F):
    sys.exit("Jalankan dari root repo ren_phone.")
src = open(F, encoding="utf-8", newline="").read()
if "GAL_PROTO_FIX_V2" in src:
    sys.exit("Patch sudah terpasang.")
nl = "\r\n" if "\r\n" in src else "\n"
src = src.replace("\r\n", "\n")

# --- 1) blok pembungkus: dari "#if RP_SD_REMOTE   // GAL_LFX_V1: Accretion v3 -- SD ada" sampai sebelum GAL_SCAN_QCAP ---
A = "#if RP_SD_REMOTE   // GAL_LFX_V1: Accretion v3 -- SD ada di Luckfox"
B = "#define GAL_SCAN_QCAP"
if src.count(A) != 1 or src.count(B) != 1:
    sys.exit("Jangkar blok pembungkus tidak ditemukan / ganda.")
i, j = src.index(A), src.index(B)
old = src[i:j]
for need in ("galOpendir", "galReaddir", "galClosedir", "#else", "#endif", "GAL_MP"):
    if need not in old:
        sys.exit("Blok pembungkus tidak seperti yang diharapkan (tidak ada %s)." % need)
first_line_end = old.index("\n")
second_line_end = old.index("\n", first_line_end + 1)
head = old[:second_line_end + 1]          # baris #if + baris lanjutan komentar (dipertahankan apa adanya)
if "jadi opendir/stat POSIX gagal" not in head:
    sys.exit("Komentar blok tidak cocok.")
NEW = head + r'''// GAL_PROTO_FIX_V2: tanda tangan di bawah HANYA memakai tipe bawaan (void*, const char*, int*). arduino-cli membuat
// prototipe otomatis di awal sketch, sebelum tipe buatan sendiri (GalDirP/GalDirent) dideklarasikan -> error "does not
// name a type". Pegangan folder = void*; galReaddir mengembalikan nama entri (berlaku sampai panggilan berikutnya)
// dan mengisi *isDir (1 = folder). Mirip readdir(): nullptr = habis.
#define GAL_MP           ""
struct GalDir { File f; char name[64]; };
static void* galOpendir(const char* p) {
  File f = SD_MMC.open(p);
  if (!f) return nullptr;
  if (!f.isDirectory()) { f.close(); return nullptr; }
  GalDir* g = new (std::nothrow) GalDir();
  if (!g) { f.close(); return nullptr; }
  g->f = f;
  g->name[0] = 0;
  return g;
}
static const char* galReaddir(void* h, int* isDir) {
  GalDir* g = (GalDir*)h;
  if (!g) return nullptr;
  File c = g->f.openNextFile();
  if (!c) return nullptr;
  const char* n = c.name();
  const char* b = strrchr(n, '/');
  strncpy(g->name, b ? b + 1 : n, sizeof(g->name) - 1);
  g->name[sizeof(g->name) - 1] = 0;
  *isDir = c.isDirectory() ? 1 : 0;
  c.close();
  return g->name;
}
static void galClosedir(void* h) { GalDir* g = (GalDir*)h; if (g) { g->f.close(); delete g; } }
#else
#define GAL_MP           "/sdcard"       // mount point SD_MMC (SD_MMC.begin("/sdcard"...))
static void* galOpendir(const char* p) { return (void*)opendir(p); }
static const char* galReaddir(void* h, int* isDir) {
  if (!h) return nullptr;
  struct dirent* e = readdir((DIR*)h);
  if (!e) return nullptr;
  *isDir = (e->d_type == DT_DIR) ? 1 : 0;
  return e->d_name;
}
static void galClosedir(void* h) { if (h) closedir((DIR*)h); }
#endif
'''
src = src[:i] + NEW + src[j:]

# --- 2) tempat pemanggilan ---
def rep(o, n):
    global src
    if src.count(o) != 1:
        sys.exit("Tidak cocok (%d kali):\n%s" % (src.count(o), o))
    src = src.replace(o, n)

rep("static GalDirP    galScanDirH = nullptr;", "static void*      galScanDirH = nullptr;")
rep("    GalDirent* e = galReaddir(galScanDirH);\n    if (!e) {",
    "    int eDir = 0;\n    const char* nm = galReaddir(galScanDirH, &eDir);\n    if (!nm) {")
rep("    const char* nm = e->d_name;\n    size_t l = strlen(nm);\n    if (l == 0 || nm[0] == '.') continue;\n    if (e->d_type == DT_DIR) {",
    "    size_t l = strlen(nm);\n    if (l == 0 || nm[0] == '.') continue;\n    if (eDir) {")
rep("  GalDirP d = galOpendir(full);\n  if (!d) return;\n  GalDirent* e;\n  while ((e = galReaddir(d)) != nullptr) {\n    if (e->d_type == DT_DIR) continue;\n    const char* nm = e->d_name;\n",
    "  void* d = galOpendir(full);\n  if (!d) return;\n  int eDir = 0;\n  const char* nm;\n  while ((nm = galReaddir(d, &eDir)) != nullptr) {\n    if (eDir) continue;\n")
rep("  GalDirP d = galOpendir(full);\n  if (!d) return 0;\n  int n = 0;\n  GalDirent* e;\n  while ((e = galReaddir(d)) != nullptr) {\n    if (e->d_type == DT_DIR) continue;\n    const char* nm = e->d_name;\n",
    "  void* d = galOpendir(full);\n  if (!d) return 0;\n  int n = 0;\n  int eDir = 0;\n  const char* nm;\n  while ((nm = galReaddir(d, &eDir)) != nullptr) {\n    if (eDir) continue;\n")

code = "\n".join(l for l in src.split("\n") if not l.lstrip().startswith("//"))
for bad in ("GalDirP", "GalDirent"):
    if bad in code:
        sys.exit("Masih ada sisa pemakaian %s -- dibatalkan, tidak ada file yang diubah." % bad)

if nl != "\n":
    src = src.replace("\n", nl)
open(F, "w", encoding="utf-8", newline="").write(src)
print("OK: galOpendir/galReaddir/galClosedir kini bertanda tangan tipe bawaan; 4 tempat pemanggilan disesuaikan.")

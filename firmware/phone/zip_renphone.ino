// ZIPX_V1: ekstrak ZIP dari app Files, memakai pembaca ZIP di ebook_core.h.
// Hasil ke folder senama ZIP; file yang sudah ada tidak ditimpa.
#define ZIPX_MAX_DEFLATE (3u * 1024u * 1024u)   // entri terkompresi didekode utuh di PSRAM

static bool zipxSafe(const char* n) {          // tolak nama yang keluar dari folder tujuan
  if (!*n || *n == '/' || strchr(n, '\\') || strchr(n, ':')) return false;
  for (const char* p = n; p; p = strchr(p, '/'), p = p ? p + 1 : p)
    if (p[0] == '.' && p[1] == '.' && (p[2] == '/' || !p[2])) return false;
  return true;
}

static bool zipxStored(void* zp, int i, File& out) {   // tanpa kompresi: disalin per potongan
  EbZip* z = (EbZip*)zp;
  const EbZipEnt* e = &z->ent[i];
  uint8_t lh[30], buf[1024];
  if (e->method != 0 || !z->rd.read(z->rd.ctx, e->lho, lh, 30) || ebU32(lh) != 0x04034B50u) return false;
  uint32_t off = e->lho + 30 + ebU16(lh + 26) + ebU16(lh + 28), left = e->usize;
  while (left) {
    uint32_t c = left > sizeof(buf) ? sizeof(buf) : left;
    if (!z->rd.read(z->rd.ctx, off, buf, c) || out.write(buf, c) != c) return false;
    off += c; left -= c; delay(0);
  }
  return true;
}

void expUnzip(const String& path) {
  File f = expFs().open(path.c_str(), FILE_READ);
  if (!f) { showToast(RPTR("ZIP gagal dibuka")); return; }
  EbRd rd; rd.read = ebkSdRead; rd.ctx = &f; rd.size = (uint32_t)f.size();
  EbZip z;
  if (ebZipOpen(&z, rd) != EB_OK) { f.close(); showToast(RPTR("ZIP rusak / tidak didukung")); vibWarn(); return; }
  String dest = path.substring(0, path.length() - 4);
  expFs().mkdir(dest.c_str());
  int ok = 0, lewat = 0;
  for (uint32_t i = 0; i < z.n; i++) {
    const char* name = z.pool + z.ent[i].nameOff;
    if (!zipxSafe(name)) { lewat++; continue; }
    String to = dest + "/" + name;
    for (int s = to.indexOf('/', dest.length() + 1); s > 0; s = to.indexOf('/', s + 1))
      expFs().mkdir(to.substring(0, s).c_str());
    if (to.endsWith("/")) continue;
    if (expFs().exists(to.c_str())) { lewat++; continue; }
    uint8_t* data = nullptr; uint32_t len = 0; int err = 0;
    if (z.ent[i].method == 8) {
      if (z.ent[i].csize <= ZIPX_MAX_DEFLATE) data = ebZipExtract(&z, (int)i, ZIPX_MAX_DEFLATE, &len, &err);
      if (!data) { lewat++; continue; }
    } else if (z.ent[i].method != 0) { lewat++; continue; }
    File out = expFs().open(to.c_str(), FILE_WRITE);
    bool good = (bool)out && (data ? out.write(data, len) == len : zipxStored(&z, (int)i, out));
    if (out) out.close();
    if (data) EB_FREE(data);
    if (good) ok++; else { lewat++; expFs().remove(to.c_str()); }
    delay(1);
  }
  ebZipClose(&z); f.close();
  char b[48]; snprintf(b, sizeof b, "%d diekstrak, %d dilewati", ok, lewat);
  scanSdFiles(); expClampScroll(); needRedraw = true;
  showToast(b); vibTap();
}

// ZIPX_V1 ZIPX_V2: ekstrak ZIP tanpa membekukan UI. SD disentuh hanya dari loop() (potongan kecil),
// dekompresi (murni CPU + PSRAM) di task terpisah. Hasil ke folder senama; file lama tidak ditimpa.
#define ZIPX_MAX_DEFLATE (3u * 1024u * 1024u)
#define ZIPX_SLICE_MS 12

static struct {
  bool on; fs::FS* fs; File in, out; void* z; String dest, to;
  uint32_t i, off, left, got; uint8_t *comp, *raw; int ok, lewat; uint8_t st;   // 0 entri baru, 1 baca, 2 inflate, 3 tulis
  volatile int inf;                                                            // 0 jalan, 1 beres, -1 gagal
  uint32_t csize, usize; unsigned long toastAt;
} zx;

static bool zipxSafe(const char* n) {
  if (!*n || *n == '/' || strchr(n, '\\') || strchr(n, ':')) return false;
  for (const char* p = n; p; p = strchr(p, '/'), p = p ? p + 1 : p)
    if (p[0] == '.' && p[1] == '.' && (p[2] == '/' || !p[2])) return false;
  return true;
}

static void zipxTask(void*) {
  uint32_t n = 0;
  int r = ebInflate(zx.comp, zx.csize, zx.raw, zx.usize, &n);
  zx.inf = (r == 0 && n == zx.usize) ? 1 : -1;
  vTaskDelete(NULL);
}

static void zipxEnd(bool good) {        // selesai dengan satu entri
  if (zx.out) zx.out.close();
  if (good) zx.ok++; else { zx.lewat++; if (zx.to.length()) zx.fs->remove(zx.to.c_str()); }
  if (zx.comp) EB_FREE(zx.comp);
  if (zx.raw) EB_FREE(zx.raw);
  zx.comp = zx.raw = nullptr; zx.to = ""; zx.st = 0; zx.i++;
}

#if RP_LFX_LINK
// LFXUNZIP_V1: di Accretion v3 ZIP diekstrak oleh Luckfox (program lfxunzip), tanpa batas 3 MB dan tanpa lewat SPI.
// Bila lfxunzip belum terpasang (Update > Luckfox), jalur lama di HP tetap dipakai.
static struct { bool on; uint32_t id; unsigned long poll, seen, toastAt; String last; } zl;

static bool zipLfxStart(const String& path) {
  if (expUseFfat || !lfxSD.exists("/.update/ver.lfxunzip")) return false;
  lfxSD.remove("/.update/unzip.st");
  zl.id = esp_random();
  File j = lfxSD.open("/.update/unzip.job", FILE_WRITE);
  if (!j) { showToast(RPTR("Luckfox tidak menjawab")); return true; }
  String job = String(zl.id) + "\n" + path + "\n" + path.substring(0, path.length() - 4) + "\n";
  bool ok = j.print(job) == job.length();
  j.close();
  if (!ok || lfxSD.termStart("R=$(cat /userdata/accretion.root 2>/dev/null||echo /userdata/accretion);B=$R/.bin/lfxunzip;[ -x $B ]||{ C=/opt/ren/uz;mkdir -p /opt/ren;cmp -s $B $C||cp $B $C||{ rm -f $C;C=/tmp/uz;cp $B $C;};chmod +x $C&&B=$C;};exec $B -r $R") != FS_OK) {
    showToast(RPTR("Luckfox sibuk, coba lagi")); vibWarn(); return true;
  }
  zl.on = true; zl.last = ""; zl.poll = zl.seen = millis(); zl.toastAt = 0;
  showToast(RPTR("Luckfox mengekstrak..."));
  return true;
}

static void zipLfxEnd(const char* msg, bool good) {
  zl.on = false; scanSdFiles(); expClampScroll(); needRedraw = true; showToast(msg);
  if (good) vibTap(); else vibWarn();
}

static void zipLfxTick() {
  if (millis() - zl.poll < 1000) return;
  zl.poll = millis();
  String s;
  File f = lfxSD.open("/.update/unzip.st", FILE_READ);
  if (f) { s = f.readStringUntil('\n'); f.close(); }
  unsigned long id = 0; char st = 0, msg[48] = ""; unsigned i = 0, n = 0, ok = 0, skip = 0;
  if (sscanf(s.c_str(), "%lu %c %u %u %u %u %47[^\n]", &id, &st, &i, &n, &ok, &skip, msg) < 6 || id != zl.id) {
    if (millis() - zl.seen > 30000) zipLfxEnd(RPTR("lfxunzip tidak menjawab"), false);
    return;
  }
  if (s != zl.last) { zl.last = s; zl.seen = millis(); }
  char b[64];
  if (st == 'D') { snprintf(b, sizeof b, RPTR("%u diekstrak, %u dilewati"), ok, skip); zipLfxEnd(b, true); }
  else if (st == 'F') zipLfxEnd(msg, false);
  else if (millis() - zl.seen > 30000) zipLfxEnd(RPTR("Ekstrak di Luckfox berhenti"), false);
  else if (millis() - zl.toastAt > 1500) {
    zl.toastAt = millis();
    snprintf(b, sizeof b, RPTR("Luckfox mengekstrak %u/%u"), i + 1 > n ? n : i + 1, n);
    showToast(b); needRedraw = true;
  }
}
#endif

void expUnzip(const String& path) {
  if (zx.on) { showToast(RPTR("Masih mengekstrak...")); return; }
#if RP_LFX_LINK
  if (zl.on) { showToast(RPTR("Masih mengekstrak...")); return; }
  if (zipLfxStart(path)) return;
#endif
  zx.fs = &expFs();
  zx.in = zx.fs->open(path.c_str(), FILE_READ);
  if (!zx.in) { showToast(RPTR("ZIP gagal dibuka")); return; }
  EbRd rd; rd.read = ebkSdRead; rd.ctx = &zx.in; rd.size = (uint32_t)zx.in.size();
  EbZip* z = (EbZip*)ebPsAlloc(sizeof(EbZip));
  if (!z || ebZipOpen(z, rd) != EB_OK) { if (z) EB_FREE(z); zx.in.close(); showToast(RPTR("ZIP rusak / tidak didukung")); vibWarn(); return; }
  zx.z = z; zx.dest = path.substring(0, path.length() - 4); zx.fs->mkdir(zx.dest.c_str());
  zx.i = 0; zx.st = 0; zx.ok = zx.lewat = 0; zx.comp = zx.raw = nullptr; zx.to = ""; zx.toastAt = 0; zx.on = true;
}

static void zipxStep() {
  EbZip* z = (EbZip*)zx.z;
  if (zx.st == 0) {
    if (zx.i >= z->n) {
      ebZipClose(z); EB_FREE(z); zx.in.close(); zx.on = false;
      char b[48]; snprintf(b, sizeof b, RPTR("%d diekstrak, %d dilewati"), zx.ok, zx.lewat);
      scanSdFiles(); expClampScroll(); needRedraw = true; showToast(b); vibTap(); return;
    }
    const EbZipEnt* e = &z->ent[zx.i];
    const char* name = z->pool + e->nameOff;
    if (!zipxSafe(name)) { zipxEnd(false); return; }
    String to = zx.dest + "/" + name;
    for (int s = to.indexOf('/', zx.dest.length() + 1); s > 0; s = to.indexOf('/', s + 1)) zx.fs->mkdir(to.substring(0, s).c_str());
    if (to.endsWith("/")) { zx.i++; return; }
    uint8_t lh[30];
    bool dfl = e->method == 8;
    if ((!dfl && e->method != 0) || zx.fs->exists(to.c_str()) || (dfl && (e->csize > ZIPX_MAX_DEFLATE || e->usize > ZIPX_MAX_DEFLATE))
        || !z->rd.read(z->rd.ctx, e->lho, lh, 30) || ebU32(lh) != 0x04034B50u) { zipxEnd(false); return; }
    zx.off = e->lho + 30 + ebU16(lh + 26) + ebU16(lh + 28);
    zx.csize = e->csize; zx.usize = e->usize; zx.got = 0; zx.left = dfl ? e->csize : e->usize;
    if (dfl) {
      zx.comp = (uint8_t*)ebPsAlloc(zx.csize + 1); zx.raw = (uint8_t*)ebPsAlloc(zx.usize + 1);
      if (!zx.comp || !zx.raw) { zipxEnd(false); return; }
    }
    zx.to = to;
    zx.out = zx.fs->open(to.c_str(), FILE_WRITE);
    if (!zx.out) { zipxEnd(false); return; }
    zx.st = 1;
  } else if (zx.st == 1) {                       // baca: deflate -> ke PSRAM, stored -> langsung salin
    if (!zx.left) {
      if (!zx.comp) { zipxEnd(true); return; }
      zx.inf = 0; zx.st = 2;
      if (xTaskCreate(zipxTask, "zipx", 12288, NULL, 1, NULL) != pdPASS) zipxEnd(false);
      return;
    }
    uint8_t buf[2048];
    uint32_t c = zx.left > sizeof(buf) ? sizeof(buf) : zx.left;
    uint8_t* dst = zx.comp ? zx.comp + zx.got : buf;
    if (!z->rd.read(z->rd.ctx, zx.off, dst, c) || (!zx.comp && zx.out.write(buf, c) != c)) { zipxEnd(false); return; }
    zx.off += c; zx.got += c; zx.left -= c;
  } else if (zx.st == 2) {
    if (zx.inf < 0) zipxEnd(false);
    else if (zx.inf > 0) { zx.got = 0; zx.st = 3; }
  } else {                                        // tulis hasil inflate per potongan
    if (zx.got >= zx.usize) { zipxEnd(true); return; }
    uint32_t c = zx.usize - zx.got > 2048 ? 2048 : zx.usize - zx.got;
    if (zx.out.write(zx.raw + zx.got, c) != c) { zipxEnd(false); return; }
    zx.got += c;
  }
}

void zipxTick() {                                 // dipanggil tiap loop()
#if RP_LFX_LINK
  if (zl.on) zipLfxTick();
#endif
  if (!zx.on) return;
  unsigned long t0 = millis();
  do { zipxStep(); } while (zx.on && zx.st != 2 && millis() - t0 < ZIPX_SLICE_MS);
  if (zx.on && millis() - zx.toastAt > 1500) {
    zx.toastAt = millis();
    char b[40]; snprintf(b, sizeof b, RPTR("Mengekstrak %u/%u"), (unsigned)(zx.i + 1), (unsigned)((EbZip*)zx.z)->n);
    showToast(b); needRedraw = true;
  }
}

// Tes PC: klien S3 <-> server Luckfox lewat link tiruan (termasuk frame rusak).
#include <assert.h>
#include <stdlib.h>
#include <string>
#include "splfs_server.h"
#include "../../firmware/spi_link/s3_fs_test/splfs_client.h"

struct Link { const char* root; fs_cache_t cache; uint16_t pend; unsigned n, breakEvery; };

static int fakeXfer(void* ctx, const uint8_t* tx, uint8_t* rx) {
  Link* l = (Link*)ctx;
  if (l->pend) { memcpy(rx + SL_HDR, l->cache.rsp, l->pend); sl_seal(rx, SL_T_RSP, 0, 0, 0, l->pend); }
  else sl_seal(rx, SL_T_NOP, 0, 0, 0, 0);
  l->pend = 0;
  uint8_t in[SL_FRAME]; memcpy(in, tx, SL_FRAME);
  l->n++;
  if (l->breakEvery && l->n % l->breakEvery == 0) { in[SL_HDR] ^= 1; in[0] ^= 1; rx[0] ^= 1; }
  sl_hdr_t h;
  if (sl_open(in, &h) == SL_OK && h.type == SL_T_REQ) l->pend = fs_serve_cached(&l->cache, l->root, in + SL_HDR, h.len);
  return 0;
}

static int call(fs_client_t* c, uint8_t op, const char* path, uint32_t off, uint32_t arg,
                const void* data, uint16_t dlen, fs_msg_t* r) {
  fs_msg_t q; memset(&q, 0, sizeof q);
  q.op = op; q.off = off; q.arg = arg; q.path = (const uint8_t*)path; q.plen = (uint16_t)strlen(path);
  q.data = (const uint8_t*)data; q.dlen = dlen;
  return fs_call(c, &q, r);
}

int main() {
  char root[] = "/tmp/splfsXXXXXX";
  assert(mkdtemp(root));
  static uint8_t tx[SL_FRAME], rx[SL_FRAME], buf[FS_CHUNK];
  for (unsigned br = 0; br <= 7; br += 7) {
    static Link l; memset(&l, 0, sizeof l); l.root = root; l.breakEvery = br;
    fs_client_t c; memset(&c, 0, sizeof c); c.xfer = fakeXfer; c.ctx = &l; c.tx = tx; c.rx = rx; c.id = br * 100;
    fs_msg_t r;
    assert(call(&c, FS_MKDIR, "/d", 0, 0, 0, 0, &r) == FS_OK);
    for (int i = 0; i < 20; i++) {
      memset(buf, i, sizeof buf);
      assert(call(&c, FS_WRITE, "/d/a", i * FS_CHUNK, i == 0, buf, FS_CHUNK, &r) == FS_OK);
    }
    for (int i = 0; i < 20; i++) {
      assert(call(&c, FS_READ, "/d/a", i * FS_CHUNK, FS_CHUNK, 0, 0, &r) == FS_OK);
      assert(r.dlen == FS_CHUNK && r.arg == 20u * FS_CHUNK && r.data[0] == i && r.data[FS_CHUNK - 1] == i);
    }
    assert(call(&c, FS_RENAME, "/d/a", 0, 0, "/d/b", 4, &r) == FS_OK);
    assert(call(&c, FS_LIST, "/d", 0, 0, 0, 0, &r) == FS_OK && r.arg == FS_END && r.dlen == 7);
    assert(call(&c, FS_STAT, "/d/a", 0, 0, 0, 0, &r) == FS_ENOENT);
    assert(call(&c, FS_READ, "/../etc/passwd", 0, 10, 0, 0, &r) == FS_EBADPATH);
    assert(call(&c, FS_REMOVE, "/d/b", 0, 0, 0, 0, &r) == FS_OK);
    assert(call(&c, FS_REMOVE, "/d", 0, 0, 0, 0, &r) == FS_OK);
    // LFX_HWMON_V1: statistik Luckfox (di PC: dari /proc host). Dua panggilan supaya CPU% punya pembanding.
    assert(call(&c, FS_SYSINFO, "", 0, 0, 0, 0, &r) == FS_OK && r.dlen == FS_SYSINFO_LEN);
    assert(call(&c, FS_SYSINFO, "", 0, 0, 0, 0, &r) == FS_OK && r.dlen == FS_SYSINFO_LEN);
    assert(sl_get32(r.data + 8) != FS_SI_NONE && sl_get32(r.data + 8) > 0);     // RAM total
    assert(sl_get32(r.data + 24) != FS_SI_NONE);                                // penyimpanan total
    assert(sl_get32(r.data + 0) == FS_SI_NONE || sl_get32(r.data + 0) <= 1000); // CPU permil
    // LFX_BENCH_V1: uji Luckfox Score
    {
      static uint8_t wb[FS_CHUNK]; memset(wb, 0x5A, sizeof wb);
      assert(call(&c, FS_BENCH, "", FS_CHUNK, FB_RD, 0, 0, &r) == FS_OK && r.dlen == FS_CHUNK);
      assert(call(&c, FS_BENCH, "", 100, FB_RD, 0, 0, &r) == FS_OK && r.dlen == 100);
      assert(call(&c, FS_BENCH, "", 0, FB_WR, wb, FS_CHUNK, &r) == FS_OK && r.arg == FS_CHUNK);
      assert(call(&c, FS_BENCH, "", 20, FB_CPU, 0, 0, &r) == FS_OK && r.off > 0 && r.arg >= 20000);
      assert(call(&c, FS_BENCH, "", 20, FB_RAM, 0, 0, &r) == FS_OK && r.off > 0 && r.arg >= 20000);
      assert(call(&c, FS_BENCH, "", 16, FB_DISK, 0, 0, &r) == FS_OK && r.off > 0);
      assert(call(&c, FS_STAT, "/.bench.tmp", 0, 0, 0, 0, &r) == FS_ENOENT);       // file uji sudah dihapus
      assert(call(&c, FS_BENCH, "", 0, 99, 0, 0, &r) == FS_EBADOP);
    }
    // LFX_POWER_V1: server hanya menandai permintaan; yang mematikan Linux adalah daemon, setelah balasan terkirim.
    assert(!fs_poweroff_pending);
    assert(call(&c, FS_POWEROFF, "", 0, 0, 0, 0, &r) == FS_OK && fs_poweroff_pending);
    fs_poweroff_pending = 0;
    if (br) assert(c.retries > 0);
    printf("ok (rusak tiap %u): retries=%u\n", br, (unsigned)c.retries);
  }
  rmdir(root);
  return 0;
}

// GALEDIT_V2: mode edit foto wpprep. Di-include oleh wpprep.cpp.
#include <sys/statvfs.h>
#include "galedit_core.h"
#include "jpeg_write.h"

struct GeCtx { const Decoded* d; GeParams p; GeGeom g; GeLevels l; int ow, oh, div;
               uint8_t* ring[3]; int tag[3]; };

static const uint8_t* ge_base_row(GeCtx* c, int y) {          // baris setelah geometri + warna, di-cache 3 baris
  const int s = y % 3;
  if (c->tag[s] == y) return c->ring[s];
  for (int x = 0; x < c->ow; x++) {
    int sum[3] = { 0, 0, 0 };
    for (int j = 0; j < c->div; j++) for (int i = 0; i < c->div; i++) {
      int sx, sy; ge_map(&c->p, &c->g, x * c->div + i, y * c->div + j, &sx, &sy);
      const uint8_t* q = c->d->rgb + ((size_t)sy * c->d->stride + sx) * 3;
      for (int k = 0; k < 3; k++) sum[k] += q[k];
    }
    uint8_t* o = c->ring[s] + x * 3;
    for (int k = 0; k < 3; k++) o[k] = (uint8_t)(sum[k] / (c->div * c->div));
    ge_color(&c->p, &c->l, o);
  }
  c->tag[s] = y;
  return c->ring[s];
}
static void ge_out_row(void* u, int y, uint8_t* out) {
  GeCtx* c = (GeCtx*)u;
  const uint8_t* m = ge_base_row(c, y);
  const int k100 = c->p.v[GE_SHARP];   // GE_SHARP 0..100 (100 = kekuatan V1)
  if (!k100) { memcpy(out, m, (size_t)c->ow * 3); return; }
  const uint8_t* a = ge_base_row(c, y > 0 ? y - 1 : 0);
  const uint8_t* b = ge_base_row(c, y < c->oh - 1 ? y + 1 : y);
  m = ge_base_row(c, y);
  for (int x = 0; x < c->ow; x++) {
    const int xl = (x > 0 ? x - 1 : 0) * 3, xr = (x < c->ow - 1 ? x + 1 : x) * 3;
    for (int k = 0; k < 3; k++) {
      const int v = m[x * 3 + k];
      out[x * 3 + k] = (uint8_t)ge_clamp(v + (4 * v - a[x * 3 + k] - b[x * 3 + k] - m[xl + k] - m[xr + k]) * k100 / 400, 0, 255);
    }
  }
}

static void ge_result(const char* root, uint32_t id, const char* msg) {
  char t[1100], p[1100];
  snprintf(t, sizeof t, "%s/.update/gedit.tmp", root); snprintf(p, sizeof p, "%s/.update/gedit.res", root);
  FILE* f = fopen(t, "wb"); if (!f) return;
  fprintf(f, "%lu %s\n", (unsigned long)id, msg); fclose(f);
  rename(t, p);
  LOG("edit: %s", msg);
}
static bool ge_path_ok(const char* s) { return s[0] == '/' && !strstr(s, ".."); }

static int ge_run(const char* root, const char* job) {
  FILE* f = fopen(job, "rb"); if (!f) return 1;
  GeCtx c; memset(&c, 0, sizeof c);
  unsigned long id = 0; char src[256] = "", dst[256] = "", line[200] = "";
  bool ok = fgets(line, sizeof line, f) && fgets(src, sizeof src, f) && fgets(dst, sizeof dst, f);
  fclose(f);
  src[strcspn(src, "\r\n")] = 0; dst[strcspn(dst, "\r\n")] = 0;
  int* v = c.p.v;
  ok = ok && ge_parse(line, &id, &c.p);
  if (!ok || !ge_path_ok(src) || !ge_path_ok(dst) || c.p.scrW < 16 || c.p.scrH < 16) { ge_result(root, id, "ERR permintaan"); return 1; }
  struct statvfs sv;
  if (statvfs(root, &sv) == 0 && (uint64_t)sv.f_bavail * sv.f_frsize < 3ull * 1024 * 1024) { ge_result(root, id, "ERR ruang"); return 1; }
  Decoded d; memset(&d, 0, sizeof d);
  if (!ensure_decoded(&d, root, src, false)) { ge_result(root, id, d.failed ? "ERR format" : "ERR ram"); dec_free(&d); return 1; }
  c.d = &d;
  ge_geom(&c.p, d.w, d.h, &c.g);
  c.div = (v[GE_HALF] && c.g.cw > 1 && c.g.ch > 1) ? 2 : 1;
  c.ow = c.g.cw / c.div; c.oh = c.g.ch / c.div;
  c.l.lo = 0; c.l.hi = 255;
  if (v[GE_AUTO]) {
    uint32_t hist[256] = { 0 }, n = 0;
    for (int y = 0; y < d.h; y += 4) for (int x = 0; x < d.w; x += 4) {
      const uint8_t* q = d.rgb + ((size_t)y * d.stride + x) * 3; hist[ge_luma(q[0], q[1], q[2])]++; n++;
    }
    ge_levels(hist, n, &c.l);
  }
  bool mem = true;
  for (int i = 0; i < 3; i++) { c.ring[i] = (uint8_t*)malloc((size_t)c.ow * 3); c.tag[i] = -1; mem = mem && c.ring[i]; }
  bool wrote = false;
  if (mem) {
    char out[1100], tmp[1110];
    snprintf(out, sizeof out, "%s%s", root, dst); snprintf(tmp, sizeof tmp, "%s.tmp", out);
    { char dir[1100]; snprintf(dir, sizeof dir, "%s", out);          // SMARTCROP_EDIT_V1: folder tujuan (mis. "/Smart Crop") dibuat bila belum ada
      char* sl = strrchr(dir, '/');
      if (sl && sl > dir + strlen(root)) { *sl = 0; mkdir(dir, 0755); } }
    if (access(out, F_OK) != 0) {                                // jangan pernah menimpa file yang ada
      FILE* o = fopen(tmp, "wb");
      if (o) {
        wrote = jw_write(o, c.ow, c.oh, 90, ge_out_row, &c);
        wrote = (fflush(o) == 0) && wrote;
        if (wrote) fsync(fileno(o));
        wrote = (fclose(o) == 0) && wrote && rename(tmp, out) == 0;
        if (!wrote) unlink(tmp);
      }
    }
  }
  for (int i = 0; i < 3; i++) free(c.ring[i]);
  dec_free(&d);
  ge_result(root, id, wrote ? "OK" : (mem ? "ERR tulis" : "ERR ram"));
  return wrote ? 0 : 1;
}

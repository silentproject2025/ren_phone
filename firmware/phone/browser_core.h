// =====================================================================
// browser_core.h -- logika murni app Browser (tanpa Arduino): URL, HTML -> teks, pembungkus baris.   // BROWSER_APP_V1
// Dipakai browser_renphone.ino di perangkat dan tests/browser/ di PC.
// =====================================================================
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#ifndef EXT_RAM_BSS_ATTR
#define EXT_RAM_BSS_ATTR
#endif
#define BRW_TXT_CAP    262144          // teks hasil konversi (byte)
#define BRW_MAX_LINES  16000
#define BRW_MAX_LINKS  96
#define BRW_HREF_LEN   112
#define BRW_LBL_LEN    30
#define BRW_URL_LEN    160

static char     brwTitle[44] EXT_RAM_BSS_ATTR = "";
static char*    brwTxt = nullptr;                    // teks halaman (PSRAM)
static size_t   brwTxtLen = 0;
static int32_t* brwLnS = nullptr;                    // awal baris (PSRAM)
static int32_t* brwLnE = nullptr;                    // akhir baris (eksklusif)
static int      brwLnN = 0;
static int      brwLinkN = 0;
static char     brwLinkHref[BRW_MAX_LINKS][BRW_HREF_LEN] EXT_RAM_BSS_ATTR;
static char     brwLinkLbl[BRW_MAX_LINKS][BRW_LBL_LEN] EXT_RAM_BSS_ATTR;

static int32_t  brwLkA[BRW_MAX_LINKS] EXT_RAM_BSS_ATTR;   // BRW_BACA_V1: rentang teks tiap tautan
static int32_t  brwLkB[BRW_MAX_LINKS] EXT_RAM_BSS_ATTR;
static bool     brwReader = false;                        // mode baca: buang nav/footer/aside

// ---------------------------------------------------------------------
// Utilitas teks / URL
// ---------------------------------------------------------------------
static int brwHexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static void brwEnc(const char* in, char* out, size_t cap) {          // percent-encode untuk kata kunci
  size_t w = 0;
  for (; *in && w + 4 < cap; in++) {
    unsigned char c = (unsigned char)*in;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out[w++] = (char)c;
    else if (c == ' ') out[w++] = '+';
    else { snprintf(out + w, cap - w, "%%%02X", c); w += 3; }
  }
  out[w] = 0;
}

static bool brwHasScheme(const char* u) { return !strncasecmp(u, "http://", 7) || !strncasecmp(u, "https://", 8); }

// Ubah ketikan pengguna jadi alamat: sudah ber-skema -> apa adanya; mirip domain -> https://; selain itu -> pencarian.
static void brwTrim(char* t) {                                       // buang spasi/newline di kedua ujung (di tempat)
  size_t n = strlen(t), a = 0;
  while (n > 0 && isspace((unsigned char)t[n - 1])) t[--n] = 0;
  while (t[a] && isspace((unsigned char)t[a])) a++;
  if (a) memmove(t, t + a, strlen(t + a) + 1);
}
static void brwNormalize(const char* in, char* out, size_t cap) {
  char t[BRW_URL_LEN - 12]; strlcpy(t, in, sizeof t); brwTrim(t);
  if (!t[0]) { out[0] = 0; return; }
  if (brwHasScheme(t)) { strlcpy(out, t, cap); return; }
  const char* dot = strchr(t, '.');
  bool looksHost = !strchr(t, ' ') && ((dot && dot > t) || !strncmp(t, "localhost", 9) || strchr(t, ':'));
  if (looksHost) { snprintf(out, cap, "https://%s", t); return; }
  char enc[120]; brwEnc(t, enc, sizeof(enc));
  snprintf(out, cap, "https://lite.duckduckgo.com/lite/?q=%s", enc);
}

// Selesaikan href relatif terhadap base. false = tautan tidak bisa dibuka (javascript:, mailto:, #...).
static bool brwResolve(const char* base, const char* href, char* out, size_t cap) {
  while (*href == ' ') href++;
  if (!*href || *href == '#') return false;
  if (!strncasecmp(href, "javascript:", 11) || !strncasecmp(href, "mailto:", 7) || !strncasecmp(href, "tel:", 4) || !strncasecmp(href, "data:", 5)) return false;
  // Hasil pencarian DuckDuckGo: //duckduckgo.com/l/?uddg=<url-ter-encode>&...  -> ambil url aslinya
  const char* ud = strstr(href, "uddg=");
  if (ud) {
    ud += 5; size_t w = 0;
    while (*ud && *ud != '&' && w + 1 < cap) {
      if (*ud == '%' && brwHexVal(ud[1]) >= 0 && brwHexVal(ud[2]) >= 0) { out[w++] = (char)(brwHexVal(ud[1]) * 16 + brwHexVal(ud[2])); ud += 3; }
      else { out[w++] = (*ud == '+') ? ' ' : *ud; ud++; }
    }
    out[w] = 0;
    return brwHasScheme(out);
  }
  if (brwHasScheme(href)) { strlcpy(out, href, cap); return true; }
  const char* se = strstr(base, "://");
  if (!se) return false;
  size_t schemeLen = (size_t)(se - base) + 3;
  const char* hostEnd = base + schemeLen;
  while (*hostEnd && *hostEnd != '/' && *hostEnd != '?' && *hostEnd != '#') hostEnd++;
  size_t originLen = (size_t)(hostEnd - base);
  if (href[0] == '/' && href[1] == '/') { snprintf(out, cap, "%.*s%s", (int)(schemeLen - 3 + 1), base, href); return true; }   // "http:" + "//host"
  if (href[0] == '/') { snprintf(out, cap, "%.*s%s", (int)originLen, base, href); return true; }
  // relatif ke folder halaman saat ini
  const char* q = base + strlen(base);
  for (const char* p = hostEnd; *p; p++) if (*p == '?' || *p == '#') { q = p; break; }
  if (href[0] == '?') { snprintf(out, cap, "%.*s%s", (int)(q - base), base, href); return true; }
  const char* slash = nullptr;
  for (const char* p = hostEnd; p < q; p++) if (*p == '/') slash = p;
  size_t dirLen = slash ? (size_t)(slash - base) + 1 : originLen;
  if (!slash) snprintf(out, cap, "%.*s/%s", (int)dirLen, base, href);
  else snprintf(out, cap, "%.*s%s", (int)dirLen, base, href);
  return true;
}

// ---------------------------------------------------------------------
// HTML -> teks
// ---------------------------------------------------------------------
struct BrwCv {
  char* out; size_t cap; size_t n;
  int nlCount; bool pendSpace; bool inPre;
  int curLink; size_t linkStart; int linkEmit;
};

static void brwPutRaw(BrwCv& c, char ch) { if (c.n + 1 < c.cap) c.out[c.n++] = ch; }
static void brwNL(BrwCv& c, int want) {                      // pastikan minimal `want` baris baru di akhir (tidak di awal teks)
  if (c.n == 0) return;
  while (c.nlCount < want) { brwPutRaw(c, '\n'); c.nlCount++; }
  c.pendSpace = false;
}
static void brwPutCh(BrwCv& c, char ch) {
  if (ch == '\r') return;
  if (!c.inPre && (ch == ' ' || ch == '\t' || ch == '\n')) { if (c.nlCount == 0 && c.n > 0) c.pendSpace = true; return; }
  if (c.inPre && ch == '\n') { brwPutRaw(c, '\n'); c.nlCount++; return; }
  if ((unsigned char)ch < 32) return;
  if (c.pendSpace) { brwPutRaw(c, ' '); c.pendSpace = false; }
  brwPutRaw(c, ch); c.nlCount = 0;
  if (c.curLink >= 0) c.linkEmit++;
}
static void brwPutStr(BrwCv& c, const char* s) { for (; *s; s++) brwPutCh(c, *s); }

static const char* brwEntity(const char* p, char* ch2, const char** repl) {   // p menunjuk setelah '&'; kembalikan posisi setelah ';' atau nullptr
  *repl = nullptr; *ch2 = 0;
  const char* e = p; int len = 0;
  while (*e && *e != ';' && len < 10 && *e != ' ' && *e != '<' && *e != '&') { e++; len++; }
  if (*e != ';') return nullptr;
  char nm[12]; memcpy(nm, p, len); nm[len] = 0;
  if (nm[0] == '#') {
    long v = (nm[1] == 'x' || nm[1] == 'X') ? strtol(nm + 2, nullptr, 16) : strtol(nm + 1, nullptr, 10);
    if (v == 160) *ch2 = ' ';
    else if (v == 8211 || v == 8212 || v == 8722) *ch2 = '-';
    else if (v == 8216 || v == 8217) *ch2 = '\'';
    else if (v == 8220 || v == 8221) *ch2 = '"';
    else if (v == 8230) *repl = "...";
    else if (v == 8226 || v == 183) *ch2 = '*';
    else if (v >= 32 && v < 127) *ch2 = (char)v;
    else *ch2 = 0;
    return e + 1;
  }
  if (!strcmp(nm, "amp")) *ch2 = '&'; else if (!strcmp(nm, "lt")) *ch2 = '<'; else if (!strcmp(nm, "gt")) *ch2 = '>';
  else if (!strcmp(nm, "quot")) *ch2 = '"'; else if (!strcmp(nm, "apos")) *ch2 = '\''; else if (!strcmp(nm, "nbsp")) *ch2 = ' ';
  else if (!strcmp(nm, "ndash") || !strcmp(nm, "mdash")) *ch2 = '-';
  else if (!strcmp(nm, "lsquo") || !strcmp(nm, "rsquo")) *ch2 = '\'';
  else if (!strcmp(nm, "ldquo") || !strcmp(nm, "rdquo")) *ch2 = '"';
  else if (!strcmp(nm, "hellip")) *repl = "...";
  else if (!strcmp(nm, "bull") || !strcmp(nm, "middot")) *ch2 = '*';
  else if (!strcmp(nm, "copy")) *repl = "(c)";
  else *ch2 = 0;                                            // entitas lain dibuang
  return e + 1;
}

static bool brwTagIs(const char* nm, const char* t) { return !strcmp(nm, t); }

// Cari "</name" (tanpa peduli huruf besar) mulai dari p; kembalikan posisi tepat setelah '>' penutupnya.
static const char* brwSkipTo(const char* p, const char* end, const char* name) {
  size_t L = strlen(name);
  while (p < end) {
    const char* lt = (const char*)memchr(p, '<', (size_t)(end - p));
    if (!lt) return end;
    if (lt + 2 + L <= end && lt[1] == '/' && !strncasecmp(lt + 2, name, L)) {
      const char* gt = (const char*)memchr(lt, '>', (size_t)(end - lt));
      return gt ? gt + 1 : end;
    }
    p = lt + 1;
  }
  return end;
}

static bool brwAttr(const char* tag, size_t tlen, const char* key, char* out, size_t cap) {   // ambil nilai atribut dari isi tag
  out[0] = 0; size_t kl = strlen(key);
  for (size_t i = 0; i + kl < tlen; i++) {
    if (i > 0 && !isspace((unsigned char)tag[i - 1])) continue;
    if (strncasecmp(tag + i, key, kl)) continue;
    size_t j = i + kl; while (j < tlen && isspace((unsigned char)tag[j])) j++;
    if (j >= tlen || tag[j] != '=') continue;
    j++; while (j < tlen && isspace((unsigned char)tag[j])) j++;
    char q = 0; if (j < tlen && (tag[j] == '"' || tag[j] == '\'')) q = tag[j++];
    size_t w = 0;
    while (j < tlen && w + 1 < cap) {
      if (q ? tag[j] == q : (isspace((unsigned char)tag[j]))) break;
      out[w++] = tag[j++];
    }
    out[w] = 0; return true;
  }
  return false;
}

static void brwCloseLink(BrwCv& c) {
  if (c.curLink < 0) return;
  if (c.linkEmit > 0) {
    char* lb = brwLinkLbl[c.curLink]; size_t w = 0;                  // label = teks yang tampil di dalam <a>...</a>
    for (size_t i = c.linkStart; i < c.n && w + 1 < BRW_LBL_LEN; i++) {
      char ch = c.out[i]; if (ch == '\n') ch = ' ';
      if (ch == ' ' && w == 0) continue;
      lb[w++] = ch;
    }
    while (w > 0 && lb[w - 1] == ' ') w--;
    lb[w] = 0;
    size_t a = c.linkStart; while (a < c.n && (c.out[a] == ' ' || c.out[a] == '\n')) a++;
    brwLkA[c.curLink] = (int32_t)a; brwLkB[c.curLink] = (int32_t)c.n;
  } else brwLinkN = c.curLink;                                  // tautan tanpa teks (gambar/ikon): batalkan nomornya
  c.curLink = -1;
}

// BRW_IMG_V1: gambar. Tiap gambar memesan BRW_IMG_ROWS baris penanda "\x01<nomor><baris>" di posisi aslinya.
#define BRW_IMGS     16
#define BRW_IMG_ROWS 8
static bool brwImgOn = false;
static int  brwImgN = 0;
#define BRW_IMG_URL  384                                  // BRW_GAMBAR_V1
static char brwImgSrc[BRW_IMGS][BRW_IMG_URL] EXT_RAM_BSS_ATTR;
static const char* brwFormLabel = "[Isi pencarian]";   // BROWSER_V3
// BRW_BIG_V1: saringan sambil mengunduh. <script>/<style>/<svg>/<noscript>/<template>, komentar, dan data: URI
// dibuang SEBELUM masuk PSRAM (tidak pernah ditampilkan), jadi halaman besar tinggal sebagian kecil.
struct BrwStrip {
  enum { COPY, COMMENT, OPEN, SKIP, CLOSE, DATA };
  int st = COPY, kind = 0, m = 0;
  char quote = 0, prev = 0;
  static const char* tag(int k) { static const char* t[] = { "script", "style", "svg", "noscript", "template" }; return t[k]; }
  static bool tail(const char* o, size_t n, const char* pat) { const size_t l = strlen(pat); return n >= l && !strncasecmp(o + n - l, pat, l); }
  // o harus muat n + 1 byte; mengembalikan panjang baru
  size_t put(char* o, size_t n, char c) {
    switch (st) {
      case COPY:
        if (c == ' ' || c == '>' || c == '/' || c == '\t' || c == '\r' || c == '\n') {
          for (int k = 0; k < 5; k++) {
            const size_t l = strlen(tag(k));
            if (n > l && o[n - l - 1] == '<' && !strncasecmp(o + n - l, tag(k), l)) {
              kind = k; quote = 0; prev = 0; st = OPEN;
              return put(o, n - l - 1, c);
            }
          }
        }
        o[n++] = c;
        if (c == '-' && tail(o, n, "<!--")) { st = COMMENT; m = 0; return n - 4; }
        if (c == ':' && (tail(o, n, "=\"data:") || tail(o, n, "='data:"))) { quote = o[n - 6]; st = DATA; return n - 5; }
        return n;
      case COMMENT:
        if (c == '-') m++;
        else { if (c == '>' && m >= 2) st = COPY; m = 0; }
        return n;
      case OPEN:                                   // sisa tag pembuka, '>' di dalam kutip diabaikan
        if (quote) { if (c == quote) quote = 0; }
        else if (c == '"' || c == '\'') quote = c;
        else if (c == '>') { st = (prev == '/') ? COPY : SKIP; m = 0; }
        prev = c;
        return n;
      case SKIP: {
        const char* t = tag(kind);
        const int l = (int)strlen(t) + 2;
        const char want = m == 0 ? '<' : m == 1 ? '/' : t[m - 2];
        if (tolower((unsigned char)c) == want) { if (++m == l) st = CLOSE; }
        else m = (c == '<') ? 1 : 0;
        return n;
      }
      case CLOSE:
        if (c == '>') st = COPY;
        return n;
      default:                                     // DATA
        if (c == quote) { st = COPY; o[n++] = c; }
        return n;
    }
  }
};

static void brwConvert(const char* h, size_t n, const char* base) {
  BrwCv c; c.out = brwTxt; c.cap = BRW_TXT_CAP; c.n = 0; c.nlCount = 2; c.pendSpace = false; c.inPre = false;
  c.curLink = -1; c.linkStart = 0; c.linkEmit = 0;
  brwLinkN = 0; brwTitle[0] = 0; brwImgN = 0;
  bool inTitle = false; size_t tl = 0;
  char fAct[BRW_HREF_LEN] = "", fHid[64] = ""; bool fGet = false;
  const char* p = h; const char* end = h + n;
  while (p < end && c.n + 8 < c.cap) {
    unsigned char ch = (unsigned char)*p;
    if (ch == '<') {
      if (end - p >= 4 && !memcmp(p, "<!--", 4)) { const char* e = strstr(p + 4, "-->"); p = e ? e + 3 : end; continue; }
      const char* q = p + 1; char quote = 0;
      while (q < end && (quote || *q != '>')) { if (quote) { if (*q == quote) quote = 0; } else if (*q == '"' || *q == '\'') quote = *q; q++; }
      if (q >= end) break;
      const char* body = p + 1; size_t blen = (size_t)(q - body);
      p = q + 1;
      bool closing = (blen > 0 && body[0] == '/');
      if (closing) { body++; blen--; }
      char nm[12]; size_t k = 0;
      while (k < blen && k < 11 && (isalnum((unsigned char)body[k]))) { nm[k] = (char)tolower((unsigned char)body[k]); k++; }
      nm[k] = 0;
      if (!nm[0]) continue;
      if (!closing && (brwTagIs(nm, "script") || brwTagIs(nm, "style") || brwTagIs(nm, "noscript") || brwTagIs(nm, "svg") || brwTagIs(nm, "template") || brwTagIs(nm, "head"))) {
        if (brwTagIs(nm, "head")) {                           // head: ambil <title> saja
          const char* he = brwSkipTo(p, end, "head");
          const char* ts = nullptr;
          for (const char* f = p; f + 6 < he; f++) if (f[0] == '<' && !strncasecmp(f, "<title", 6)) { ts = f; break; }
          if (ts) {
            const char* g = (const char*)memchr(ts, '>', (size_t)(he - ts));
            if (g) {
              g++; size_t w = 0;
              while (g < he && *g != '<' && w + 1 < sizeof(brwTitle)) {
                unsigned char t = (unsigned char)*g;
                if (t == '&') {
                  char e2; const char* rp; const char* nx = brwEntity(g + 1, &e2, &rp);
                  if (nx) { if (rp) { for (const char* q2 = rp; *q2 && w + 1 < sizeof(brwTitle); q2++) brwTitle[w++] = *q2; } else if (e2) brwTitle[w++] = e2; g = nx; continue; }
                }
                if (t >= 32 && t < 127) brwTitle[w++] = (char)t; else if (t == '\n' || t == '\t') brwTitle[w++] = ' ';
                g++;
              }
              brwTitle[w] = 0; brwTrim(brwTitle);
            }
          }
          p = he;
        } else p = brwSkipTo(p, end, nm);
        continue;
      }
      if (brwReader && !closing && (brwTagIs(nm, "nav") || brwTagIs(nm, "footer") || brwTagIs(nm, "aside"))) {
        brwCloseLink(c); p = brwSkipTo(p, end, nm); brwNL(c, 1); continue;
      }
      if (brwTagIs(nm, "title")) {                            // title di luar <head> (html tanpa head)
        if (!closing) { inTitle = true; tl = 0; }
        else inTitle = false;
        continue;
      }
      if (brwTagIs(nm, "a")) {
        if (!closing) {
          brwCloseLink(c);
          char hr[BRW_HREF_LEN + 40];
          if (brwAttr(body, blen, "href", hr, sizeof(hr)) && brwLinkN < BRW_MAX_LINKS) {
            char full[BRW_HREF_LEN];
            if (brwResolve(base, hr, full, sizeof(full))) {
              c.curLink = brwLinkN++; c.linkEmit = 0; c.linkStart = c.n;
              strlcpy(brwLinkHref[c.curLink], full, BRW_HREF_LEN);
              brwLinkLbl[c.curLink][0] = 0;
            }
          }
        } else brwCloseLink(c);
        continue;
      }
      if (brwTagIs(nm, "form")) {                              // BROWSER_V3: hanya form GET
        fGet = false; fHid[0] = 0;
        char v[BRW_HREF_LEN];
        if (!closing && !(brwAttr(body, blen, "method", v, sizeof v) && !strcasecmp(v, "post"))) {
          if (brwAttr(body, blen, "action", v, sizeof v) && v[0]) fGet = brwResolve(base, v, fAct, sizeof fAct);
          else { strlcpy(fAct, base, sizeof fAct); fGet = strlen(base) < sizeof fAct; }
          if (fGet) { char* q = strchr(fAct, '?'); if (q) *q = 0; }
        }
      }
      if (fGet && !closing && brwTagIs(nm, "input")) {
        char ty[12] = "", name[24] = "", val[40] = "", ev[64];
        brwAttr(body, blen, "type", ty, sizeof ty); brwAttr(body, blen, "name", name, sizeof name); brwAttr(body, blen, "value", val, sizeof val);
        if (name[0] && !strcasecmp(ty, "hidden")) {
          brwEnc(val, ev, sizeof ev); const size_t u = strlen(fHid);
          if (u + strlen(name) + strlen(ev) + 3 < sizeof fHid) snprintf(fHid + u, sizeof fHid - u, "%s=%s&", name, ev);
        } else if (name[0] && (!ty[0] || !strcasecmp(ty, "text") || !strcasecmp(ty, "search")) && brwLinkN < BRW_MAX_LINKS
                   && strlen(fAct) + strlen(fHid) + strlen(name) + 6 < BRW_HREF_LEN) {
          brwCloseLink(c); brwNL(c, 1);
          snprintf(brwLinkHref[brwLinkN], BRW_HREF_LEN, "%s?%s%s={q}", fAct, fHid, name);
          brwLinkLbl[brwLinkN][0] = 0; c.curLink = brwLinkN++; c.linkEmit = 0; c.linkStart = c.n;
          brwPutStr(c, brwFormLabel); brwCloseLink(c); brwNL(c, 1); fGet = false;
        }
        continue;
      }
      if (brwImgOn && !closing && brwTagIs(nm, "img") && brwImgN < BRW_IMGS) {
        char src[BRW_IMG_URL], num[8];
        const bool has = (brwAttr(body, blen, "data-src", src, sizeof src) && src[0]) || (brwAttr(body, blen, "src", src, sizeof src) && src[0]);
        const bool tiny = (brwAttr(body, blen, "width", num, sizeof num) && atoi(num) > 0 && atoi(num) < 24) || (brwAttr(body, blen, "height", num, sizeof num) && atoi(num) > 0 && atoi(num) < 24);
        for (char* am = src; (am = strstr(am, "&amp;")) != nullptr; am++) memmove(am + 1, am + 5, strlen(am + 5) + 1);
        if (has && !tiny && strlen(src) < BRW_IMG_URL - 1 && brwResolve(base, src, brwImgSrc[brwImgN], BRW_IMG_URL)) {
          brwNL(c, 1);
          for (int r = 0; r < BRW_IMG_ROWS; r++) { brwPutRaw(c, '\x01'); brwPutRaw(c, (char)('A' + brwImgN)); brwPutRaw(c, (char)('a' + r)); brwPutRaw(c, '\n'); }
          c.nlCount = 1; c.pendSpace = false; brwImgN++;
        }
        continue;
      }
      if (brwTagIs(nm, "br")) { brwPutRaw(c, '\n'); c.nlCount++; c.pendSpace = false; continue; }
      if (brwTagIs(nm, "pre")) { brwNL(c, 2); c.inPre = !closing; continue; }
      if (brwTagIs(nm, "li")) { if (!closing) { brwNL(c, 1); brwPutStr(c, "- "); } continue; }
      if (brwTagIs(nm, "hr")) { brwNL(c, 1); brwPutStr(c, "--------------------"); brwNL(c, 1); continue; }
      if (!strcmp(nm, "p") || !strcmp(nm, "h1") || !strcmp(nm, "h2") || !strcmp(nm, "h3") || !strcmp(nm, "h4") || !strcmp(nm, "h5") || !strcmp(nm, "h6") ||
          !strcmp(nm, "table") || !strcmp(nm, "ul") || !strcmp(nm, "ol") || !strcmp(nm, "blockquote") || !strcmp(nm, "form") || !strcmp(nm, "section") || !strcmp(nm, "article")) { brwNL(c, 2); continue; }
      if (!strcmp(nm, "div") || !strcmp(nm, "tr") || !strcmp(nm, "header") || !strcmp(nm, "footer") || !strcmp(nm, "nav") || !strcmp(nm, "main") ||
          !strcmp(nm, "dt") || !strcmp(nm, "dd") || !strcmp(nm, "figure") || !strcmp(nm, "address")) { brwNL(c, 1); continue; }
      if (!strcmp(nm, "td") || !strcmp(nm, "th")) { if (closing) c.pendSpace = c.n > 0 && c.nlCount == 0; continue; }
      continue;                                               // tag lain (span, b, i, em, ...) diabaikan, isinya tetap tampil
    }
    // teks biasa
    if (ch == '&') {
      char ch2; const char* rp; const char* nx = brwEntity(p + 1, &ch2, &rp);
      if (nx) {
        if (inTitle) { if (tl + 1 < sizeof(brwTitle)) brwTitle[tl++] = ch2 ? ch2 : ' '; brwTitle[tl] = 0; }
        else if (rp) brwPutStr(c, rp);
        else if (ch2) brwPutCh(c, ch2);
        p = nx; continue;
      }
      brwPutCh(c, '&'); p++; continue;
    }
    if (ch >= 0x80) {                                         // UTF-8: petakan tanda baca umum, buang sisanya
      int len = (ch >= 0xF0) ? 4 : (ch >= 0xE0) ? 3 : (ch >= 0xC0) ? 2 : 1;
      if (ch == 0xE2 && end - p >= 3 && (unsigned char)p[1] == 0x80) {
        unsigned char t = (unsigned char)p[2]; char m = 0; const char* r = nullptr;
        if (t == 0x93 || t == 0x94) m = '-'; else if (t == 0x98 || t == 0x99) m = '\''; else if (t == 0x9C || t == 0x9D) m = '"';
        else if (t == 0xA6) r = "..."; else if (t == 0xA2) m = '*';
        if (!inTitle) { if (r) brwPutStr(c, r); else if (m) brwPutCh(c, m); }
      } else if (ch == 0xC2 && end - p >= 2 && (unsigned char)p[1] == 0xA0) { if (!inTitle) brwPutCh(c, ' '); }
      p += len; continue;
    }
    if (inTitle) { if (tl + 1 < sizeof(brwTitle) && ch >= 32) brwTitle[tl++] = (char)ch; else if (tl + 1 < sizeof(brwTitle)) brwTitle[tl++] = ' '; brwTitle[tl] = 0; p++; continue; }
    brwPutCh(c, (char)ch);
    p++;
  }
  brwCloseLink(c);
  while (c.n > 0 && (c.out[c.n - 1] == '\n' || c.out[c.n - 1] == ' ')) c.n--;
  c.out[c.n] = 0; brwTxtLen = c.n;
  brwTrim(brwTitle);
  for (int i = 0; i < brwLinkN; i++) if (!brwLinkLbl[i][0]) strlcpy(brwLinkLbl[i], brwLinkHref[i], BRW_LBL_LEN);
}

// BROWSER_V3: baris berikutnya (mulai `from`, memutar) yang memuat q; -1 = tidak ada
static bool brwHas(const char* s, int n, const char* q) {
  const int m = (int)strlen(q);
  for (int i = 0; m && i + m <= n; i++) if (!strncasecmp(s + i, q, m)) return true;
  return false;
}
static int brwFindLine(const char* q, int from) {
  for (int k = 0; k < brwLnN; k++) {
    const int i = (from + k) % brwLnN;
    if (brwHas(brwTxt + brwLnS[i], brwLnE[i] - brwLnS[i], q)) return i;
  }
  return -1;
}

// Bungkus per baris (kolom = lebar layar / 6 px).
static void brwWrap(int cols) {
  if (cols < 10) cols = 10;
  brwLnN = 0;
  size_t i = 0, n = brwTxtLen;
  while (i <= n && brwLnN < BRW_MAX_LINES) {
    size_t ls = i, le = i;
    while (le < n && brwTxt[le] != '\n') le++;                // [ls, le) = satu paragraf
    if (le == ls) { brwLnS[brwLnN] = (int32_t)ls; brwLnE[brwLnN++] = (int32_t)ls; }
    else {
      size_t a = ls;
      while (a < le && brwLnN < BRW_MAX_LINES) {
        while (a < le && brwTxt[a] == ' ') a++;
        if (a >= le) break;
        size_t b = a + (size_t)cols;
        if (b >= le) b = le;
        else {
          size_t sp = b;
          while (sp > a && brwTxt[sp] != ' ') sp--;
          if (sp > a) b = sp;                                   // pecah di spasi terakhir yang muat
        }
        brwLnS[brwLnN] = (int32_t)a; brwLnE[brwLnN++] = (int32_t)b;
        a = b;
      }
    }
    i = le + 1;
  }
}


#pragma once
// ============================================================
//  webtext.h -- WEB_LFX_V1: HTML sederhana -> baris sel teks (52 kolom) + resolusi URL.
//  Murni (tanpa I/O, tanpa SPI) supaya bisa diuji di PC. Dipakai webview.c (mode teks).
//  Yang didukung: judul, h1-h6, p, br, hr, ul/ol/li, a (href), pre, tabel (sebagai teks), img (alt), entitas, UTF-8 -> ASCII.
//  Diabaikan: script, style, head, svg, noscript, template, komentar. Tidak ada CSS dan tidak ada JavaScript.
// ============================================================
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <stdio.h>

#define WT_COLS      52
#define WT_MAXLINES  12000
#define WT_MAXLINKS  2000
#define WT_HREFMAX   512
#define WT_URLMAX    1024

enum { WA_NORM = 0, WA_HEAD = 1, WA_LINK = 2, WA_DIM = 3, WA_BOLD = 4 };

typedef struct { uint8_t ch[WT_COLS]; uint8_t at[WT_COLS]; uint16_t lk[WT_COLS]; uint8_t len; } wt_line_t;

#define WT_IMGS 12
typedef struct { int line, rows, bw, w, h; uint8_t* px; uint16_t* rgb; char src[512]; } wt_img_t;   // WEB_IMG_V1
typedef struct {
  wt_line_t* lines; int nlines, cap;
  char* href[WT_MAXLINKS + 1]; int nlinks;      // 1..nlinks (mentah, belum di-resolve)
  char title[96];
  int truncated;                                // 1 = halaman dipotong (terlalu panjang)
  wt_img_t img[WT_IMGS]; int nimg;
} wt_t;

static void wt_init(wt_t* t) { memset(t, 0, sizeof *t); }
static void wt_free(wt_t* t) {
  for (int i = 1; i <= t->nlinks; i++) free(t->href[i]);
  for (int i = 0; i < t->nimg; i++) { free(t->img[i].px); free(t->img[i].rgb); }
  free(t->lines); memset(t, 0, sizeof *t);
}

// ---------------- konteks tata letak ----------------
typedef struct {
  wt_t* t;
  int col, pend_space, want_blank, pre, skip_text, attr_stack_head, link, list_depth;
  uint8_t attr, base_attr;
  int ol_n[8], ol_on[8];
  uint8_t wch[2 * WT_COLS], wat[2 * WT_COLS]; uint16_t wlk[2 * WT_COLS]; int wn;
} wt_ctx;

static int wt_new_line(wt_ctx* c) {
  wt_t* t = c->t;
  if (t->nlines >= WT_MAXLINES) { t->truncated = 1; return 0; }
  if (t->nlines >= t->cap) {
    int nc = t->cap ? t->cap * 2 : 256; if (nc > WT_MAXLINES) nc = WT_MAXLINES;
    wt_line_t* p = (wt_line_t*)realloc(t->lines, (size_t)nc * sizeof(wt_line_t));
    if (!p) { t->truncated = 1; return 0; }
    t->lines = p; t->cap = nc;
  }
  memset(&t->lines[t->nlines], 0, sizeof(wt_line_t));
  t->nlines++; c->col = 0;
  return 1;
}
static int wt_put_cell(wt_ctx* c, uint8_t ch, uint8_t at, uint16_t lk) {
  if (c->t->nlines == 0 && !wt_new_line(c)) return 0;
  if (c->col >= WT_COLS && !wt_new_line(c)) return 0;
  wt_line_t* l = &c->t->lines[c->t->nlines - 1];
  l->ch[c->col] = ch; l->at[c->col] = at; l->lk[c->col] = lk; c->col++; l->len = (uint8_t)c->col;
  return 1;
}
static int wt_last_blank(const wt_ctx* c, int back) {   // baris ke-back dari akhir kosong?
  int i = c->t->nlines - 1 - back; return i < 0 ? 1 : c->t->lines[i].len == 0;
}
static void wt_flush_word(wt_ctx* c) {
  if (!c->wn) return;
  if (c->col == 0) {
    if (c->t->nlines == 0) wt_new_line(c);
    if (c->want_blank && c->t->nlines >= 2 && !wt_last_blank(c, 1)) wt_new_line(c);
    c->want_blank = 0; c->pend_space = 0;
  }
  int need = c->wn + (c->col > 0 && c->pend_space ? 1 : 0);
  if (c->col > 0 && c->col + need > WT_COLS) { wt_new_line(c); c->pend_space = 0; }
  if (c->col > 0 && c->pend_space) {
    const wt_line_t* l = &c->t->lines[c->t->nlines - 1];
    const uint16_t lk = (l->lk[c->col - 1] && l->lk[c->col - 1] == c->wlk[0]) ? c->wlk[0] : 0;   // link menyambung lewat spasi
    wt_put_cell(c, ' ', lk ? c->wat[0] : WA_NORM, lk);
  }
  c->pend_space = 0;
  for (int i = 0; i < c->wn; i++) wt_put_cell(c, c->wch[i], c->wat[i], c->wlk[i]);   // kata lebih panjang dari baris: wt_put_cell membungkus sendiri
  c->wn = 0;
}
static void wt_break(wt_ctx* c, int blank) {   // akhiri baris; blank >= 2: sisakan satu baris kosong sebelum teks berikutnya
  wt_flush_word(c);
  if (c->col > 0) wt_new_line(c);
  if (blank >= 2) c->want_blank = 1;
  c->pend_space = 0;
}
static void wt_text_char(wt_ctx* c, int ch) {
  if (c->skip_text) return;
  if (c->pre) {
    wt_flush_word(c);
    if (ch == '\n') { wt_new_line(c); return; }
    if (ch == '\r') return;
    if (ch == '\t') { for (int i = 0; i < 4; i++) wt_put_cell(c, ' ', WA_NORM, 0); return; }
    if (c->col == 0 && c->want_blank) { if (c->t->nlines >= 2 && !wt_last_blank(c, 1)) wt_new_line(c); c->want_blank = 0; }
    wt_put_cell(c, (uint8_t)ch, c->attr, (uint16_t)c->link);
    return;
  }
  if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f') { wt_flush_word(c); c->pend_space = 1; return; }
  if (ch < 32 || ch > 126) ch = '?';
  if (c->wn >= 2 * WT_COLS) wt_flush_word(c);
  c->wch[c->wn] = (uint8_t)ch; c->wat[c->wn] = c->attr; c->wlk[c->wn] = (uint16_t)c->link; c->wn++;
}
static void wt_text_str(wt_ctx* c, const char* s) { for (; *s; s++) wt_text_char(c, (unsigned char)*s); }
static void wt_literal(wt_ctx* c, const char* s, uint8_t at) {   // teks tetap (penanda daftar, alt gambar) tanpa pemecahan kata
  wt_flush_word(c);
  if (c->col == 0 && c->want_blank) { if (c->t->nlines >= 2 && !wt_last_blank(c, 1)) wt_new_line(c); c->want_blank = 0; }
  if (c->col > 0 && c->pend_space && c->col < WT_COLS) wt_put_cell(c, ' ', WA_NORM, 0);
  c->pend_space = 0;
  for (; *s; s++) wt_put_cell(c, (uint8_t)*s, at, 0);
}

// UTF-8 / entitas -> ASCII
static const char* wt_fold(unsigned cp) {
  static char one[2];
  switch (cp) {
    case 0xA0: case 0x2002: case 0x2003: case 0x2009: case 0x200B: return " ";
    case 0x2018: case 0x2019: case 0x201A: case 0x2032: return "'";
    case 0x201C: case 0x201D: case 0x201E: case 0x2033: return "\"";
    case 0x2013: case 0x2014: case 0x2212: return "-";
    case 0x2026: return "...";
    case 0x2022: case 0xB7: case 0x25CF: return "*";
    case 0xA9: return "(c)"; case 0xAE: return "(R)"; case 0x2122: return "(tm)";
    case 0x2192: return "->"; case 0x2190: return "<-"; case 0xAB: return "<<"; case 0xBB: return ">>";
    case 0xD7: return "x"; case 0x20AC: return "EUR"; case 0xA3: return "GBP";
    default: break;
  }
  if (cp >= 0xC0 && cp <= 0xFF) {
    static const char* m = "AAAAAAACEEEEIIIIDNOOOOO*OUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    one[0] = m[cp - 0xC0]; one[1] = 0; return one;
  }
  one[0] = '?'; one[1] = 0; return one;
}
static int wt_entity(const char* s, size_t n, unsigned* cp) {   // s menunjuk ke '&'. Mengembalikan panjang entitas (termasuk ';') atau 0
  if (n < 3) return 0;
  size_t i = 1;
  if (s[1] == '#') {
    unsigned v = 0; i = 2;
    if (i < n && (s[i] == 'x' || s[i] == 'X')) { i++; size_t st = i; while (i < n && isxdigit((unsigned char)s[i]) && i - st < 7) { v = v * 16 + (unsigned)(isdigit((unsigned char)s[i]) ? s[i] - '0' : (tolower((unsigned char)s[i]) - 'a' + 10)); i++; } if (i == st) return 0; }
    else { size_t st = i; while (i < n && isdigit((unsigned char)s[i]) && i - st < 8) { v = v * 10 + (unsigned)(s[i] - '0'); i++; } if (i == st) return 0; }
    if (i < n && s[i] == ';') i++;
    *cp = v; return (int)i;
  }
  static const struct { const char* n; unsigned cp; } tab[] = {
    {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", 0xA0}, {"copy", 0xA9}, {"reg", 0xAE},
    {"hellip", 0x2026}, {"mdash", 0x2014}, {"ndash", 0x2013}, {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201C},
    {"rdquo", 0x201D}, {"bull", 0x2022}, {"middot", 0xB7}, {"trade", 0x2122}, {"laquo", 0xAB}, {"raquo", 0xBB}, {"times", 0xD7},
    {"rarr", 0x2192}, {"larr", 0x2190}, {"euro", 0x20AC}, {"pound", 0xA3}
  };
  size_t k = 1; while (k < n && k < 10 && isalnum((unsigned char)s[k])) k++;
  if (k >= n || s[k] != ';') return 0;
  {  // Latin-1 bernama (0xC0..0xFF), huruf besar/kecil dibedakan: eacute != Eacute
    static const char* const lat1[64] = {
      "Agrave","Aacute","Acirc","Atilde","Auml","Aring","AElig","Ccedil","Egrave","Eacute","Ecirc","Euml","Igrave","Iacute","Icirc","Iuml",
      "ETH","Ntilde","Ograve","Oacute","Ocirc","Otilde","Ouml","times","Oslash","Ugrave","Uacute","Ucirc","Uuml","Yacute","THORN","szlig",
      "agrave","aacute","acirc","atilde","auml","aring","aelig","ccedil","egrave","eacute","ecirc","euml","igrave","iacute","icirc","iuml",
      "eth","ntilde","ograve","oacute","ocirc","otilde","ouml","divide","oslash","ugrave","uacute","ucirc","uuml","yacute","thorn","yuml" };
    for (int e = 0; e < 64; e++) if (strlen(lat1[e]) == k - 1 && !strncmp(s + 1, lat1[e], k - 1)) { *cp = 0xC0u + (unsigned)e; return (int)k + 1; }
  }
  for (size_t e = 0; e < sizeof tab / sizeof tab[0]; e++)
    if (strlen(tab[e].n) == k - 1 && !strncasecmp(s + 1, tab[e].n, k - 1)) { *cp = tab[e].cp; return (int)k + 1; }
  return 0;
}

// ---------------- atribut tag ----------------
static int wt_attr(const char* tag, size_t n, const char* name, char* out, size_t cap) {   // tag = isi antara '<' dan '>'
  size_t nl = strlen(name);
  for (size_t i = 0; i + nl < n; i++) {
    if ((i == 0 || isspace((unsigned char)tag[i - 1]) || tag[i - 1] == '"' || tag[i - 1] == '\'') && !strncasecmp(tag + i, name, nl)) {
      size_t j = i + nl; while (j < n && isspace((unsigned char)tag[j])) j++;
      if (j >= n || tag[j] != '=') continue;
      j++; while (j < n && isspace((unsigned char)tag[j])) j++;
      char q = (j < n && (tag[j] == '"' || tag[j] == '\'')) ? tag[j++] : 0;
      size_t o = 0;
      while (j < n && (q ? tag[j] != q : !isspace((unsigned char)tag[j]))) { if (o + 1 < cap) out[o++] = tag[j]; j++; }
      out[o] = 0; return 1;
    }
  }
  return 0;
}
static const char* wt_find_ci(const char* s, const char* e, const char* pat) {
  size_t pl = strlen(pat);
  for (; s + pl <= e; s++) if (!strncasecmp(s, pat, pl)) return s;
  return NULL;
}
static void wt_decode_into(const char* s, size_t n, char* out, size_t cap) {   // entitas di nilai atribut
  size_t o = 0;
  for (size_t i = 0; i < n && o + 1 < cap; i++) {
    unsigned cp;
    if (s[i] == '&') { int l = wt_entity(s + i, n - i, &cp); if (l) { if (cp == '&') out[o++] = '&'; else if (cp < 128) out[o++] = (char)cp; else out[o++] = '?'; i += (size_t)l - 1; continue; } }
    out[o++] = s[i];
  }
  out[o] = 0;
}

static void wt_set_head(wt_ctx* c, int on) { c->attr = on ? WA_HEAD : (c->link ? WA_LINK : WA_NORM); c->base_attr = on ? WA_HEAD : WA_NORM; }

static void wt_tag(wt_ctx* c, const char* tag, size_t n, const char** cursor, const char* end) {
  int closing = 0; size_t i = 0;
  if (n && tag[0] == '/') { closing = 1; i = 1; }
  char name[16]; size_t k = 0;
  while (i < n && k < sizeof name - 1 && (isalnum((unsigned char)tag[i]))) name[k++] = (char)tolower((unsigned char)tag[i++]);
  name[k] = 0;
  if (!k) return;
  if (!closing && (!strcmp(name, "script") || !strcmp(name, "style") || !strcmp(name, "noscript") || !strcmp(name, "svg") || !strcmp(name, "template") || !strcmp(name, "iframe") || !strcmp(name, "object"))) {
    if (n && tag[n - 1] == '/') return;
    char pat[24]; snprintf(pat, sizeof pat, "</%s", name);
    const char* q = wt_find_ci(*cursor, end, pat);
    if (!q) { *cursor = end; return; }
    const char* gt = memchr(q, '>', (size_t)(end - q));
    *cursor = gt ? gt + 1 : end; return;
  }
  if (!closing && !strcmp(name, "title")) {
    const char* q = wt_find_ci(*cursor, end, "</title");
    const char* e2 = q ? q : end; size_t o = 0; char* d = c->t->title;
    for (const char* p = *cursor; p < e2 && o + 1 < sizeof c->t->title; p++) {
      unsigned char ch = (unsigned char)*p;
      if (ch == '&') { unsigned cp; int l = wt_entity(p, (size_t)(e2 - p), &cp); if (l) { d[o++] = cp < 128 && cp >= 32 ? (char)cp : ' '; p += l - 1; continue; } }
      d[o++] = (ch < 32 || ch >= 127) ? ' ' : (char)ch;
    }
    d[o] = 0;
    while (o && d[o - 1] == ' ') d[--o] = 0;
    { char* s = d; while (*s == ' ') s++; if (s != d) memmove(d, s, strlen(s) + 1); }
    if (!q) { *cursor = end; return; }
    const char* gt = memchr(q, '>', (size_t)(end - q)); *cursor = gt ? gt + 1 : end; return;
  }
  const int h = (name[0] == 'h' && name[1] >= '1' && name[1] <= '6' && !name[2]);
  if (h) { wt_break(c, 2); wt_set_head(c, !closing); return; }
  if (!strcmp(name, "p") || !strcmp(name, "blockquote") || !strcmp(name, "table") || !strcmp(name, "form") || !strcmp(name, "section") || !strcmp(name, "article") || !strcmp(name, "header") || !strcmp(name, "footer") || !strcmp(name, "nav") || !strcmp(name, "main")) { wt_break(c, !strcmp(name, "p") || !strcmp(name, "blockquote") || !strcmp(name, "table") ? 2 : 1); return; }
  if (!strcmp(name, "div") || !strcmp(name, "tr") || !strcmp(name, "dt") || !strcmp(name, "dd") || !strcmp(name, "aside") || !strcmp(name, "figure") || !strcmp(name, "figcaption") || !strcmp(name, "address")) { wt_break(c, 1); return; }
  if (!strcmp(name, "br")) { wt_flush_word(c); wt_new_line(c); c->pend_space = 0; return; }
  if (!strcmp(name, "hr")) { wt_break(c, 1); { char bar[WT_COLS + 1]; memset(bar, '-', WT_COLS); bar[WT_COLS] = 0; wt_literal(c, bar, WA_DIM); } wt_break(c, 1); return; }
  if (!strcmp(name, "ul") || !strcmp(name, "ol") || !strcmp(name, "menu")) {
    wt_break(c, closing ? 1 : 1);
    if (!closing) { if (c->list_depth < 7) c->list_depth++; c->ol_on[c->list_depth] = !strcmp(name, "ol"); c->ol_n[c->list_depth] = 0; }
    else if (c->list_depth > 0) c->list_depth--;
    return;
  }
  if (!strcmp(name, "li")) {
    if (closing) return;
    wt_break(c, 1);
    char mark[24]; int d = c->list_depth ? c->list_depth : 1; int ind = (d - 1) * 2; if (ind > 8) ind = 8;
    size_t o = 0; while ((int)o < ind) mark[o++] = ' ';
    if (c->ol_on[d]) o += (size_t)snprintf(mark + o, sizeof mark - o, "%d. ", ++c->ol_n[d]); else { mark[o++] = '*'; mark[o++] = ' '; }
    mark[o] = 0; wt_literal(c, mark, WA_DIM); return;
  }
  if (!strcmp(name, "td") || !strcmp(name, "th")) { if (!closing) { wt_flush_word(c); if (c->col > 0) wt_literal(c, " | ", WA_DIM); } if (!closing && !strcmp(name, "th")) c->attr = WA_BOLD; else if (closing) wt_set_head(c, 0); return; }
  if (!strcmp(name, "pre")) { wt_break(c, 1); c->pre = !closing; if (closing) wt_break(c, 1); return; }
  if (!strcmp(name, "b") || !strcmp(name, "strong")) { if (!c->link && !c->base_attr) c->attr = closing ? WA_NORM : WA_BOLD; return; }
  if (!strcmp(name, "a")) {
    if (closing) { wt_flush_word(c); c->link = 0; c->attr = c->base_attr; return; }
    char raw[WT_HREFMAX + 8];
    if (wt_attr(tag, n, "href", raw, sizeof raw) && c->t->nlinks < WT_MAXLINKS) {
      char dec[WT_HREFMAX + 8]; wt_decode_into(raw, strlen(raw), dec, sizeof dec);
      size_t l = strlen(dec); char* cp = (char*)malloc(l + 1);
      if (cp) { memcpy(cp, dec, l + 1); c->t->href[++c->t->nlinks] = cp; c->link = c->t->nlinks; c->attr = WA_LINK; }
    }
    return;
  }
  if (!strcmp(name, "img")) {
    char alt[64], raw[64];
    if (!closing && wt_attr(tag, n, "alt", raw, sizeof raw) && raw[0]) {
      wt_decode_into(raw, strlen(raw), alt, sizeof alt);
      char lit[80]; size_t o = 0; lit[o++] = '[';
      for (size_t q = 0; alt[q] && o < 36; q++) lit[o++] = (alt[q] >= 32 && alt[q] < 127) ? alt[q] : '?';
      lit[o++] = ']'; lit[o] = 0;
      wt_literal(c, lit, WA_DIM);
    }
    char src[512], num[12];
    if (!closing && c->t->nimg < WT_IMGS && ((wt_attr(tag, n, "data-src", src, sizeof src) && src[0]) || (wt_attr(tag, n, "src", src, sizeof src) && src[0])) && strncmp(src, "data:", 5) && !strstr(src, ".svg")) {
      const int aw = wt_attr(tag, n, "width", num, sizeof num) ? atoi(num) : 0, ah = wt_attr(tag, n, "height", num, sizeof num) ? atoi(num) : 0;
      if ((aw && aw < 24) || (ah && ah < 24)) return;   // ikon/pelacak kecil dilewati
      const int bw = aw > 0 && aw < 304 ? aw : 304;
      int h = aw > 0 && ah > 0 ? (int)((long)ah * bw / aw) : 90; if (h > 170) h = 170;
      wt_break(c, 1);
      wt_img_t* im = &c->t->img[c->t->nimg];
      wt_decode_into(src, strlen(src), im->src, sizeof im->src);
      im->bw = bw; im->rows = (h + 9) / 10; im->line = c->t->nlines ? c->t->nlines - 1 : 0;
      if (!c->t->nlines) wt_new_line(c);
      for (int k = 0; k < im->rows; k++) wt_new_line(c);          // ruang gambar di posisi aslinya
      c->t->nimg++;
    }
    return;
  }
}

// html tidak harus NUL-terminated. Hasil ditambahkan ke t (panggil wt_init dulu).
static void wt_parse(wt_t* t, const char* html, size_t n) {
  wt_ctx* c = (wt_ctx*)calloc(1, sizeof *c);
  if (!c) { t->truncated = 1; return; }
  c->t = t; c->attr = c->base_attr = WA_NORM;
  const char* p = html; const char* end = html + n;
  while (p < end && !t->truncated) {
    unsigned char ch = (unsigned char)*p;
    if (ch == '<' && p + 1 < end && (isalpha((unsigned char)p[1]) || p[1] == '/' || p[1] == '!' || p[1] == '?')) {
      if (p + 3 < end && !strncmp(p, "<!--", 4)) { const char* q = wt_find_ci(p + 4, end, "-->"); p = q ? q + 3 : end; continue; }
      const char* q = p + 1; char quote = 0;
      while (q < end && (quote || *q != '>')) { if (quote) { if (*q == quote) quote = 0; } else if (*q == '"' || *q == '\'') quote = *q; q++; }
      if (q >= end) break;
      if (p[1] != '!' && p[1] != '?') { const char* cur = q + 1; wt_tag(c, p + 1, (size_t)(q - p - 1), &cur, end); p = cur; } else p = q + 1;
      continue;
    }
    if (ch == '&') { unsigned cp; int l = wt_entity(p, (size_t)(end - p), &cp); if (l) { if (cp < 128 && cp >= 32) wt_text_char(c, (int)cp); else if (cp == '\n' || cp == '\t') wt_text_char(c, (int)cp); else wt_text_str(c, wt_fold(cp)); p += l; continue; } }
    if (ch >= 0x80) {
      unsigned cp = 0; int l = 1;
      if ((ch & 0xE0) == 0xC0 && p + 1 < end) { cp = ((ch & 0x1Fu) << 6) | (p[1] & 0x3Fu); l = 2; }
      else if ((ch & 0xF0) == 0xE0 && p + 2 < end) { cp = ((ch & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu); l = 3; }
      else if ((ch & 0xF8) == 0xF0 && p + 3 < end) { cp = ((ch & 0x07u) << 18) | ((p[1] & 0x3Fu) << 12) | ((p[2] & 0x3Fu) << 6) | (p[3] & 0x3Fu); l = 4; }
      wt_text_str(c, wt_fold(cp)); p += l; continue;
    }
    wt_text_char(c, ch); p++;
  }
  wt_flush_word(c);
  free(c);
  while (t->nlines > 0 && t->lines[t->nlines - 1].len == 0 && !(t->nimg && t->nlines <= t->img[t->nimg - 1].line + t->img[t->nimg - 1].rows)) t->nlines--;   // buang baris kosong di akhir
}

// ---------------- URL ----------------
// 1 = bisa dibuka (out terisi), 0 = tidak (anchor, mailto, javascript, tel, kosong).
static int wt_resolve(const char* base, const char* href, char* out, size_t cap) {
  char tmp[WT_URLMAX + 8]; size_t n = 0;
  while (*href && isspace((unsigned char)*href)) href++;
  while (*href && n < WT_URLMAX && *href != '#') tmp[n++] = *href++;
  while (n && isspace((unsigned char)tmp[n - 1])) n--;
  tmp[n] = 0;
  if (!n) return 0;
  if (!strncasecmp(tmp, "http://", 7) || !strncasecmp(tmp, "https://", 8)) { return (size_t)snprintf(out, cap, "%s", tmp) < cap; }
  for (size_t i = 0; tmp[i] && tmp[i] != '/' && tmp[i] != '?'; i++) if (tmp[i] == ':') return 0;   // skema lain
  const char* se = strstr(base, "://"); if (!se) return 0;
  const char* auth = se + 3; const char* pathp = auth + strcspn(auth, "/?");
  size_t olen = (size_t)(pathp - base);                              // "https://host"
  char res[WT_URLMAX * 2 + 16];
  if (tmp[0] == '/' && tmp[1] == '/') { snprintf(res, sizeof res, "%.*s:%s", (int)(se - base), base, tmp); return (size_t)snprintf(out, cap, "%s", res) < cap; }
  char path[WT_URLMAX * 2 + 16];
  if (tmp[0] == '/') snprintf(path, sizeof path, "%s", tmp);
  else {
    const char* q = strchr(pathp, '?'); size_t plen = q ? (size_t)(q - pathp) : strlen(pathp);
    if (tmp[0] == '?') snprintf(path, sizeof path, "%.*s%s", (int)plen, plen ? pathp : "/", tmp);
    else {
      size_t dl = plen; while (dl > 0 && pathp[dl - 1] != '/') dl--;
      if (!dl) snprintf(path, sizeof path, "/%s", tmp); else snprintf(path, sizeof path, "%.*s%s", (int)dl, pathp, tmp);
    }
  }
  // normalisasi ./ dan ../ pada bagian path (sebelum '?')
  char* qm = strchr(path, '?'); char qs[WT_URLMAX + 8] = ""; if (qm) { snprintf(qs, sizeof qs, "%s", qm); *qm = 0; }
  char np[WT_URLMAX * 2 + 16]; size_t no = 0; np[0] = 0;
  const char* s = path;
  while (*s) {
    const char* e = s + 1; while (*e && *e != '/') e++;            // segmen "/xxx"
    size_t sl = (size_t)(e - s);
    if (sl == 2 && s[1] == '.') { /* "/." dilewati */ }
    else if (sl == 3 && s[1] == '.' && s[2] == '.') { while (no > 0 && np[no - 1] != '/') no--; if (no > 0) no--; }
    else { if (no + sl + 1 < sizeof np) { memcpy(np + no, s, sl); no += sl; } }
    s = e;
  }
  np[no] = 0; if (!no) { np[0] = '/'; np[1] = 0; }
  if (path[0] && path[strlen(path) - 1] == '/' && np[strlen(np) - 1] != '/') strcat(np, "/");
  return (size_t)snprintf(out, cap, "%.*s%s%s", (int)olen, base, np, qs) < cap;
}

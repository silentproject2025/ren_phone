#!/usr/bin/env python3
# apply_music_playlist.py -- MUS_PLST_V1   (target: firmware/phone/musicbt_renphone.ino)
# Jalankan dari root repo:  python3 apply_music_playlist.py   (--check = cek anchor saja)
# PLAYLIST untuk Musik Online (Jamendo / Audius):
#  * Tiap baris lagu online punya ikon bulat di kanan: "+" = belum ada, centang = sudah di playlist. Ketuk ikon = tambah / hapus.
#    (ketuk bagian lain dari baris = putar, seperti biasa)
#  * Tombol baru "Playlist" di bar bawah halaman Online: menampilkan lagu tersimpan. Daftar itu dimuat ke daftar online yang sama,
#    jadi putar / berikutnya / sebelumnya / cover / output SPK-BT tetap memakai jalur lama tanpa perubahan.
#  * Disimpan di NVS ("music"/"plst"), maks 30 lagu / 8 KB. Judul, artis, durasi, URL stream, URL cover.
# BELUM DICOMPILE / DITES DI BOARD.
import os, sys
M = "MUS_PLST_V1"
P = os.path.join("firmware", "phone", "musicbt_renphone.ino")
CHECK = "--check" in sys.argv
def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)
if not os.path.exists(P): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % P)
s = rd(P)
if M in s: print("sudah terpasang (%s)" % M); sys.exit(0)

# 1) blok helper playlist, sebelum musPtrMove (dipakai musPtrUp & musDrawJam)
HELP = r'''// =====================================================================
//  MUS_PLST_V1 -- playlist lagu online (disimpan di NVS "music"/"plst"; hanya disentuh dari thread UI, bukan musTask)
//  Format: satu baris per lagu  judul \t artis \t detik \t url \t cover \n   (tab/baris-baru di dalam field diganti spasi)
// =====================================================================
#define MUS_PLST_CAP 8192
#define MUS_PLST_MAX 30
static char* musPlstBuf = nullptr;
static int   musPlstLen = 0;
static bool  musPlstOk  = false;

static bool musPlstEnsure() {
  if (musPlstOk) return true;
  if (!musPlstBuf) musPlstBuf = (char*)heap_caps_malloc(MUS_PLST_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!musPlstBuf) return false;
  musPlstLen = 0; musPlstBuf[0] = 0;
  Preferences p; p.begin("music", false);
  size_t n = p.getBytesLength("plst");
  if (n > 0 && n < (size_t)MUS_PLST_CAP) { musPlstLen = (int)p.getBytes("plst", musPlstBuf, n); if (musPlstLen < 0) musPlstLen = 0; musPlstBuf[musPlstLen] = 0; }
  p.end();
  musPlstOk = true;
  return true;
}
static bool musPlstSave() {
  Preferences p; p.begin("music", false);
  bool ok = true;
  if (musPlstLen > 0) ok = (p.putBytes("plst", musPlstBuf, (size_t)musPlstLen) == (size_t)musPlstLen);
  else p.remove("plst");
  p.end();
  return ok;
}
static int musPlstCount() {
  int n = 0;
  for (int i = 0; i < musPlstLen; i++) if (musPlstBuf[i] == '\n') n++;
  return n;
}
static void musPlstCp(char* dst, int cap, const char* src, int len) {
  if (len > cap - 1) len = cap - 1;
  if (len < 0) len = 0;
  memcpy(dst, src, (size_t)len); dst[len] = 0;
}
// indeks baris yang URL-nya sama, atau -1
static int musPlstFind(const char* url) {
  if (!url || !url[0] || !musPlstEnsure()) return -1;
  int ul = (int)strlen(url), n = 0;
  const char* p = musPlstBuf;
  while (*p) {
    const char* e = strchr(p, '\n'); if (!e) e = p + strlen(p);
    const char* f = p; int t = 0;
    while (f < e && t < 3) { if (*f == '\t') t++; f++; }
    const char* ue = f; while (ue < e && *ue != '\t') ue++;
    if ((int)(ue - f) == ul && strncmp(f, url, (size_t)ul) == 0) return n;
    n++;
    p = (*e) ? e + 1 : e;
  }
  return -1;
}
static void musPlstClean(char* t) { for (; *t; t++) if (*t == '\t' || *t == '\n' || *t == '\r') *t = ' '; }
// 1 = ditambah, 0 = sudah ada, -1 = gagal/tak ada URL, -2 = penuh, -3 = gagal simpan
static int musPlstAddJam(int idx) {
  if (!musPlstEnsure()) return -1;
  const char* u = jamUrl(idx);
  if (!u || !u[0]) return -1;
  if (musPlstFind(u) >= 0) return 0;
  if (musPlstCount() >= MUS_PLST_MAX) return -2;
  char t[JAM_TITLE_LEN], a[JAM_ARTIST_LEN], im[JAM_IMG_LEN];
  strncpy(t, jamTitle(idx), sizeof(t) - 1);   t[sizeof(t) - 1] = 0;   musPlstClean(t);
  strncpy(a, jamArtist(idx), sizeof(a) - 1);  a[sizeof(a) - 1] = 0;   musPlstClean(a);
  strncpy(im, jamImg(idx), sizeof(im) - 1);   im[sizeof(im) - 1] = 0; musPlstClean(im);
  static char line[JAM_TITLE_LEN + JAM_ARTIST_LEN + JAM_URL_LEN + JAM_IMG_LEN + 24];
  int L = snprintf(line, sizeof(line), "%s\t%s\t%d\t%s\t%s\n", t, a, jamDurSec(idx), u, im);
  if (L <= 0 || L >= (int)sizeof(line) || musPlstLen + L >= MUS_PLST_CAP) return -2;
  memcpy(musPlstBuf + musPlstLen, line, (size_t)L); musPlstLen += L; musPlstBuf[musPlstLen] = 0;
  if (!musPlstSave()) { musPlstLen -= L; musPlstBuf[musPlstLen] = 0; return -3; }
  return 1;
}
static bool musPlstRemoveAt(int n) {
  if (!musPlstEnsure() || n < 0) return false;
  const char* p = musPlstBuf; int k = 0;
  while (*p && k < n) { const char* e = strchr(p, '\n'); if (!e) return false; p = e + 1; k++; }
  if (!*p) return false;
  const char* e = strchr(p, '\n'); if (!e) e = p + strlen(p); else e++;
  int a = (int)(p - musPlstBuf), b = (int)(e - musPlstBuf);
  memmove(musPlstBuf + a, musPlstBuf + b, (size_t)(musPlstLen - b + 1));
  musPlstLen -= (b - a);
  return musPlstSave();
}
// muat playlist ke daftar online (jamTracks) supaya putar / berikutnya / cover memakai jalur yang sama
static void musPlstShow() {
  if (jamBusy()) { showToast(RPTR("Masih memuat...")); return; }
  if (!musPlstEnsure()) { showToast(RPTR("RAM tidak cukup")); return; }
  if (!jamTracks) jamTracks = (JamTrack*)heap_caps_malloc(sizeof(JamTrack) * JAM_MAX_TRACKS, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!jamTracks) { showToast(RPTR("RAM tidak cukup")); return; }
  int n = 0;
  const char* p = musPlstBuf;
  while (*p && n < JAM_MAX_TRACKS) {
    const char* e = strchr(p, '\n'); if (!e) e = p + strlen(p);
    JamTrack& t = jamTracks[n];
    t.title[0] = t.artist[0] = t.url[0] = t.img[0] = 0; t.durSec = 0;
    const char* q = p; int fi = 0;
    while (fi < 5 && q <= e) {
      const char* fe = q; while (fe < e && *fe != '\t') fe++;
      int len = (int)(fe - q);
      if (fi == 0) musPlstCp(t.title, sizeof(t.title), q, len);
      else if (fi == 1) musPlstCp(t.artist, sizeof(t.artist), q, len);
      else if (fi == 2) { char d[8]; musPlstCp(d, sizeof(d), q, len); t.durSec = (uint16_t)atoi(d); }
      else if (fi == 3) musPlstCp(t.url, sizeof(t.url), q, len);
      else              musPlstCp(t.img, sizeof(t.img), q, len);
      fi++; q = fe + 1;
    }
    if (t.url[0]) n++;
    p = (*e) ? e + 1 : e;
  }
  jamN = n; jamResF = n;
  musJamTag = -2; musJamOpened = true; musJamQuery = "";
  if (musJamKbOn()) { kbVisible = false; kbTarget = nullptr; }
  musJamTop = 0; musLsFrac = 0; needRedraw = true;
}
// ketuk ikon di baris ke-idx daftar online: tambah / hapus
static void musPlstToggle(int idx) {
  if (idx < 0 || idx >= jamCount()) return;
  int at = musPlstFind(jamUrl(idx));
  if (at >= 0) {
    if (musPlstRemoveAt(at)) {
      showToast(RPTR("Dihapus dari playlist"));
      if (musJamTag == -2) { int keep = musJamTop; musPlstShow(); int mx = jamCount() - 1; if (mx < 0) mx = 0; musJamTop = keep < mx ? keep : mx; }
    } else showToast(RPTR("Gagal menyimpan playlist"));
  } else {
    int r = musPlstAddJam(idx);
    if (r == 1)       showToast(RPTR("Ditambahkan ke playlist"));
    else if (r == 0)  showToast(RPTR("Sudah ada di playlist"));
    else if (r == -2) showToast(RPTR("Playlist penuh"));
    else              showToast(RPTR("Gagal menyimpan playlist"));
  }
  needRedraw = true;
}
// ikon bulat di kanan baris: "+" = belum, centang = sudah di playlist
static void musPlstIcon(LGFX_Sprite& s, int cx, int cy, bool on) {
  if (on) {
    nyxAaCircle(s, cx, cy, 8, T().accent);
    s.drawLine(cx - 4, cy, cx - 1, cy + 3, T().bg);     s.drawLine(cx - 1, cy + 3, cx + 4, cy - 3, T().bg);
    s.drawLine(cx - 4, cy + 1, cx - 1, cy + 4, T().bg); s.drawLine(cx - 1, cy + 4, cx + 4, cy - 2, T().bg);
  } else {
    nyxAaCircleRing(s, cx, cy, 8, musLn());
    s.drawFastHLine(cx - 3, cy, 7, T().subtext); s.drawFastVLine(cx, cy - 3, 7, T().subtext);
  }
}

'''
s = sub(s, "// jari bergeser (event held)\nstatic void musPtrMove(int x, int y) {", HELP + "// jari bergeser (event held)\nstatic void musPtrMove(int x, int y) {", "helper")

# 2) ketuk ikon di kanan baris online = tambah/hapus (bukan putar)
s = sub(s,
"    if (musPage == 4) musPost('J', pr, nullptr); else musPost('p', pr, nullptr);\n    musPage = 0; vibTap();",
"""    if (musPage == 4 && musPtrX0 >= SCR_W - 36) { musPlstToggle(pr); vibTap(); }   // MUS_PLST_V1: ikon playlist
    else {
    if (musPage == 4) musPost('J', pr, nullptr); else musPost('p', pr, nullptr);
    musPage = 0; vibTap();
    }""", "tap row")

# 3) gambar baris online: ruang utk ikon + ikon
s = sub(s, "  int maxc = (SCR_W - 46 - 56) / 6;", "  int maxc = (SCR_W - 46 - 80) / 6;   // MUS_PLST_V1: ruang ikon playlist", "maxc")
s = sub(s, "    if (cur) musMiniEq(s, SCR_W - 18 - 14, y + 22, musLoaded && !musPaused, T().accent);\n    else { int d = jamDurSec(idx);",
           "    if (cur) musMiniEq(s, SCR_W - 18 - 14 - 24, y + 22, musLoaded && !musPaused, T().accent);\n    else { int d = jamDurSec(idx);", "eq")
s = sub(s, "s.setCursor(SCR_W - 20 - s.textWidth(dt), y + 10); s.print(dt); } }\n",
           "s.setCursor(SCR_W - 44 - s.textWidth(dt), y + 10); s.print(dt); } }\n    musPlstIcon(s, SCR_W - 17, y + 14, musPlstFind(jamUrl(idx)) >= 0);   // MUS_PLST_V1\n", "dur+icon")

# 4) pesan kosong utk playlist
s = sub(s,
"    } else if (jamSrc == JAM_SRC_JAMENDO && strcmp(JAM_CLIENT_ID, \"ISI_CLIENT_ID_KAMU\") == 0) {   // AUDIUS_V1",
"""    } else if (musJamTag == -2) {                                              // MUS_PLST_V1
      s.setTextColor(T().text);    s.setCursor(12, tY);      s.print(RPTR("Playlist masih kosong."));
      s.setTextColor(T().subtext); s.setCursor(12, tY + 14); s.print(RPTR("Ketuk ikon + di lagu online untuk menambah."));
    } else if (jamSrc == JAM_SRC_JAMENDO && strcmp(JAM_CLIENT_ID, "ISI_CLIENT_ID_KAMU") == 0) {   // AUDIUS_V1""", "empty msg")

# 5) bar bawah halaman Online: 4 tombol (tambah "Playlist")
s = sub(s,
"""  if (!kbOn) {                                      // bar bawah: ▲ ▼ Pemutar
    int bw3 = (SCR_W - 24 - 12) / 3;
    int bx0 = 12, bx1 = 12 + bw3 + 6, bx2 = 12 + 2 * (bw3 + 6);
    musBtnGhost(s, bx0, bw3); musArrow(s, bx0, bw3, true);
    musBtnGhost(s, bx1, bw3); musArrow(s, bx1, bw3, false);
    musBtnSolid(s, bx2, bw3, T().accent);
    musDrawLabel(s, RPTR("Pemutar"), bx2, mBotY, bw3, mBotH, T().bg);
  }""",
"""  if (!kbOn) {                                      // bar bawah: ▲ ▼ Playlist Pemutar   (MUS_PLST_V1: 3 -> 4 tombol)
    int bw4 = (SCR_W - 24 - 18) / 4;
    int bx0 = 12, bx1 = 12 + bw4 + 6, bx2 = 12 + 2 * (bw4 + 6), bx3 = 12 + 3 * (bw4 + 6);
    musBtnGhost(s, bx0, bw4); musArrow(s, bx0, bw4, true);
    musBtnGhost(s, bx1, bw4); musArrow(s, bx1, bw4, false);
    if (musJamTag == -2) { musBtnSolid(s, bx2, bw4, T().accent2); musDrawLabel(s, RPTR("Playlist"), bx2, mBotY, bw4, mBotH, T().bg); }
    else                 { musBtnGhost(s, bx2, bw4);              musDrawLabel(s, RPTR("Playlist"), bx2, mBotY, bw4, mBotH, T().accent2); }
    musBtnSolid(s, bx3, bw4, T().accent);
    musDrawLabel(s, RPTR("Pemutar"), bx3, mBotY, bw4, mBotH, T().bg);
  }""", "bottom bar draw")
s = sub(s,
"""  int bw3 = (SCR_W - 24 - 12) / 3;
  int bx0 = 12, bx1 = 12 + bw3 + 6, bx2 = 12 + 2 * (bw3 + 6);
  if (musHit(x, y, bx0, mBotY, bw3, mBotH)) { musJamTop -= rows; if (musJamTop < 0) musJamTop = 0; musLsFrac = 0; vibTap(); needRedraw = true; return; }
  if (musHit(x, y, bx1, mBotY, bw3, mBotH)) { if (musJamTop + rows < n) musJamTop += rows; musLsFrac = 0; vibTap(); needRedraw = true; return; }
  if (musHit(x, y, bx2, mBotY, bw3, mBotH)) { musPage = 0; vibTap(); needRedraw = true; return; }""",
"""  int bw4 = (SCR_W - 24 - 18) / 4;                  // MUS_PLST_V1: 4 tombol
  int bx0 = 12, bx1 = 12 + bw4 + 6, bx2 = 12 + 2 * (bw4 + 6), bx3 = 12 + 3 * (bw4 + 6);
  if (musHit(x, y, bx0, mBotY, bw4, mBotH)) { musJamTop -= rows; if (musJamTop < 0) musJamTop = 0; musLsFrac = 0; vibTap(); needRedraw = true; return; }
  if (musHit(x, y, bx1, mBotY, bw4, mBotH)) { if (musJamTop + rows < n) musJamTop += rows; musLsFrac = 0; vibTap(); needRedraw = true; return; }
  if (musHit(x, y, bx2, mBotY, bw4, mBotH)) { vibTap(); musPlstShow(); needRedraw = true; return; }
  if (musHit(x, y, bx3, mBotY, bw4, mBotH)) { musPage = 0; vibTap(); needRedraw = true; return; }""", "bottom bar touch")

if CHECK: print("OK: semua anchor ketemu (belum ditulis)."); sys.exit(0)
wr(P, s); print("terpasang %s -> %s" % (M, P))

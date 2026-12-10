// =====================================================================
// kapsul_renphone.ino -- app KAPSUL WAKTU (SCR_KAPSUL, ikon '&').   // KAPSUL_V1
// Tulis pesan untuk dirimu di masa depan, kunci sampai tanggal tertentu; saat waktunya tiba muncul notifikasi dan pesannya bisa dibuka.
//   * Inti (format berkas, hitung mundur, parser) = kapsul_core.h, teruji di PC: tests/kapsul/run.sh.
//   * Disimpan di SD (/kapsul.dat; bila tak ada SD -> FFat) DAN di database Supabase-mu (slot "capsule", terenkripsi di perangkat,
//     lihat backup_vault_renphone.ino + supabase/vault.sql), jadi tidak hilang kalau kartu SD rusak / perangkat diganti.
//     Aturan salinan: yang savedAt-nya lebih baru menang. Tanpa WiFi semuanya tetap jalan lokal dan disinkronkan nanti.
//   * Butuh jam yang sudah sinkron (NTP): tanpa itu kapsul tidak bisa dibuat dan tidak akan terbuka (mencegah curang lewat jam salah).
//   * JUJUR soal kunci: ini kunci "janji", bukan brankas. Isi pesan tersimpan sebagai teks di kartu SD-mu (terenkripsi hanya di cloud),
//     jadi orang yang mencabut kartu SD bisa membacanya. App ini tidak akan menampilkannya sebelum waktunya.
// ATURAN PROYEK: fungsi publik hanya bertipe primitif; layout dihitung dari SCR_W/SCR_H (landscape & portrait).
// =====================================================================
#include "kapsul_core.h"

#define KS_FILE     "/kapsul.dat"
#define KS_ROW_H    46
#define KS_ROW_GAP  4
#define KS_STATUS_N 44

static KsCap    ksCaps[KS_MAX] EXT_RAM_BSS_ATTR;
static KsCap    ksTmp[KS_MAX]  EXT_RAM_BSS_ATTR;
static uint8_t  ksBuf[(KS_MAX * (KS_TXT + 48)) + 64] EXT_RAM_BSS_ATTR;
static int      ksN = 0;
static uint32_t ksSavedAt = 0;
static bool     ksLoaded = false, ksDirty = false;
static unsigned long ksDirtyMs = 0, ksPollMs = 0, ksTickMs = 0, ksPullRetryMs = 0;
static uint8_t  ksPullState = 0;                 // 0 belum | 1 menunggu hasil | 2 selesai
static bool     ksPushing = false;
static uint8_t  ksView = 0;                      // 0 daftar | 1 detail | 2 tulis
static int      ksSel = -1;
static String   ksDraft;
static int      ksDur = 2;                       // indeks preset terpilih
static unsigned long ksDelArm = 0;
static float    ksScroll = 0;
static bool     ksDrag = false;
static int      ksLastY = 0;
static char     ksStatus[KS_STATUS_N] = "";

static const uint32_t KS_PRESET_SEC[6] = { 60u, 7u * 86400u, 30u * 86400u, 91u * 86400u, 182u * 86400u, 365u * 86400u };
static const char* ksPresetName(int i) {
  switch (i) {
    case 0:  return RPTR("1 menit");
    case 1:  return RPTR("7 hari");
    case 2:  return RPTR("30 hari");
    case 3:  return RPTR("3 bulan");
    case 4:  return RPTR("6 bulan");
    default: return RPTR("1 tahun");
  }
}

static uint32_t ksNow() {
  if (!ntpSynced) return 0;
  time_t t = time(nullptr);
  return t > 1600000000 ? (uint32_t)t : 0;
}
static void ksSetStatus(const char* m) { strlcpy(ksStatus, m ? m : "", sizeof(ksStatus)); needRedraw = true; }

// ---------------------------------------------------------------------
// Penyimpanan lokal
// ---------------------------------------------------------------------
static fs::FS* ksFs() { if (sdReady) return &SD_MMC; if (ffatReady) return &FFat; return nullptr; }
static void ksSaveLocal() {
  fs::FS* fsx = ksFs(); if (!fsx) return;
  size_t L = ksSerialize(ksCaps, ksN, ksSavedAt, ksBuf, sizeof(ksBuf));
  if (!L) return;
  File f = fsx->open(KS_FILE, FILE_WRITE);
  if (f) { f.write(ksBuf, L); f.close(); }
}
static void ksLoadLocal() {
  ksN = 0; ksSavedAt = 0;
  fs::FS* fsx = ksFs(); if (!fsx || !fsx->exists(KS_FILE)) return;
  File f = fsx->open(KS_FILE, FILE_READ); if (!f) return;
  size_t n = f.size();
  if (n == 0 || n > sizeof(ksBuf)) { f.close(); return; }
  size_t got = f.read(ksBuf, n); f.close();
  uint32_t sv = 0; int c = ksParse(ksBuf, got, ksCaps, KS_MAX, &sv);
  if (c >= 0) { ksN = c; ksSavedAt = sv; ksSort(ksCaps, ksN); }
}
// Daftar berubah oleh pengguna: simpan lokal + jadwalkan dorong ke database.
static void ksChanged() {
  uint32_t now = ksNow();
  ksSavedAt = (now > ksSavedAt) ? now : ksSavedAt + 1;
  ksSort(ksCaps, ksN);
  ksSaveLocal();
  ksDirty = true; ksDirtyMs = millis();
  ksSetStatus(RPTR("Menunggu sinkron cloud..."));
}

// ---------------------------------------------------------------------
// Cloud (vault, slot 0)
// ---------------------------------------------------------------------
static void ksCloudPush() {
  size_t L = ksSerialize(ksCaps, ksN, ksSavedAt, ksBuf, sizeof(ksBuf));
  if (L < 5) return;
  if (vaultStart(VT_OP_PUT, 0, ksBuf, L)) { ksDirty = false; ksPushing = true; ksSetStatus(RPTR("Menyimpan ke cloud...")); }
  else ksDirtyMs = millis() + 12000;                      // coba lagi nanti (sibuk / WiFi / RAM)
}
static void ksOnVault(int op, int code) {
  if (op == VT_OP_PUT) {
    ksPushing = false;
    if (code == VT_OK) ksSetStatus(RPTR("Tersimpan di cloud"));
    else { ksDirty = true; ksDirtyMs = millis() + (code == VT_WAIT ? 2000 : 27000); ksSetStatus(vaultMsg(code)); }
    return;
  }
  // GET
  if (code == VT_OK) {
    size_t n = 0; const uint8_t* d = vaultResData(&n); uint32_t rs = 0;
    int c = d ? ksParse(d, n, ksTmp, KS_MAX, &rs) : -1;
    if (c >= 0 && ksRemoteWins(ksSavedAt, rs)) {
      memcpy(ksCaps, ksTmp, sizeof(KsCap) * (size_t)c);
      ksN = c; ksSavedAt = rs; ksSort(ksCaps, ksN); ksSaveLocal();
      ksSetStatus(RPTR("Disinkronkan dari cloud"));
    } else if (c >= 0 && ksSavedAt != rs) {
      ksDirty = true; ksDirtyMs = millis();               // lokal lebih baru -> dorong
    } else if (c >= 0) ksSetStatus(RPTR("Sinkron dengan cloud"));
    else ksSetStatus(RPTR("Data cloud rusak, diabaikan"));
    ksPullState = 2;
  } else if (code == VT_NONE) {
    ksPullState = 2;
    if (ksN > 0) { ksDirty = true; ksDirtyMs = millis(); }
  } else {
    ksPullState = 0; ksPullRetryMs = millis() + 30000;
    ksSetStatus(vaultMsg(code));
  }
  vaultResFree();
}

// dipanggil tiap putaran loop dari featuresLoopPoll()
void ksPoll() {
  unsigned long ms = millis();
  if (!ksLoaded) {
    if (sdReady || ffatReady || ms > 20000UL) { ksLoadLocal(); ksLoaded = true; ksPollMs = ms; }
    return;
  }
  { int op = 0, code = 0; if (vaultTake(0, &op, &code)) ksOnVault(op, code); }
  if (locked || gameModeActive) return;

  if (ms - ksPollMs >= 3000UL) {                                       // kapsul yang baru terbuka -> notifikasi sekali
    ksPollMs = ms;
    uint32_t now = ksNow();
    if (now) for (int i = 0; i < ksN; i++) {
      if (ksUnlocked(ksCaps[i], now) && !(ksCaps[i].flags & KS_F_NOTIFIED)) {
        ksCaps[i].flags |= KS_F_NOTIFIED; ksSaveLocal();
        diNotify('&', String(RPTR("Kapsul waktu terbuka!")), T().accent, 4500, false, "", SCR_KAPSUL, true);
        notifAdd(SCR_KAPSUL, 1);
        needRedraw = true;
      }
    }
  }
  if (wifiConnected && ntpSynced && !vaultBusy()) {
    if (ksPullState == 0 && ms > 8000UL && ms >= ksPullRetryMs) {
      if (vaultStart(VT_OP_GET, 0, nullptr, 0)) ksPullState = 1; else ksPullRetryMs = ms + 15000UL;
    } else if (ksPullState == 2 && ksDirty && !ksPushing && ms >= ksDirtyMs + 3000UL) ksCloudPush();
  }
  if (curScreen() == SCR_KAPSUL && ksView < 2 && ms - ksTickMs >= 1000UL) { ksTickMs = ms; needRedraw = true; }
}

// ---------------------------------------------------------------------
// Aksi
// ---------------------------------------------------------------------
static void ksClampDraft() {
  for (int g = 0; g < 96; g++) { String w = emjToWire(ksDraft); if ((int)w.length() <= KS_TXT) break; ksDraft.remove(ksDraft.length() - 1); }
  while (ksDraft.length() && ((uint8_t)ksDraft[ksDraft.length() - 1] & 0xC0) == 0x80) ksDraft.remove(ksDraft.length() - 1);   // jangan putus UTF-8
  if (ksDraft.length() && (uint8_t)ksDraft[ksDraft.length() - 1] >= 0xC0) ksDraft.remove(ksDraft.length() - 1);
}
static void ksCreate() {
  uint32_t now = ksNow();
  if (!now) { showToast(RPTR("Jam belum sinkron, sambungkan WiFi dulu")); return; }
  if (ksN >= KS_MAX) { showToast(RPTR("Kapsul penuh")); return; }
  String w = emjToWire(ksDraft); w.trim();
  if (w.length() == 0) { showToast(RPTR("Tulis pesannya dulu")); return; }
  KsCap& c = ksCaps[ksN];
  memset(&c, 0, sizeof(c));
  c.created = now; c.openAt = now + KS_PRESET_SEC[ksDur]; c.flags = 0;
  strlcpy(c.text, w.c_str(), sizeof(c.text));
  ksCleanText(c.text);
  ksN++;
  ksDraft = ""; kbVisible = false; kbTarget = nullptr;
  ksChanged();
  ksView = 0; ksScroll = 0;
  showToast(RPTR("Kapsul terkunci"));
}
static void ksDelete(int i) {
  if (i < 0 || i >= ksN) return;
  for (int k = i; k < ksN - 1; k++) ksCaps[k] = ksCaps[k + 1];
  ksN--;
  ksChanged();
  ksSel = -1; ksView = 0; ksDelArm = 0;
  showToast(RPTR("Dihapus"));
}

// ---------------------------------------------------------------------
// LANGIT_V2: pesan untuk sebuah bintang (dipanggil dari app Langit Malam)
// Kapsulnya kapsul biasa; teksnya diawali baris tanda "Untuk bintang <nama>" supaya daftar Kapsul tetap terbaca
// dan Langit bisa mengenali kapsul milik bintang itu. Format berkas /kapsul.dat TIDAK berubah.
// ---------------------------------------------------------------------
#define KS_STAR_TAG "Untuk bintang "
static bool ksIsForStar(int idx, const char* star) {
  const KsCap& c = ksCaps[idx];
  size_t tl = strlen(KS_STAR_TAG), sl = strlen(star);
  return strncmp(c.text, KS_STAR_TAG, tl) == 0 && strncmp(c.text + tl, star, sl) == 0 && c.text[tl + sl] == '\n';
}
// maksimum panjang pesan (byte) untuk bintang bernama star
int ksStarMsgMax(const char* star) {
  int m = KS_TXT - (int)strlen(KS_STAR_TAG) - (int)strlen(star) - 1;
  return m > 0 ? m : 0;
}
// 0 = tersimpan, 1 = jam belum sinkron, 2 = kapsul penuh, 3 = pesan kosong, 4 = pesan terlalu panjang
int ksAddForStar(const char* star, const char* msg, int durIdx) {
  if (!ksLoaded) { ksLoadLocal(); ksLoaded = true; }
  uint32_t now = ksNow();
  if (!now) return 1;
  if (ksN >= KS_MAX) return 2;
  String m = String(msg ? msg : ""); m.trim();
  if (m.length() == 0) return 3;
  if ((int)m.length() > ksStarMsgMax(star)) return 4;
  if (durIdx < 0 || durIdx > 5) durIdx = 2;
  KsCap& c = ksCaps[ksN];
  memset(&c, 0, sizeof(c));
  c.created = now; c.openAt = now + KS_PRESET_SEC[durIdx]; c.flags = 0;
  snprintf(c.text, sizeof(c.text), "%s%s\n%s", KS_STAR_TAG, star, m.c_str());
  ksCleanText(c.text);
  ksN++;
  ksChanged();
  return 0;
}
// jumlah kapsul untuk bintang ini
int ksStarCount(const char* star) {
  if (!ksLoaded) { ksLoadLocal(); ksLoaded = true; }
  int n = 0;
  for (int i = 0; i < ksN; i++) if (ksIsForStar(i, star)) n++;
  return n;
}
// epoch (detik UTC) pembukaan terdekat yang masih terkunci; 0 = tak ada yang terkunci
unsigned long ksStarNextOpen(const char* star) {
  if (!ksLoaded) { ksLoadLocal(); ksLoaded = true; }
  uint32_t now = ksNow(), best = 0;
  for (int i = 0; i < ksN; i++) {
    if (!ksIsForStar(i, star) || ksUnlocked(ksCaps[i], now)) continue;
    if (best == 0 || ksCaps[i].openAt < best) best = ksCaps[i].openAt;
  }
  return (unsigned long)best;
}
// jumlah kapsul bintang ini yang sudah terbuka
int ksStarOpenCount(const char* star) {
  if (!ksLoaded) { ksLoadLocal(); ksLoaded = true; }
  uint32_t now = ksNow(); int n = 0;
  for (int i = 0; i < ksN; i++) if (ksIsForStar(i, star) && ksUnlocked(ksCaps[i], now)) n++;
  return n;
}
const char* ksDurName(int i) { return ksPresetName(i < 0 ? 0 : (i > 5 ? 5 : i)); }

// ---------------------------------------------------------------------
// Gambar
// ---------------------------------------------------------------------
static float ksMaxScroll(int listH) {
  float m = (float)(ksN * (KS_ROW_H + KS_ROW_GAP) - listH);
  return m > 0 ? m : 0;
}
static int ksListTop() { return 62; }
static int ksListBot() { return SCR_H - 20; }

static void ksDrawHeader(LGFX_Sprite& s, const char* title, const char* btn) {
  drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  iosTitle(s, 10, 26, title);
  int bw = (int)s.textWidth(btn) + 20;
  nyxAaRR(s, SCR_W - 10 - bw, 29, bw, 20, 10, T().accent);
  s.setTextColor(T().bg);
  s.setCursor(SCR_W - 10 - bw + 10, 35); s.print(btn);
}
static int ksHeaderBtnX(LGFX_Sprite& s, const char* btn) { return SCR_W - 10 - ((int)s.textWidth(btn) + 20); }

static void ksGlyph(LGFX_Sprite& s, int cx, int cy, uint16_t c1, uint16_t c2) {     // kapsul (pil) dua warna
  nyxAaRR(s, cx - 13, cy - 7, 14, 14, 7, c1);
  nyxAaRR(s, cx - 1, cy - 7, 14, 14, 7, c2);
  s.fillRect(cx - 6, cy - 7, 12, 14, c1);
  s.fillRect(cx, cy - 7, 6, 14, c2);
}
static void ksLine1(const char* in, char* out, size_t cap, int cols) {            // satu baris, dipotong
  String t = emjNormalize(String(in)); t.replace('\n', ' ');
  if ((int)t.length() > cols && cols > 3) { t = t.substring(0, cols - 2); t += ".."; }
  strlcpy(out, t.c_str(), cap);
}

static void ksDrawList(LGFX_Sprite& s) {
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  uint32_t now = ksNow();
  int top = ksListTop(), bot = ksListBot(), lh = bot - top;
  if (!now) {
    s.setTextColor(T().danger);
    const char* m = RPTR("Menunggu jam sinkron (WiFi)...");
    s.setCursor((SCR_W - (int)s.textWidth(m)) / 2, top + 2); s.print(m);
    top += 14; lh -= 14;
  }
  if (ksN == 0) {
    s.setTextColor(T().text);
    const char* a = RPTR("Belum ada kapsul");
    s.setCursor((SCR_W - (int)s.textWidth(a)) / 2, top + lh / 2 - 14); s.print(a);
    s.setTextColor(T().subtext);
    const char* b = RPTR("Tulis pesan untuk dirimu di masa depan.");
    s.setCursor((SCR_W - (int)s.textWidth(b)) / 2, top + lh / 2); s.print(b);
    const char* c = RPTR("Ketuk + Baru untuk mulai.");
    s.setCursor((SCR_W - (int)s.textWidth(c)) / 2, top + lh / 2 + 14); s.print(c);
    return;
  }
  float mx = ksMaxScroll(lh); if (ksScroll > mx) ksScroll = mx; if (ksScroll < 0) ksScroll = 0;
  s.setClipRect(4, top, SCR_W - 8, lh);
  for (int i = 0; i < ksN; i++) {
    int y = top + i * (KS_ROW_H + KS_ROW_GAP) - (int)ksScroll;
    if (y + KS_ROW_H < top || y > top + lh) continue;
    const KsCap& c = ksCaps[i];
    bool open = ksUnlocked(c, now);
    drawGlassPanel(s, 8, y, SCR_W - 16, KS_ROW_H, 12, T().surface, 190);
    ksGlyph(s, 30, y + KS_ROW_H / 2, open ? T().accent : T().subtext, open ? T().good : T().divider);
    int tx = 54, cols = (SCR_W - tx - 14) / 6;
    char l1[96], l2[96], d1[16], d2[16], rm[20];
    ksFmtDate(c.created, GMT_OFFSET + DST_OFFSET, d1, sizeof(d1));
    ksFmtDate(c.openAt, GMT_OFFSET + DST_OFFSET, d2, sizeof(d2));
    if (open) {
      ksLine1(c.text, l1, sizeof(l1), cols);
      s.setTextColor(T().text); s.setCursor(tx, y + 9); s.print(l1);
      snprintf(l2, sizeof(l2), "%s %s", RPTR("Terbuka"), d2);
      s.setTextColor(T().subtext); s.setCursor(tx, y + 26); s.print(l2);
      if (!(c.flags & KS_F_READ)) { nyxAaCircle(s, SCR_W - 24, y + 12, 4, T().danger); }
    } else {
      ksFmtRemain(ksRemain(c, now), rm, sizeof(rm));
      snprintf(l1, sizeof(l1), "%s  %s", RPTR("Terkunci"), now ? rm : "--");
      s.setTextColor(T().text); s.setCursor(tx, y + 9); s.print(l1);
      snprintf(l2, sizeof(l2), "%s %s | %s %s", RPTR("Buka"), d2, RPTR("dibuat"), d1);
      s.setTextColor(T().subtext); s.setCursor(tx, y + 26); s.print(l2);
    }
  }
  s.clearClipRect();
}

static void ksDrawDetail(LGFX_Sprite& s) {
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (ksSel < 0 || ksSel >= ksN) return;
  const KsCap& c = ksCaps[ksSel];
  uint32_t now = ksNow();
  bool open = ksUnlocked(c, now);
  int px = 8, py = 62, pw = SCR_W - 16, ph = backY() - 44 - py;
  drawGlassPanel(s, px, py, pw, ph, 14, T().surface, 190);
  char d1[16], d2[16];
  ksFmtDate(c.created, GMT_OFFSET + DST_OFFSET, d1, sizeof(d1));
  ksFmtDate(c.openAt, GMT_OFFSET + DST_OFFSET, d2, sizeof(d2));
  if (!open) {
    char rm[20]; ksFmtRemain(ksRemain(c, now), rm, sizeof(rm));
    const char* a = RPTR("Dibuka dalam");
    s.setTextColor(T().subtext); s.setCursor(px + (pw - (int)s.textWidth(a)) / 2, py + ph / 2 - 40); s.print(a);
    s.setTextSize(3); s.setTextColor(T().accent);
    s.setCursor(px + (pw - (int)s.textWidth(now ? rm : "--")) / 2, py + ph / 2 - 20); s.print(now ? rm : "--");
    s.setTextSize(1); s.setTextColor(T().text);
    char b[64]; snprintf(b, sizeof(b), "%s %s", RPTR("Terkunci sampai"), d2);
    s.setCursor(px + (pw - (int)s.textWidth(b)) / 2, py + ph / 2 + 22); s.print(b);
    s.setTextColor(T().subtext);
    char b2[64]; snprintf(b2, sizeof(b2), "%s %s", RPTR("Dibuat"), d1);
    s.setCursor(px + (pw - (int)s.textWidth(b2)) / 2, py + ph / 2 + 36); s.print(b2);
    const char* h = RPTR("Isinya baru bisa dibaca saat waktunya tiba.");
    if ((int)s.textWidth(h) < pw - 8) { s.setCursor(px + (pw - (int)s.textWidth(h)) / 2, py + ph / 2 + 54); s.print(h); }
  } else {
    char hd[64]; snprintf(hd, sizeof(hd), "%s %s  |  %s %s", RPTR("Dibuat"), d1, RPTR("Terbuka"), d2);
    s.setTextColor(T().subtext); s.setCursor(px + 10, py + 8); s.print(hd);
    s.drawFastHLine(px + 8, py + 22, pw - 16, T().divider);
    s.setClipRect(px + 4, py + 26, pw - 8, ph - 30);
    s.setTextColor(T().text); s.setTextWrap(true);
    s.setCursor(px + 10, py + 30); s.print(emjNormalize(String(c.text)).c_str());
    s.setTextWrap(false);
    s.clearClipRect();
  }
  // tombol Hapus (ketuk dua kali)
  int by = backY() - 36, bh = 28, bw = pw;
  bool armed = ksDelArm && millis() - ksDelArm < 3000UL;
  nyxAaRR(s, px, by, bw, bh, 14, armed ? T().danger : blend565(T().bg, T().danger, 60));
  const char* bl = armed ? RPTR("Yakin hapus? Ketuk lagi") : RPTR("Hapus kapsul");
  s.setTextColor(armed ? (uint16_t)0xFFFF : T().danger);
  s.setCursor(px + (bw - (int)s.textWidth(bl)) / 2, by + 10); s.print(bl);
}

static int ksChipW() { return (SCR_W - 16 - 12) / 3; }
static int ksChipTop() { return backY() - 100; }
static int ksKeyBtnY() { return backY() - 36; }

static void ksDrawCompose(LGFX_Sprite& s) {
  const char* cancel = RPTR("Batal");
  ksDrawHeader(s, RPTR("Kapsul baru"), cancel);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  int bot = kbVisible ? kbY() - 4 : ksChipTop() - 6;
  drawGlassPanel(s, 8, 62, SCR_W - 16, bot - 62, 12, T().surface, 190);
  s.setClipRect(10, 64, SCR_W - 20, bot - 66);
  s.setTextColor(T().text); s.setTextWrap(true);
  s.setCursor(16, 70);
  if (ksDraft.length() == 0 && !kbVisible) { s.setTextColor(T().subtext); s.print(RPTR("Ketuk untuk menulis pesan untuk dirimu di masa depan...")); }
  else s.print((ksDraft + "|").c_str());
  s.setTextWrap(false);
  s.clearClipRect();
  char cn[16]; snprintf(cn, sizeof(cn), "%d/%d", (int)emjToWire(ksDraft).length(), KS_TXT);
  s.setTextColor(T().subtext);
  s.setCursor(SCR_W - 16 - (int)s.textWidth(cn), bot - 12); s.print(cn);
  if (kbVisible) { drawKb(s); return; }
  // pilihan durasi
  int cw = ksChipW(), top = ksChipTop();
  const char* lbl = RPTR("Dibuka dalam:");
  for (int i = 0; i < 6; i++) {
    int cx = 8 + (i % 3) * (cw + 6), cy = top + 10 + (i / 3) * 26;
    bool on = (i == ksDur);
    nyxAaRR(s, cx, cy, cw, 22, 11, on ? T().accent : blend565(T().bg, T().text, 28));
    const char* nm = ksPresetName(i);
    s.setTextColor(on ? T().bg : T().text);
    s.setCursor(cx + (cw - (int)s.textWidth(nm)) / 2, cy + 7); s.print(nm);
  }
  s.setTextColor(T().subtext); s.setCursor(10, top); s.print(lbl);
  int by = ksKeyBtnY();
  nyxAaRR(s, 8, by, SCR_W - 16, 30, 15, T().accent);
  const char* kl = RPTR("Kunci kapsul");
  s.setTextColor(T().bg);
  s.setCursor((SCR_W - (int)s.textWidth(kl)) / 2, by + 11); s.print(kl);
}

static void ksDrawFooter(LGFX_Sprite& s) {
  if (!ksStatus[0]) return;
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  s.setTextColor(T().subtext);
  s.setCursor((SCR_W - (int)s.textWidth(ksStatus)) / 2, SCR_H - 12); s.print(ksStatus);
}

// ---------------------------------------------------------------------
// Antarmuka app (dipanggil dari tabel apps[])
// ---------------------------------------------------------------------
void ksEnter() {
  if (!ksLoaded) { ksLoadLocal(); ksLoaded = true; }
  ksView = 0; ksSel = -1; ksScroll = 0; ksDrag = false; ksDelArm = 0;
  kbVisible = false; kbTarget = nullptr;
  needRedraw = true;
}
void ksExit() { ksDrag = false; kbVisible = false; kbTarget = nullptr; }

void drawKs(LGFX_Sprite& s) {
  if (wallpaperReady) wallpaperImg.pushSprite(&s, 0, 0); else iosBackdrop(s);
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  if (ksView == 2) ksDrawCompose(s);
  else if (ksView == 1) { ksDrawHeader(s, RPTR("Kapsul"), RPTR("Daftar")); ksDrawDetail(s); }
  else { ksDrawHeader(s, RPTR("Kapsul Waktu"), RPTR("+ Baru")); ksDrawList(s); ksDrawFooter(s); }
  if (!(ksView == 2 && kbVisible)) drawBack(s);
  drawToast(s);
}

void ksTouch(int x, int y, bool held, bool isNew) {
  if (ksView == 2 && kbVisible) {                                  // keyboard terbuka: sama seperti Notepad
    if (!isNew) return;
    if (y < kbY() - 2) { kbVisible = false; kbTarget = nullptr; }
    else { kbTouch(x, y); ksClampDraft(); }
    needRedraw = true;
    return;
  }
  if (ksView == 0 && !isNew) {                                     // jari ditahan = gulir daftar
    if (held && ksDrag) { ksScroll += (float)(ksLastY - y); ksLastY = y; needRedraw = true; }
    return;
  }
  if (!isNew) return;
  ksDrag = false;
  if (isBack(x, y)) { navBack(); return; }

  // tombol header (kanan)
  if (y >= 22 && y < 56) {
    vibTap();
    if (ksView == 0) { ksView = 2; needRedraw = true; }
    else if (ksView == 1) { ksView = 0; ksSel = -1; ksDelArm = 0; needRedraw = true; }
    else { ksView = 0; kbVisible = false; kbTarget = nullptr; needRedraw = true; }
    return;
  }

  if (ksView == 0) {
    if (y >= SCR_H - 22) {                                         // ketuk baris status = sinkron ulang
      if (wifiConnected) { ksPullState = 0; ksPullRetryMs = 0; ksSetStatus(RPTR("Menyinkronkan...")); }
      return;
    }
    int top = ksListTop() + (ksNow() ? 0 : 14);
    if (y >= top && y < ksListBot()) {
      int rel = y - top + (int)ksScroll;
      int i = rel / (KS_ROW_H + KS_ROW_GAP);
      if (i >= 0 && i < ksN && (rel % (KS_ROW_H + KS_ROW_GAP)) < KS_ROW_H) {
        vibTap();
        ksSel = i; ksView = 1; ksDelArm = 0;
        if (ksUnlocked(ksCaps[i], ksNow()) && !(ksCaps[i].flags & KS_F_READ)) { ksCaps[i].flags |= KS_F_READ; ksSaveLocal(); }
        needRedraw = true;
        return;
      }
      ksDrag = true; ksLastY = y;
    }
    return;
  }

  if (ksView == 1) {
    int by = backY() - 36;
    if (y >= by && y < by + 28) {
      vibTap();
      if (ksDelArm && millis() - ksDelArm < 3000UL) ksDelete(ksSel);
      else { ksDelArm = millis(); needRedraw = true; }
    }
    return;
  }

  // ksView == 2 (tulis)
  int top = ksChipTop();
  if (y >= ksKeyBtnY() && y < ksKeyBtnY() + 30) { vibTap(); ksCreate(); needRedraw = true; return; }
  if (y >= top + 10 && y < top + 10 + 52) {
    int cw = ksChipW();
    for (int i = 0; i < 6; i++) {
      int cx = 8 + (i % 3) * (cw + 6), cy = top + 10 + (i / 3) * 26;
      if (x >= cx && x < cx + cw && y >= cy && y < cy + 22) { vibTap(); ksDur = i; needRedraw = true; return; }
    }
  }
  if (y >= 62 && y < top - 4) { kbTarget = &ksDraft; kbVisible = true; kbMode = KB_LOWER; needRedraw = true; }
}

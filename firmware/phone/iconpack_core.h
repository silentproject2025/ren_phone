// =====================================================================
// iconpack_core.h -- logika murni "Icon Pack" (tanpa Arduino; diuji di PC)   // ICONPACK_V1
// =====================================================================
// Isi: pembaca indeks katalog (iconpacks.json), validasi berkas .icp, pencari mask per simbol.
// UI + jaringan + LittleFS ada di theme_renphone.ino (tab "Icons") dan iconpack_renphone.ino.
//
// Format berkas .icp (dibuat tools/gen_iconpacks.py), semua byte:
//   0..3  "NYXI"        4  versi (1)      5  sisi mask (32 = NYX_IC_N)      6..7  jumlah ikon (little-endian)
//   lalu `jumlah` entri @ 513 byte:  [1 byte simbol: 0x21..0x7E = ikon app, 0x80..0xFE = ikon UI (lihat UIC_* di bawah)][512 byte mask alpha 4-bit 32x32, 2 piksel/byte, nibble tinggi dulu]
//   -> format mask SAMA dgn icons_data.h, jadi dipakai langsung oleh nyxIconDraw().
//
// Format indeks (rilis "iconpacks"):
//   { "v": 1, "packs": [ { "id": "tabler", "name": "Tabler", "license": "MIT", "style": "outline",
//       "icons": 52, "size": 26697, "sha256": "<64 hex>", "file": "tabler.icp" }, ... ] }
//
// Memakai pembaca JSON mini milik nyxstore_core.h (tanpa ArduinoJson).
// =====================================================================
#pragma once
#include "nyxstore_core.h"

#define ICP_VER          1
#define ICP_SIDE         32
#define ICP_MASK_BYTES   512
#define ICP_ENTRY_BYTES  513
#define ICP_HDR          8
#define ICP_MAX_COUNT    160   // UI_ICONS_V1: 96 -> 160 (ikon app + ikon UI)
#define ICP_MAX_FILE     (ICP_HDR + ICP_MAX_COUNT * ICP_ENTRY_BYTES)
#define ICP_MAX_PACKS    24   // ICONPACK_MORE2_V1: 12 -> 24 (susunan di PSRAM)
#define ICP_INDEX_MAX    (16u * 1024u)

// UI_ICONS_V1: ikon UI (status bar, Control Center, Pengaturan, kontrol musik, ...). Simbol 0x80..0xFE, TIDAK bentrok dgn ikon app (ASCII).
// Pack TANPA simbol ini -> bagian UI itu tetap memakai gambar vektor bawaan (per simbol, bukan per pack).
// tools/gen_iconpacks.py membaca daftar ini langsung dari berkas ini (regex "#define UIC_<NAMA> 0x<HH>") -> tambah baris di sini + di tabel generator.
#define UIC_WIFI_HI    0x80
#define UIC_WIFI_MID   0x81
#define UIC_WIFI_LO    0x82
#define UIC_WIFI_OFF   0x83
#define UIC_AIRPLANE   0x84
#define UIC_MOON       0x85
#define UIC_PALETTE    0x86
#define UIC_ROTATE     0x87
#define UIC_SHAKE      0x88
#define UIC_LOCK       0x89
#define UIC_BULB       0x8A
#define UIC_BELL       0x8B
#define UIC_BELL_OFF   0x8C
#define UIC_BT         0x8D
#define UIC_CAPTURE    0x8E
#define UIC_BATSAVE    0x8F
#define UIC_BAT_0      0x90
#define UIC_BAT_1      0x91
#define UIC_BAT_2      0x92
#define UIC_BAT_3      0x93
#define UIC_BAT_CHG    0x94
#define UIC_ROT_LOCK   0x95
#define UIC_NOTE       0x96
#define UIC_SEARCH     0x97
#define UIC_CLOSE      0x98
#define UIC_CHEV_L     0x99
#define UIC_PREV       0x9A
#define UIC_NEXT       0x9B
#define UIC_PLAY       0x9C
#define UIC_PAUSE      0x9D
#define UIC_SHUFFLE    0x9E
#define UIC_REPEAT     0x9F
#define UIC_REPEAT1    0xA0
#define UIC_HEART      0xA1
#define UIC_VOL_OFF    0xA2
#define UIC_VOL_LO     0xA3
#define UIC_VOL_HI     0xA4
#define UIC_SUN        0xA5
#define UIC_TEXT       0xA6
#define UIC_GLOBE      0xA7
#define UIC_GRID       0xA8
#define UIC_IMAGE      0xA9
#define UIC_BOLT       0xAA
#define UIC_CROSSHAIR  0xAB
#define UIC_TAP        0xAC
#define UIC_CLOUD_UP   0xAD
#define UIC_KEYBOARD   0xAE
#define UIC_ARROWS_UD  0xAF
#define UIC_CHART      0xB0
#define UIC_INFO       0xB1
#define UIC_TRASH      0xB2
#define UIC_CODE       0xB3
#define UIC_POWER      0xB4
#define UIC_CHECK      0xB5

namespace iconpack {

// simbol yg sah di berkas .icp: ASCII tercetak (ikon app) ATAU 0x80..0xFE (ikon UI)
inline bool symOk(uint8_t s) { return (s >= 0x21 && s < 0x7F) || (s >= 0x80 && s < 0xFF); }

struct Pack {
  char     id[24];
  char     name[24];
  char     lic[16];
  char     style[12];
  char     file[40];
  char     sha[65];
  uint32_t size;
  uint16_t icons;
};

// id pack = nama berkas di LittleFS (/iconpacks/<id>.icp) -> aturan SAMA dgn id app Nyx (a-z A-Z 0-9 _ -)
inline bool idOk(const char* id) { return nyxstore::idOk(id); }

// periksa isi berkas .icp utuh. *count diisi bila lolos.
inline bool validate(const uint8_t* b, size_t len, int* count) {
  if (!b || len < ICP_HDR) return false;
  if (b[0] != 'N' || b[1] != 'Y' || b[2] != 'X' || b[3] != 'I') return false;
  if (b[4] != ICP_VER || b[5] != ICP_SIDE) return false;
  int n = (int)b[6] | ((int)b[7] << 8);
  if (n <= 0 || n > ICP_MAX_COUNT) return false;
  if (len != (size_t)ICP_HDR + (size_t)n * ICP_ENTRY_BYTES) return false;
  for (int i = 0; i < n; i++) {                       // simbol harus ASCII tercetak & tak boleh ganda
    uint8_t s = b[ICP_HDR + (size_t)i * ICP_ENTRY_BYTES];
    if (!symOk(s)) return false;
    for (int j = 0; j < i; j++) if (b[ICP_HDR + (size_t)j * ICP_ENTRY_BYTES] == s) return false;
  }
  if (count) *count = n;
  return true;
}

// mask milik `sym` (512 byte) atau nullptr bila pack tak punya simbol itu (-> pemanggil jatuh ke Phosphor bawaan)
inline const uint8_t* find(const uint8_t* b, int count, char sym) {
  if (!b || count <= 0) return nullptr;
  for (int i = 0; i < count; i++) {
    const uint8_t* e = b + ICP_HDR + (size_t)i * ICP_ENTRY_BYTES;
    if ((char)e[0] == sym) return e + 1;
  }
  return nullptr;
}

// satu objek pack. false = JSON rusak (berhenti total); *valid = isi lolos validasi.
inline bool parsePack(nyxstore::Cur& c, Pack* p, bool* valid) {
  using namespace nyxstore;
  memset(p, 0, sizeof(*p));
  skipWs(c);
  if (c.p >= c.e || *c.p != '{') return false;
  c.p++; skipWs(c);
  if (c.p < c.e && *c.p == '}') { c.p++; *valid = false; return true; }
  uint32_t icons = 0;
  for (;;) {
    char key[24];
    if (!readStr(c, key, sizeof(key))) return false;
    skipWs(c); if (c.p >= c.e || *c.p != ':') return false; c.p++; skipWs(c);
    char tmp[96]; bool ok = true;
    if (!strcmp(key, "id"))           ok = readStr(c, tmp, sizeof(tmp)) && (copyStr(p->id, sizeof(p->id), tmp), true);
    else if (!strcmp(key, "name"))    ok = readStr(c, tmp, sizeof(tmp)) && (copyStr(p->name, sizeof(p->name), tmp), true);
    else if (!strcmp(key, "license")) ok = readStr(c, tmp, sizeof(tmp)) && (copyStr(p->lic, sizeof(p->lic), tmp), true);
    else if (!strcmp(key, "style"))   ok = readStr(c, tmp, sizeof(tmp)) && (copyStr(p->style, sizeof(p->style), tmp), true);
    else if (!strcmp(key, "file"))    ok = readStr(c, tmp, sizeof(tmp)) && (copyStr(p->file, sizeof(p->file), tmp), true);
    else if (!strcmp(key, "sha256"))  ok = readStr(c, tmp, sizeof(tmp)) && (copyStr(p->sha, sizeof(p->sha), tmp), true);
    else if (!strcmp(key, "size"))    ok = readUInt(c, &p->size);
    else if (!strcmp(key, "icons"))   ok = readUInt(c, &icons);
    else                              ok = skipValue(c);
    if (!ok) return false;
    skipWs(c);
    if (c.p < c.e && *c.p == ',') { c.p++; continue; }
    if (c.p < c.e && *c.p == '}') { c.p++; break; }
    return false;
  }
  p->icons = (uint16_t)(icons > ICP_MAX_COUNT ? ICP_MAX_COUNT : icons);
  if (!p->file[0]) snprintf(p->file, sizeof(p->file), "%s.icp", p->id);
  for (char* q = p->sha; *q; q++) if (*q >= 'A' && *q <= 'F') *q = (char)(*q - 'A' + 'a');
  *valid = idOk(p->id) && p->name[0] && shaOk(p->sha) && fileNameOk(p->file)
           && p->size >= ICP_HDR + ICP_ENTRY_BYTES && p->size <= ICP_MAX_FILE;
  return true;
}

// baca seluruh indeks -> jumlah pack VALID di out (<= maxN); *skipped = entri ditolak.
// -1 bila bukan indeks yang masuk akal.
inline int parseIndex(const char* json, size_t len, Pack* out, int maxN, int* skipped) {
  using namespace nyxstore;
  if (skipped) *skipped = 0;
  Cur c = { json, json + len };
  skipWs(c);
  if (c.p >= c.e || *c.p != '{') return -1;
  c.p++;
  bool found = false; int n = 0;
  for (;;) {
    char key[24];
    skipWs(c);
    if (c.p < c.e && *c.p == '}') break;
    if (!readStr(c, key, sizeof(key))) return found ? n : -1;
    skipWs(c); if (c.p >= c.e || *c.p != ':') return found ? n : -1; c.p++; skipWs(c);
    if (!strcmp(key, "packs")) {
      if (c.p >= c.e || *c.p != '[') return -1;
      c.p++; found = true; skipWs(c);
      if (c.p < c.e && *c.p == ']') { c.p++; }
      else for (;;) {
        Pack tmp; bool valid = false;
        if (!parsePack(c, &tmp, &valid)) return n;               // rusak di tengah: pakai yg sudah terbaca
        if (valid && n < maxN) {
          bool dup = false;
          for (int i = 0; i < n; i++) if (!strcmp(out[i].id, tmp.id)) dup = true;
          if (!dup) out[n++] = tmp; else if (skipped) (*skipped)++;
        } else if (skipped) (*skipped)++;
        skipWs(c);
        if (c.p < c.e && *c.p == ',') { c.p++; continue; }
        if (c.p < c.e && *c.p == ']') { c.p++; break; }
        return n;
      }
    } else if (!skipValue(c)) return found ? n : -1;
    skipWs(c);
    if (c.p < c.e && *c.p == ',') { c.p++; continue; }
    break;
  }
  return found ? n : -1;
}

}  // namespace iconpack

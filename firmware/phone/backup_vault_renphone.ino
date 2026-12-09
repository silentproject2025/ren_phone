// =====================================================================
// backup_vault_renphone.ino -- VAULT: simpan data app (Kapsul Waktu, Hari Bangkit) di database Supabase-mu.   // VAULT_V1
//
// Nama file sengaja "backup_v..." supaya dikompilasi SETELAH backup_sync_renphone.ino ("backup_s...") dan SEBELUM kapsul_/bangkit_:
// bsKeys / bsRpc / bkAlloc / bkZero di sana dipakai di sini. Skema + keamanan: supabase/vault.sql (jalankan setelah backup.sql).
//
//   * Identitas, token, dan kunci enkripsi = yang SAMA dengan Backup cloud (kode perangkat + rahasia chip). Isi dienkripsi DI PERANGKAT
//     (NYXE1: AES-256-CTR + HMAC); server dan admin database hanya melihat data acak. Kunci tidak pernah dikirim.
//   * Satu slot per app:  0 = "capsule" (Kapsul Waktu)   1 = "streak" (Hari Bangkit).
//   * Operasi jalan di task sendiri. App memanggil vaultStart(), lalu mengambil hasilnya lewat vaultTake() tiap putaran loop.
//   * Mati bila RP_REG_URL kosong (devreg_conf.h). Tidak jalan bersamaan dengan Backup cloud (RAM internal untuk TLS terbatas).
// ATURAN PROYEK: fungsi publik hanya bertipe primitif (bug prototype arduino-cli).
// =====================================================================
#define VT_SLOTS      2
#define VT_OP_PUT     1
#define VT_OP_GET     2
#define VT_PLAIN_MAX  (40 * 1024)          // isi terbesar satu slot (sebelum enkripsi)
#define VT_RESP_MAX   100000               // balasan get_vault terbesar yang diterima
// kode hasil
#define VT_OK         0
#define VT_NONE       1                    // get: belum ada data di database
#define VT_NET        2                    // gagal tersambung / server error
#define VT_DENIED     3                    // kode perangkat dipakai pemilik lain
#define VT_CRYPTO     4                    // data rusak / bukan milik perangkat ini
#define VT_MEM        5                    // RAM kurang
#define VT_WAIT       6                    // terlalu cepat (too_soon)
#define VT_OFF        7                    // fitur cloud dimatikan di firmware
#define VT_UNREG      8                    // perangkat belum terdaftar (devreg)

static const char* const VT_SLOT_NAME[VT_SLOTS] = { "capsule", "streak" };
static volatile bool vtBusy = false, vtReady = false;
static uint8_t  vtOp = 0, vtSlot = 0;
static uint8_t* vtJob = nullptr;           // PUT: isi (PSRAM, dibebaskan task)
static size_t   vtJobLen = 0;
static volatile int vtResCode = 0;
static uint8_t  vtResOp = 0, vtResSlot = 0;
static uint8_t* vtResBuf = nullptr;        // GET: isi yang sudah didekripsi (PSRAM, dibebaskan lewat vaultResFree)
static size_t   vtResLen = 0;

static void vtFinish(int code, uint8_t* resBuf, size_t resLen) {
  vtResBuf = resBuf; vtResLen = resLen;
  vtResOp = vtOp; vtResSlot = vtSlot; vtResCode = code;
  vtReady = true; vtBusy = false;
}

static void vtTask(void*) {
  BkCloudKeys k; memset(&k, 0, sizeof(k));
  char* resp = NULL; size_t rn = 0;
  uint8_t* out = nullptr; size_t outLen = 0;
  int result = VT_NET;
  if (!bsKeys(k.token, k.enc)) { result = VT_CRYPTO; goto fin; }
  {
    const char* id = devRegId();
    const char* slot = VT_SLOT_NAME[vtSlot];
    if (vtOp == VT_OP_PUT) {
      size_t plen = 14 + vtJobLen;
      uint8_t* plain = bkAlloc(plen);
      size_t ecap = plen + BK_ENC_OVERHEAD + 16;
      uint8_t* eb = plain ? bkAlloc(ecap) : nullptr;
      if (!plain || !eb) { if (plain) free(plain); result = VT_MEM; goto fin; }
      memset(plain, 0, 14); memcpy(plain, "NYXB1\0", 6); plain[7] = 1;             // header file: sihir NYXB1 + versi 1
      { time_t t = time(nullptr); uint32_t e = t > 1600000000 ? (uint32_t)t : 0; memcpy(plain + 8, &e, 4); }
      memcpy(plain + 14, vtJob, vtJobLen);
      uint8_t rnd[32]; for (int i = 0; i < 32; i += 4) { uint32_t r = esp_random(); memcpy(rnd + i, &r, 4); }
      size_t el = bkEncrypt(plain, plen, k.enc, 32, rnd, rnd + 16, 1, eb, ecap);   // kunci enc = 256 bit acak -> 1 putaran PBKDF2 cukup
      bkZero(plain, plen); free(plain); bkZero(rnd, sizeof(rnd));
      if (!el) { free(eb); result = VT_CRYPTO; goto fin; }
      size_t bcap = 192 + bkB64Len(el) + 1;
      char* body = (char*)bkAlloc(bcap);
      if (!body) { free(eb); result = VT_MEM; goto fin; }
      int p = snprintf(body, bcap, "{\"p_device_id\":\"%.16s\",\"p_token\":\"%.64s\",\"p_slot\":\"%s\",\"p_data\":\"", id, k.token, slot);
      size_t e64 = bkB64Enc(eb, el, body + p, bcap - (size_t)p - 3);
      bkZero(eb, el); free(eb);
      if (!e64) { bkZero(body, bcap); free(body); result = VT_MEM; goto fin; }
      p += (int)e64; body[p++] = '"'; body[p++] = '}'; body[p] = 0;
      int code = bsRpc("put_vault", body, (size_t)p, &resp, &rn, 64);
      bkZero(body, bcap); free(body);
      char st[16] = "";
      if (code >= 200 && code < 300 && resp) bkCloudPlainStr(resp, rn, st, sizeof(st));
      if      (!strcmp(st, "ok"))             result = VT_OK;
      else if (!strcmp(st, "too_soon"))       result = VT_WAIT;
      else if (!strcmp(st, "denied"))         result = VT_DENIED;
      else if (!strcmp(st, "unknown_device")) result = VT_UNREG;
      else                                    result = VT_NET;                    // termasuk invalid / too_big / full / kode HTTP buruk
    } else {
      char ab[256]; int al = snprintf(ab, sizeof(ab), "{\"p_device_id\":\"%.16s\",\"p_token\":\"%.64s\",\"p_slot\":\"%s\"}", id, k.token, slot);
      int code = bsRpc("get_vault", ab, (size_t)al, &resp, &rn, VT_RESP_MAX);
      const char *v; size_t vl;
      if (code < 200 || code >= 300 || !resp) { result = VT_NET; goto fin; }
      if (!bkCloudJsonStr(resp, rn, "status", &v, &vl) || !bkCloudJsonEq(v, vl, "ok")) { result = VT_NONE; goto fin; }
      if (!bkCloudJsonStr(resp, rn, "data", &v, &vl)) { result = VT_NET; goto fin; }
      uint8_t* raw = bkAlloc(vl); uint8_t* pb = bkAlloc(vl);
      if (!raw || !pb) { if (raw) free(raw); if (pb) free(pb); result = VT_MEM; goto fin; }
      long n = bkB64Dec(v, vl, raw, vl);
      size_t pl = 0; int dr = (n > 0) ? bkDecrypt(raw, (size_t)n, k.enc, 32, pb, vl, &pl) : BK_DEC_FORMAT;
      bkZero(raw, vl); free(raw);
      if (dr != BK_DEC_OK || pl <= 14) { bkZero(pb, vl); free(pb); result = VT_CRYPTO; goto fin; }
      out = bkAlloc(pl - 14 + 1);
      if (!out) { bkZero(pb, vl); free(pb); result = VT_MEM; goto fin; }
      memcpy(out, pb + 14, pl - 14); out[pl - 14] = 0; outLen = pl - 14;
      bkZero(pb, vl); free(pb);
      result = VT_OK;
    }
  }
fin:
  if (vtJob) { bkZero(vtJob, vtJobLen); free(vtJob); vtJob = nullptr; vtJobLen = 0; }
  if (resp) { bkZero(resp, rn); free(resp); }
  bkZero(&k, sizeof(k));
  vtFinish(result, out, outLen);
  vTaskDelete(NULL);
}

// ---------------------------------------------------------------------
// API untuk app. Hanya tipe primitif.
// ---------------------------------------------------------------------
bool vaultBusy() { return vtBusy || bkCloudBusy(); }

// op = VT_OP_PUT (data/n = isi slot, disalin) | VT_OP_GET (data/n diabaikan). false = tidak dimulai (alasan di vaultWhyNot()).
// Tidak dimulai tidak menghasilkan hasil di vaultTake(); coba lagi nanti.
static uint8_t vtWhy = 0;   // 0 ok | 1 sibuk | 2 WiFi | 3 dimatikan | 4 RAM | 5 parameter
bool vaultStart(int op, int slot, const uint8_t* data, size_t n) {
  vtWhy = 0;
  if (slot < 0 || slot >= VT_SLOTS || (op != VT_OP_PUT && op != VT_OP_GET)) { vtWhy = 5; return false; }
  if (sizeof(RP_REG_URL) <= 1) { vtWhy = 3; return false; }
  if (vtBusy || vtReady || bkCloudBusy()) { vtWhy = 1; return false; }
  if (WiFi.status() != WL_CONNECTED) { vtWhy = 2; return false; }
  if (op == VT_OP_PUT && (!data || n < 5 || n > VT_PLAIN_MAX)) { vtWhy = 5; return false; }
  if (!smEnsureContig(BS_MIN_INT_BLOCK)) { vtWhy = 4; return false; }
  if (op == VT_OP_PUT) {
    uint8_t* b = bkAlloc(n);
    if (!b) { vtWhy = 4; return false; }
    memcpy(b, data, n); vtJob = b; vtJobLen = n;
  }
  vtOp = (uint8_t)op; vtSlot = (uint8_t)slot; vtBusy = true;
  if (xTaskCreatePinnedToCore(vtTask, "vault", 12288, NULL, 1, NULL, 0) != pdPASS) {
    vtBusy = false; vtWhy = 4;
    if (vtJob) { free(vtJob); vtJob = nullptr; vtJobLen = 0; }
    return false;
  }
  return true;
}
int vaultWhyNot() { return (int)vtWhy; }

// Ambil hasil yang belum dibaca KALAU milik slot ini (sekali pakai). Isi GET diambil dengan vaultResData() lalu dibebaskan vaultResFree().
bool vaultTake(int slot, int* op, int* code) {
  if (!vtReady || vtBusy || vtResSlot != (uint8_t)slot) return false;
  *op = (int)vtResOp; *code = (int)vtResCode; vtReady = false;
  return true;
}
const uint8_t* vaultResData(size_t* n) { *n = vtResLen; return vtResBuf; }
void vaultResFree() { if (vtResBuf) { bkZero(vtResBuf, vtResLen + 1); free(vtResBuf); } vtResBuf = nullptr; vtResLen = 0; }
// Teks status singkat utk satu kode hasil (utk baris status di UI)
const char* vaultMsg(int code) {
  switch (code) {
    case VT_OK:     return RPTR("Tersimpan di cloud");
    case VT_NONE:   return RPTR("Belum ada data di cloud");
    case VT_DENIED: return RPTR("Kode ini sudah diklaim perangkat lain");
    case VT_CRYPTO: return RPTR("Data cloud rusak / bukan milik perangkat ini");
    case VT_MEM:    return RPTR("RAM kurang, coba lagi nanti");
    case VT_WAIT:   return RPTR("Terlalu cepat, mencoba lagi...");
    case VT_OFF:    return RPTR("Cloud dimatikan di firmware");
    case VT_UNREG:  return RPTR("Perangkat belum terdaftar, coba lagi nanti");
    default:        return RPTR("Cloud tidak tersambung");
  }
}

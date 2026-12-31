// MC_SYNC_V1 -- progres Minecraft otomatis ke Supabase (supabase/mc_saves.sql).
// Unggah: sekali sesudah WiFi tersambung, lalu tiap 20 detik sesudah keluar dari game (hanya kalau isi berubah).
// Pulihkan: hanya kalau file dunia TIDAK ada di perangkat (tidak pernah menimpa dunia lokal).
#include "mc_rle.h"
#include <mbedtls/sha256.h>
#include <Preferences.h>

bool smEnsureContig(uint32_t need);   // sysmem_renphone.ino

#define MCS_MAX 1000000
#define MCS_SLOT10 1
#define MCS_PACK 440000

static volatile bool mcsBusy = false, mcsRetry = false, mcsRestored = false;

static void mcsPath(int slot, char* out, size_t n){
  if(slot == 0) strlcpy(out, "/mcworld.dat", n);
  else if(slot > 10) snprintf(out, n, "/mcworld_%d.dat", slot - 10);
  else snprintf(out, n, "/.savegame/mcworld3_%d.dat", slot);
}
static fs::FS* mcsFs(){
  if(sdReady) return &SD_MMC;
#if !RP_LFX_LINK
  if(ffatReady) return &FFat;
#endif
  return nullptr;
}

static void mcsUpload(fs::FS* fs, int slot, const char* path, const char* token){
  File f = fs->open(path, "r");
  if(!f) return;
  size_t n = f.size();
  if(!n || n > MCS_MAX){ f.close(); return; }
  uint8_t* raw = bkAlloc(n); uint8_t* pack = bkAlloc(MCS_PACK);
  char* body = nullptr; char* resp = nullptr; size_t rn = 0;
  bool ok = raw && pack && f.read(raw, n) == n;
  f.close();
  if(ok){
    uint8_t sum[32]; mbedtls_sha256(raw, n, sum, 0);
    char key[8]; snprintf(key, sizeof key, "h%d", slot);
    uint8_t old[32] = {0};
    Preferences p;
    if(p.begin("mcsync", true)){ p.getBytes(key, old, 32); p.end(); }
    if(memcmp(sum, old, 32)){
      size_t pn = mcRleEnc(raw, n, pack, MCS_PACK);
      size_t cap = bkB64Len(pn) + 256;
      body = pn ? (char*)bkAlloc(cap) : nullptr;
      if(body){
        int h = snprintf(body, cap, "{\"p_device_id\":\"%s\",\"p_token\":\"%s\",\"p_slot\":%d,\"p_raw\":%u,\"p_data\":\"",
                         devRegId(), token, slot, (unsigned)n);
        size_t e = bkB64Enc(pack, pn, body + h, cap - h - 3);
        memcpy(body + h + e, "\"}", 3);
        int code = bsRpc("put_mc_save", body, h + e + 2, &resp, &rn, 64);
        char st[16] = "";
        if(code >= 200 && code < 300 && resp) bkCloudPlainStr(resp, rn, st, sizeof st);
        if(!strcmp(st, "ok")){ if(p.begin("mcsync", false)){ p.putBytes(key, sum, 32); p.end(); } }
        else mcsRetry = true;
        Serial.printf("[mcsync] slot %d naik %u -> %u byte: %s\n", slot, (unsigned)n, (unsigned)pn, st);
      } else Serial.printf("[mcsync] slot %d terlalu besar / memori kurang\n", slot);
    }
  }
  free(raw); free(pack); free(body); free(resp);
}

static void mcsRestore(fs::FS* fs, int slot, const char* path, const char* token){
  // Tanya server hanya kalau file lokal hilang DAN (pernah diunggah, atau belum pernah dicek -- mis. flash dihapus)
  char kh[8], kn[8]; snprintf(kh, sizeof kh, "h%d", slot); snprintf(kn, sizeof kn, "n%d", slot);
  Preferences p;
  if(p.begin("mcsync", true)){
    const bool skip = !p.isKey(kh) && p.isKey(kn);
    p.end();
    if(skip) return;
  }
  char body[200];
  int bl = snprintf(body, sizeof body, "{\"p_device_id\":\"%s\",\"p_token\":\"%s\",\"p_slot\":%d}", devRegId(), token, slot);
  char* resp = nullptr; size_t rn = 0;
  int code = bsRpc("get_mc_save", body, bl, &resp, &rn, 601000);
  const char* v; size_t vl;
  if(code < 200 || code >= 300 || !resp){ mcsRetry = true; free(resp); return; }
  if(bkCloudJsonStr(resp, rn, "status", &v, &vl) && bkCloudJsonEq(v, vl, "none")){
    if(p.begin("mcsync", false)){ p.putUChar(kn, 1); p.end(); }
  }
  if(bkCloudJsonStr(resp, rn, "data", &v, &vl)){
    long want = bkCloudJsonInt(resp, rn, "raw");
    uint8_t* pack = bkAlloc(vl); uint8_t* raw = (want > 0 && want <= MCS_MAX) ? bkAlloc(want) : nullptr;
    if(pack && raw){
      long pn = bkB64Dec(v, vl, pack, vl);
      if(pn > 0 && mcRleDec(pack, pn, raw, want) == (size_t)want){
        if(slot >= 1 && slot <= 10) fs->mkdir("/.savegame");
        String tmp = String(path) + ".cloud";
        File o = fs->open(tmp, "w");
        bool ok = o && o.write(raw, want) == (size_t)want;
        if(o) o.close();
        if(ok && !fs->exists(path) && fs->rename(tmp, path)) mcsRestored = true;
        else fs->remove(tmp);
      }
    }
    free(pack); free(raw);
  }
  free(resp);
}

static void mcsTask(void*){
  char token[65]; uint8_t enc[32];
  fs::FS* fs = mcsFs();
  if(fs && bsKeys(token, enc)){
#if RP_LFX_LINK
    const int count = 10;
#else
    const int count = 10;
#endif
    if(bkCloudMode()) Serial.println("[mcsync] PERINGATAN: kunci cadangan NVS, erase flash = dunia di cloud tidak bisa dibuka");
    for(int i = 1; i <= count; i++){
#if RP_LFX_LINK
      const int s = i;
#else
      const int s = i == 1 ? 0 : 10 + i;
#endif
      char path[40]; mcsPath(s, path, sizeof path);
#if RP_LFX_LINK
      if(!lfxSD.ping()){ mcsRetry = true; break; }   // link putus bukan berarti file hilang
#endif
      if(fs->exists(path)) mcsUpload(fs, s, path, token);
      else mcsRestore(fs, s, path, token);
    }
  } else mcsRetry = true;
  memset(token, 0, sizeof token); memset(enc, 0, sizeof enc);
  mcsBusy = false;
  vTaskDelete(NULL);
}

void mcSyncTick(){
  static bool wasPlaying = false, pending = true;
  static uint32_t due = 30000;
  if(mcsRestored){ mcsRestored = false; showToast(RPTR("Dunia Minecraft dipulihkan")); }
#if RP_LFX_LINK
  const bool playing = curScreen() == SCR_DOOM && emuSys == 4;
#else
  const bool playing = curScreen() == SCR_MC && mclPlaying;
#endif
  if(mclMp && mclActive()) return;   // MC_MP_V1: jangan rebutan RAM dengan main bareng
  if(playing){ wasPlaying = true; return; }
  if(wasPlaying){ wasPlaying = false; pending = true; due = millis() + 20000; }
  if(mcsRetry && !mcsBusy){ mcsRetry = false; pending = true; due = millis() + 60000; }
  if(!pending || mcsBusy || (int32_t)(millis() - due) < 0) return;
  if(curScreen() == SCR_DOOM || curScreen() == SCR_NES) return;
  if(!wifiConnected || WiFi.status() != WL_CONNECTED || bkCloudBusy() || !mcsFs()) return;
  if(!smEnsureContig(BS_MIN_INT_BLOCK)){ due = millis() + 60000; return; }
  pending = false; mcsBusy = true;
  if(!rpBgBoleh(12288) || xTaskCreate(mcsTask, "mcsync", 12288, NULL, 1, NULL) != pdPASS){ mcsBusy = false; pending = true; due = millis() + 60000; }
}

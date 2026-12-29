// =====================================================================
// mcmp_renphone.ino -- MC_MP_V1: Minecraft main bareng lintas board (dunia V2, jalan di ESP32-S3).
// Room 4 angka -> seed sama di semua board. Yang dikirim hanya posisi pemain dan blok yang diubah.
// Broker = broker Chat, diambil otomatis dari Supabase (brokercfg). Topik renphone/chat/mc/<room>/<id>.
// Task jaringan TIDAK menyentuh flash/NVS (stack di PSRAM); NVS & file hanya dari loop utama.
// =====================================================================
#include <PubSubClient.h>
#include <WiFiClientSecure.h>

#define MP_PEERS   3
#define MP_LOG     4000
#define MP_PER_MSG 40

static uint32_t *mpIdx = nullptr, *mpStamp = nullptr;     // log blok yang diubah (maks MP_LOG)
static uint8_t  *mpBlk = nullptr, *mpShadow = nullptr, *mpDirty = nullptr;
static int       mpN = 0;
static uint32_t  mpClock = 0;
static SemaphoreHandle_t mpMux = nullptr;                 // melindungi log, peers, posisi sendiri
static struct { char id[17]; float x, y, z, yaw; uint32_t seen; bool fresh;
                float sx, sy, sz, syaw, walk, phase; bool init; } mpPeer[MP_PEERS] EXT_RAM_BSS_ATTR;   // MC_MP_AVATAR_V2: s* = posisi yang digambar (dihaluskan)
static float mpMe[4];
static volatile bool mpSaveDirty = false;        // MC_MP_SAVE_V2: simpan hanya bila log berubah
static volatile bool mpOn = false, mpLinked = false, mpResend = false, mpHaveMe = false;
static char mpHost[96] EXT_RAM_BSS_ATTR, mpUser[48] EXT_RAM_BSS_ATTR, mpPass[64] EXT_RAM_BSS_ATTR, mpRoom[5] = "0001";
static TaskHandle_t mpTask = nullptr;
static StaticTask_t* mpTCB = nullptr;
static StackType_t* mpStack = nullptr;
static bool mpFetching = false, mpPanelOpen = false;

// ---------------------------------------------------------------- log blok
static int mpFind(uint32_t idx){ for(int i = 0; i < mpN; i++) if(mpIdx[i] == idx) return i; return -1; }
static void mpPut(uint32_t idx, uint8_t blk, uint32_t stamp, bool dirty){     // pemanggil memegang mpMux
  int i = mpFind(idx);
  if(i < 0){ if(mpN >= MP_LOG) return; i = mpN++; mpIdx[i] = idx; }
  else if(stamp < mpStamp[i] || (stamp == mpStamp[i] && blk <= mpBlk[i])) return;
  mpBlk[i] = blk; mpStamp[i] = stamp; mpDirty[i] = dirty ? 1 : 2; mpSaveDirty = true;           // 2 = dari teman, belum diterapkan
}

// ---------------------------------------------------------------- jaringan
static void mpOnMsg(char* topic, uint8_t* d, unsigned int len){
  const char* id = strrchr(topic, '/');
  if(!id || !len || !strcmp(id + 1, devRegId())) return;
  id++;
  xSemaphoreTake(mpMux, portMAX_DELAY);
  int slot = -1, empty = -1;
  for(int i = 0; i < MP_PEERS; i++){
    if(!strncmp(mpPeer[i].id, id, 16)) slot = i;
    else if(!mpPeer[i].id[0] || millis() - mpPeer[i].seen > 5000) empty = i;
  }
  if(slot < 0 && empty >= 0 && d[0] != 'B'){
    slot = empty; strlcpy(mpPeer[slot].id, id, 17); mpPeer[slot].fresh = false; mpPeer[slot].init = false; mpPeer[slot].seen = millis();
    mpResend = true;                                   // teman baru: kirim semua perubahan kita
  }
  if(slot >= 0){
    if(d[0] == 'P' && len == 17){ float v[4]; memcpy(v, d + 1, 16);
      if(isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]) && isfinite(v[3])){
        mpPeer[slot].x = v[0]; mpPeer[slot].y = v[1]; mpPeer[slot].z = v[2]; mpPeer[slot].yaw = v[3];
        mpPeer[slot].seen = millis(); mpPeer[slot].fresh = true; } }
    else if(d[0] == 'H') mpResend = true;
    else if(d[0] == 'B'){ mpPeer[slot].id[0] = 0; mpPeer[slot].fresh = false; }
    else if(d[0] == 'E'){
      for(unsigned o = 1; o + 9 <= len; o += 9){
        uint32_t idx, st; memcpy(&idx, d + o, 4); memcpy(&st, d + o + 5, 4);
        const uint8_t b = d[o + 4];
        if(idx >= (uint32_t)MC_W * MC_D * MC_H || b > B_SANDSTONE) continue;
        if(st > mpClock) mpClock = st;
        mpPut(idx, b, st, false);
      }
    }
  }
  xSemaphoreGive(mpMux);
}

static void mpTaskFn(void*){
  for(;;){
    if(!mpOn || !wifiConnected){ mpLinked = false; vTaskDelay(pdMS_TO_TICKS(200)); continue; }
    {
      WiFiClientSecure net; net.setInsecure();
      PubSubClient mqtt(net);
      mqtt.setServer(mpHost, 8883); mqtt.setBufferSize(MP_PER_MSG * 9 + 160); mqtt.setCallback(mpOnMsg);
      char pub[64], sub[48], cid[32];
      snprintf(pub, sizeof pub, "renphone/chat/mc/%s/%s", mpRoom, devRegId());
      snprintf(sub, sizeof sub, "renphone/chat/mc/%s/+", mpRoom);
      snprintf(cid, sizeof cid, "mc-%s", devRegId());
      const uint8_t bye = 'B', hi = 'H';
      if(mqtt.connect(cid, mpUser, mpPass, pub, 0, false, "B") && mqtt.subscribe(sub, 1)){
        mpLinked = true; mqtt.publish(pub, &hi, 1); mpResend = true;
        uint32_t tPos = 0; int rs = -1;
        static uint8_t msg[1 + MP_PER_MSG * 9] EXT_RAM_BSS_ATTR;
        while(mpOn && mqtt.loop()){
          if(mpHaveMe && millis() - tPos >= 150){
            tPos = millis(); msg[0] = 'P';
            xSemaphoreTake(mpMux, portMAX_DELAY); memcpy(msg + 1, mpMe, 16); xSemaphoreGive(mpMux);
            mqtt.publish(pub, msg, 17);
          }
          if(mpResend){ mpResend = false; rs = 0; }
          int n = 0; msg[0] = 'E';
          xSemaphoreTake(mpMux, portMAX_DELAY);
          for(int i = 0; i < mpN && n < MP_PER_MSG; i++){        // perubahan baru milik sendiri
            if(mpDirty[i] != 1) continue;
            uint8_t* e = msg + 1 + n * 9; memcpy(e, &mpIdx[i], 4); e[4] = mpBlk[i]; memcpy(e + 5, &mpStamp[i], 4);
            mpDirty[i] = 0; n++;
          }
          while(rs >= 0 && n < MP_PER_MSG){                       // kirim ulang seluruh log untuk teman baru
            if(rs >= mpN){ rs = -1; break; }
            uint8_t* e = msg + 1 + n * 9; memcpy(e, &mpIdx[rs], 4); e[4] = mpBlk[rs]; memcpy(e + 5, &mpStamp[rs], 4);
            rs++; n++;
          }
          xSemaphoreGive(mpMux);
          if(n) mqtt.publish(pub, msg, 1 + n * 9);
          vTaskDelay(pdMS_TO_TICKS(20));
        }
        if(mqtt.connected()){ mqtt.publish(pub, &bye, 1); mqtt.disconnect(); }
      }
      mpLinked = false;
    }
    for(int i = 0; i < 15 && mpOn; i++) vTaskDelay(pdMS_TO_TICKS(200));
  }
}

// ---------------------------------------------------------------- broker (dipanggil dari loop utama)
static void mpParseHost(const String& in){
  String h = in; int i = h.indexOf("://"); if(i >= 0) h = h.substring(i + 3);
  i = h.indexOf('/'); if(i >= 0) h = h.substring(0, i);
  i = h.indexOf(':'); if(i >= 0) h = h.substring(0, i);
  strlcpy(mpHost, h.c_str(), sizeof mpHost);
}
void mpPanelShow(){
  mpPanelOpen = true;
  Preferences p;
  if(p.begin("mcmp", true)){
    String r = p.getString("room", "0001"); strlcpy(mpRoom, r.c_str(), sizeof mpRoom);
    mpParseHost(p.getString("h", ""));
    strlcpy(mpUser, p.getString("u", "").c_str(), sizeof mpUser);
    strlcpy(mpPass, p.getString("w", "").c_str(), sizeof mpPass);
    p.end();
  }
  if(wifiConnected) mpFetching = bcRequest(0);        // 0 = broker Chat; hasil diambil di mpPanelPoll
  needRedraw = true;
}
static void mpPanelPoll(){
  if(!mpFetching) return;
  const uint8_t st = bcState(0);
  if(st == 1) return;                                  // BC_BUSY
  String h, u, w;
  if(st == 2 && bcTake(0, h, u, w)){
    mpParseHost(h); strlcpy(mpUser, u.c_str(), sizeof mpUser); strlcpy(mpPass, w.c_str(), sizeof mpPass);
    Preferences p; if(p.begin("mcmp", false)){ p.putString("h", h); p.putString("u", u); p.putString("w", w); p.end(); }
  } else bcAck(0);
  mpFetching = false; needRedraw = true;
}
bool mpPanel(){ return mpPanelOpen; }
void mpPanelHide(){ mpPanelOpen = false; needRedraw = true; }
uint32_t mpSeed(){ uint32_t h = 2166136261u; for(const char* c = mpRoom; *c; c++) h = (h ^ (uint8_t)*c) * 16777619u; return (h & 0xFFFFu) | 1u; }

// ---------------------------------------------------------------- mulai / selesai
static void mpFreeAll(){
  free(mpIdx); free(mpStamp); free(mpBlk); free(mpDirty); free(mpShadow);
  mpIdx = mpStamp = nullptr; mpBlk = mpDirty = mpShadow = nullptr; mpN = 0;
}
static fs::FS* mpFs(){ if(sdReady) return &SD_MMC; if(ffatReady) return &FFat; return nullptr; }
void mpSave(){
  fs::FS* f = mpFs(); if(!f || !mpShadow || !mpMux) return;
  if(!mpSaveDirty) return;
  // salin log ke RAM dulu (mutex hanya sebentar), baru tulis ke flash/SD tanpa memegang mutex
  const int n = mpN > MP_LOG ? MP_LOG : mpN;
  uint8_t* buf = (uint8_t*)ps_malloc((size_t)n * 9 + 9);
  if(!buf) return;
  xSemaphoreTake(mpMux, portMAX_DELAY);
  const int cnt = n < mpN ? n : mpN;
  for(int i = 0; i < cnt; i++){ uint8_t* e = buf + i * 9; memcpy(e, &mpIdx[i], 4); e[4] = mpBlk[i]; memcpy(e + 5, &mpStamp[i], 4); }
  xSemaphoreGive(mpMux);
  wakeYieldMic(4000);                                   // task wake word (stack PSRAM) berhenti membaca I2S selama flash menulis
  char path[24], tmp[28]; snprintf(path, sizeof path, "/mcmp_%s.dat", mpRoom); snprintf(tmp, sizeof tmp, "%s.tmp", path);
  f->remove(tmp);
  File o = f->open(tmp, "w");
  bool ok = false;
  if(o){
    ok = true;
    for(int off = 0; off < cnt * 9 && ok; off += 1800){     // potongan 1800 byte: tiap tulis pendek, loop & task lain sempat jalan
      const int c = min(1800, cnt * 9 - off);
      ok = o.write(buf + off, c) == (size_t)c;
      delay(1);
    }
    o.close();
  }
  if(ok){ if(!f->rename(tmp, path)){ f->remove(path); f->rename(tmp, path); } mpSaveDirty = false; }   // SAFEWRITE_V1 else f->remove(tmp);
  free(buf);
  wakeResumeMic();
}
bool mpBegin(){
  if(!wifiConnected){ showToast(RPTR("WiFi belum terhubung")); return false; }
  if(!mpHost[0]){ showToast(mpFetching ? RPTR("Sedang mengambil broker...") : RPTR("Broker belum tersedia")); return false; }
  if(!mpMux) mpMux = xSemaphoreCreateMutex();
  mpFreeAll();
  mpIdx = (uint32_t*)ps_malloc(MP_LOG * 4); mpStamp = (uint32_t*)ps_malloc(MP_LOG * 4);
  mpBlk = (uint8_t*)ps_malloc(MP_LOG); mpDirty = (uint8_t*)ps_malloc(MP_LOG);
  mpShadow = (uint8_t*)ps_malloc((size_t)MC_W * MC_D * MC_H);
  if(!mpMux || !mpIdx || !mpStamp || !mpBlk || !mpDirty || !mpShadow){ mpFreeAll(); showToast(RPTR("Memori tidak cukup")); return false; }
  memset(mpPeer, 0, sizeof mpPeer); mpClock = 0; mpHaveMe = false;
  Preferences p; if(p.begin("mcmp", false)){ p.putString("room", mpRoom); p.end(); }
  return true;
}
// dipanggil sesudah dunia dibuat dari mpSeed()
void mpStart(){
  memcpy(mpShadow, mclW->b, sizeof mclW->b);
  fs::FS* f = mpFs();
  char path[24]; snprintf(path, sizeof path, "/mcmp_%s.dat", mpRoom);
  if(f && f->exists(path)){
    File in = f->open(path, "r"); uint8_t e[9];
    while(in && in.read(e, 9) == 9){
      uint32_t idx, st; memcpy(&idx, e, 4); memcpy(&st, e + 5, 4);
      if(idx < (uint32_t)sizeof mclW->b && e[4] <= B_SANDSTONE){ if(st > mpClock) mpClock = st; mpPut(idx, e[4], st, false); }
    }
    in.close();
    mpSaveDirty = false;
  }
  mpOn = true;
  if(!mpTask && createTaskPsramStack(mpTaskFn, "mcmp", 16384, NULL, &mpStack, &mpTCB, &mpTask, 0) != pdPASS){ mpTask = nullptr; showToast(RPTR("Gagal memulai jaringan")); }
}
void mpStop(){
  if(!mpOn && !mpShadow) return;
  mpSave();
  mpOn = false;
  for(int i = 0; i < 150 && mpLinked; i++) delay(20);   // tunggu task selesai membaca log
  if(!mpLinked) mpFreeAll();
}

// ---------------------------------------------------------------- tiap frame
// edited = pemain sedang menghancurkan / menaruh
void mpFrame(bool edited){
  if(!mpShadow) return;
  xSemaphoreTake(mpMux, portMAX_DELAY);
  mpMe[0] = mclP.x; mpMe[1] = mclP.y; mpMe[2] = mclP.z; mpMe[3] = mclP.yaw; mpHaveMe = true;
  if(edited && memcmp(mpShadow, mclW->b, sizeof mclW->b)){
    for(uint32_t i = 0; i < sizeof mclW->b; i++) if(mpShadow[i] != mclW->b[i]){
      mpShadow[i] = mclW->b[i]; mpPut(i, mclW->b[i], ++mpClock, true);
    }
  }
  for(int i = 0; i < mpN; i++) if(mpDirty[i] == 2){ mclW->b[mpIdx[i]] = mpShadow[mpIdx[i]] = mpBlk[i]; mpDirty[i] = 0; }
  xSemaphoreGive(mpMux);
}

// ---------------------------------------------------------------- gambar teman
static float mpWrap(float d, float n){ while(d > n / 2) d -= n; while(d < -n / 2) d += n; return d; }
// MC_MP_AVATAR_V2: teman digambar dari posisi yang dihaluskan (kiriman cuma 6-7x/detik, naik blok = loncat 1 m),
// punya mata (hanya terlihat dari depan), lengan, dan ayunan tangan/kaki saat berjalan. Dilihat dari belakang: rambut.
static bool mpRayHit(float ox, float oy, float oz, float rx, float ry, float rz, float dist){   // true = tertutup blok
  for(float t = 0.3f; t < dist - 0.45f; t += 0.25f){
    const float k = t / dist;
    if(mc_solid(mclW, (int)floorf(ox + rx * k), (int)floorf(oy + ry * k), (int)floorf(oz + rz * k))) return true;
  }
  return false;
}
// (dx0,dy0,dw,dh) = lokasi frame game di layar
void mpDraw(LGFX_Sprite& s, int dx0, int dy0, int dw, int dh){
  if(!mpShadow) return;
  static uint32_t lastMs = 0;
  const uint32_t nowMs = millis();
  float dt = lastMs ? (nowMs - lastMs) / 1000.0f : 0.033f; lastMs = nowMs;
  if(dt > 0.2f) dt = 0.2f; if(dt < 0.001f) dt = 0.001f;
  const float al = 1.0f - expf(-dt * 12.0f);                                  // pemulusan ~80 ms
  const uint16_t SKIN = 0xDD0D, SHIRT = 0x2C7F, PANTS = 0x31B2, HAIR = s.color565(70, 44, 24), EYEW = 0xFFFF, EYEB = s.color565(40, 50, 140);
  const float sy = sinf(mclP.yaw), cy = cosf(mclP.yaw), sp = sinf(mclP.pitch), cp = cosf(mclP.pitch);
  const float f[3] = { sy * cp, sp, cy * cp }, r[3] = { cy, 0, -sy }, u[3] = { -sy * sp, cp, -cy * sp };
  const float TX = 0.70f, TY = TX * MC_OUT_H / MC_OUT_W;                    // sama dengan mc_render
  const float eye = mclP.y + MC_EYE + mclP.camoff;
  int online = 0;
  for(int i = 0; i < MP_PEERS; i++){
    xSemaphoreTake(mpMux, portMAX_DELAY);
    const bool ok = mpPeer[i].fresh && millis() - mpPeer[i].seen < 3000;
    const float px = mpPeer[i].x, py = mpPeer[i].y, pz = mpPeer[i].z, pyaw = mpPeer[i].yaw;
    xSemaphoreGive(mpMux);
    if(!ok){ mpPeer[i].init = false; continue; }
    online++;
    // --- posisi yang digambar: dekati posisi kiriman; loncat jauh / teman baru -> langsung
    float ddx = mpWrap(px - mpPeer[i].sx, MC_W), ddz = mpWrap(pz - mpPeer[i].sz, MC_D), ddy = py - mpPeer[i].sy;
    if(!mpPeer[i].init || fabsf(ddx) > 6.0f || fabsf(ddz) > 6.0f || fabsf(ddy) > 6.0f){
      mpPeer[i].sx = px; mpPeer[i].sy = py; mpPeer[i].sz = pz; mpPeer[i].syaw = pyaw; mpPeer[i].walk = 0; mpPeer[i].init = true;
    } else {
      mpPeer[i].sx += ddx * al; mpPeer[i].sz += ddz * al; mpPeer[i].sy += ddy * al;
      float dyw = mpWrap(pyaw - mpPeer[i].syaw, 6.2831853f); mpPeer[i].syaw += dyw * al;
      const float spd = sqrtf(ddx * ddx + ddz * ddz) * al / dt;                // kecepatan datar yang terlihat
      mpPeer[i].walk += (constrain(spd / 3.0f, 0.0f, 1.0f) - mpPeer[i].walk) * al;
      mpPeer[i].phase += (2.0f + spd * 1.6f) * dt;
    }
    const float qx = mpPeer[i].sx, qy = mpPeer[i].sy, qz = mpPeer[i].sz;
    const float rx = mpWrap(qx - mclP.x, MC_W), rz = mpWrap(qz - mclP.z, MC_D), ry = qy + 0.9f - eye;
    const float z = rx * f[0] + ry * f[1] + rz * f[2];
    if(z < 0.5f || z > 40.0f) continue;
    const float dist = sqrtf(rx * rx + ry * ry + rz * rz);
    // tertutup blok? cek dada, kepala, kaki: kelihatan bila salah satu terbuka (jadi tidak hilang di tepi blok)
    bool hidden = mpRayHit(mclP.x, eye, mclP.z, rx, ry, rz, dist)
               && mpRayHit(mclP.x, eye, mclP.z, rx, ry + 0.8f, rz, sqrtf(dist * dist + 0.64f + 1.6f * ry))
               && mpRayHit(mclP.x, eye, mclP.z, rx, ry - 0.8f, rz, sqrtf(dist * dist + 0.64f - 1.6f * ry));
    if(hidden) continue;
    const float sx = (rx * r[0] + rz * r[2]) / z / TX, scy = (rx * u[0] + ry * u[1] + rz * u[2]) / z / TY;
    const int cx = dx0 + (int)((sx + 1) * 0.5f * dw), cyy = dy0 + (int)((1 - scy) * 0.5f * dh);
    const int hh = constrain((int)(1.8f / z / TY * dh * 0.5f), 4, dh), ww = max(3, hh / 3);
    // arah hadap teman terhadap kita: facing > 0 = menghadap kita (mata kelihatan); lat = sisi kiri/kanan
    const float hl = sqrtf(rx * rx + rz * rz) + 0.0001f, ex = -rx / hl, ez = -rz / hl;
    const float facing = sinf(mpPeer[i].syaw) * ex + cosf(mpPeer[i].syaw) * ez;
    const float lat = cosf(mpPeer[i].syaw) * ex - sinf(mpPeer[i].syaw) * ez;
    const int top = cyy - hh / 2;
    const int headW = max(2, ww * 3 / 4), headH = max(2, hh / 4), legH = hh * 3 / 8, legW = ww * 2 / 5 + 1;
    const int sw = (int)(sinf(mpPeer[i].phase) * mpPeer[i].walk * (hh / 12.0f));  // ayunan: + = tangan kiri naik
    const int aw = max(1, ww / 4), armH = hh * 3 / 8;
    s.setClipRect(dx0, dy0, dw, dh);
    // kaki (satu melangkah = lebih pendek)
    s.fillRect(cx - ww / 2, top + hh * 5 / 8, legW, legH - max(0, sw), PANTS);
    s.fillRect(cx + ww / 10, top + hh * 5 / 8, legW, legH - max(0, -sw), PANTS);
    // badan
    s.fillRect(cx - ww / 2, top + hh / 4, ww, hh * 3 / 8, SHIRT);
    // lengan: lengan baju + tangan (kulit) di ujung bawah; menggantung di kiri-kanan badan
    const int handH = max(1, armH / 4), armLX = cx - ww / 2 - aw, armRX = cx + ww / 2;
    s.fillRect(armLX, top + hh / 4 - sw, aw, armH - handH, SHIRT);  s.fillRect(armLX, top + hh / 4 - sw + armH - handH, aw, handH, SKIN);
    s.fillRect(armRX, top + hh / 4 + sw, aw, armH - handH, SHIRT);  s.fillRect(armRX, top + hh / 4 + sw + armH - handH, aw, handH, SKIN);
    // kepala
    const int hx = cx - headW / 2;
    s.fillRect(hx, top, headW, headH, facing > -0.15f ? SKIN : HAIR);
    if(facing > -0.15f) s.fillRect(hx, top, headW, max(1, headH / 4), HAIR);        // poni
    if(facing > 0.15f && headW >= 4){                                              // mata: bergeser mengikuti sudut pandang
      const int eyW = max(1, headW / 5), eyH = max(1, headH / 6), gap = max(1, headW / 4);
      const int shift = (int)(-lat * headW * 0.18f);
      const int ey = top + headH * 2 / 5;
      const int e1 = cx - gap - eyW / 2 + shift, e2 = cx + gap - eyW / 2 + shift;
      s.fillRect(e1, ey, eyW + 1, eyH + 1, EYEW); s.fillRect(e2, ey, eyW + 1, eyH + 1, EYEW);
      if(headW >= 9){ s.fillRect(e1 + eyW / 2, ey, max(1, eyW / 2 + 1), eyH + 1, EYEB); s.fillRect(e2 + eyW / 2, ey, max(1, eyW / 2 + 1), eyH + 1, EYEB); }
    }
    s.clearClipRect();
  }
  char t[32]; snprintf(t, sizeof t, "Room %s  %s %d", mpRoom, mpLinked ? "teman:" : RPTR("menyambung..."), online);
  s.setTextSize(1); s.setTextColor(TFT_WHITE, TFT_BLACK); s.setCursor(dx0 + dw - s.textWidth(t) - 4, dy0 + 4); s.print(t);
}

// ---------------------------------------------------------------- layar pilih room
void mpPanelDraw(LGFX_Sprite& s){
  mpPanelPoll();
  s.fillSprite(T().bg); drawStatusBar(s);
  s.setTextSize(2); s.setTextColor(T().text);
  s.setCursor(SCR_W / 2 - s.textWidth(RPTR("Main Bareng")) / 2, STATUS_H + 30); s.print(RPTR("Main Bareng"));
  s.setTextSize(1); s.setTextColor(T().subtext);
  const char* info = !wifiConnected ? RPTR("Sambungkan WiFi dulu") : mpFetching ? RPTR("Mengambil broker...") : mpHost[0] ? RPTR("Ketuk angka. Room harus sama di kedua board") : RPTR("Broker belum tersedia");
  s.setCursor(SCR_W / 2 - s.textWidth(info) / 2, STATUS_H + 60); s.print(info);
  const int y = STATUS_H + 80;
  for(int i = 0; i < 4; i++){
    const int x = SCR_W / 2 - 106 + i * 54;
    s.fillRoundRect(x, y, 50, 56, 8, T().surface);
    s.setTextSize(4); s.setTextColor(T().text); s.setCursor(x + 14, y + 14); s.print(mpRoom[i]);
  }
  s.fillRoundRect(16, y + 72, SCR_W - 32, 40, 10, T().accent);
  s.setTextSize(2); s.setTextColor(T().bg); s.setCursor(SCR_W / 2 - s.textWidth("Gabung") / 2, y + 84); s.print("Gabung");
  drawBack(s); drawToast(s);
}
// true = tombol Gabung diketuk
bool mpPanelTap(int x, int y){
  const int y0 = STATUS_H + 80;
  if(y >= y0 && y < y0 + 56){
    const int i = (x - (SCR_W / 2 - 106)) / 54;
    if(x >= SCR_W / 2 - 106 && i < 4){ mpRoom[i] = mpRoom[i] == '9' ? '0' : mpRoom[i] + 1; needRedraw = true; }
    return false;
  }
  return y >= y0 + 72 && y < y0 + 112;
}

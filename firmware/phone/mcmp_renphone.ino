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
static struct { char id[17]; float x, y, z, yaw; uint32_t seen; bool fresh; } mpPeer[MP_PEERS];
static float mpMe[4];
static volatile bool mpOn = false, mpLinked = false, mpResend = false, mpHaveMe = false;
static char mpHost[96], mpUser[48], mpPass[64], mpRoom[5] = "0001";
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
  mpBlk[i] = blk; mpStamp[i] = stamp; mpDirty[i] = dirty ? 1 : 2;           // 2 = dari teman, belum diterapkan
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
    slot = empty; strlcpy(mpPeer[slot].id, id, 17); mpPeer[slot].fresh = false; mpPeer[slot].seen = millis();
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
        static uint8_t msg[1 + MP_PER_MSG * 9];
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
  fs::FS* f = mpFs(); if(!f || !mpShadow) return;
  char path[24]; snprintf(path, sizeof path, "/mcmp_%s.dat", mpRoom);
  File o = f->open(path, "w"); if(!o) return;
  xSemaphoreTake(mpMux, portMAX_DELAY);
  for(int i = 0; i < mpN; i++){ uint8_t e[9]; memcpy(e, &mpIdx[i], 4); e[4] = mpBlk[i]; memcpy(e + 5, &mpStamp[i], 4); o.write(e, 9); }
  xSemaphoreGive(mpMux);
  o.close();
}
bool mpBegin(){
  if(!wifiConnected){ showToast("WiFi belum terhubung"); return false; }
  if(!mpHost[0]){ showToast(mpFetching ? "Sedang mengambil broker..." : "Broker belum tersedia"); return false; }
  if(!mpMux) mpMux = xSemaphoreCreateMutex();
  mpFreeAll();
  mpIdx = (uint32_t*)ps_malloc(MP_LOG * 4); mpStamp = (uint32_t*)ps_malloc(MP_LOG * 4);
  mpBlk = (uint8_t*)ps_malloc(MP_LOG); mpDirty = (uint8_t*)ps_malloc(MP_LOG);
  mpShadow = (uint8_t*)ps_malloc((size_t)MC_W * MC_D * MC_H);
  if(!mpMux || !mpIdx || !mpStamp || !mpBlk || !mpDirty || !mpShadow){ mpFreeAll(); showToast("Memori tidak cukup"); return false; }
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
  }
  mpOn = true;
  if(!mpTask && createTaskPsramStack(mpTaskFn, "mcmp", 16384, NULL, &mpStack, &mpTCB, &mpTask, 0) != pdPASS){ mpTask = nullptr; showToast("Gagal memulai jaringan"); }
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
// (dx0,dy0,dw,dh) = lokasi frame game di layar
void mpDraw(LGFX_Sprite& s, int dx0, int dy0, int dw, int dh){
  if(!mpShadow) return;
  const float sy = sinf(mclP.yaw), cy = cosf(mclP.yaw), sp = sinf(mclP.pitch), cp = cosf(mclP.pitch);
  const float f[3] = { sy * cp, sp, cy * cp }, r[3] = { cy, 0, -sy }, u[3] = { -sy * sp, cp, -cy * sp };
  const float TX = 0.70f, TY = TX * MC_OUT_H / MC_OUT_W;                    // sama dengan mc_render
  const float eye = mclP.y + MC_EYE + mclP.camoff;
  int online = 0;
  for(int i = 0; i < MP_PEERS; i++){
    xSemaphoreTake(mpMux, portMAX_DELAY);
    const bool ok = mpPeer[i].fresh && millis() - mpPeer[i].seen < 3000;
    const float px = mpPeer[i].x, py = mpPeer[i].y, pz = mpPeer[i].z;
    xSemaphoreGive(mpMux);
    if(!ok) continue;
    online++;
    const float rx = mpWrap(px - mclP.x, MC_W), rz = mpWrap(pz - mclP.z, MC_D), ry = py + 0.9f - eye;
    const float z = rx * f[0] + ry * f[1] + rz * f[2];
    if(z < 0.5f || z > 40.0f) continue;
    const float dist = sqrtf(rx * rx + ry * ry + rz * rz);
    bool hidden = false;                                                      // tertutup blok?
    for(float t = 0.3f; t < dist - 0.5f && !hidden; t += 0.25f){
      const float k = t / dist;
      hidden = mc_solid(mclW, (int)floorf(mclP.x + rx * k), (int)floorf(eye + ry * k), (int)floorf(mclP.z + rz * k));
    }
    if(hidden) continue;
    const float sx = (rx * r[0] + rz * r[2]) / z / TX, scy = (rx * u[0] + ry * u[1] + rz * u[2]) / z / TY;
    const int cx = dx0 + (int)((sx + 1) * 0.5f * dw), cyy = dy0 + (int)((1 - scy) * 0.5f * dh);
    const int hh = constrain((int)(1.8f / z / TY * dh * 0.5f), 4, dh), ww = max(3, hh / 3);
    s.setClipRect(dx0, dy0, dw, dh);
    const int top = cyy - hh / 2;
    s.fillRect(cx - ww * 3 / 8, top, ww * 3 / 4, hh / 4, 0xDD0D);                 // kepala
    s.fillRect(cx - ww / 2, top + hh / 4, ww, hh * 3 / 8, 0x2C7F);                // badan
    s.fillRect(cx - ww / 2, top + hh * 5 / 8, ww * 2 / 5 + 1, hh * 3 / 8, 0x31B2);   // kaki
    s.fillRect(cx + ww / 10, top + hh * 5 / 8, ww * 2 / 5 + 1, hh * 3 / 8, 0x31B2);
    s.clearClipRect();
  }
  char t[32]; snprintf(t, sizeof t, "Room %s  %s %d", mpRoom, mpLinked ? "teman:" : "menyambung...", online);
  s.setTextSize(1); s.setTextColor(TFT_WHITE, TFT_BLACK); s.setCursor(dx0 + dw - s.textWidth(t) - 4, dy0 + 4); s.print(t);
}

// ---------------------------------------------------------------- layar pilih room
void mpPanelDraw(LGFX_Sprite& s){
  mpPanelPoll();
  s.fillSprite(T().bg); drawStatusBar(s);
  s.setTextSize(2); s.setTextColor(T().text);
  s.setCursor(SCR_W / 2 - s.textWidth("Main Bareng") / 2, STATUS_H + 30); s.print("Main Bareng");
  s.setTextSize(1); s.setTextColor(T().subtext);
  const char* info = !wifiConnected ? "Sambungkan WiFi dulu" : mpFetching ? "Mengambil broker..." : mpHost[0] ? "Ketuk angka. Room harus sama di kedua board" : "Broker belum tersedia";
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

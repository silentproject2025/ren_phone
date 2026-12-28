// AGPU_DEMO_V1: demo AGPU: kepala pet 3D + daftar yang bisa digeser. Hanya memakai API gpu...() (agpu_s3.h).
#if RP_LFX_LINK
void drawSettings(LGFX_Sprite&); void glassBackdrop(LGFX_Sprite&); void drawStatusBar(LGFX_Sprite&);
static void gpuLaunch(const char* model);
#define DM_U(v) ((int16_t)((v) * 256))
static bool demoReady = false;
static const int16_t dmHeadV[] = { DM_U(-.8),DM_U(-.7),DM_U(-.6), DM_U(-.8),DM_U(-.7),DM_U(.6), DM_U(-.8),DM_U(.7),DM_U(-.6), DM_U(-.8),DM_U(.7),DM_U(.6),
                                   DM_U(.8),DM_U(-.7),DM_U(-.6),  DM_U(.8),DM_U(-.7),DM_U(.6),  DM_U(.8),DM_U(.7),DM_U(-.6),  DM_U(.8),DM_U(.7),DM_U(.6) };
static const uint8_t dmHeadT[] = { 0,2,6,2, 0,6,4,2,  1,5,7,2, 1,7,3,2,  0,1,3,2, 0,3,2,2,  4,6,7,2, 4,7,5,2,  0,4,5,2, 0,5,1,2,  2,3,7,2, 2,7,6,2 };
#define DM_EYE(x0, x1, y0, y1) DM_U(x0),DM_U(y0),DM_U(-.63), DM_U(x0),DM_U(y1),DM_U(-.63), DM_U(x1),DM_U(y1),DM_U(-.63), DM_U(x1),DM_U(y0),DM_U(-.63)
static const int16_t dmOpenV[]  = { DM_EYE(-.5, -.18, -.1, .35), DM_EYE(.18, .5, -.1, .35), DM_EYE(-.2, .2, -.42, -.32) };
static const int16_t dmShutV[]  = { DM_EYE(-.5, -.18, .08, .15), DM_EYE(.18, .5, .08, .15), DM_EYE(-.2, .2, -.42, -.32) };
static const uint8_t dmFaceT[]  = { 0,1,2,1, 0,2,3,1,  4,5,6,1, 4,6,7,1,  8,9,10,1, 8,10,11,1 };

static uint16_t demoFrame(uint8_t* payload, uint16_t buttons){
  (void)buttons;
  static float scroll = 0, vel = 0;
  static int lastY = 0, sel = -1, moved = 0, rate = 0, count = 0;
  static bool was = false;
  static uint32_t last = 0, sec = 0;
  const uint32_t now = millis();
  const float dt = fminf(0.1f, (now - last) / 1000.0f); last = now;
  count++; if(now - sec >= 1000){ rate = count; count = 0; sec = now; }

  // geser dengan jari, lalu meluncur
  const int ROWS = 14, RH = 48, TOP = 44, maxS = ROWS * RH - (320 - TOP);
  lgfx::touch_point_t tp;
  const bool down = display.getTouch(&tp);
  const int tx = down ? tp.x * 480 / display.width() : 0, ty = down ? tp.y * 320 / display.height() : 0;
  if(down){
    if(!was){ moved = 0; vel = 0; lastY = ty; sel = (tx >= 220 && ty >= TOP) ? (ty - TOP + (int)scroll) / RH : -1; }
    const int d = lastY - ty; lastY = ty; moved += abs(d);
    if(moved > 8) sel = -1;
    scroll += d; if(dt > 0) vel = vel * 0.5f + (d / dt) * 0.5f;
  } else { scroll += vel * dt; vel *= powf(0.04f, dt); }
  was = down;
  if(scroll < 0){ scroll = 0; vel = 0; }
  if(scroll > maxS){ scroll = maxS; vel = 0; }

  gpuBegin();
  const float t = now / 1000.0f, yaw = sinf(t * 1.1f) * 0.55f, nod = sinf(t * 0.7f) * 0.12f, bob = sinf(t * 2.2f) * 0.08f;
  const bool shut = fmodf(t, 3.0f) < 0.15f;
  gpuDraw(0, -1.5f, bob, 0, yaw, nod, 0, 1, GPU_TOON);
  gpuDraw(shut ? 2 : 1, -1.5f, bob, 0, yaw, nod, 0, 1, GPU_GLOW);

  for(int i = 0; i < ROWS; i++){                        // daftar (hanya baris yang terlihat)
    const int y = TOP + i * RH - (int)scroll;
    if(y <= -RH || y >= 320) continue;
    const int y0 = y < 0 ? 0 : y, y1 = y + RH - 6 > 320 ? 320 : y + RH - 6;
    if(y1 <= y0) continue;
    gpuRect(220, y0, 244, y1 - y0, i == sel ? 1 : 3);
    if(y >= TOP - 8 && y + 28 <= 320){ char b[20]; snprintf(b, sizeof b, "MENU %d", i + 1); gpuText(236, y + 13, 2, b, i == sel ? GPU_BG : GPU_WHITE); }
  }
  gpuRect(0, 0, 480, TOP - 4, GPU_BG);                  // judul menutupi baris yang lewat
  gpuText(16, 12, 3, "DEMO AGPU", 1);
  gpuText(344, 14, 2, "PAKET", GPU_WHITE);
  gpuNumber(428, 14, 2, (uint16_t)rate);
  return gpuSubmit(payload);
}
static void demoStart(){
  gpuReset(); gpuAA(true); gpuCamera(0.0f, 5.5f);
  gpuColor(1, 60, 235, 255); gpuColor(2, 70, 76, 96); gpuColor(3, 40, 46, 62);
  gpuMesh(0, dmHeadV, 8, dmHeadT, 12); gpuMesh(1, dmOpenV, 12, dmFaceT, 6); gpuMesh(2, dmShutV, 12, dmFaceT, 6);
  demoReady = gpuStart(demoFrame); needRedraw = true;
}
// AGPU_GULIR_V1: potret Setting asli (drawSettings) lalu biarkan Luckfox yang menggesernya.
static uint16_t gulirFrame(uint8_t* payload, uint16_t buttons){
  (void)buttons;
  lgfx::touch_point_t tp;
  const bool down = display.getTouch(&tp);
  uint8_t* p = payload + 26;
  p[0] = 'S'; p[1] = 'C'; p[2] = down ? 1 : 0; p[3] = 0;
  sl_put16(p + 4, (uint16_t)(down ? tp.y * 320 / display.height() : 0));
  sl_put16(p + 6, sgStDec); sl_put16(p + 8, sgStWait); sl_put16(p + 10, sgStLcd); sl_put16(p + 12, sgStDual);   // GULIR_PROF_V1
  sl_put16(p + 14, uiLang == LANG_ID ? 1 : 0);
  return 42;
}
static bool gulirCapture(){
  const int W = SCR_W, H = SCR_H;
  const int oldPage = settPage; const float oldScroll = settScroll; const String oldQuery = settQuery;
  settPage = 0; settQuery = ""; settScroll = 0;
  drawSettings(canvas);                                  // membangun tata letak
  const int top = settAreaTop(), bot = settAreaBot(), vis = bot - top, th = settTotalH;
  uint16_t* bg = (uint16_t*)ps_malloc((size_t)W * H * 2);
  uint16_t* body = (th > 0 && th <= 4000) ? (uint16_t*)ps_malloc((size_t)W * th * 2) : nullptr;
  bool ok = bg && body && vis > 0;
  if(ok){
    const uint16_t* fb = (const uint16_t*)canvas.getBuffer();
    memcpy(bg + (size_t)bot * W, fb + (size_t)bot * W, (size_t)W * (H - bot) * 2);   // tombol kembali
    glassBackdrop(canvas); drawStatusBar(canvas);
    memcpy(bg, fb, (size_t)W * bot * 2);
    const uint16_t KEY = __builtin_bswap16(0xF81F);
    for(int off = 0; off < th; off += vis){
      settScroll = fminf((float)off, settMaxScroll());
      const int skew = off - (int)lroundf(settScroll);
      drawSettings(canvas);
      for(int y = 0; y < vis && off + y < th; y++){
        const int sy = top + skew + y;
        uint16_t* d = body + (size_t)(off + y) * W;
        for(int x = 0; x < W; x++){
          const uint16_t c = fb[(size_t)sy * W + x];
          d[x] = (x >= W - 8 || c == bg[(size_t)sy * W + x]) ? KEY : c;   // 8 kolom kanan = batang gulir
        }
      }
    }
    File f = lfxSD.open("/.update/setting.scr", "w");
    ok = (bool)f;
    if(ok){
      const uint16_t hd[4] = { (uint16_t)W, (uint16_t)top, (uint16_t)bot, (uint16_t)th };
      ok = f.write((const uint8_t*)"SCR1", 4) == 4 && f.write((const uint8_t*)hd, 8) == 8;
      auto put = [&](const uint8_t* src, size_t n){
        for(size_t at = 0; ok && at < n; at += 4096){ const size_t k = n - at < 4096 ? n - at : 4096; ok = f.write(src + at, k) == k; }
      };
      put((const uint8_t*)bg, (size_t)W * H * 2);
      put((const uint8_t*)body, (size_t)W * th * 2);
      f.close();
    }
  }
  free(bg); free(body);
  settPage = oldPage; settScroll = oldScroll; settQuery = oldQuery;
  return ok;
}
static void gulirStart(){
  if(SCR_W != 480 || SCR_H != 320){ showToast(RPTR("Putar ke lanskap dulu"), 1500); return; }
  showToast(RPTR("Menyiapkan gambar..."), 1500);
  if(!gulirCapture()){ showToast(RPTR("Gagal menyiapkan gambar"), 1500); return; }
  gpuReset(); gpuFrameFn = gulirFrame; gpuLaunch(":gulir");
}
static void lappStart(){
  if(SCR_W != 480 || SCR_H != 320){ showToast(RPTR("Putar ke lanskap dulu"), 1500); return; }
  gpuReset(); gpuFrameFn = gulirFrame; gpuLaunch(":app");
}
void demoEnter(){ demoReady = gpuAvailable(); needRedraw = true; }
void demoExit(){}
void drawDemo(LGFX_Sprite& s){
  s.fillScreen(T().bg);
  lfxText(s, "Demo AGPU", SCR_W / 2, STATUS_H + 24, &lgfx::fonts::FreeSansBold9pt7b, T().accent, true);
  lfxButton(s, SCR_H / 2 - 62, 44, demoReady ? "Mulai" : RPTR("Jalankan Update Luckfox dulu"), demoReady ? T().accent : T().surface, demoReady ? T().bg : T().subtext);
  lfxButton(s, SCR_H / 2 - 10, 44, RPTR("Tes Scroll Setting"), demoReady ? T().accent : T().surface, demoReady ? T().bg : T().subtext);
  lfxButton(s, SCR_H / 2 + 42, 44, RPTR("Tes Aplikasi Luckfox"), demoReady ? T().accent : T().surface, demoReady ? T().bg : T().subtext);
  drawBack(s); drawToast(s);
}
void demoTouch(int x, int y, bool held, bool isNew){
  (void)held;
  if(!isNew) return;
  if(isBack(x, y)){ navBack(); return; }
  if(y >= SCR_H / 2 - 62 && y < SCR_H / 2 - 18 && gpuAvailable()){ vibTap(); demoStart(); }
  else if(y >= SCR_H / 2 - 10 && y < SCR_H / 2 + 34 && gpuAvailable()){ vibTap(); gulirStart(); needRedraw = true; }
  else if(y >= SCR_H / 2 + 42 && y < SCR_H / 2 + 86 && gpuAvailable()){ vibTap(); lappStart(); needRedraw = true; }
}
#endif  // RP_LFX_LINK

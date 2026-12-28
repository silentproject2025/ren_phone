// PET_FACE_V1: wajah pet besar di tengah layar Suara AI. st: 0 santai, 1 mendengar, 2 berpikir, 3 bicara.
static bool petHas(const char* s, const char* list) {       // list = "kata|kata"
  String low(s); low.toLowerCase();
  for (const char* p = list; *p;) {
    const char* e = strchr(p, '|'); const int n = e ? (int)(e - p) : (int)strlen(p);
    if (n && low.indexOf(String(p).substring(0, n)) >= 0) return true;
    p += n + (e ? 1 : 0);
  }
  return false;
}

static void petFaceBuild(PiScene& s, int st, float lvl, bool err, int mood, uint32_t now, uint32_t age) {
  const float eyeK = petCfg.eye == 0 ? 0.8f : petCfg.eye == 2 ? 1.15f : 1.0f;
  const float rad = petCfg.shape == 0 ? 20.0f : petCfg.shape == 2 ? 1.5f : 6.0f;
  const float t = now / 1000.0f;
  const uint16_t base = piRgb888(petCfg.color), pink = piRgb(255, 90, 140), yellow = piRgb(255, 220, 60);
  float gx = 0, gy = 0, hw[2] = {9, 9}, hh[2] = {12, 12}, open = 0, smile = 0.6f;
  bool happy = false, hearts = false, notes = false, zzz = false;
  float blink = 0; { const float b = fmodf(t, 3.3f); if (b < 0.18f) blink = sinf(b / 0.18f * 3.14159f); }
  if (age < 180) blink = sinf(age / 180.0f * 3.14159f);          // kedip saat ganti keadaan
  s.n = 0;
  if (err) { gy = 1; smile = -0.8f; }
  else if (st == 1) {                                            // mendengar: mata membesar mengikuti suara
    const float v = piClamp(lvl, 0, 1);
    hh[0] = hh[1] = 13 + v * 4; hw[0] = hw[1] = 9.5f + v * 1.5f; open = 2 + v * 3; gx = sinf(t * 1.3f) * 2;
    for (int i = 0; i < 2; i++) {                                // gelombang suara di kiri & kanan
      const float p = fmodf(t * 1.4f + i * 0.5f, 1.0f), x = 37 + p * 15, a = (1 - p) * (0.3f + v);
      for (int d = -1; d <= 1; d += 2) piAdd(s, PI_CAP, d * x, 20, d * x, 36, 1.0f, base, a);
    }
  } else if (st == 2) {                                          // berpikir: lirik atas, satu mata menyipit
    const bool left = fmodf(t, 3.2f) < 1.6f;
    gx = left ? -7 : 7; gy = -5; hh[left ? 1 : 0] = 7; smile = 0;
    for (int i = 0; i < 3; i++) { const float a = t * 4 + i * 2.094f; piAdd(s, PI_RR, 44 + cosf(a) * 7, 10 + sinf(a) * 7, 2.2f, 2.2f, 2.2f, base, 0.4f + i * 0.3f); }
  } else if (st == 3) {                                          // bicara: mulut komat-kamit, badan memantul
    open = 1.5f + 4.5f * fabsf(sinf(t * 11) * sinf(t * 4.3f + 1));
    gy = -fabsf(sinf(t * 5.5f)) * 2; gx = sinf(t * 1.7f) * 3; happy = fmodf(t, 5.0f) > 3.8f;
  } else if (mood >= 0 && age < 3000) {                          // reaksi sehabis menjawab
    happy = true; smile = 1;
    if (mood == 1) hearts = true;
    if (mood == 2) { open = 4; gy = -fabsf(sinf(t * 10)) * 4; }  // ketawa
    if (mood == 3) { happy = false; smile = -0.8f; hh[0] = hh[1] = 8; gy = 4; }          // sedih / minta maaf
    if (mood == 4) { happy = false; smile = 0.1f; hh[0] = 15; hh[1] = 9; gx = 5; }       // penasaran
  } else if (age > 30000) {                                      // lama didiamkan: tidur
    hh[0] = hh[1] = 1.5f; gy = 3 + sinf(t * 1.5f); smile = 0.2f; zzz = true;
  } else switch ((age / 5000) % 6) {                             // santai: tingkah bergantian
    case 1: gx = sinf(t * 2) * 10; break;
    case 2: if (fmodf(t, 2.0f) < 0.5f) hh[1] = 1.5f; smile = 1; break;
    case 3: gx = sinf(t * 2.5f) * 4; open = 2.2f; notes = true; break;
    case 4: { const float y = sinf((age % 5000) / 5000.0f * 3.14159f); hh[0] = hh[1] = 12 - 9 * y; open = 6 * y; } break;
    case 5: happy = true; smile = 1; break;
  }
  for (int e = 0; e < 2; e++) {
    const float ex = (e ? 21.0f : -21.0f) + gx, ey = 23 + gy;
    if (hearts) { piAdd(s, PI_HEART, ex, ey, 0, 0, 22 + sinf(t * 9) * 2, pink, 1); continue; }
    if (err) { piAdd(s, PI_CAP, ex - 6, ey - 6, ex + 6, ey + 6, 2.2f, base, 1); piAdd(s, PI_CAP, ex - 6, ey + 6, ex + 6, ey - 6, 2.2f, base, 1); continue; }
    const float h = fmaxf(hh[e] * eyeK * (1 - blink * 0.9f), 1.5f), w = hw[e] * eyeK;
    PiPrim* m = piAdd(s, PI_RR, ex, ey, w, h, fminf(rad, fminf(w, h)), base, 1);
    if (m && happy) { m->cutY = ey + h; m->cutR = w + 2; }       // mata "^ ^"
  }
  const float mx = gx * 0.4f, my = 45 + gy * 0.4f;
  if (petCfg.mouth) {
    if (open > 0.8f) piAdd(s, PI_RR, mx, my, 3 + open * 0.6f, open, fminf(open, 3 + open * 0.6f), base, 1);
    else {
      float px = 0, py = 0;
      for (int i = 0; i <= 6; i++) {
        const float u = i / 3.0f - 1, x = mx + u * 8, y = my + smile * 4 * (0.5f - u * u);
        if (i) piAdd(s, PI_CAP, px, py, x, y, 1.4f, base, 1);
        px = x; py = y;
      }
    }
  }
  for (int i = 0; i < 2 && petCfg.deco; i++) {
    const float p = fmodf(t * 0.6f + i * 0.5f, 1.0f), a = sinf(p * 3.14159f);
    const float x = (i ? 45.0f : -45.0f) + sinf(p * 6) * 3, y = 38 - p * 26, z = 2 + p * 2;
    if (hearts) piAdd(s, PI_HEART, x, y, 0, 0, 9, pink, a);
    if (notes) { piAdd(s, PI_RR, x - 1, y + 4, 3, 2.4f, 2.4f, yellow, a); piAdd(s, PI_CAP, x + 1.5f, y + 4, x + 1.5f, y - 5, 0.9f, yellow, a); }
    if (zzz && i) { piAdd(s, PI_CAP, x - z, y - z, x + z, y - z, 0.9f, base, a); piAdd(s, PI_CAP, x + z, y - z, x - z, y + z, 0.9f, base, a); piAdd(s, PI_CAP, x - z, y + z, x + z, y + z, 0.9f, base, a); }
  }
}

void vaPetDraw(LGFX_Sprite& s, int x, int y, int w, int h, int st, float level, bool err, const char* reply) {
  static PiScene sc;
  static int lastSt = -1, mood = -1;
  static uint32_t since = 0, seen = 0;
  petCfgLoad();
  const uint32_t now = millis();
  if (now - seen > 1500) { lastSt = -1; mood = -1; }            // layar baru dibuka: mulai segar
  seen = now;
  if (st != lastSt) {
    mood = -1;
    if (lastSt == 3 && st == 0) mood = petHas(reply, "sayang|cinta|love|suka banget") ? 1 : petHas(reply, "haha|wkwk|hehe|lucu") ? 2
                                     : petHas(reply, "maaf|sorry|sedih") ? 3 : strchr(reply, '?') ? 4 : 0;
    lastSt = st; since = now;
  }
  const bool light = ((s.readPixel(x + w / 2, y + h / 2) >> 5) & 63) > 40;   // latar terang: wajah digelapkan supaya kontras
  petFaceBuild(sc, st, level, err, mood, now, now - since);
  const float k = fminf((w - 4) / 112.0f, (h - 4) / 56.0f);
  const int cx = x + w / 2, top = y + (h - (int)(56 * k)) / 2, half = (int)(56 * k);
  for (int py = 0; py < (int)(56 * k); py++)
    for (int px = -half; px < half; px++) {
      const uint16_t bg = s.readPixel(cx + px, top + py);
      const uint16_t c = piShade(sc, (px + 0.5f) / k, (py + 0.5f) / k, bg, light ? 165 : 256, k);
      if (c != bg) s.drawPixel(cx + px, top + py, c);
    }
}

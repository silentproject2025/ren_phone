// PET_SETT_V1: halaman Pengaturan > Pet (preview hidup + semua opsi pet Dynamic Island).
static const uint32_t PET_SWATCH[8] = {0x3CEBFF, 0x5AFFAA, 0xFFDC3C, 0xFF9640, 0xFF5A8C, 0xB478FF, 0x5A8CFF, 0xF0F4FF};
static const uint8_t PET_EVT_MASK[5] = {1<<0, (1<<1)|(1<<2), 1<<3, 1<<4, 1<<5};   // musik, charger, baterai, wifi, screenshot
static const uint8_t PET_EVT_ACT[5]  = {7, 8, 6, 4, 2};
static int petPrevAct = 0;
static uint32_t petPrevT0 = 0;

static const char* petTx(const char* id, const char* en) { return uiLang == LANG_ID ? id : en; }

void petCfgLoad() {
  static bool loaded = false;
  if (loaded) return;
  loaded = true;
  Preferences p;
  if (!p.begin("petui", true)) return;
  const PiStyle d;
  petCfg.on     = p.getInt("on", d.on);
  petCfg.color  = (uint32_t)p.getInt("color", d.color) & 0xFFFFFF;
  petCfg.shape  = constrain((int)p.getInt("shape", d.shape), 0, 2);
  petCfg.eye    = constrain((int)p.getInt("eye", d.eye), 0, 2);
  petCfg.size   = constrain((int)p.getInt("size", d.size), 0, 2);
  petCfg.speed  = constrain((int)p.getInt("speed", d.speed), 0, 2);
  petCfg.freq   = constrain((int)p.getInt("freq", d.freq), 0, 2);
  petCfg.dur    = constrain((int)p.getInt("dur", d.dur), 0, 2);
  petCfg.mouth  = p.getInt("mouth", d.mouth);
  petCfg.deco   = p.getInt("deco", d.deco);
  petCfg.aod    = p.getInt("aod", d.aod);
  petCfg.acts   = p.getInt("acts", d.acts) & 0x7F;
  petCfg.events = p.getInt("events", d.events) & 0x3F;
  p.end();
}
void petCfgSave() {
  Preferences p;
  if (!p.begin("petui", false)) { showToast(petTx("Gagal simpan", "Save failed")); return; }
  p.putInt("on", petCfg.on);       p.putInt("color", (int)petCfg.color); p.putInt("shape", petCfg.shape);
  p.putInt("eye", petCfg.eye);     p.putInt("size", petCfg.size);        p.putInt("speed", petCfg.speed);
  p.putInt("freq", petCfg.freq);   p.putInt("dur", petCfg.dur);          p.putInt("mouth", petCfg.mouth);
  p.putInt("deco", petCfg.deco);   p.putInt("aod", petCfg.aod);          p.putInt("acts", petCfg.acts);
  p.putInt("events", petCfg.events);
  p.end();
}

static void petPreview(int act) { petPrevAct = act; petPrevT0 = millis(); }

static uint32_t petHueRgb(float h) {                 // h 0..1, warna cerah
  const float x = h * 6.0f;
  auto ch = [x](float n) { const float k = fmodf(n + x, 6.0f); return (uint32_t)(255 * (1.0f - 0.8f * piClamp(fminf(k, 4.0f - k), 0, 1))); };
  return (ch(5) << 16) | (ch(3) << 8) | ch(1);
}
void petHueFromX(int x) {
  const int x0 = 10 + 72, x1 = 10 + (SCR_W - 20) - 16;
  petCfg.color = petHueRgb((float)(constrain(x, x0, x1) - x0) / (float)(x1 - x0) * 0.999f);
  needRedraw = true;
}

static void petSeg(LGFX_Sprite& s, int x, int y, int w, int h, const char* label, const char* a, const char* b, const char* c, int sel) {
  const int sx = x + 10, sy = y + h - 26, segW = (w - 20) / 3;
  settPrintFit(s, x + 14, y + 7, label, w - 28, T().text);
  nyxAaRR(s, sx, sy, segW * 3, 22, 11, T().surface2);
  nyxAaRR(s, sx + 2 + sel * segW, sy + 2, segW - 4, 18, 9, T().accent);
  const char* it[3] = {a, b, c};
  for (int k = 0; k < 3; k++) {
    s.setTextColor(k == sel ? (uint16_t)0xFFFF : T().subtext);
    s.setCursor(sx + k * segW + segW / 2 - s.textWidth(it[k]) / 2, sy + 7); s.print(it[k]);
  }
}
static void petToggle(LGFX_Sprite& s, int x, int y, int w, int h, const char* label, bool on) {
  settPrintFit(s, x + 14, y + h / 2 - 4, label, w - 14 - 62, T().text);
  iosSwitch(s, x + w - 48, y + (h - 20) / 2, on);
}
static void petChips(LGFX_Sprite& s, int x, int y, int w, const char* title, const char* const* names, int n, int cols, uint32_t onBits) {
  settPrintFit(s, x + 14, y + 6, title, w - 28, T().subtext);
  const int bw = (w - 16) / cols;
  for (int i = 0; i < n; i++) {
    const int bx = x + 8 + (i % cols) * bw + 2, by = y + 18 + (i / cols) * 22;
    const bool on = (onBits >> i) & 1;
    nyxAaRR(s, bx, by, bw - 4, 19, 9, on ? T().accent : T().surface2);
    s.setTextColor(on ? (uint16_t)0xFFFF : T().subtext);
    s.setCursor(bx + (bw - 4 - s.textWidth(names[i])) / 2, by + 6); s.print(names[i]);
  }
}
static int petChipAt(int x, int y, int rx, int ry, int w, int n, int cols) {   // -1 = bukan chip
  const int bw = (w - 16) / cols, dx = x - rx - 8, dy = y - ry - 17;
  if (dx < 0 || dy < 0 || dx / bw >= cols) return -1;
  const int i = (dy / 22) * cols + dx / bw;
  return i < n ? i : -1;
}

static void petDrawPreview(LGFX_Sprite& s, int x, int y, int w, int h) {
  static PiScene sc;
  nyxAaRR(s, x + 8, y + 6, w - 16, h - 12, 12, 0x2124);   // latar mirip layar
  const uint32_t total = PI_DUR_MS[petCfg.dur];
  piBuild(sc, petPrevAct, (millis() - petPrevT0) % total, total, piRgb888(petCfg.color), &petCfg);
  const float k = fminf(2.0f, (float)(w - 24) / PI_W) * PI_SIZE_K[petCfg.size];
  const int cx = x + w / 2, top = y + 10, half = (int)(sc.w * k / 2) + 2, ph = (int)(sc.h * k) + 1;
  for (int py = 0; py < ph; py++)
    for (int px = -half; px < half; px++) {
      const uint16_t bg = s.readPixel(cx + px, top + py);
      const uint16_t c = piShade(sc, (px + 0.5f) / k, (py + 0.5f) / k, bg, 256, k);
      if (c != bg) s.drawPixel(cx + px, top + py, c);
    }
  const char* hint = petCfg.on ? petTx("Ketuk untuk ganti tingkah", "Tap to change animation") : petTx("Pet sedang dimatikan", "Pet is turned off");
  s.setTextColor(0x9CF3); s.setCursor(cx - s.textWidth(hint) / 2, y + h - 17); s.print(hint);
}

void petSettDraw(LGFX_Sprite& s, int type, int x, int y, int w, int h) {
  petCfgLoad();
  switch (type) {
    case SR_PETPREV: petDrawPreview(s, x, y, w, h); break;
    case SR_PETON:   petToggle(s, x, y, w, h, petTx("Tampilkan pet", "Show pet"), petCfg.on); break;
    case SR_PETCOL: {
      const int step = (w - 16) / 8;
      for (int i = 0; i < 8; i++) {
        const int cx = x + 8 + step * i + step / 2, cy = y + h / 2;
        if (PET_SWATCH[i] == petCfg.color) nyxAaCircle(s, cx, cy, step / 2, T().text);
        nyxAaCircle(s, cx, cy, step / 2 - 3, piRgb888(PET_SWATCH[i]));
      }
    } break;
    case SR_PETHUE: {
      const int x0 = x + 72, x1 = x + w - 16, my = y + h / 2;
      settPrintFit(s, x + 14, my - 4, petTx("Bebas", "Custom"), x0 - x - 22, T().text);
      for (int px = x0; px <= x1; px++) s.drawFastVLine(px, my - 3, 7, piRgb888(petHueRgb((float)(px - x0) / (x1 - x0) * 0.999f)));
      // penanda: warna terpilih
      const int r = petCfg.color >> 16, g = (petCfg.color >> 8) & 255, b = petCfg.color & 255;
      const int mx = max(r, max(g, b)), mn = min(r, min(g, b));
      float hue = 0;
      if (mx > mn) {
        if (mx == r) hue = fmodf((float)(g - b) / (mx - mn) + 6.0f, 6.0f);
        else if (mx == g) hue = (float)(b - r) / (mx - mn) + 2;
        else hue = (float)(r - g) / (mx - mn) + 4;
      }
      const int kx = x0 + (int)(hue / 6.0f * (x1 - x0));
      nyxAaCircle(s, kx, my, 8, 0xFFFF); nyxAaCircle(s, kx, my, 6, piRgb888(petCfg.color));
    } break;
    case SR_PETSHAPE: petSeg(s, x, y, w, h, petTx("Bentuk mata", "Eye shape"), petTx("Bulat", "Round"), petTx("Lembut", "Soft"), petTx("Kotak", "Square"), petCfg.shape); break;
    case SR_PETEYE:   petSeg(s, x, y, w, h, petTx("Besar mata", "Eye size"), petTx("Kecil", "Small"), "Normal", petTx("Besar", "Big"), petCfg.eye); break;
    case SR_PETSIZE:  petSeg(s, x, y, w, h, petTx("Ukuran pet", "Pet size"), petTx("Mini", "Mini"), petTx("Sedang", "Medium"), petTx("Besar", "Big"), petCfg.size); break;
    case SR_PETSPEED: petSeg(s, x, y, w, h, petTx("Gerakan", "Motion"), petTx("Pelan", "Slow"), "Normal", petTx("Cepat", "Fast"), petCfg.speed); break;
    case SR_PETMOUTH: petToggle(s, x, y, w, h, petTx("Mulut", "Mouth"), petCfg.mouth); break;
    case SR_PETDECO:  petToggle(s, x, y, w, h, petTx("Hiasan (hati, not, dll)", "Decorations"), petCfg.deco); break;
    case SR_PETFREQ:  petSeg(s, x, y, w, h, petTx("Sering muncul", "How often"), petTx("Jarang", "Rare"), "Normal", petTx("Sering", "Often"), petCfg.freq); break;
    case SR_PETDUR:   petSeg(s, x, y, w, h, petTx("Lama tampil", "Duration"), "4s", "6s", "10s", petCfg.dur); break;
    case SR_PETAOD:   petToggle(s, x, y, w, h, petTx("Muncul di AOD", "Show on AOD"), petCfg.aod); break;
    case SR_PETACTS: {
      const char* id[PI_ACTS] = {"Lirik", "Kedip", "Ketawa", "Cinta", "Ngantuk", "Siul", "Kaget"};
      const char* en[PI_ACTS] = {"Look", "Wink", "Laugh", "Love", "Sleepy", "Whistle", "Wow"};
      petChips(s, x, y, w, petTx("Tingkah santai", "Idle animations"), uiLang == LANG_ID ? id : en, PI_ACTS, 4, petCfg.acts);
    } break;
    case SR_PETEVT: {
      const char* id[5] = {"Musik", "Charger", "Baterai", "WiFi", "Foto layar"};
      const char* en[5] = {"Music", "Charger", "Battery", "WiFi", "Shot"};
      uint32_t bits = 0;
      for (int i = 0; i < 5; i++) if (petCfg.events & PET_EVT_MASK[i]) bits |= 1u << i;
      petChips(s, x, y, w, petTx("Bereaksi saat", "Reacts to"), uiLang == LANG_ID ? id : en, 5, 3, bits);
    } break;
    case SR_PETRESET: {
      const char* t = petTx("Kembalikan ke bawaan", "Reset to default");
      s.setTextColor(T().danger); s.setCursor(x + w / 2 - s.textWidth(t) / 2, y + h / 2 - 4); s.print(t);
    } break;
  }
}

// x,y = titik ketuk; rx,ry,w = posisi baris
void petSettTap(int type, int x, int y, int rx, int ry, int w) {
  petCfgLoad();
  const int sx = rx + 10, segW = (w - 20) / 3;
  const int seg = (y >= ry + 18 && x >= sx && x < sx + segW * 3) ? (x - sx) / segW : -1;
  uint8_t* field = nullptr;
  switch (type) {
    case SR_PETPREV: petPreview((petPrevAct + 1) % (PI_ACTS + 2)); needRedraw = true; return;
    case SR_PETON:   petCfg.on = !petCfg.on; break;
    case SR_PETMOUTH: petCfg.mouth = !petCfg.mouth; break;
    case SR_PETDECO: petCfg.deco = !petCfg.deco; break;
    case SR_PETAOD:  petCfg.aod = !petCfg.aod; break;
    case SR_PETCOL: {
      const int i = (x - rx - 8) / ((w - 16) / 8);
      if (x < rx + 8 || i > 7) return;
      petCfg.color = PET_SWATCH[i];
    } break;
    case SR_PETSHAPE: field = &petCfg.shape; break;
    case SR_PETEYE:   field = &petCfg.eye; break;
    case SR_PETSIZE:  field = &petCfg.size; break;
    case SR_PETSPEED: field = &petCfg.speed; break;
    case SR_PETFREQ:  field = &petCfg.freq; break;
    case SR_PETDUR:   field = &petCfg.dur; break;
    case SR_PETACTS: {
      const int i = petChipAt(x, y, rx, ry, w, PI_ACTS, 4);
      if (i < 0) return;
      const uint8_t next = petCfg.acts ^ (1 << i);
      if (!next) { showToast(petTx("Minimal satu tingkah", "Keep at least one")); return; }
      petCfg.acts = next;
      if (next & (1 << i)) petPreview(i);
    } break;
    case SR_PETEVT: {
      const int i = petChipAt(x, y, rx, ry, w, 5, 3);
      if (i < 0) return;
      petCfg.events ^= PET_EVT_MASK[i];
      if (petCfg.events & PET_EVT_MASK[i]) petPreview(PET_EVT_ACT[i]);
    } break;
    case SR_PETRESET: petCfg = PiStyle(); showToast(petTx("Pet dikembalikan ke bawaan", "Pet reset")); break;
    default: return;
  }
  if (field) { if (seg < 0) return; *field = (uint8_t)seg; }
  petCfgSave();
  needRedraw = true;
}

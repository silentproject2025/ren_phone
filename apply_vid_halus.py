#!/usr/bin/env python3
"""VID_HALUS_V1: video Accretion v3 lebih halus + loading komet seperti loading boot.
Jalankan dari root repo:  python apply_vid_halus.py"""
import pathlib, sys

VP = pathlib.Path("firmware/spi_link/vid/vid.c")
SP = pathlib.Path("firmware/phone/doom_renphone.ino")
txt = {p: p.read_text(encoding="utf-8", errors="surrogateescape") for p in (VP, SP)}
if any("VID_HALUS_V1" in t for t in txt.values()):
    sys.exit("Patch sudah terpasang.")

def sub(p, old, new):
    n = txt[p].count(old)
    if n != 1:
        sys.exit(f"GAGAL: anchor ketemu {n}x: {old[:70]!r}\nTidak ada file yang diubah.")
    txt[p] = txt[p].replace(old, new)

# ---- Luckfox: palet adaptif + deblocking ----
a = txt[VP].index("static void pal_cube(void) {")
b = txt[VP].index("// ---- pengirim SPI di thread sendiri")
txt[VP] = txt[VP][:a] + r'''// VID_HALUS_V1: palet 256 warna mengikuti isi video (median cut), diganti hanya saat adegan berubah.
static const uint8_t bayer[4][4] = { {0,8,2,10}, {12,4,14,6}, {3,11,1,9}, {15,7,13,5} };
static int16_t  lut[32768];              // warna RGB555 -> indeks palet (-1 = belum dicari)
static uint32_t hist[32768];
static uint16_t keys[32768];
static uint8_t  pr[256], pg[256], pb[256];
static int      npal, sort_ch, since_pal;
typedef struct { int lo, n; uint32_t pix; int range, ch; } box_t;

static int chan(uint16_t k, int c) { return (k >> (10 - 5 * c)) & 31; }
static int cmp_key(const void* a, const void* b) { return chan(*(const uint16_t*)a, sort_ch) - chan(*(const uint16_t*)b, sort_ch); }
static void box_stat(box_t* b) {
  int mn[3] = {31, 31, 31}, mx[3] = {0, 0, 0}; b->pix = 0;
  for (int i = b->lo; i < b->lo + b->n; i++) {
    b->pix += hist[keys[i]];
    for (int c = 0; c < 3; c++) { const int v = chan(keys[i], c); if (v < mn[c]) mn[c] = v; if (v > mx[c]) mx[c] = v; }
  }
  b->range = 0; b->ch = 0;
  for (int c = 0; c < 3; c++) if (mx[c] - mn[c] > b->range) { b->range = mx[c] - mn[c]; b->ch = c; }
}
static int key_of(uint16_t c) { return ((c >> 11) << 10) | (((c >> 6) & 31) << 5) | (c & 31); }

static void build_palette(const uint16_t* src) {
  int nk = 0, nb = 1; box_t box[256];
  memset(hist, 0, sizeof hist);
  for (int i = 0; i < SRC_W * SRC_H; i++) if (!hist[key_of(src[i])]++) keys[nk++] = (uint16_t)key_of(src[i]);
  box[0].lo = 0; box[0].n = nk; box_stat(&box[0]);
  while (nb < 256) {
    int best = -1; double score = 0;
    for (int i = 0; i < nb; i++) { const double s = (double)box[i].range * box[i].pix; if (box[i].n > 1 && s > score) { score = s; best = i; } }
    if (best < 0) break;
    box_t* b = &box[best];
    sort_ch = b->ch; qsort(keys + b->lo, (size_t)b->n, 2, cmp_key);
    uint32_t acc = 0; int cut = 1;
    for (; cut < b->n - 1; cut++) { acc += hist[keys[b->lo + cut - 1]]; if (acc >= b->pix / 2) break; }
    box[nb].lo = b->lo + cut; box[nb].n = b->n - cut; b->n = cut;
    box_stat(b); box_stat(&box[nb]); nb++;
  }
  memset(pal, 0, sizeof pal);
  for (int i = 0; i < nb; i++) {
    uint64_t s[3] = {0, 0, 0}, n = 0;
    for (int j = box[i].lo; j < box[i].lo + box[i].n; j++) {
      const uint32_t h = hist[keys[j]]; n += h;
      for (int c = 0; c < 3; c++) s[c] += (uint64_t)h * chan(keys[j], c);
    }
    if (!n) n = 1;
    pr[i] = (uint8_t)((s[0] * 255 + n * 31 / 2) / (n * 31));
    pg[i] = (uint8_t)((s[1] * 255 + n * 31 / 2) / (n * 31));
    pb[i] = (uint8_t)((s[2] * 255 + n * 31 / 2) / (n * 31));
    pal[i] = (uint16_t)((pr[i] >> 3) << 11 | (pg[i] >> 2) << 5 | (pb[i] >> 3));
  }
  npal = nb; since_pal = 0; memset(lut, -1, sizeof lut);
}
static int nearest(int r, int g, int b) {
  const int k = (r >> 3) << 10 | (g >> 3) << 5 | (b >> 3);
  if (lut[k] < 0) {
    int best = 0, bd = 1 << 30;
    for (int i = 0; i < npal; i++) {
      const int dr = r - pr[i], dg = g - pg[i], db = b - pb[i], d = 2 * dr * dr + 4 * dg * dg + db * db;
      if (d < bd) { bd = d; best = i; }
    }
    lut[k] = (int16_t)best;
  }
  return lut[k];
}
// rata-rata selisih warna sampel terhadap palet sekarang (besar = adegan sudah berubah)
static int pal_error(const uint16_t* src) {
  long sum = 0; int n = 0;
  for (int i = 0; i < SRC_W * SRC_H; i += 37, n++) {
    const uint16_t c = src[i];
    const int r = (c >> 11) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31, p = nearest(r, g, b);
    sum += abs(r - pr[p]) + abs(g - pg[p]) + abs(b - pb[p]);
  }
  return (int)(sum / n);
}
static void convert(const uint8_t* src8) {
  const uint16_t* src = (const uint16_t*)src8;
  since_pal++;
  if (!npal || (since_pal > 8 && pal_error(src) > 20) || (since_pal > 90 && pal_error(src) > 14)) build_palette(src);
  for (int y = 0; y < SRC_H; y++) {
    const uint16_t* s = src + y * SRC_W; uint8_t* d = out_pix + y * VF_W;
    for (int x = 0; x < SRC_W; x++) {
      const uint16_t c = s[x];
      const int dd = (bayer[y & 3][x & 3] - 7) / 2;          // dither tipis supaya gradasi kulit tidak berpita
      int r = (c >> 11) * 255 / 31 + dd, g = ((c >> 5) & 63) * 255 / 63 + dd, b = (c & 31) * 255 / 31 + dd;
      r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
      d[x] = (uint8_t)nearest(r, g, b);
    }
  }
}

''' + txt[VP][b:]
sub(VP, "  pal_cube();\n", "")
sub(VP, '"%s -v error -nostdin -threads 1 -probesize 262144 -analyzeduration 0 -skip_loop_filter all %s -flags2 fast -noautorotate',
        '"%s -v error -nostdin -threads 1 -probesize 262144 -analyzeduration 0 %s -noautorotate')
sub(VP, "flags=fast_bilinear,pad", "flags=bilinear,pad")
sub(VP, 'ff, heavy ? "-skip_frame noref" : "",', 'ff, heavy ? "-skip_loop_filter all -flags2 fast -skip_frame noref" : "",')

# ---- ESP32-S3: perbesar halus + loading komet ----
sub(SP, "// true = sempat menampilkan frame. err terisi", r'''// VID_HALUS_V1: rata-rata dua warna RGB565, dan loading video = 3 komet (boot_loader_core.h) + ikon play.
static inline uint16_t vidAvg(uint16_t a, uint16_t b){ return (uint16_t)(((a & 0xF7DE) >> 1) + ((b & 0xF7DE) >> 1) + (a & b & 0x0821)); }
static void vidLoaderDraw(LGFX_Sprite& g, float t){
  BlParams p; blParams(t, p);
  const uint16_t c0 = bootRGB(250,62,4), c1 = bootRGB(255,205,185);
  const float fade = t < 0.3f ? t / 0.3f : 1.0f;
  g.fillSprite(0x0000);
  for(int y = -BL_EXT; y <= BL_EXT; y++) for(int x = -BL_EXT; x <= BL_EXT; x++){
    float m; const float a = blPixel((float)x, (float)y, p, &m) * fade;
    if(a > 0.01f) g.drawPixel(BL_EXT + x, BL_EXT + y, lerpColor565(0x0000, lerpColor565(c0, c1, m), a));
  }
  g.fillTriangle(BL_EXT - 3, BL_EXT - 5, BL_EXT - 3, BL_EXT + 5, BL_EXT + 5, BL_EXT, lerpColor565(0x0000, 0xFFFF, fade));
}

// true = sempat menampilkan frame. err terisi''')
sub(SP, '''    display.setTextSize(2); display.setTextColor(TFT_WHITE);
    display.setCursor(GX + 20, GY + 88); display.print("Menjalankan di Luckfox...");
''', '''    LGFX_Sprite vidSpr(&display);   // VID_HALUS_V1
    bool vidSprOk = false;
    if(emuSys == 3){ vidSpr.setPsram(true); vidSpr.setColorDepth(16); vidSprOk = vidSpr.createSprite(2 * BL_EXT + 1, 2 * BL_EXT + 1) != nullptr; }
    display.setTextColor(TFT_WHITE);
    if(vidSprOk){
      display.setTextSize(1);
      display.setCursor((display.width() - 12 * 6) / 2, display.height() / 2 + BL_EXT + 14); display.print("Memuat video");
    } else {
      display.setTextSize(2);
      display.setCursor(GX + 20, GY + 88); display.print("Menjalankan di Luckfox...");
    }
''')
sub(SP, "      if(!played){   // VID_LOAD_V1\n", '''      if(!played && vidSprOk){   // VID_HALUS_V1
        static uint32_t ldAt = 0;
        if(millis() - ldAt >= 16){
          ldAt = millis();
          vidLoaderDraw(vidSpr, (float)(ldAt - t0) / 1000.0f);
          display.waitDMA();
          vidSpr.pushSprite(display.width() / 2 - BL_EXT, display.height() / 2 - BL_EXT);
        }
      }
      if(!played && !vidSprOk){   // VID_LOAD_V1
''')
sub(SP, "got = lfxReap(100);", "got = lfxReap((!played && vidSprOk) ? 16 : 100);")
sub(SP, "} else got = doomLfxXfer(btn, shown, 100);", "} else got = doomLfxXfer(btn, shown, (!played && vidSprOk) ? 16 : 100);")
sub(SP, '''          for(int j = 0; j < 6; j++){
            const uint8_t* line = src + (r + j * 2 / 3) * VF_W;
            for(int x = 0; x < VF_W; x += 2){
              const uint16_t a = palx[line[x]], b = palx[line[x + 1]];
              *o++ = a; *o++ = a; *o++ = b;
            }
          }
''', '''          static const uint8_t ra[6] = { 0, 0, 1, 2, 2, 3 }, rb[6] = { 0, 1, 1, 2, 3, 3 };   // VID_HALUS_V1
          for(int j = 0; j < 6; j++){
            const uint8_t* la = src + (r + ra[j]) * VF_W;
            const uint8_t* lb = src + (r + rb[j]) * VF_W;
            for(int x = 0; x < VF_W; x += 2){
              uint16_t a = __builtin_bswap16(palx[la[x]]), b = __builtin_bswap16(palx[la[x + 1]]);
              if(la != lb){ a = vidAvg(a, __builtin_bswap16(palx[lb[x]])); b = vidAvg(b, __builtin_bswap16(palx[lb[x + 1]])); }
              *o++ = __builtin_bswap16(a); *o++ = __builtin_bswap16(vidAvg(a, b)); *o++ = __builtin_bswap16(b);
            }
          }
''')

for p, t in txt.items():
    p.write_text(t, encoding="utf-8", errors="surrogateescape")
print("OK: VID_HALUS_V1 terpasang.")

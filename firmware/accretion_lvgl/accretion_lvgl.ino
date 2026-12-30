// Accretion v3 - uji LVGL penuh (HIGH PERFORMANCE). Firmware terpisah, bukan pengganti firmware HP.
// Layar ST7796 480x320 (SPI DMA) + sentuh FT6236. Pin sama dengan display_conf.h (Accretion v3).
// Tombol BOOT ditahan 2 detik: balik ke firmware di slot OTA lain. Tekan singkat: ganti clock SPI 80 -> 60 -> 40 MHz (kalau layar bergaris/korup di 80).
#include <Arduino.h>
#include <Wire.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <Preferences.h>
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <lvgl.h>

#define SCR_W 480
#define SCR_H 320
#define BUF_LINES 48
#define PIN_TOUCH_SDA 6
#define PIN_TOUCH_SCL 7
#define TOUCH_ADDR 0x38
#define PIN_BOOT 0

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ST7796 panel;
  lgfx::Bus_SPI bus;
  lgfx::Light_PWM light;
public:
  LGFX() {
    { auto c = bus.config();
      c.spi_host = SPI2_HOST; c.spi_mode = 0;
      c.freq_write = 80000000; c.freq_read = 16000000;
      c.spi_3wire = false; c.use_lock = true; c.dma_channel = SPI_DMA_CH_AUTO;
      c.pin_sclk = 12; c.pin_mosi = 11; c.pin_miso = 13; c.pin_dc = 2;
      bus.config(c); panel.setBus(&bus); }
    { auto c = panel.config();
      c.pin_cs = 10; c.pin_rst = 14; c.pin_busy = -1;
      c.memory_width = 320; c.memory_height = 480;
      c.panel_width = 320; c.panel_height = 480;
      c.invert = true; c.rgb_order = false; c.bus_shared = false;
      panel.config(c); }
    { auto c = light.config();
      c.pin_bl = 21; c.freq = 44100; c.pwm_channel = 7;
      light.config(c); panel.setLight(&light); }
    setPanel(&panel);
  }
  void setSpiHz(uint32_t hz) {
    auto c = bus.config(); c.freq_write = hz; bus.config(c);
  }
};

static LGFX tft;
static const uint32_t SPI_PRESET[] = { 80000000, 60000000, 40000000 };
static int spiIdx = 0;
static lv_obj_t *lblSpi, *lblMem;

// ---------------- driver LVGL ----------------
static uint32_t tickCb() { return millis(); }

static void flushCb(lv_display_t *disp, const lv_area_t *a, uint8_t *px) {
  int32_t w = lv_area_get_width(a), h = lv_area_get_height(a);
  lv_draw_sw_rgb565_swap(px, w * h);          // panel minta big-endian
  // DMA: CPU lanjut menggambar buffer kedua selagi buffer ini dikirim
  tft.pushImageDMA(a->x1, a->y1, w, h, (lgfx::swap565_t *)px);
  lv_display_flush_ready(disp);
}

static void touchCb(lv_indev_t *, lv_indev_data_t *data) {
  uint8_t b[5];
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write((uint8_t)0x02);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(TOUCH_ADDR, 5) != 5) {
    data->state = LV_INDEV_STATE_RELEASED;
    return;
  }
  for (int i = 0; i < 5; i++) b[i] = Wire.read();
  int n = b[0] & 0x0F;
  if (n < 1 || n > 2) { data->state = LV_INDEV_STATE_RELEASED; return; }
  int rx = ((b[1] & 0x0F) << 8) | b[2];       // ruang native portrait 320x480
  int ry = ((b[3] & 0x0F) << 8) | b[4];
  data->point.x = constrain(ry, 0, SCR_W - 1);        // rotasi 1 (landscape)
  data->point.y = constrain(319 - rx, 0, SCR_H - 1);
  data->state = LV_INDEV_STATE_PRESSED;
}

// ---------------- OTA0 <-> OTA1 ----------------
// Memakai catatan NVS "otaguard" yang sama dengan firmware HP (ota_check_renphone.ino).
static const esp_partition_t *otherSlot() {
  const esp_partition_t *run = esp_ota_get_running_partition();
  const esp_partition_t *o = esp_ota_get_next_update_partition(run);
  esp_app_desc_t d;
  if (!o || o == run || esp_ota_get_partition_description(o, &d) != ESP_OK) return NULL;
  return o;
}

static void guardClear(bool rolledBack) {
  Preferences p;
  if (!p.begin("otaguard", false)) return;
  if (p.getUChar("pend", 0)) { p.putUChar("pend", 0); p.putUChar("tries", 0); }
  if (rolledBack) p.putUChar("rbmsg", 1);
  p.end();
}

static bool backToPhone(bool rolledBack) {
  const esp_partition_t *o = otherSlot();
  if (!o || esp_ota_set_boot_partition(o) != ESP_OK) return false;   // image diverifikasi
  guardClear(rolledBack);
  ESP.restart();
  return true;
}

// Crash berulang sebelum sempat sehat -> otomatis balik
static void guardBoot() {
  Preferences p;
  if (!p.begin("otaguard", false)) return;
  uint8_t t = 0;
  if (p.getUChar("pend", 0)) { t = p.getUChar("tries", 0) + 1; p.putUChar("tries", t); }
  p.end();
  if (t > 3) backToPhone(true);
}

static void showInfo(const char *title, const char *text) {
  lv_obj_t *box = lv_msgbox_create(NULL);
  lv_msgbox_add_title(box, title);
  lv_msgbox_add_text(box, text);
  lv_msgbox_add_close_button(box);
}

static void backYes(lv_event_t *) {
  if (!backToPhone(false)) showInfo("Gagal", "Slot OTA lain kosong atau rusak.");
}

static void backAsk(lv_event_t *) {
  lv_obj_t *box = lv_msgbox_create(NULL);
  lv_msgbox_add_title(box, "Balik ke firmware HP?");
  lv_msgbox_add_text(box, "Perangkat akan restart ke slot OTA lain.");
  lv_msgbox_add_close_button(box);
  lv_obj_t *yes = lv_msgbox_add_footer_button(box, "Ya, balik");
  lv_obj_add_event_cb(yes, backYes, LV_EVENT_CLICKED, NULL);
}

// ---------------- UI ----------------
static void updateSpiLabel() {
  if (lblSpi) lv_label_set_text_fmt(lblSpi, "SPI %d MHz", (int)(SPI_PRESET[spiIdx] / 1000000));
}

static void nextSpi() {
  spiIdx = (spiIdx + 1) % 3;
  tft.waitDMA();
  tft.endWrite();
  tft.setSpiHz(SPI_PRESET[spiIdx]);
  tft.startWrite();
  updateSpiLabel();
  lv_obj_invalidate(lv_screen_active());
}

static void appClicked(lv_event_t *e) {
  const char *name = (const char *)lv_event_get_user_data(e);
  lv_obj_t *box = lv_msgbox_create(NULL);
  lv_msgbox_add_title(box, name);
  lv_msgbox_add_text(box, "Sentuhan OK. Ini tombol contoh untuk uji LVGL.");
  lv_msgbox_add_close_button(box);
}

static void buildHome(lv_obj_t *tab) {
  static const struct { const char *icon, *name; uint32_t color; } APPS[] = {
    { LV_SYMBOL_CALL, "Telepon", 0x22A861 },   { LV_SYMBOL_ENVELOPE, "Chat", 0x2F80ED },
    { LV_SYMBOL_AUDIO, "Musik", 0xE04F5F },    { LV_SYMBOL_IMAGE, "Galeri", 0xB455D6 },
    { LV_SYMBOL_PLAY, "Video", 0xE8842C },     { LV_SYMBOL_DIRECTORY, "Berkas", 0xC99A16 },
    { LV_SYMBOL_WIFI, "WiFi", 0x1A9FB0 },      { LV_SYMBOL_LOOP, "Kembali", 0xC0392B },
  };
  lv_obj_set_flex_flow(tab, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_flex_align(tab, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_remove_flag(tab, LV_OBJ_FLAG_SCROLLABLE);
  for (auto &a : APPS) {
    lv_obj_t *btn = lv_button_create(tab);
    lv_obj_set_size(btn, 100, 108);
    lv_obj_set_style_bg_color(btn, lv_color_hex(a.color), 0);
    lv_obj_set_style_radius(btn, 18, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);       // bayangan = mahal
    lv_obj_add_event_cb(btn, strcmp(a.name, "Kembali") ? appClicked : backAsk, LV_EVENT_CLICKED, (void *)a.name);
    lv_obj_t *ic = lv_label_create(btn);
    lv_label_set_text(ic, a.icon);
    lv_obj_set_style_text_font(ic, &lv_font_montserrat_28, 0);
    lv_obj_align(ic, LV_ALIGN_CENTER, 0, -12);
    lv_obj_t *tx = lv_label_create(btn);
    lv_label_set_text(tx, a.name);
    lv_obj_align(tx, LV_ALIGN_BOTTOM_MID, 0, 4);
  }
}

static void buildList(lv_obj_t *tab) {
  lv_obj_set_style_pad_all(tab, 0, 0);
  lv_obj_remove_flag(tab, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t *list = lv_list_create(tab);
  lv_obj_set_size(list, lv_pct(100), lv_pct(100));
  lv_obj_set_style_radius(list, 0, 0);
  char s[32];
  for (int i = 1; i <= 60; i++) {
    snprintf(s, sizeof(s), "Item nomor %d - uji scroll", i);
    lv_list_add_button(list, (i & 1) ? LV_SYMBOL_AUDIO : LV_SYMBOL_IMAGE, s);
  }
}

static void animX(void *o, int32_t v) { lv_obj_set_x((lv_obj_t *)o, v); }
static void animY(void *o, int32_t v) { lv_obj_set_y((lv_obj_t *)o, v); }
static void animArc(void *o, int32_t v) { lv_arc_set_value((lv_obj_t *)o, v); }

static void startAnim(void *obj, lv_anim_exec_xcb_t cb, int from, int to, int ms) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, obj);
  lv_anim_set_exec_cb(&a, cb);
  lv_anim_set_values(&a, from, to);
  lv_anim_set_duration(&a, ms);
  lv_anim_set_playback_duration(&a, ms);
  lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
  lv_anim_start(&a);
}

static void buildAnim(lv_obj_t *tab) {
  lv_obj_set_style_pad_all(tab, 0, 0);
  lv_obj_remove_flag(tab, LV_OBJ_FLAG_SCROLLABLE);
  static const uint32_t COL[] = { 0xE04F5F, 0x2F80ED, 0x22A861, 0xE8842C, 0xB455D6 };
  for (int i = 0; i < 5; i++) {
    lv_obj_t *o = lv_obj_create(tab);
    lv_obj_set_size(o, 36, 36);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(COL[i]), 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    startAnim(o, animX, 8, 300, 900 + i * 170);
    startAnim(o, animY, 6, 230, 700 + i * 130);
  }
  lv_obj_t *arc = lv_arc_create(tab);
  lv_obj_set_size(arc, 120, 120);
  lv_obj_align(arc, LV_ALIGN_RIGHT_MID, -14, 0);
  lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
  startAnim(arc, animArc, 0, 100, 1500);
}

static void brightCb(lv_event_t *e) {
  tft.setBrightness(lv_slider_get_value((lv_obj_t *)lv_event_get_target(e)));
}
static void spiBtnCb(lv_event_t *) { nextSpi(); }
static void memTimer(lv_timer_t *) {
  lv_label_set_text_fmt(lblMem, "RAM internal bebas: %u KB\nPSRAM bebas: %u KB\nCPU: %u MHz",
    (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
    (unsigned)(ESP.getFreePsram() / 1024), (unsigned)getCpuFrequencyMhz());
}

static void buildInfo(lv_obj_t *tab) {
  lv_obj_set_flex_flow(tab, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(tab, 14, 0);
  lv_obj_t *t = lv_label_create(tab);
  lv_label_set_text(t, "Accretion v3 - LVGL HP");
  lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
  lblMem = lv_label_create(tab);
  lv_obj_t *back = lv_button_create(tab);
  lv_obj_set_style_bg_color(back, lv_color_hex(0xC0392B), 0);
  lv_label_set_text(lv_label_create(back), LV_SYMBOL_LOOP " Balik ke firmware HP");
  lv_obj_add_event_cb(back, backAsk, LV_EVENT_CLICKED, NULL);
  lv_obj_t *btn = lv_button_create(tab);
  lblSpi = lv_label_create(btn);
  updateSpiLabel();
  lv_obj_add_event_cb(btn, spiBtnCb, LV_EVENT_CLICKED, NULL);
  lv_label_set_text(lv_label_create(tab), "Kecerahan");
  lv_obj_t *sl = lv_slider_create(tab);
  lv_obj_set_width(sl, lv_pct(90));
  lv_slider_set_range(sl, 10, 255);
  lv_slider_set_value(sl, 200, LV_ANIM_OFF);
  lv_obj_add_event_cb(sl, brightCb, LV_EVENT_VALUE_CHANGED, NULL);
  lv_timer_create(memTimer, 1000, NULL);
  memTimer(NULL);
}

static void buildUi() {
  lv_obj_t *tv = lv_tabview_create(lv_screen_active());
  lv_tabview_set_tab_bar_position(tv, LV_DIR_BOTTOM);
  lv_tabview_set_tab_bar_size(tv, 44);
  buildHome(lv_tabview_add_tab(tv, LV_SYMBOL_HOME " Home"));
  buildList(lv_tabview_add_tab(tv, LV_SYMBOL_LIST " Daftar"));
  buildAnim(lv_tabview_add_tab(tv, LV_SYMBOL_PLAY " Animasi"));
  buildInfo(lv_tabview_add_tab(tv, LV_SYMBOL_SETTINGS " Info"));
}

// ---------------- setup / loop ----------------
void setup() {
  Serial.begin(115200);
  guardBoot();
  setCpuFrequencyMhz(240);
  pinMode(PIN_BOOT, INPUT_PULLUP);
  Wire.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL, 400000);
  Wire.setTimeOut(10);

  tft.init();
  tft.setRotation(1);
  tft.setBrightness(200);
  tft.fillScreen(TFT_BLACK);
  tft.initDMA();
  tft.startWrite();           // bus tidak dibagi: transaksi dibiarkan terbuka

  lv_init();
  lv_tick_set_cb(tickCb);

  // dua buffer di RAM internal DMA (jauh lebih cepat daripada PSRAM)
  const size_t bytes = SCR_W * BUF_LINES * 2;
  void *b1 = heap_caps_malloc(bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  void *b2 = heap_caps_malloc(bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!b1 || !b2) {
    while (true) { Serial.println("Gagal alokasi buffer LVGL"); delay(1000); }
  }
  lv_display_t *disp = lv_display_create(SCR_W, SCR_H);
  lv_display_set_flush_cb(disp, flushCb);
  lv_display_set_buffers(disp, b1, b2, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_theme(disp, lv_theme_default_init(disp, lv_palette_main(LV_PALETTE_BLUE),
    lv_palette_main(LV_PALETTE_ORANGE), true, &lv_font_montserrat_14));

  lv_indev_t *indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touchCb);
  lv_timer_set_period(lv_indev_get_read_timer(indev), 10);

  buildUi();
}

void loop() {
  static uint32_t downAt = 0;
  static bool healthy = false;
  if (digitalRead(PIN_BOOT) == LOW) {
    if (!downAt) downAt = millis() | 1;
    else if (millis() - downAt > 2000) {
      if (!backToPhone(false)) showInfo("Gagal", "Slot OTA lain kosong atau rusak.");
      downAt = millis() | 1;
    }
  } else if (downAt) {
    uint32_t held = millis() - downAt;
    if (held > 30 && held < 1000) nextSpi();
    downAt = 0;
  }
  if (!healthy && millis() > 10000) { healthy = true; guardClear(false); }

  uint32_t wait = lv_timer_handler();
  delay(wait > 5 ? 5 : (wait ? wait : 1));
}

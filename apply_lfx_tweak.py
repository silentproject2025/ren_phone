#!/usr/bin/env python3
# LFX_TWEAK_V1: tab "LFX" di Opsi Developer. Jalankan dari akar repo ren_phone.
import sys
D = 'firmware/phone/devopt_renphone.ino'
U = 'firmware/spi_link/luckfox/updater.sh'
def load(p): return open(p, 'rb').read().decode('utf-8', 'surrogateescape').replace('\r\n', '\n')
d, u = load(D), load(U)
if 'LFX_TWEAK_V1' in d + u: sys.exit('Patch sudah terpasang.')
def rep(s, a, b):
    if s.count(a) != 1: sys.exit('Gagal: penanda tidak cocok, tidak ada file yang diubah: ' + a[:60])
    return s.replace(a, b)

# ---------- Luckfox ----------
u = rep(u, "alive()   {", r'''# LFX_TWEAK_V1: pengaturan sysfs dari Opsi Developer. Hanya perintah dalam daftar ini. Semua kembali normal setelah reboot.
TZ0=${TZ0:-/sys/class/thermal/thermal_zone0}; CPUF=${CPUF:-/sys/devices/system/cpu/cpu0/cpufreq}
sysw() { echo "$2" 2>/dev/null >"$1"; }
tstat() {
  echo "$(cat $TZ0/temp 2>/dev/null || echo 0) $(cat $TZ0/mode 2>/dev/null || echo -) $(cat $TZ0/trip_point_0_temp 2>/dev/null || echo 0) $(cat $CPUF/scaling_governor 2>/dev/null || echo -) $(cat $CPUF/scaling_cur_freq 2>/dev/null || echo 0)" >"$UP/tweakst.tmp" && mv -f "$UP/tweakst.tmp" "$UP/tweakst"
}
trips() { sysw $TZ0/trip_point_1_temp "$2"; sysw $TZ0/trip_point_0_temp "$1"; }   # titik kritis (trip 2) tidak disentuh
tweak() {
  c=; v=; read -r c v <"$UP/TWEAK"; rm -f "$UP/TWEAK"; v=$(printf %s "$v" | tr -d '\r')
  case "$c $v" in
    "thermal off") sysw $TZ0/mode disabled ;;
    "thermal on")  sysw $TZ0/mode enabled ;;
    "trip 75") trips 75000 85000 ;;
    "trip 90") trips 90000 100000 ;;
    "trip 100") trips 100000 110000 ;;
    "gov ondemand"|"gov performance") sysw $CPUF/scaling_governor "$v" ;;
    "freq 408000"|"freq 600000"|"freq 816000"|"freq 1104000") sysw $CPUF/scaling_governor userspace; sysw $CPUF/scaling_setspeed "$v" ;;
    "reset 1") sysw $TZ0/mode enabled; trips 75000 85000; sysw $CPUF/scaling_governor ondemand ;;
  esac
  [ "$c" = stat ] || echo "tweak: $c $v" >>"$LOG"
  tstat
}
alive()   {''')
u = rep(u, '"$UP/GALEDIT" "$UP/GALZOOM" #', '"$UP/GALEDIT" "$UP/GALZOOM" "$UP/TWEAK" "$UP/tweakst" #')   # perintah lama tidak boleh jalan setelah boot
u = rep(u, '  [ -f "$UP/PLAY" ] && play\n', '  [ -f "$UP/TWEAK" ] && tweak\n  [ -f "$UP/PLAY" ] && play\n')

# ---------- HP ----------
d = rep(d, '#define DA_IMU_DEC   16\n', '#define DA_LFX       41   // LFX_TWEAK_V1\n#define DA_IMU_DEC   16\n')
d = rep(d, 'void devoptEnter() {', r'''// ---- LFX_TWEAK_V1: pengaturan Luckfox. HP menulis /.update/TWEAK, updater.sh yang menjalankan. ----
struct DvLfx { const char* label; const char* cmd; const char* bahaya; };
static const DvLfx DV_LFX[] = {
  { "Thermal: MATIKAN", "thermal off", "Chip tidak lagi diperlambat saat panas, dan mati darurat 115 C bisa ikut tidak bekerja. Risiko: chip rusak permanen, baterai LiPo menggembung atau terbakar. Jangan ditinggal." },
  { "Thermal: nyalakan", "thermal on", nullptr },
  { "Batas panas 75 C (bawaan)", "trip 75", nullptr },
  { "Batas panas 90 C", "trip 90", "Chip baru diperlambat pada 90 C. Casing bisa sangat panas, umur chip dan baterai berkurang." },
  { "Batas panas 100 C", "trip 100", "Mendekati batas kritis 115 C. Risiko luka bakar, HP mati mendadak, komponen dan baterai rusak." },
  { "CPU otomatis (bawaan)", "gov ondemand", nullptr },
  { "CPU selalu maksimum", "gov performance", "CPU terus di 1104 MHz walau menganggur. Lebih panas dan baterai cepat habis." },
  { "Kunci 408 MHz", "freq 408000", "Luckfox jadi sangat lambat. Video, game, dan kamera bisa patah-patah atau gagal." },
  { "Kunci 600 MHz", "freq 600000", "Luckfox lebih lambat. Video dan game bisa patah-patah." },
  { "Kunci 816 MHz", "freq 816000", "Sedikit lebih lambat dari maksimum." },
  { "Kunci 1104 MHz", "freq 1104000", "CPU terus di clock tertinggi. Lebih panas dan baterai cepat habis." },
  { "Kembalikan semua bawaan", "reset 1", nullptr },
};
#define DV_LFX_N ((int)(sizeof(DV_LFX) / sizeof(DV_LFX[0])))
#define DV_RED 0xF800
static int      dvLfxPend = 0;                 // perintah yang menunggu konfirmasi
static uint32_t dvLfxHold = 0, dvLfxPoll = 0, dvLfxSent = 0;   // mulai ditahan / polling / perintah terkirim
static int      dvLfxTemp = 0, dvLfxTrip = 0, dvLfxFreq = 0;
static char     dvLfxMode[12] = "", dvLfxGov[16] = "";
static bool     dvLfxOk = false;

static bool dvLfxSend(const char* cmd) {
  if (!sdReady || SD_MMC.exists("/.update/TWEAK")) return false;
  File f = SD_MMC.open("/.update/TWEAK.tmp", "w");
  if (!f) return false;
  f.print(cmd); f.print('\n'); f.close();
  if (!SD_MMC.rename("/.update/TWEAK.tmp", "/.update/TWEAK")) return false;
  dvLfxSent = millis();
  return true;
}
static void dvLfxRead() {
  if (!sdReady) return;
  File f = SD_MMC.open("/.update/tweakst", "r");
  if (!f) return;
  char b[96]; int n = f.read((uint8_t*)b, sizeof(b) - 1); f.close();
  if (n <= 0) return;
  b[n] = 0;
  dvLfxOk = sscanf(b, "%d %11s %d %15s %d", &dvLfxTemp, dvLfxMode, &dvLfxTrip, dvLfxGov, &dvLfxFreq) == 5;
}
static void dvLfxTick() {                      // tiap 1,5 dtk selagi tab LFX terbuka
  if (millis() - dvLfxPoll < 1500UL) return;
  dvLfxPoll = millis();
  if (!sdReady) return;
  if (SD_MMC.exists("/.update/TWEAK")) {       // belum diambil; batalkan supaya tidak jalan belakangan tanpa disadari
    if (millis() - dvLfxSent > 10000UL) { SD_MMC.remove("/.update/TWEAK"); dvLfxOk = false; showToast(RPTR("Luckfox tidak merespons")); }
  } else { dvLfxRead(); dvLfxSend("stat"); }
  needRedraw = true;
}
static void dvLfxDo(int i) {
  if (SD_MMC.exists("/.update/TWEAK")) SD_MMC.remove("/.update/TWEAK");
  showToast(dvLfxSend(DV_LFX[i].cmd) ? RPTR("Dikirim ke Luckfox") : RPTR("Gagal mengirim"));
}
static int dvDrawLfx(LGFX_Sprite& s, int y0) {
  int y = y0 + 4;
  char a[64];
  s.setTextSize(1);
  if (!dvLfxOk) {
    s.setTextColor(T().subtext); s.setCursor(10, y); s.print(RPTR("Menunggu Luckfox (perlu updater baru)")); y += 24;
  } else {
    const bool off = strcmp(dvLfxMode, "disabled") == 0;
    snprintf(a, sizeof(a), "Suhu %d C   CPU %d MHz", dvLfxTemp / 1000, dvLfxFreq / 1000);
    s.setTextColor(dvLfxTemp >= 75000 ? DV_RED : T().text); s.setCursor(10, y); s.print(a); y += 14;
    snprintf(a, sizeof(a), "Thermal %s, batas %d C, %s", off ? "MATI" : "aktif", dvLfxTrip / 1000, dvLfxGov);
    s.setTextColor(off || dvLfxTrip > 75000 ? DV_RED : T().subtext); s.setCursor(10, y); s.print(a); y += 20;
  }
  for (int i = 0; i < DV_LFX_N; i++) {
    const int x = 8, w = SCR_W - 16, h = 26;
    if (y + h > dvViewTop() && y < dvViewBottom()) {
      nyxAaRR(s, x, y, w, h, h / 2, blend565(T().bg, T().text, 30));
      if (DV_LFX[i].bahaya) nyxAaRRRing(s, x, y, w, h, h / 2, DV_RED);
      s.setTextColor(DV_LFX[i].bahaya ? DV_RED : T().text);
      s.setCursor(x + (w - (int)strlen(DV_LFX[i].label) * 6) / 2, y + (h - 8) / 2); s.print(DV_LFX[i].label);
      dvHit(x, y, w, h, DA_LFX, i, false);
    }
    y += h + 6;
  }
  s.setTextColor(T().subtext); s.setCursor(10, y + 2); s.print(RPTR("Semua kembali bawaan setelah reboot."));
  return y + 20 - y0;
}
static void dvLfxModal(LGFX_Sprite& s) {
  const DvLfx& c = DV_LFX[dvLfxPend];
  const int w = SCR_W - 24, x = 12;
  const int h = 40 + dvWrapH(w - 24, 11, c.bahaya) + 56, y = (SCR_H - h) / 2;
  nyxAaRR(s, x, y, w, h, 14, 0x3000);
  nyxAaRRRing(s, x, y, w, h, 14, DV_RED);
  s.setTextSize(2); s.setTextColor(DV_RED); s.setCursor(x + 12, y + 10); s.print(RPTR("BAHAYA"));
  s.setTextSize(1); s.setCursor(x + 90, y + 14); s.print(c.label);
  dvWrap(s, x + 12, y + 36, w - 24, 11, 12, c.bahaya, 0xFFFF);
  const int bw = (w - 36) / 2, by = y + h - 40;
  const float p = dvLfxHold ? min(1.0f, (millis() - dvLfxHold) / 5000.0f) : 0.0f;
  nyxAaRR(s, x + 12, by, bw, 30, 12, blend565(T().bg, T().text, 40));
  s.setTextColor(T().text); s.setCursor(x + 12 + (bw - 30) / 2, by + 11); s.print(RPTR("Batal"));
  s.fillRect(x + 24 + bw, by, (int)(bw * p), 30, DV_RED);
  nyxAaRRRing(s, x + 24 + bw, by, bw, 30, 12, DV_RED);
  s.setTextColor(0xFFFF); s.setCursor(x + 24 + bw + (bw - 66) / 2, by + 11); s.print(RPTR("Tahan 5 dtk"));
  dvHitN = 0;
  dvHit(x + 12, by, bw, 30, DA_CANCEL, 0, true);
  dvHit(x + 24 + bw, by, bw, 30, DA_OK, 0, true);
}

void devoptEnter() {''')
d = rep(d, 'const int w = (SCR_W - 16 - 12) / 3;', 'const int w = (SCR_W - 16 - 18) / 4;')
d = rep(d, 'const char* nm[3] = { "Pin", "Sensor", "Tes" };', 'const char* nm[4] = { "Pin", "Sensor", "Tes", "LFX" };')
d = rep(d, 'for (int i = 0; i < 3; i++) {\n    int xx = 8 + i * (w + 6);', 'for (int i = 0; i < 4; i++) {\n    int xx = 8 + i * (w + 6);')
d = rep(d, '(dvTab == 1) ? dvDrawSensor(s, y0) : dvDrawAqc(s, y0);', '(dvTab == 1) ? dvDrawSensor(s, y0) : (dvTab == 2) ? dvDrawAqc(s, y0) : dvDrawLfx(s, y0);')
d = rep(d, '  if (!dvModal) return;\n  const int w = SCR_W - 40, x = 20;', '  if (!dvModal) return;\n  if (dvModal == 3) { dvLfxModal(s); return; }\n  const int w = SCR_W - 40, x = 20;')
d = rep(d, '    case DA_CANCEL: dvModal = 0; break;\n', '''    case DA_LFX:
      if (arg < 0 || arg >= DV_LFX_N) break;
      if (DV_LFX[arg].bahaya) { dvLfxPend = arg; dvLfxHold = 0; dvModal = 3; } else dvLfxDo(arg);
      break;
    case DA_CANCEL: dvModal = 0; dvLfxHold = 0; break;
''')
d = rep(d, '  if (curScreen() != SCR_DEVOPT) return;\n', '''  if (curScreen() != SCR_DEVOPT) { dvLfxHold = 0; return; }
  if (dvTab == 3) dvLfxTick();
  if (dvModal == 3 && dvLfxHold) {             // tombol merah sedang ditahan
    needRedraw = true;
    if (millis() - dvLfxHold >= 5000UL) { dvLfxHold = 0; dvModal = 0; dvLfxDo(dvLfxPend); }
  }
''')
d = rep(d, '    if (dvModal) { if (h >= 0) dvDoAction(dvHits[h].act, dvHits[h].arg); return; }\n', '''    if (dvModal == 3) {
      if (h >= 0 && dvHits[h].act == DA_OK) dvLfxHold = millis();
      else if (h >= 0) dvDoAction(dvHits[h].act, dvHits[h].arg);
      needRedraw = true; return;
    }
    if (dvModal) { if (h >= 0) dvDoAction(dvHits[h].act, dvHits[h].arg); return; }
''')
d = rep(d, '  if (!held) {                                                   // jari diangkat\n', '''  if (dvModal == 3) {                          // lepas atau geser keluar tombol = batal menahan
    const int h = held ? dvFindHit(x, y) : -1;
    if (h < 0 || dvHits[h].act != DA_OK) dvLfxHold = 0;
    needRedraw = true;
    if (!held) dvTouching = false;
    return;
  }
  if (!held) {                                                   // jari diangkat
''')
for p, s in ((D, d), (U, u)): open(p, 'wb').write(s.encode('utf-8', 'surrogateescape'))
print('OK: tab LFX sudah dipatch.')

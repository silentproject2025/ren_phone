#!/usr/bin/env python3
# LFXU_APP_V1: tombol update Luckfox pindah dari HWmonitor ke app Update (tab "Luckfox").
# Jalankan dari folder repo:  python3 apply_lfx_update_app.py
import sys

PH, OTA = "firmware/phone/phone.ino", "firmware/phone/ota_check_renphone.ino"
src = {p: open(p, encoding="utf-8", newline="").read() for p in (PH, OTA)}
if "LFXU_APP_V1" in src[PH]:
    sys.exit("Sudah pernah diterapkan.")

def rep(p, old, new):
    s = src[p]
    if "\r\n" in s:
        old, new = old.replace("\n", "\r\n"), new.replace("\n", "\r\n")
    if s.count(old) != 1:
        sys.exit("GAGAL (%dx cocok) di %s:\n%s\nTidak ada file yang diubah." % (s.count(old), p, old))
    src[p] = s.replace(old, new)

# --- tab ketiga di app Update ---
rep(PH, '''static void updDrawTabs(LGFX_Sprite& s){
  int hw = (U4_W-4)/2;
  const char* names[2] = { "WiFi", "SD Card" };
  for(int i=0;i<2;i++){''', '''// LFXU_APP_V1: tab Luckfox di app Update
#if RP_LFX_LINK
#define U4_NTAB 3
void lfxUpdateTap();
int lfxUpdatePending();
static void updDrawLfxTab(LGFX_Sprite& s){
  iosRR(s, U4_X, U4_BODY_Y, U4_W, 40, 10, T().surface);
  s.setTextColor(T().text);    s.setCursor(U4_X+12, U4_BODY_Y+9);  s.print("Luckfox");
  s.setTextColor(T().subtext); s.setCursor(U4_X+12, U4_BODY_Y+23); s.print(RPTR("Program & updater di SD Luckfox"));
  const int n = lfxUpdatePending();
  iosRR(s, U4_X, U4_CTA_Y, U4_W, U4_CTA_H, 10, T().accent);
  s.setTextColor(T().bg);
  String label = n ? String(RPTR("Pasang")) + " " + n + " update" : String(RPTR("Cek update"));
  updCenterText(s, U4_X, U4_W, U4_CTA_Y+(U4_CTA_H-8)/2, label.c_str());
}
#else
#define U4_NTAB 2
#endif
static void updDrawTabs(LGFX_Sprite& s){
  int hw = (U4_W-4*(U4_NTAB-1))/U4_NTAB;
  const char* names[3] = { "WiFi", "SD Card", "Luckfox" };
  for(int i=0;i<U4_NTAB;i++){''')

rep(PH, '''    if(updTab == 0) updDrawWifiTab(s); else updDrawSdTab(s);''',
'''    if(updTab == 0) updDrawWifiTab(s);
#if RP_LFX_LINK
    else if(updTab == 2) updDrawLfxTab(s);
#endif
    else updDrawSdTab(s);''')

rep(PH, '''    int hw = (U4_W-4)/2;
    int t = (x < U4_X+hw+2) ? 0 : 1;
    if(t != updTab){''', '''    int hw = (U4_W-4*(U4_NTAB-1))/U4_NTAB;
    int t = constrain((x-U4_X)/(hw+4), 0, U4_NTAB-1);
    if(t != updTab){''')

rep(PH, '''  // tab SD Card
  int per = updSdPer();''', '''#if RP_LFX_LINK
  if(updTab == 2){
    if(y>=U4_CTA_Y-2 && y<=U4_CTA_Y+U4_CTA_H) lfxUpdateTap();
    return;
  }
#endif

  // tab SD Card
  int per = updSdPer();''')

# --- hapus tombol dari HWmonitor ---
rep(PH, '''    if(hwmonTab==1){ lfxUpdateTap(); return; }   // LFX_UPDATE_V1''',
'''    if(hwmonTab==1) return;   // LFXU_APP_V1: update pindah ke app Update''')

rep(PH, '''    nyxAaRR(s, SCR_W - 168, 24, 78, 18, 9, pc);
    s.setTextColor(T().accent); s.setCursor(SCR_W - 168 + (78 - (int)s.textWidth(ts)) / 2, 29); s.print(ts);''',
'''    if (hwmonTab != 1) {   // LFXU_APP_V1: tab Luckfox tidak punya tombol ini lagi
    nyxAaRR(s, SCR_W - 168, 24, 78, 18, 9, pc);
    s.setTextColor(T().accent); s.setCursor(SCR_W - 168 + (78 - (int)s.textWidth(ts)) / 2, 29); s.print(ts);
    }''')
rep(PH, '''#if RP_LFX_LINK
    if (hwmonTab == 1) ts = "Update";            // LFX_UPDATE_V1
#endif
''', '')

# --- status "ada update" dipakai label tombol ---
rep(OTA, '''// Ketuk 1: cek. Ketuk 2 (dalam 8 dtk): pasang semua yang berubah.
void lfxUpdateTap() {
  static uint32_t until = 0;
  needRedraw = true;
  if (until && millis() < until) {
    until = 0;''', '''// Ketuk 1: cek. Ketuk 2: pasang semua yang berubah.
int lfxUpdatePending() {   // LFXU_APP_V1
  int n = 0;
  for (auto& it : lfxuItems) if (it.size) n++;
  return n;
}
void lfxUpdateTap() {
  needRedraw = true;
  if (lfxUpdatePending()) {''')
rep(OTA, '''  until = 0;
  if (!wifiConnected)''', '''  if (!wifiConnected)''')
rep(OTA, '''  until = millis() + 8000;
''', '')

for p, t in src.items():
    open(p, "w", encoding="utf-8", newline="").write(t)
print("OK: tombol update Luckfox sudah pindah ke app Update.")

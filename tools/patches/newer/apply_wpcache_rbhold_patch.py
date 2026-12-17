#!/usr/bin/env python3
# LFX_WPCACHE_V1 + DOOM_RB_HOLD_V1. Jalankan dari root repo ren_phone.
import sys
P, D, C = "firmware/phone/phone.ino", "firmware/phone/doom_renphone.ino", "CHANGELOG.md"
src = {f: open(f, encoding="utf-8", newline="").read() for f in (P, D, C)}
if "LFX_WPCACHE_V1" in src[P]:
    sys.exit("Patch sudah terpasang.")

def rep(f, old, new):
    nl = "\r\n" if "\r\n" in src[f] else "\n"
    old, new = old.replace("\n", nl), new.replace("\n", nl)
    if src[f].count(old) != 1:
        sys.exit("GAGAL, tidak ada file yang diubah. Teks tidak cocok di %s:\n%s" % (f, old))
    src[f] = src[f].replace(old, new)

# 1) Sambung Luckfox: cek lebih sering di menit pertama + muat ulang wallpaper
rep(P, "static void lfxTick(){\n", "bool loadWallpaper();   // LFX_WPCACHE_V1\nstatic void lfxTick(){\n")
rep(P, "if(sdReady || millis()-last<3000) return;",
       "if(sdReady || millis()-last < (millis()<60000 ? 1500UL : 3000UL)) return;")
rep(P, 'sdReady=true; loadNote(); Serial.println("[sd] Luckfox tersambung"); }',
       'sdReady=true; loadNote(); loadWallpaper(); { extern bool homeCacheValid, homeBandReady; homeCacheValid=false; homeBandReady=false; } needRedrawNow(); Serial.println("[sd] Luckfox tersambung"); }')

# 2) Cache wallpaper di FFat
rep(P, "static bool loadWallpaperImpl(){",
r'''#if RP_SD_REMOTE
// LFX_WPCACHE_V1: salinan wallpaper di flash ESP32, dipakai selagi Luckfox masih boot.
static const char* wpCachePath(){ return (SCR_W>=SCR_H) ? "/wpc_l.jpg" : "/wpc_p.jpg"; }
static void wpCacheSave(const char* srcPath){
  if(!ffatReady) return;
  File s = SD_MMC.open(srcPath, FILE_READ);
  if(!s) return;
  const size_t n = s.size();
  if(n==0 || n>1500000){ s.close(); return; }
  uint8_t* buf = (uint8_t*)ps_malloc(n);
  if(!buf){ s.close(); return; }
  size_t got = 0;
  while(got<n){ size_t r = s.read(buf+got, n-got); if(!r) break; got += r; }
  s.close();
  if(got!=n){ free(buf); return; }
  bool same = false;                       // isi sama -> jangan tulis flash lagi
  if(FFat.exists(wpCachePath())){
    File c = FFat.open(wpCachePath(), FILE_READ);
    if(c && c.size()==n){
      uint8_t t[512]; size_t off = 0; same = true;
      while(off<n){ size_t r = c.read(t, sizeof t); if(!r || r>n-off || memcmp(t, buf+off, r)){ same=false; break; } off += r; }
    }
    if(c) c.close();
  }
  if(!same){
    FFat.remove(wpCachePath());
    File c = FFat.open(wpCachePath(), FILE_WRITE);
    if(c){ const bool ok = c.write(buf, n)==n; c.close(); if(!ok) FFat.remove(wpCachePath()); }
  }
  free(buf);
}
#endif
static bool loadWallpaperImpl(){''')

rep(P, "if(!wpPath) return false;                  // gak ada sumber valid",
r'''#if RP_SD_REMOTE
  if(!wpPath && !sdReady && ffatReady && FFat.exists(wpCachePath())) wpPath = wpCachePath();   // LFX_WPCACHE_V1
  if(!wpPath && sdReady && ffatReady && FFat.exists(wpCachePath()) && lfxSD.ping()) FFat.remove(wpCachePath());   // wallpaper memang sudah dihapus
#endif
  if(!wpPath) return false;                  // gak ada sumber valid''')

rep(P, "  wallpaperReady=true;\n  needRedrawNow();\n",
       "  wallpaperReady=true;\n#if RP_SD_REMOTE\n  if(sdReady) wpCacheSave(wpPath);   // LFX_WPCACHE_V1\n#endif\n  needRedrawNow();\n")

# 3) R/B harus ditahan 1 detik
rep(D, "static void doomTouchSlot(int s,int x,int y,bool held,bool isNew){\n",
r'''static uint32_t doomRbHold[2] = {0,0};   // DOOM_RB_HOLD_V1: waktu mulai tahan (0 = tidak)
static void doomTouchSlot(int s,int x,int y,bool held,bool isNew){
  if(!held || isNew) doomRbHold[s] = 0;
  else if(doomRbHold[s]){
    if(!doomInCirc(x,y,doomRbCx(),doomRbCy(),16)) doomRbHold[s] = 0;            // jari geser keluar = batal
    else if(millis()-doomRbHold[s] >= 1000){ doomLfxSwapRB = !doomLfxSwapRB; doomRbDirty = true; doomRbHold[s] = 0; }
  }
''')
rep(D, "{ doomLfxSwapRB = !doomLfxSwapRB; doomRbDirty = true; doomSlotBtn[s]=true; }   // DOOM_LFX_RB_TOGGLE_V1",
       "{ doomRbHold[s] = millis()|1; doomSlotBtn[s]=true; }   // DOOM_LFX_RB_TOGGLE_V1 + DOOM_RB_HOLD_V1")

rep(C, "## Unreleased\n", "## Unreleased\n- Changed: Accretion v3 keeps a copy of the wallpaper in FFat so it shows while the Luckfox is still booting, and reloads it once the link is up (LFX_WPCACHE_V1). The DOOM *R/B* pill now needs a 1 s hold (DOOM_RB_HOLD_V1). Not yet tested on a device.\n")

for f, t in src.items():
    open(f, "w", encoding="utf-8", newline="").write(t)
print("OK, patch terpasang.")

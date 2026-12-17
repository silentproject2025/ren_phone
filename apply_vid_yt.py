#!/usr/bin/env python3
"""VID_YT_V1: sembunyikan panel ala YouTube, ketuk 2x tanpa panel, mulai putar lebih cepat."""
import pathlib, sys
S = pathlib.Path("firmware/phone/doom_renphone.ino"); V = pathlib.Path("firmware/spi_link/vid/vid.c")
t = {p: p.read_text(encoding="utf-8", errors="surrogateescape") for p in (S, V)}
if "VID_YT_V1" in t[S]: sys.exit("Patch sudah terpasang.")
def sub(p, a, b):
    if t[p].count(a) != 1: sys.exit(f"GAGAL anchor ({t[p].count(a)}x): {a[:60]!r}. Tidak ada file diubah.")
    t[p] = t[p].replace(a, b)

sub(S, "static int vidSpd = 2, vidDrag = -1, vidSlide = 0;\n",
"""static int vidSpd = 2, vidDrag = -1, vidSlide = 0;
static volatile uint32_t vidPendAt = 0;   // VID_YT_V1: panel muncul setelah jeda (menunggu ketukan ke-2)
static volatile bool vidHidden = false;
""")
sub(S, """  const bool shown = vidPaused || (int32_t)(vidHudUntil - now) > 0;
  vidHudUntil = now + 3500; vidDirty = true;
  if(vidLocked){""", """  const bool shown = !vidHidden && (vidPaused || (int32_t)(vidHudUntil - now) > 0);
  const int side = x < W/3 ? -1 : x > W*2/3 ? 1 : 0;
  const bool onCtl = shown && (y >= by || (!vidLocked && (y < VID_TOP_H || x < VID_SL_W)));
  if(!onCtl && !vidLocked){
    if(side && side == tapSide && now - tapAt < 350){   // ketuk 2x (boleh beruntun): loncat, panel tidak muncul
      vidSend(side < 0 ? 4 : 8); vidPaused = false; tapAt = now; vidPendAt = 0;
      vidHidden = true; vidHudUntil = now; return;
    }
    tapSide = side; tapAt = now;
    if(shown){
      if(side){ vidHidden = true; vidHudUntil = now; }
      else { vidSend(128); vidPaused = !vidPaused; vidHudUntil = now + 3500; vidDirty = true; }
    } else if(side) vidPendAt = now + 360;
    else { vidHidden = false; vidHudUntil = now + 3500; vidDirty = true; }
    return;
  }
  vidHidden = false; vidHudUntil = now + 3500; vidDirty = true;
  if(vidLocked){""")
a = "  const int side = x < W/3 ? -1 : x > W*2/3 ? 1 : 0;   // ketuk 2x tepi = -/+10 dtk\n"
i = t[S].find(a); j = t[S].find("\n}\n", i)
if i < 0 or j < 0: sys.exit("GAGAL blok ketuk 2x. Tidak ada file diubah.")
t[S] = t[S][:i] + t[S][j+1:]
sub(S, "        const bool want = vidPaused || (int32_t)(vidHudUntil - millis()) > 0;\n",
"""        if(vidPendAt && (int32_t)(millis() - vidPendAt) >= 0){ vidPendAt = 0; vidHidden = false; vidHudUntil = millis() + 3500; vidDirty = true; }
        const bool want = !vidHidden && (vidPaused || (int32_t)(vidHudUntil - millis()) > 0);
""")
sub(S, "vidLocked = false; vidSpd = 2;", "vidLocked = false; vidHidden = false; vidPendAt = 0; vidSpd = 2;")

# Luckfox: mulai setelah beberapa detik cache, sisanya dibuat di latar
sub(V, "  if (el < 3 || !n || n < f + 2 * fps)", "  if (el < 1 || !n || n < f + 3 * fps)")
i = t[V].find("  if (dur <= 0) return n >= f + 8 * fps;"); e = "  return left / rate <= 0.75 * (total - f) / fps;\n"
j = t[V].find(e, i)
if i < 0 or j < 0: sys.exit("GAGAL blok vc_ready. Tidak ada file diubah.")
t[V] = t[V][:i] + "  (void)total; (void)dur;\n  return 1;   // VID_YT_V1: cukup 3 dtk di depan\n" + t[V][j+len(e):]
sub(V, "if (cnt >= need || pe ||", "if (cnt >= need || (cache && cnt >= (int)(fps * 2)) || pe ||")
sub(V, "next += wstep / spd;\n", """{ double w = wstep / spd;   // VID_YT_V1: kalau hampir menyusul cache, pelankan (jangan berhenti)
      if (cache) {
        pthread_mutex_lock(&rmu); const unsigned n = vc_built; const int done = vc_done; pthread_mutex_unlock(&rmu);
        const double el = now_s() - vc_t0, rate = el > 1 ? (n - vc_base) / el : 0;
        if (!done && rate > 0 && n - pos * fps < 6 * fps) { double m = 1.0 / (rate * 0.95); if (m > 2.5 / fps) m = 2.5 / fps; if (m > w) w = m; }
      }
      next += w; }
""")
for p in (S, V): p.write_text(t[p], encoding="utf-8", errors="surrogateescape")
print("OK: patch terpasang.")

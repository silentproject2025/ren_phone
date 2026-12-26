#!/usr/bin/env python3
# VID_FPS_PICK_V1: pilihan target FPS di pemutar video Luckfox. Jalankan dari folder repo ren_phone.
import sys

V = 'firmware/spi_link/vid/vid.c'
P = 'firmware/phone/doom_renphone.ino'
src = {f: open(f, encoding='utf-8', newline='').read() for f in (V, P)}
if any('VID_FPS_PICK_V1' in s for s in src.values()):
    sys.exit('Patch sudah terpasang.')

def rep(f, old, new):
    if src[f].count(old) != 1:
        sys.exit('GAGAL (tidak ada yang diubah). Tidak cocok di %s:\n%s' % (f, old))
    src[f] = src[f].replace(old, new)

# ---------- Luckfox (vid.c) ----------
rep(V, "static volatile uint32_t st_pos, st_dur;   // VID_PANEL_V2 (ms)\n",
"""static volatile uint32_t st_pos, st_dur;   // VID_PANEL_V2 (ms)
static volatile uint16_t st_pref, st_real, st_eff;   // VID_FPS_PICK_V1: pilihan, fps nyata x10, target x10
""")
rep(V, "sl_put32(tx + SL_HDR + 4, st_dur);\n",
"""sl_put32(tx + SL_HDR + 4, st_dur);
  sl_put16(tx + SL_HDR + 8, st_pref); sl_put16(tx + SL_HDR + 10, st_real); sl_put16(tx + SL_HDR + 12, st_eff);
""")
rep(V, "sl_seal(tx, 'S', 0, ++vtx_seq, 0, 8);", "sl_seal(tx, 'S', 0, ++vtx_seq, 0, 14);")

rep(V, "int main(int argc, char** argv) {\n",
"""// VID_FPS_PICK_V1: pilihan disimpan di <folder video>/.vid_fps (0 = Auto)
static void fpsp_path(char* out, size_t n, const char* file) {
  const char* c = strrchr(file, '/');
  snprintf(out, n, "%.*s.vid_fps", c ? (int)(c - file + 1) : 0, file);
}
static int fpsp_load(const char* file) {
  char p[1100]; fpsp_path(p, sizeof p, file);
  FILE* f = fopen(p, "r"); if (!f) return 0;
  int v = 0; if (fscanf(f, "%d", &v) != 1 || v < 5 || v > 30) v = 0;
  fclose(f); return v;
}
static void fpsp_save(const char* file, int v) {
  char p[1100]; fpsp_path(p, sizeof p, file);
  FILE* f = fopen(p, "w"); if (!f) return;
  fprintf(f, "%d\\n", v); fclose(f);
}
static double fps_pick(double arg, int user, int cache) {
  double f = arg > 0 ? arg : src_fps > 0 ? src_fps : 24;
  if (arg <= 0) while (f > 30.5) f /= 2;
  if (user > 0 && user < f) f = user;              // tidak pernah melebihi fps asli video
  if (f < 5) f = 5;
  if (f > 30) f = 30;
  if (!user && cache && f > VC_FPS) f = VC_FPS;    // Auto = perilaku lama
  return f;
}

int main(int argc, char** argv) {
""")
rep(V, """  if (fps <= 0) {                                       // VID_FPS_SRC_V1
    fps = src_fps > 0 ? src_fps : 24;
    while (fps > 30.5) fps /= 2;                        // 60 -> 30, 50 -> 25: jarak frame tetap rata
  }
  if (fps < 5) fps = 5;
  if (fps > 30) fps = 30;
  if (cache && fps > VC_FPS) fps = VC_FPS;   // VID_CACHE_V1
""", """  const double fps_arg = fps;
  int fps_user = fpsp_load(file);                       // VID_FPS_PICK_V1
  fps = fps_pick(fps_arg, fps_user, cache);
""")
rep(V, "    if (fps > VC_FPS) fps = VC_FPS;\n    if (vc_start",
       "    if (!fps_user && fps > VC_FPS) fps = VC_FPS;\n    if (vc_start")
rep(V, "const double step = 1.0 / fps;", "double step = 1.0 / fps;")
rep(V, "  double spd = 1.0;\n", "  double spd = 1.0;\n  double mt = t0; unsigned mf = 0;   // VID_FPS_PICK_V1: pengukur fps nyata\n")
rep(V, "    va_poll();\n    if (seek || a_resync)",
"""    if ((rise & BTN_QLOAD) && vtx_s3_fps >= 1000 && vtx_s3_fps <= 1030) {   // VID_FPS_PICK_V1: 1000 = Auto
      fps_user = vtx_s3_fps - 1000; fpsp_save(file, fps_user);
      const double nf = fps_pick(fps_arg, fps_user, cache);
      if (nf != fps) {
        pthread_mutex_lock(&rmu); fps = g_fps = nf; pthread_mutex_unlock(&rmu);
        step = wstep = 1.0 / fps; dr_ok = 0; seek = 1;
        if (cache && vc_start(ff, file, fps) != 0) vc_fail = 1;
        printf("target %.3f fps\\n", fps); fflush(stdout);
      }
    }
    if (paused || buffering || eof || seek) { mt = t; mf = frames; st_real = 0; }
    else if (t - mt >= 1.5) { st_real = (uint16_t)((frames - mf) * 10 / (t - mt) + 0.5); mt = t; mf = frames; }
    st_pref = (uint16_t)fps_user; st_eff = (uint16_t)(fps * 10 + 0.5);
    va_poll();
    if (seek || a_resync)""")

# ---------- HP (doom_renphone.ino) ----------
rep(P, "static int vidSpd = 2, vidDrag = -1, vidSlide = 0;\n",
"""static int vidSpd = 2, vidDrag = -1, vidSlide = 0;
// VID_FPS_PICK_V1
static const uint8_t VID_FPS_OPT[7] = { 0, 10, 12, 14, 18, 24, 30 };   // 0 = Auto
static volatile uint16_t vidFpsSel = 0, vidFpsReal = 0, vidFpsEff = 0;
static volatile bool vidFpsOk = false;       // true kalau program vid di Luckfox sudah mendukung
static volatile uint32_t vidFpsHold = 0;     // abaikan status lama sebentar setelah ganti
""")
rep(P, "else if(x > W - 132){ vidSend(1); vidPaused = false; }\n",
"""else if(x > W - 132){ vidSend(1); vidPaused = false; }
    else if(x > W - 176 && vidFpsOk){
      int i = 0; while(i < 6 && VID_FPS_OPT[i] != vidFpsSel) i++;
      vidFpsSel = VID_FPS_OPT[(i + 1) % 7]; vidFpsHold = now + 1200; vidFpsReal = 0;
      vidVal = 1000 + vidFpsSel; vidSend(16384); vidPaused = false;
    }
""")
rep(P, "g.setCursor(16 + bw - g.textWidth(b), 17); g.print(b);\n",
"""g.setCursor(16 + bw - g.textWidth(b), 17); g.print(b);
  if(vidFpsOk && vidFpsReal){
    char r[24]; snprintf(r, sizeof r, "%u.%u / %u fps", vidFpsReal / 10, vidFpsReal % 10, (vidFpsEff + 5) / 10);
    aviGText(g, r, m, 17, 1, AVI_ACC);
  }
""")
rep(P, "nyxAaRR(g, 8, 6, W - 148, 32, 16, AVI_PILL);", "nyxAaRR(g, 8, 6, W - 192, 32, 16, AVI_PILL);")
rep(P, "min(38, (W - 180) / 6), n);", "min(38, (W - 224) / 6), n);")
rep(P, "      vidBtnDraw(g, W - 22, 22, 15); aviIcX(",
"""      if(vidFpsOk){
        char f[8]; if(vidFpsSel) snprintf(f, sizeof f, "%u", (unsigned)vidFpsSel); else snprintf(f, sizeof f, "Auto");
        nyxAaRR(g, W - 172, 9, 40, 26, 13, AVI_GLASS);
        g.setTextColor(TFT_WHITE); g.setCursor(W - 152 - g.textWidth(f) / 2, 18); g.print(f);
      }
      vidBtnDraw(g, W - 22, 22, 15); aviIcX(""")
rep(P, "vidPosMs = 0; vidDurMs = 0; uint32_t hudSec = 0;\n",
"""vidPosMs = 0; vidDurMs = 0; uint32_t hudSec = 0;
    vidFpsOk = false; vidFpsSel = vidFpsReal = vidFpsEff = 0; vidFpsHold = 0;
""")
rep(P, "vidPosMs = sl_get32(rxf + SL_HDR); vidDurMs = sl_get32(rxf + SL_HDR + 4); tLast = millis(); continue; }",
"""vidPosMs = sl_get32(rxf + SL_HDR); vidDurMs = sl_get32(rxf + SL_HDR + 4); tLast = millis();
        if(h.len >= 14){   // VID_FPS_PICK_V1
          vidFpsOk = true;
          if((int32_t)(millis() - vidFpsHold) >= 0){ vidFpsSel = sl_get16(rxf + SL_HDR + 8); vidFpsReal = sl_get16(rxf + SL_HDR + 10); vidFpsEff = sl_get16(rxf + SL_HDR + 12); }
        }
        continue; }""")

for f, s in src.items():
    open(f, 'w', encoding='utf-8', newline='').write(s)
print('OK: VID_FPS_PICK_V1 terpasang.')

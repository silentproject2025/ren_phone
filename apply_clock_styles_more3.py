#!/usr/bin/env python3
"""CLKSTYLE_MORE3_V1: 5 gaya jam Layar Kunci terinspirasi tren 2026 (dari 20 jadi 25): Kaca (Liquid Glass iOS 26),
Jangkung (jam diregangkan), Surya (busur matahari/bulan), Kapsul (Material 3 Expressive), Balon (digit menggembung).
Dipasang SETELAH apply_clock_styles_more.py dan apply_clock_styles_more2.py. Mengubah
firmware/phone/clock_styles_renphone.h, kata kunci pencarian di phone.ino dan CHANGELOG.md.
Jalankan dari root repo:  python apply_clock_styles_more3.py
Nomor gaya 0..19 tidak berubah, jadi pilihan user yang sudah tersimpan tetap valid."""
import sys, pathlib

P = pathlib.Path("firmware/phone")
HDR, INO, CHL = P / "clock_styles_renphone.h", P / "phone.ino", pathlib.Path("CHANGELOG.md")
h = HDR.read_text(encoding="utf-8", errors="surrogateescape")
ino = INO.read_text(encoding="utf-8", errors="surrogateescape")
chl = CHL.read_text(encoding="utf-8", errors="surrogateescape")
if "CLKSTYLE_MORE3_V1" in h:
    sys.exit("Patch sudah terpasang.")
if "CLKSTYLE_MORE2_V1" not in h:
    sys.exit("Jalankan apply_clock_styles_more.py lalu apply_clock_styles_more2.py dulu (patch ini menumpang di atasnya).")


def sub(text, old, new, what):
    n = text.count(old)
    if n != 1:
        sys.exit(f"GAGAL ({what}): anchor ketemu {n}x: {old[:70]!r}\nTidak ada file yang diubah.")
    return text.replace(old, new)


h = sub(h, "CLK_ANAROM, CLK_ORBIT, CLK_COUNT };",
        "CLK_ANAROM, CLK_ORBIT,\n       CLK_KACA, CLK_JANGKUNG, CLK_SURYA, CLK_KAPSUL, CLK_BALON, CLK_COUNT };", "enum")
h = sub(h, '    case CLK_ORBIT:    return "Orbit";\n',
        '    case CLK_ORBIT:    return "Orbit";\n'
        '    case CLK_KACA:     return "Kaca";\n'
        '    case CLK_JANGKUNG: return "Jangkung";\n'
        '    case CLK_SURYA:    return "Surya";\n'
        '    case CLK_KAPSUL:   return "Kapsul";\n'
        '    case CLK_BALON:    return "Balon";\n', "nama")
h = sub(h, "st==CLK_ANAROM || st==CLK_ORBIT; }",
        "st==CLK_ANAROM || st==CLK_ORBIT || st==CLK_SURYA; }", "bulat")
h = sub(h, "  else if(st==CLK_BINER){ tw = (fh/4) * 46 / 10; }",
        "  else if(st==CLK_BINER){ tw = (fh/4) * 46 / 10; }\n"
        "  else if(st==CLK_JANGKUNG){ tw = fh * 40 / 100; }                 // sempit: digit diregangkan ke atas", "ownfix")
h = sub(h, "const bool own = (st==CLK_TUMPUK || st==CLK_BINER || clkIsRound(st));",
        "const bool own = (st==CLK_TUMPUK || st==CLK_BINER || st==CLK_JANGKUNG || clkIsRound(st));", "own")

MORE3 = r'''// =====================================================================
//  CLKSTYLE_MORE3_V1 -- 5 gaya terinspirasi tren lock screen 2026 (iOS 26 Liquid Glass & jam yang diregangkan,
//  Pixel Material 3 Expressive, jam informatif Samsung/Vivo). Memakai helper goresan dari CLKSTYLE_MORE2_V1.
// =====================================================================
// ---- Kaca: digit kaca buram (isi lebih tebal dari Outline, tepi terang) ----
static void clkGlassDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  float sc = tw / coMeasure(tb); const float sh = (fh - 6) / CO_HU; if(sh < sc) sc = sh;
  if(!clkODraw(0, s, tb, tx, ty, tw, fh, sc, fg, 120)) clkFallbackText(s, tb, tx, ty, tw, fg);
}

// ---- Jangkung: jam di atas menit, diregangkan ke atas mengisi tinggi kotak (cf. jam "stretch" iOS 26) ----
static void clkTallDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  CoSeg* sg = clkSegBuf();
  if(!sg){ clkFallbackText(s, tb, tx, ty, tw, fg); return; }
  char hs[3] = { tb[0], tb[1], 0 }, ms[3] = { tb[3], tb[4], 0 };
  int gap = fh * 4 / 100; if(gap < 4) gap = 4;
  const int lh = (fh - gap) / 2;
  const float u2 = coMeasure("00");
  const float sc = (tw - 2) / u2, k = lh / (CO_HU * sc);          // k = faktor regang vertikal
  const float ox = tx + (tw - u2*sc) / 2, r = sc * CO_R * 1.3f;     // lebih tebal supaya tetap kokoh saat diregangkan
  for(int L=0; L<2; L++){
    const float oy = ty + L * (lh + gap);
    const int n = coBuild(L ? ms : hs, sc, ox, 0.0f, sg, CO_MAXSEG);
    for(int i=0;i<n;i++){
      CoSeg g = sg[i]; g.y0 = oy + g.y0 * k; g.y1 = oy + g.y1 * k;
      clkStroke(s, g, r, L ? CLK_HI : fg);
    }
  }
}

// ---- Surya: busur hari (06-18 matahari kuning, malam bulan biru), jam di bawah garis cakrawala ----
static void clkSunDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  const int cx = tx + tw/2, hy = ty + fh * 50 / 100;
  int R = fh/2 - 4; if(R > tw/2 - 4) R = tw/2 - 4;
  int hh, mm; const bool v = clkTbDigits(tb, hh, mm);
  s.drawWideLine(cx - R - 6, hy, cx + R + 6, hy, 1.0f, fg);        // cakrawala
  s.fillArc(cx, hy, R, R - 2, 180, 360, fg);                         // busur langit
  for(int q=0;q<3;q++){                                              // tanda 06 / 12 / 18
    const float a = (float)M_PI + q * (float)M_PI / 2.0f;
    s.drawWideLine(cx + cosf(a)*(R-8), hy + sinf(a)*(R-8), cx + cosf(a)*(R+3), hy + sinf(a)*(R+3), 1.0f, fg);
  }
  if(v){
    const float t = hh + mm / 60.0f;
    const bool day = (t >= 6.0f && t < 18.0f);
    float f = day ? (t - 6.0f) / 12.0f : ((t < 6.0f ? t + 24.0f : t) - 18.0f) / 12.0f;
    if(f < 0) f = 0; if(f > 1) f = 1;
    const float a = (float)M_PI + f * (float)M_PI;
    const int px = cx + (int)(cosf(a) * (R - 1)), py = hy + (int)(sinf(a) * (R - 1));
    int sr = R / 8; if(sr < 4) sr = 4;
    if(day){
      nyxAaCircle(s, px, py, sr + 3, blend565(CLK_HI, 0x0000, 110));  // halo
      nyxAaCircle(s, px, py, sr, CLK_HI);
    } else {
      nyxAaCircle(s, px, py, sr, 0xBDFF);                              // bulan
      nyxAaCircle(s, px + sr/2, py - sr/3, sr - 1 > 1 ? sr - 1 : 1, blend565(0xBDFF, 0x0000, 200));
    }
  }
  const int iw = tw * 95 / 100, ih = ty + fh - (hy + 8);
  CoSeg* sg; float sc, ox; const int n = clkStrokes(tb, cx - iw/2, hy + 8, iw, ih > 12 ? ih : 12, sg, sc, ox);
  if(n < 0) return;
  float rr = sc * 0.07f; if(rr < 1.4f) rr = 1.4f;
  for(int i=0;i<n;i++) clkStroke(s, sg[i], clkIsDot(sg[i]) ? rr*1.8f : rr, clkIsDot(sg[i]) ? CLK_HI : fg);
}

// ---- Kapsul: jam dan menit dalam dua kapsul berwarna, digit gelap/terang kontras (Material 3 Expressive) ----
static void clkCapsDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  char hs[3] = { tb[0], tb[1], 0 }, ms[3] = { tb[3], tb[4], 0 };
  int gp = tw/28; if(gp < 6) gp = 6;
  const int pw = (tw - gp) / 2;
  int rad = fh/2; if(rad > pw/2) rad = pw/2;
  for(int k=0;k<2;k++){
    const int px = tx + k * (pw + gp);
    const uint16_t pill = k ? CLK_HI : fg;
    const uint16_t ink = clkLum565(pill) > 140 ? (uint16_t)0x0000 : (uint16_t)0xFFFF;
    nyxAaRR(s, px, ty, pw, fh, rad, pill);
    CoSeg* sg; float sc, ox;
    const int n = clkStrokes(k ? ms : hs, px + pw/8, ty + fh/6, pw*3/4, fh*2/3, sg, sc, ox);
    if(n < 0) continue;
    float r = sc * CO_R * 0.9f; if(r < 1.5f) r = 1.5f;
    for(int i=0;i<n;i++) clkStroke(s, sg[i], r, ink);
  }
}

// ---- Balon: digit menggembung dgn bayangan & kilau (cf. gaya "Inflated" Pixel) ----
static void clkBalloonDraw(LGFX_Sprite& s, const char* tb, int tx, int ty, int tw, int fh, uint16_t fg){
  CoSeg* sg; float sc, ox; const int n = clkStrokes(tb, tx + 3, ty + 3, tw - 6, fh - 6, sg, sc, ox);
  if(n < 0){ clkFallbackText(s, tb, tx, ty, tw, fg); return; }
  const uint16_t base = clkColorIdx > 0 ? fg : (uint16_t)0xFC77;         // otomatis = merah muda
  const uint16_t shade = blend565(base, 0x0000, 130), shine = blend565(base, 0xFFFF, 175);
  const float r = sc * 0.15f;
  float d = sc * 0.025f; if(d < 1.5f) d = 1.5f;
  float sr = sc * 0.032f; if(sr < 1.2f) sr = 1.2f;
  const float sh = sc * 0.05f;
  for(int i=0;i<n;i++){ CoSeg g = sg[i]; g.x0 += d; g.x1 += d; g.y0 += d; g.y1 += d; clkStroke(s, g, r, shade); }
  for(int i=0;i<n;i++) clkStroke(s, sg[i], r, base);
  for(int i=0;i<n;i++){ CoSeg g = sg[i]; g.x0 -= sh; g.x1 -= sh; g.y0 -= sh; g.y1 -= sh; clkStroke(s, g, sr, shine); }
}

'''
h = sub(h, "static void clkMoreDraw(LGFX_Sprite& s, int st, const char* tb, bool ok, int tx, int ty, int tw, int fh, uint16_t fg){",
        MORE3 + "static void clkMoreDraw(LGFX_Sprite& s, int st, const char* tb, bool ok, int tx, int ty, int tw, int fh, uint16_t fg){", "blok")
h = sub(h, "    default:          clkAnaDraw (s, st, ok, tx, ty, tw, fh, fg); break;   // CLK_ANAMIN, CLK_ANANGKA",
        "    case CLK_KACA:     clkGlassDraw  (s, tb, tx, ty, tw, fh, fg); break;   // CLKSTYLE_MORE3_V1\n"
        "    case CLK_JANGKUNG: clkTallDraw   (s, tb, tx, ty, tw, fh, fg); break;\n"
        "    case CLK_SURYA:    clkSunDraw    (s, tb, tx, ty, tw, fh, fg); break;\n"
        "    case CLK_KAPSUL:   clkCapsDraw   (s, tb, tx, ty, tw, fh, fg); break;\n"
        "    case CLK_BALON:    clkBalloonDraw(s, tb, tx, ty, tw, fh, fg); break;\n"
        "    default:          clkAnaDraw (s, st, ok, tx, ty, tw, fh, fg); break;   // CLK_ANAMIN, CLK_ANANGKA", "dispatch")

ino = sub(ino, "romawi orbit layar kunci",
          "romawi orbit kaca glass liquid regang jangkung surya matahari bulan kapsul balon layar kunci", "pencarian")
chl = sub(chl, "## Unreleased\n\n",
          "## Unreleased\n\n- New: 5 more Lock Screen clock styles inspired by 2026 lock screen trends, 25 in total (CLKSTYLE_MORE3_V1): *Kaca* (frosted glass digits, cf. iOS 26 Liquid Glass), "
          "*Jangkung* (hours over minutes, stretched tall), *Surya* (sun/moon arc for the time of day), *Kapsul* (two colour pills, Material 3 Expressive style) "
          "and *Balon* (inflated digits with shine). Style numbers 0-19 are unchanged. Script: `apply_clock_styles_more3.py` "
          "(run after `apply_clock_styles_more2.py`). Not yet tested on a device.\n", "changelog")

HDR.write_text(h + "\n// CLKSTYLE_MORE3_V1\n", encoding="utf-8", errors="surrogateescape")
INO.write_text(ino, encoding="utf-8", errors="surrogateescape")
CHL.write_text(chl, encoding="utf-8", errors="surrogateescape")
print("OK: 5 gaya jam baru lagi terpasang (total 25).")

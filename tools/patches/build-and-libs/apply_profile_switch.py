#!/usr/bin/env python3
"""PROFILE_SWITCH_V1
1) Tombol "Ganti profil" di app Update > lanjutan: kalau slot OTA lain berisi firmware
   profil library berbeda (hemat-ram / high-performance), baris "Kembali ke versi lama"
   berubah jadi "Ganti profil" + nama profil di slot lain. Aksinya sama (swap boot slot).
   Profil dibaca dari penanda kecil di .rodata_custom_desc (tepat setelah esp_app_desc_t).
2) Logo boot per profil: high-performance tetap ikon api, hemat-ram pakai ikon daun hijau
   (Phosphor "leaf" fill, MIT). Boot gaming + lencana HIGH PERFORMANCE tetap khusus perf.

Pakai (dari root repo):  python3 apply_profile_switch.py
Aman dijalankan ulang. Kalau ada potongan tak cocok -> berhenti TANPA mengubah file apa pun.
Catatan: penanda profil baru ada setelah KEDUA firmware (hemat & perf) dibangun ulang dgn patch ini.
"""
import sys, pathlib

MARK = "PROFILE_SWITCH_V1"
PC  = pathlib.Path("firmware/phone/perf_conf.h")
PH  = pathlib.Path("firmware/phone/phone.ino")
OTA = pathlib.Path("firmware/phone/ota_check_renphone.ino")
ICD = pathlib.Path("firmware/phone/icons_data.h")
GEN = pathlib.Path("tools/gen_icons.py")

LEAF = "0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x03,0x79,0xBD,0xEF,0xFF,0xEA,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5A,0xEF,0xFF,0xFF,0xFF,0xFF,0xFE,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x7E,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x4D,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0x00,0x00,0x00,0x08,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0x00,0x00,0x00,0xAF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFE,0x00,0x00,0x00,0x00,0x00,0x08,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFD,0x00,0x00,0x00,0x00,0x00,0x4F,0xFF,0xFF,0xFF,0xFF,0xE3,0x3F,0xFF,0xFF,0xFF,0xFB,0x00,0x00,0x00,0x00,0x00,0xCF,0xFF,0xFF,0xFF,0xFE,0x30,0x3F,0xFF,0xFF,0xFF,0xF9,0x00,0x00,0x00,0x00,0x04,0xFF,0xFF,0xFF,0xFF,0xE3,0x02,0xEF,0xFF,0xFF,0xFF,0xF7,0x00,0x00,0x00,0x00,0x09,0xFF,0xFF,0xFF,0xFE,0x30,0x2E,0xFF,0xFF,0xFF,0xFF,0xF3,0x00,0x00,0x00,0x00,0x0C,0xFF,0xFF,0xFF,0xE3,0x02,0xEF,0xFF,0xFF,0xFF,0xFF,0xE0,0x00,0x00,0x00,0x00,0x0E,0xFF,0xFF,0xFE,0x30,0x2D,0xFF,0xFF,0xFF,0xFF,0xFF,0xA0,0x00,0x00,0x00,0x00,0x0F,0xFF,0xFF,0xE3,0x02,0xDF,0xFF,0xFF,0xFF,0xFF,0xFF,0x50,0x00,0x00,0x00,0x00,0x0E,0xFF,0xFE,0x40,0x2D,0xFF,0xFF,0xFF,0xFF,0xFF,0xFE,0x00,0x00,0x00,0x00,0x00,0x0C,0xFF,0xE4,0x02,0xDF,0xFF,0xFF,0xFF,0xFF,0xFF,0xF7,0x00,0x00,0x00,0x00,0x00,0x09,0xFE,0x40,0x2D,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xD1,0x00,0x00,0x00,0x00,0x00,0x05,0xF4,0x02,0xDF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x40,0x00,0x00,0x00,0x00,0x00,0x00,0x20,0x1D,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xF8,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0xDF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x90,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x1C,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xF8,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0xCF,0xDE,0xFF,0xFF,0xFF,0xFF,0xFC,0x40,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x0C,0xFC,0x10,0x59,0xCE,0xFE,0xC9,0x40,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x0C,0xC1,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00"

PC_EDITS = [
 ('  return "Bawaan core";\n#endif\n}\n',
  '  return "Bawaan core";\n#endif\n}\n\n'
  '// ' + MARK + ': ikon profil di logo boot (perf = api, hemat = daun)\n'
  '#define RP_PROF_ICON   (RP_LIBS_PROFILE == 1 || RP_LIBS_PROFILE == 2)\n'
  '#if RP_LIBS_PROFILE == 1\n'
  '#define RP_PROF_COL     0x3E4B      // hijau daun  (RGB565 ~ 60,200,90)\n'
  '#define RP_PROF_COL2    0xAF2B      // hijau muda  (RGB565 ~ 170,230,90)\n'
  "#define RP_PROF_SYM     '%'         // ikon daun bawaan (Phosphor \"leaf\" fill)\n"
  '#define RP_PROF_USEPACK 0           // daun selalu dari tabel bawaan, bukan Icon Pack\n'
  '#else\n'
  '#define RP_PROF_COL     RP_PERF_COL\n'
  '#define RP_PROF_COL2    RP_PERF_COL2\n'
  '#define RP_PROF_SYM     RP_PERF_SYM\n'
  '#define RP_PROF_USEPACK 1\n'
  '#endif\n\n'
  '// ' + MARK + ': penanda profil di image, tepat setelah esp_app_desc_t (offset 288),\n'
  '// supaya app Update bisa membaca profil firmware di slot OTA lain.\n'
  'struct RpProfDesc { uint32_t magic; uint8_t prof; uint8_t rsv[3]; };\n'
  '#define RP_PROF_MAGIC 0x46505052UL   // "RPPF"\n'
  '__attribute__((used, section(".rodata_custom_desc")))\n'
  'static const RpProfDesc rpProfDesc = { RP_PROF_MAGIC, (uint8_t)RP_LIBS_PROFILE, {0,0,0} };\n'
  'static inline const char* rpProfName(int p) {\n'
  '  return p == 1 ? "Hemat RAM" : p == 2 ? "High Performance" : p == 3 ? "Kustom" : "Bawaan core";\n'
  '}\n'),
]

PH_EDITS = [
 # helper ikon profil
 ('  nyxIconDrawMask(s, m, cx, cy, r, ink);\n  return true;\n}\n// UI_ICONS_V1:',
  '  nyxIconDrawMask(s, m, cx, cy, r, ink);\n  return true;\n}\n'
  '// ' + MARK + ': ikon profil di boot. Api ikut Icon Pack aktif; daun selalu dari tabel bawaan.\n'
  'static bool rpProfIconDraw(LGFX_Sprite& s, int cx, int cy, int r, uint16_t ink){\n'
  '#if RP_PROF_USEPACK\n'
  '  return nyxIconDraw(s, RP_PROF_SYM, cx, cy, r, ink);\n'
  '#else\n'
  '  for(int i=0;i<NYX_ICON_COUNT;i++) if(nyxIconTbl[i].sym==RP_PROF_SYM){ nyxIconDrawMask(s, nyxIconTbl[i].m, cx, cy, r, ink); return true; }\n'
  '  return false;\n'
  '#endif\n'
  '}\n// UI_ICONS_V1:'),
 # prototipe
 ('bool otaRollbackReady(); void otaRollbackRefresh(); bool otaRollbackNow(bool);',
  'bool otaRollbackReady(); void otaRollbackRefresh(); bool otaRollbackNow(bool); int otaRollbackProfile();   // ' + MARK),
 # boot: fungsi ikon (api/daun)
 ('#if RP_LIBS_PROFILE == 2\n// BOOT_LOGO_PERF: titik oranye berubah jadi ikon api',
  '#if RP_PROF_ICON   // ' + MARK + ': perf = api, hemat = daun\n// BOOT_LOGO_PERF: titik oranye berubah jadi ikon api'),
 ('  if(glow>0.02f) nyxAaCircle(g,x,y,r+4,lerpColor565(0x0000,RP_PERF_COL,0.16f*glow*a));\n'
  '  uint16_t c=lerpColor565(RP_PERF_COL,lerpColor565(RP_PERF_COL2,0xFFFF,0.20f),m);\n'
  '  nyxIconDraw(g,RP_PERF_SYM,x,y,r,lerpColor565(0x0000,c,a));\n',
  '  if(glow>0.02f) nyxAaCircle(g,x,y,r+4,lerpColor565(0x0000,RP_PROF_COL,0.16f*glow*a));\n'
  '  uint16_t c=lerpColor565(RP_PROF_COL,lerpColor565(RP_PROF_COL2,0xFFFF,0.20f),m);\n'
  '  rpProfIconDraw(g,x,y,r,lerpColor565(0x0000,c,a));   // ' + MARK + '\n'),
 ('#if RP_LIBS_PROFILE == 2\n  bootDrawFlame(g,fx,fy,L->dr+3,a,1.0f,0.0f);',
  '#if RP_PROF_ICON\n  bootDrawFlame(g,fx,fy,L->dr+3,a,1.0f,0.0f);'),
 ('#if RP_LIBS_PROFILE == 2\n      float tp=bootSeg(lp,0.40f,0.78f);',
  '#if RP_PROF_ICON\n      float tp=bootSeg(lp,0.40f,0.78f);'),
 ('#if RP_LIBS_PROFILE == 2\n      float mp=bootSeg(lp,0.80f,0.98f);',
  '#if RP_PROF_ICON\n      float mp=bootSeg(lp,0.80f,0.98f);'),
 ('#if RP_LIBS_PROFILE == 2\n      int pr=(LG->dr+3)',
  '#if RP_PROF_ICON\n      int pr=(LG->dr+3)'),
 ('#if RP_LIBS_PROFILE == 2\n  const int PR0=6;',
  '#if RP_PROF_ICON\n  const int PR0=6;'),
 ('#if RP_LIBS_PROFILE == 2\n            bootDrawFlame(dotSpr',
  '#if RP_PROF_ICON\n            bootDrawFlame(dotSpr'),
 # app Update: baris rollback -> "Ganti profil" bila slot lain beda profil
 ('      lab = RPTR("Kembali ke versi lama");\n'
  '      hint = rbOk ? String(RPTR("Slot OTA sebelumnya")) : String(RPTR("Tidak tersedia"));\n'
  '      pill = rbPend ? String(RPTR("Yakin?")) : String(RPTR("Kembalikan"));\n',
  '      int rbProf = otaRollbackProfile();\n'
  '      bool swp = rbOk && rbProf >= 1 && rbProf != RP_LIBS_PROFILE;   // ' + MARK + '\n'
  '      lab = swp ? RPTR("Ganti profil") : RPTR("Kembali ke versi lama");\n'
  '      hint = swp ? (String(RPTR("Slot lain: ")) + rpProfName(rbProf))\n'
  '                 : (rbOk ? String(RPTR("Slot OTA sebelumnya")) : String(RPTR("Tidak tersedia")));\n'
  '      pill = rbPend ? String(RPTR("Yakin?"))\n'
  '                    : (swp ? String(rbProf == 1 ? RPTR("Ke Hemat") : rbProf == 2 ? RPTR("Ke Perf") : RPTR("Ganti"))\n'
  '                           : String(RPTR("Kembalikan")));\n'),
]

OTA_EDITS = [
 ('static bool otaRbReady = false;\n'
  'void otaRollbackRefresh() { otaRbReady = otaOtherSlotValid(nullptr); }\n'
  'bool otaRollbackReady()   { return otaRbReady; }\n',
  '// ' + MARK + ': profil library firmware di slot OTA lain (-1 = tak diketahui / build lama tanpa penanda)\n'
  'static_assert(sizeof(esp_app_desc_t) == 256, "esp_app_desc_t berubah ukuran");\n'
  'static int otaSlotProfile(const esp_partition_t* p) {\n'
  '  if (!p) return -1;\n'
  '  RpProfDesc d;\n'
  '  // esp_image_header_t (24) + esp_image_segment_header_t (8) + esp_app_desc_t (256)\n'
  '  if (esp_partition_read(p, 24 + 8 + 256, &d, sizeof(d)) != ESP_OK) return -1;\n'
  '  if (d.magic != RP_PROF_MAGIC || d.prof > 3) return -1;\n'
  '  return d.prof;\n'
  '}\n'
  'static bool otaRbReady = false;\n'
  'static int  otaRbProf  = -1;\n'
  'void otaRollbackRefresh() {\n'
  '  const esp_partition_t* o = nullptr;\n'
  '  otaRbReady = otaOtherSlotValid(&o);\n'
  '  otaRbProf  = otaRbReady ? otaSlotProfile(o) : -1;\n'
  '}\n'
  'bool otaRollbackReady()   { return otaRbReady; }\n'
  'int  otaRollbackProfile() { return otaRbProf; }\n'),
 ('    const char* t1 = RPTR("Kembali ke versi sebelumnya...");\n',
  '    String t1s = (otaRbProf >= 1 && otaRbProf != RP_LIBS_PROFILE)   // ' + MARK + '\n'
  '               ? String(RPTR("Pindah ke ")) + rpProfName(otaRbProf) + "..."\n'
  '               : String(RPTR("Kembali ke versi sebelumnya..."));\n'
  '    const char* t1 = t1s.c_str();\n'),
]

ICD_EDITS = [
 ('static const NyxIconDef nyxIconTbl[] = {\n',
  'static const uint8_t nyxic_25[512] PROGMEM = {' + LEAF + '};   // ' + MARK + ': daun (Phosphor leaf fill)\n'
  'static const NyxIconDef nyxIconTbl[] = {\n'),
 ("  { 'l', nyxic_6c },\n", "  { 'l', nyxic_6c },\n  { '%', nyxic_25 },\n"),
 ('#define NYX_ICON_COUNT 54\n', '#define NYX_ICON_COUNT 55\n'),
]

GEN_EDITS = [
 (' \'l\': (None,   ["hourglass-medium", "hourglass"]),  # Pomodoro (dulu \'T\' = trofi)\n',
  ' \'l\': (None,   ["hourglass-medium", "hourglass"]),  # Pomodoro (dulu \'T\' = trofi)\n'
  ' \'%\': ("fill", ["leaf"]),                          # ' + MARK + ': ikon boot profil hemat-ram\n'),
]

def patch(path, edits):
    src = path.read_text(encoding="utf-8")
    if MARK in src:
        print(f"= {path}: sudah terpasang, dilewati"); return None
    out = src
    for i, (old, new) in enumerate(edits, 1):
        n = out.count(old)
        if n != 1:
            sys.exit(f"GAGAL {path}: potongan #{i} ditemukan {n}x (harus 1x):\n{old[:140]!r}\nTidak ada file yang diubah.")
        out = out.replace(old, new)
    return out

def main():
    jobs = [(PC, PC_EDITS), (PH, PH_EDITS), (OTA, OTA_EDITS), (ICD, ICD_EDITS), (GEN, GEN_EDITS)]
    for p, _ in jobs:
        if not p.exists(): sys.exit(f"{p} tidak ada -- jalankan dari root repo")
    results = [(p, patch(p, e)) for p, e in jobs]   # cek semua dulu, baru tulis
    for p, out in results:
        if out is not None:
            p.write_text(out, encoding="utf-8"); print("+ patched", p)

if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""NYXSCORE_CLOUD_V1: pasang pengiriman skor Nyx Score ke Supabase.

Jalankan dari akar repo:   python3 tools/patches/apply_nyxscore_cloud.py
Syarat: firmware/phone/nyxscore_cloud_renphone.ino sudah ada (file dari patch ini).
Aman dijalankan ULANG (idempotent): bagian yang sudah terpasang dilewati.
"""
import sys, pathlib

ROOT = pathlib.Path(".")
ABOUT = ROOT / "firmware/phone/about_renphone.ino"
PHONE = ROOT / "firmware/phone/phone.ino"
WF    = ROOT / ".github/workflows/build-firmware.yml"
NEWF  = ROOT / "firmware/phone/nyxscore_cloud_renphone.ino"
MARK  = "NYXSCORE_CLOUD_V1"

def rd(p): return p.read_text(encoding="utf-8")
def wr(p, s): p.write_text(s, encoding="utf-8", newline="\n")

def insert(path, anchor, new, before=False, label=""):
    s = rd(path)
    if new.strip() in s:
        print(f"  lewati  {label} (sudah terpasang)"); return True
    if s.count(anchor) != 1:
        print(f"  GAGAL   {label}: anchor ditemukan {s.count(anchor)}x (harus 1x)"); return False
    s = s.replace(anchor, new + anchor if before else anchor + new)
    wr(path, s); print(f"  ok      {label}"); return True

def main():
    for p in (ABOUT, PHONE, WF, NEWF):
        if not p.exists():
            print(f"Tidak ketemu: {p}  (jalankan dari akar repo; salin nyxscore_cloud_renphone.ino dulu)"); return 1
    ok = True
    # 1) about_renphone.ino: deklarasi + panggilan di akhir benchmark
    ok &= insert(ABOUT, "static void nscFinish() {",
        "void nscCloudQueue(uint32_t, const uint32_t*, const uint32_t*, uint16_t, const char*);   // " + MARK + " (nyxscore_cloud_renphone.ino)\n",
        before=True, label="about: deklarasi")
    ok &= insert(ABOUT, '  char b[40]; snprintf(b, sizeof b, "Nyx Score: %u", (unsigned)t);',
        "  nscCloudQueue(t, nscSc, nscRaw, nscMHz, rpLibsProfileName());   // " + MARK + ": kirim ke Supabase (no-op kalau tak dikonfigurasi)\n",
        before=True, label="about: panggilan di nscFinish")
    # 2) phone.ino: deklarasi + tick di loop()
    ok &= insert(PHONE, "void devRegTick(); const char* devRegId();",
        "void nscCloudTick();   // " + MARK + " (nyxscore_cloud_renphone.ino)\n",
        before=True, label="phone: deklarasi")
    ok &= insert(PHONE, "  devRegTick();     // DEVREG_V1:",
        "  nscCloudTick();   // " + MARK + ": kirim skor Nyx Score yang menunggu (no-op kalau tak ada)\n",
        before=True, label="phone: tick di loop")
    # 3) workflow build: salin file baru ke build_sketch
    ok &= insert(WF, "          cp firmware/phone/devreg_renphone.ino build_sketch/\n",
        "          cp firmware/phone/nyxscore_cloud_renphone.ino build_sketch/   # " + MARK + ": kirim skor benchmark ke Supabase\n",
        label="workflow: cp")
    print("SELESAI" if ok else "ADA YANG GAGAL (lihat di atas)")
    return 0 if ok else 2

if __name__ == "__main__":
    sys.exit(main())

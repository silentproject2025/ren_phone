#!/usr/bin/env python3
# apply_di_swipe_defer.py -- DI_SWIPE_DEFER_V1  (target: firmware/phone/phone.ino, CHANGELOG.md)
# Swipe halaman Home landscape tersendat kalau Dynamic Island aktif: pil (pulse / animasi / expanded) memaksa
# needRedraw tiap frame, berebut waktu dengan frame hardware-scroll pager.
# Sekarang selagi halaman bergerak (hpMotionNow()), redraw milik pil ditunda; begitu gerakan selesai digambar sekali.
# Pil beku sebentar saat swipe. Logika lain tidak berubah.
# Jalankan dari root repo:  python3 apply_di_swipe_defer.py
import os, sys
PH = os.path.join("firmware", "phone", "phone.ino")
CL = "CHANGELOG.md"
for p in (PH, CL):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
s = open(PH, encoding="utf-8", newline="").read()
cl = open(CL, encoding="utf-8", newline="").read()
if "DI_SWIPE_DEFER_V1" in s: print("sudah terpasang"); sys.exit(0)
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n"); cl = cl.replace("\r\n", "\n")
old = "  if(midAnim || (diState==DI_COMPACT && diPulse) || diTargetState==DI_EXPANDED) needRedraw=true;\n"
new = ("  {   // DI_SWIPE_DEFER_V1: selagi halaman Home digeser, jangan paksa redraw pil; gambar sekali setelah gerakan selesai\n"
       "    static bool diDeferred = false;\n"
       "    const bool diWant = midAnim || (diState==DI_COMPACT && diPulse) || diTargetState==DI_EXPANDED;\n"
       "    if(diWant && hpMotionNow()) diDeferred = true;\n"
       "    else if(diWant || diDeferred){ needRedraw = true; diDeferred = false; }\n"
       "  }\n")
if s.count(old) != 1: sys.exit("GAGAL: pola diUpdate ditemukan %dx (harus 1x)." % s.count(old))
s = s.replace(old, new)
m = "## Unreleased\n"
if m not in cl: sys.exit("GAGAL: '## Unreleased' tidak ada di CHANGELOG.md")
cl = cl.replace(m, m + "- Fixed: swiping Home pages in landscape stuttered while the Dynamic Island was active (DI_SWIPE_DEFER_V1). A pulsing, animating or expanded pill forced a redraw every frame and competed with the pager's hardware-scroll frames. While the page is moving the pill redraw is now deferred and drawn once when the motion ends, so the pill freezes for a moment during the swipe. Not yet compiled or tested on a device. Script: `apply_di_swipe_defer.py`\n", 1)
open(PH, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
open(CL, "w", encoding="utf-8", newline="").write(cl.replace("\n", nl))
print("OK: DI_SWIPE_DEFER_V1 terpasang")

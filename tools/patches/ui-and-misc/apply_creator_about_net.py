#!/usr/bin/env python3
# apply_creator_about_net.py -- CREATOR_ABOUT_NET_V1
# Jalankan dari root repo:  python3 apply_creator_about_net.py   (--check = cek anchor saja)
# About Phone: "Kreator" + lencana sekarang ikut verifikasi SERVER (sama dgn Chat/Telepon):
#   username publik terisi + sudah sinkron + ada di daftar get_creators()  ->  Kreator.
# Mekanisme RP_CREATOR_TAG lama tetap jalan sebagai cadangan (tanpa tag = tidak berpengaruh).
# Tidak di-cache: daftar kreator datang belakangan (WiFi + ~90 dtk), jadi status ikut berubah sendiri.
import os, sys
M = "CREATOR_ABOUT_NET_V1"
AB = os.path.join("firmware", "phone", "about_renphone.ino")
CHECK = "--check" in sys.argv
def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)
if not os.path.exists(AB): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % AB)
ab = rd(AB)
if M in ab: print("sudah terpasang (%s)" % M); sys.exit(0)
if "CREATOR_BADGE_V1" not in ab: sys.exit("GAGAL: about_renphone.ino belum punya CREATOR_BADGE_V1.")

# 1) fungsi lama (cek tag) -> ganti nama jadi cadangan
ab = sub(ab,
"""static bool creatorIsMe() {
  if (creatorState >= 0) return creatorState == 1;""",
"""static bool creatorTagIsMe() {                // CREATOR_ABOUT_NET_V1: cek tag lokal (cadangan)
  if (creatorState >= 0) return creatorState == 1;""", "creatorIsMe lama")

# 2) tambah creatorIsMe baru tepat setelah fungsi cadangan
ab = sub(ab,
"""
  return creatorState == 1;
}
""",
"""
  return creatorState == 1;
}

// CREATOR_ABOUT_NET_V1: kreator = username publik terisi + sudah sinkron ke server + ada di daftar kreator server.
// Murah (<= 8 perbandingan), jadi aman dipanggil tiap refresh / gambar. Tag lokal hanya cadangan.
const char* devRegName();
bool devRegNameSynced();
bool creatorNameIs(const char* nm);
static bool creatorIsMe() {
  const char* u = devRegName();
  if (u && u[0] && devRegNameSynced() && creatorNameIs(u)) return true;
  return creatorTagIsMe();
}
""", "akhir fungsi tag")

if CHECK: print("OK: semua anchor ditemukan (%s)" % M); sys.exit(0)
wr(AB, ab)
print("terpasang: %s di %s" % (M, AB))

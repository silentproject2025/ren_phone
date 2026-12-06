#!/usr/bin/env python3
# apply_chat_name_follow.py -- CHAT_NAME_FOLLOW_V1
# Jalankan dari root repo:  python3 apply_chat_name_follow.py   (--check = cek anchor saja)
# Nama di Chat otomatis mengikuti USERNAME publik (Profil) begitu username itu sudah sinkron ke server.
# Sebelumnya nama Chat disimpan sekali (mis. "Pemilik" dari nama profil bawaan) lalu tak pernah diperbarui, dan
# layar pengaturan Chat (kolom Nama) hanya muncul kalau login belum terisi -> tidak ada cara mengubahnya.
# Dicek tiap Chat dibuka. Username belum sinkron / kosong = nama Chat tidak disentuh.
import os, sys
M = "CHAT_NAME_FOLLOW_V1"
CH = os.path.join("firmware", "phone", "chat_renphone.ino")
CHECK = "--check" in sys.argv
def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)
if not os.path.exists(CH): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % CH)
ch = rd(CH)
if M in ch: print("sudah terpasang (%s)" % M); sys.exit(0)

ch = sub(ch,
"""  if (!chatConfigured() && chatCfgFromSd()) { chatCfgSave(); showToast(RPTR("Konfigurasi dimuat dari SD"), 2200); }
""",
"""  if (!chatConfigured() && chatCfgFromSd()) { chatCfgSave(); showToast(RPTR("Konfigurasi dimuat dari SD"), 2200); }
  { const char* un = devRegName();                    // CHAT_NAME_FOLLOW_V1: nama Chat = username publik yg sudah sinkron
    if (un && un[0] && devRegNameSynced() && !chatName.equals(un)) { chatName = un; chatCfgSave(); } }
""", "chatEnter")

if CHECK: print("OK: semua anchor ditemukan (%s)" % M); sys.exit(0)
wr(CH, ch)
print("terpasang: %s di %s" % (M, CH))

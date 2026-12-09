#!/usr/bin/env python3
# apply_kapsul_bangkit_langit.py -- KAPSUL_V1 / BANGKIT_V1 / LANGIT_V1 / VAULT_V1
# Jalankan dari root repo:  python3 tools/patches/apply_kapsul_bangkit_langit.py
#
# Memasang tiga app baru + penyimpanan cloud-nya:
#   Kapsul Waktu (SCR_KAPSUL, ikon '&')  firmware/phone/kapsul_core.h  + kapsul_renphone.ino   tests/kapsul/run.sh
#   Hari Bangkit (SCR_BANGKIT, ikon '^') firmware/phone/bangkit_core.h + bangkit_renphone.ino  tests/bangkit/run.sh
#   Langit Malam (SCR_LANGIT, ikon '%')  firmware/phone/langit_core.h  + langit_renphone.ino   tests/langit/run.sh
#   Vault (data app terenkripsi di Supabase)  firmware/phone/backup_vault_renphone.ino + supabase/vault.sql
#   Bersama: firmware/phone/daycal_core.h
# Skrip ini hanya integrasi: phone.ino (enum, prototipe, apps[], APP_COUNT 53 -> 56, 3 ikon), features_renphone.ino (3 poll),
# build-firmware.yml (cp), kamus bahasa, CHANGELOG, docs. Aman dijalankan ulang. Bila satu pola tidak cocok, TIDAK ADA berkas diubah.
import os, re, sys, subprocess

MARK = "KAPSUL_V1"
PH   = os.path.join("firmware", "phone", "phone.ino")
FT   = os.path.join("firmware", "phone", "features_renphone.ino")
WF   = os.path.join(".github", "workflows", "build-firmware.yml")
CL   = "CHANGELOG.md"
DOC  = os.path.join("docs", "features", "system-ui.md")
PAIRS = os.path.join("tools", "i18n_pairs.txt")
NEWFILES = [os.path.join("firmware", "phone", n) for n in (
    "daycal_core.h", "kapsul_core.h", "kapsul_renphone.ino", "bangkit_core.h", "bangkit_renphone.ino",
    "langit_core.h", "langit_renphone.ino", "backup_vault_renphone.ino")] + [os.path.join("supabase", "vault.sql")]

EN = {
 "1 menit": "1 minute", "7 hari": "7 days", "30 hari": "30 days", "3 bulan": "3 months", "6 bulan": "6 months", "1 tahun": "1 year",
 "Menunggu sinkron cloud...": "Waiting to sync to cloud...", "Menyimpan ke cloud...": "Saving to cloud...", "Tersimpan di cloud": "Saved to cloud",
 "Disinkronkan dari cloud": "Synced from cloud", "Sinkron dengan cloud": "In sync with cloud", "Data cloud rusak, diabaikan": "Cloud data is corrupt, ignored",
 "Kapsul waktu terbuka!": "Time capsule unlocked!", "Jam belum sinkron, sambungkan WiFi dulu": "Clock not synced, connect to WiFi first",
 "Kapsul penuh": "Capsules full", "Tulis pesannya dulu": "Write the message first", "Kapsul terkunci": "Capsule locked",
 "Menunggu jam sinkron (WiFi)...": "Waiting for clock sync (WiFi)...", "Belum ada kapsul": "No capsules yet",
 "Tulis pesan untuk dirimu di masa depan.": "Write a message to your future self.", "Ketuk + Baru untuk mulai.": "Tap + New to start.",
 "Terkunci": "Locked", "dibuat": "created", "Dibuka dalam": "Opens in", "Terkunci sampai": "Locked until", "Dibuat": "Created",
 "Isinya baru bisa dibaca saat waktunya tiba.": "You can read it once the time comes.", "Yakin hapus? Ketuk lagi": "Sure? Tap again to delete",
 "Hapus kapsul": "Delete capsule", "Kapsul baru": "New capsule",
 "Ketuk untuk menulis pesan untuk dirimu di masa depan...": "Tap to write a message to your future self...", "Dibuka dalam:": "Opens in:",
 "Kunci kapsul": "Lock capsule", "Kapsul": "Capsule", "Kapsul Waktu": "Time Capsule", "+ Baru": "+ New", "Menyinkronkan...": "Syncing...",
 "Olahraga": "Exercise", "Tidur cukup": "Enough sleep", "Ngoding": "Coding", "Baca buku": "Read a book", "Minum air": "Drink water", "Meditasi": "Meditation",
 "Isi nama pengguna GitHub dulu": "Enter a GitHub username first", "Mengambil dari GitHub...": "Fetching from GitHub...",
 "hari aktif (30 hari)": "active days (30 days)", "Pengguna GitHub tidak ditemukan": "GitHub user not found",
 "Batas GitHub tercapai, coba nanti": "GitHub rate limit reached, try later", "RAM kurang, coba lagi nanti": "Not enough RAM, try again later",
 "Gagal tersambung ke GitHub": "Could not connect to GitHub", "Jangan putus streak-mu hari ini!": "Don't break your streak today!",
 "Otomatis dari GitHub": "Automatic from GitHub", "Lencana": "Badge", "hari!": "days!", "Beri nama kebiasaannya": "Name the habit",
 "Kebiasaan penuh": "Habits full", "Kebiasaan ditambahkan": "Habit added", "Nama pengguna GitHub tidak valid": "Invalid GitHub username",
 "Belum ada kebiasaan": "No habits yet", "Mulai dari satu hal kecil setiap hari.": "Start with one small thing every day.",
 "Ketuk + Habit untuk menambah.": "Tap + Habit to add one.", "terbaik": "best", "hari berturut-turut": "days in a row",
 "Lencana berikutnya:": "Next badge:", "hari lagi": "days to go", "Otomatis (GitHub)": "Automatic (GitHub)", "Batalkan centang": "Uncheck",
 "Centang hari ini": "Check today", "Kebiasaan baru": "New habit", "Nama kebiasaan...": "Habit name...",
 "Centang otomatis dari GitHub": "Auto-check from GitHub", "Nama pengguna GitHub": "GitHub username",
 "Kebiasaan yang ditautkan terisi otomatis dari": "The linked habit is filled automatically from",
 "push ke repo publik (90 hari terakhir).": "pushes to public repos (last 90 days).", "Belum ada nama pengguna": "No username yet",
 "Simpan & sinkron": "Save & sync", "Hari Bangkit": "Rise Days", "Sekarang": "Now", "Matahari": "Sun", "Bulan": "Moon",
 "Merkurius": "Mercury", "Saturnus": "Saturn", "tinggi": "altitude", "azimut": "azimuth", "Ketuk bintang atau planet": "Tap a star or planet",
 "Siang hari: bintang tidak terlihat": "Daytime: stars are not visible", "Senja: hanya yang terang terlihat": "Twilight: only bright ones are visible",
 "Malam: langit gelap": "Night: dark sky", "terang": "lit", "Langit yang sama di atas semua orang.": "The same sky above everyone.",
 "Langit Malam": "Night Sky", "Belum ada data di cloud": "No data in the cloud yet",
 "Data cloud rusak / bukan milik perangkat ini": "Cloud data is corrupt / not from this device",
 "Terlalu cepat, mencoba lagi...": "Too fast, retrying...", "Cloud dimatikan di firmware": "Cloud is disabled in firmware",
 "Cloud tidak tersambung": "Cloud not connected",
}

def rd(p):
    with open(p, encoding="utf-8", newline="") as f: return f.read()
def wr(p, s):
    with open(p, "w", encoding="utf-8", newline="") as f: f.write(s)
def sub(s, old, new, label):
    n = s.count(old)
    if n != 1:
        sys.exit("GAGAL: pola '%s' cocok %d kali (harus 1). Tidak ada berkas diubah." % (label, n))
    return s.replace(old, new)
def norm(s):
    nl = "\r\n" if "\r\n" in s else "\n"
    return s.replace("\r\n", "\n"), nl

def main():
    for p in [PH, FT, WF, CL, DOC, PAIRS] + NEWFILES:
        if not os.path.exists(p):
            sys.exit("GAGAL: %s tidak ada. Jalankan dari root repo dan pastikan semua berkas baru sudah disalin." % p)
    if MARK in rd(PH):
        print("Sudah diterapkan (%s)." % MARK); return

    # ---- semua string RPTR di berkas baru harus punya terjemahan (atau sudah ada di kamus) ----
    pr, prnl = norm(rd(PAIRS))
    have = set(l.split(" ::: ")[0] for l in pr.split("\n") if " ::: " in l and not l.startswith("#"))
    used = []
    for p in NEWFILES:
        if p.endswith((".ino",)):
            for m in re.finditer(r'RPTR\("((?:[^"\\]|\\.)*)"\)', rd(p)):
                if m.group(1) not in used: used.append(m.group(1))
    SAME = ("GitHub", "Streak", "+ Habit")           # sama di kedua bahasa: tidak perlu masuk kamus
    missing = [u for u in used if u not in have and u not in EN and u not in SAME]
    if missing:
        sys.exit("GAGAL: string tanpa terjemahan: %r" % missing)

    p, pnl = norm(rd(PH))
    p = sub(p, "              // Gempa: info gempa bumi BMKG -- lihat gempa_renphone.ino + gempa_core.h  // GEMPA_APP_V1\n              SCR_GEMPA };\n",
        "              // Gempa: info gempa bumi BMKG -- lihat gempa_renphone.ino + gempa_core.h  // GEMPA_APP_V1\n"
        "              SCR_GEMPA,\n"
        "              // Kapsul Waktu / Hari Bangkit / Langit Malam -- lihat kapsul_renphone.ino, bangkit_renphone.ino, langit_renphone.ino  // KAPSUL_V1\n"
        "              SCR_KAPSUL, SCR_BANGKIT, SCR_LANGIT };\n", "enum")
    p = sub(p,
        "void gmpEnter(); void gmpExit(); void drawGmp(LGFX_Sprite&); void gmpTouch(int,int,bool,bool); void gmpPoll();   // GEMPA_APP_V1\n",
        "void gmpEnter(); void gmpExit(); void drawGmp(LGFX_Sprite&); void gmpTouch(int,int,bool,bool); void gmpPoll();   // GEMPA_APP_V1\n"
        "void ksEnter(); void ksExit(); void drawKs(LGFX_Sprite&); void ksTouch(int,int,bool,bool); void ksPoll();   // KAPSUL_V1\n"
        "void bgEnter(); void bgExit(); void drawBg(LGFX_Sprite&); void bgTouch(int,int,bool,bool); void bgPoll();   // BANGKIT_V1\n"
        "void lngEnter(); void lngExit(); void drawLng(LGFX_Sprite&); void lngTouch(int,int,bool,bool); void lngPoll();   // LANGIT_V1\n", "proto")
    p = sub(p,
        "  { \"Gempa\", 'e', 0, gmpEnter, gmpExit, drawGmp, gmpTouch, SCR_GEMPA },\n};\n",
        "  { \"Gempa\", 'e', 0, gmpEnter, gmpExit, drawGmp, gmpTouch, SCR_GEMPA },\n"
        "  // ---- Kapsul Waktu: pesan untuk diri sendiri, terkunci sampai tanggal tertentu ----  // KAPSUL_V1\n"
        "  { \"Kapsul Waktu\", '&', 0, ksEnter, ksExit, drawKs, ksTouch, SCR_KAPSUL },\n"
        "  // ---- Hari Bangkit: pelacak kebiasaan + streak, bisa tertaut GitHub ----  // BANGKIT_V1\n"
        "  { \"Hari Bangkit\", '^', 0, bgEnter, bgExit, drawBg, bgTouch, SCR_BANGKIT },\n"
        "  // ---- Langit Malam: peta bintang, Bulan, dan planet di atas kotamu ----  // LANGIT_V1\n"
        "  { \"Langit Malam\", '%', 0, lngEnter, lngExit, drawLng, lngTouch, SCR_LANGIT },\n};\n", "apps[]")
    p = sub(p, "#define APP_COUNT (53 - RP_NASA_N)", "#define APP_COUNT (56 - RP_NASA_N)", "APP_COUNT")
    p = sub(p, "    case 'e': { // GEMPA_APP_V1:",
        "    case '&': { // KAPSUL_V1: Kapsul Waktu: kapsul (pil) dua tone + jam kecil\n"
        "      int rr=max(8,r-5);\n"
        "      nyxAaRR(s, cx-rr, cy-rr/2, rr*2, rr, rr/2, ic);\n"
        "      s.fillRect(cx-1, cy-rr/2, 2, rr, bgCircle);\n"
        "      nyxAaCircle(s, cx+rr/2, cy, max(2,rr/5), bgCircle);\n"
        "      break;\n"
        "    }\n"
        "    case '^': { // BANGKIT_V1: Hari Bangkit: tiga batang yang menaik\n"
        "      int rr=max(8,r-6); int bw=max(4,rr*2/3); int gx=cx-(3*bw+4)/2;\n"
        "      for(int k=0;k<3;k++){ int h=rr*(k+2)/2; nyxAaRR(s, gx+k*(bw+2), cy+rr-h, bw, h, 2, ic); }\n"
        "      break;\n"
        "    }\n"
        "    case '%': { // LANGIT_V1: Langit Malam: bulan sabit + bintang\n"
        "      int rr=max(8,r-6);\n"
        "      nyxAaCircle(s, cx-rr/5, cy+rr/8, rr, ic);\n"
        "      nyxAaCircle(s, cx+rr/3, cy-rr/8, rr*4/5, bgCircle);\n"
        "      { int sx=cx+rr/2, sy=cy-rr*2/3, a=max(3,rr/3); s.drawLine(sx-a,sy,sx+a,sy,ic); s.drawLine(sx,sy-a,sx,sy+a,ic); s.fillCircle(sx,sy,1,ic); }\n"
        "      break;\n"
        "    }\n"
        "    case 'e': { // GEMPA_APP_V1:", "ikon")

    f, fnl = norm(rd(FT))
    f = sub(f, "  gmpPoll();        // GEMPA_APP_V1: app Gempa (gempa_renphone.ino)\n",
        "  gmpPoll();        // GEMPA_APP_V1: app Gempa (gempa_renphone.ino)\n"
        "  ksPoll();         // KAPSUL_V1: app Kapsul Waktu (kapsul_renphone.ino)\n"
        "  bgPoll();         // BANGKIT_V1: app Hari Bangkit (bangkit_renphone.ino)\n"
        "  lngPoll();        // LANGIT_V1: app Langit Malam (langit_renphone.ino)\n", "featuresLoopPoll")

    w, wnl = norm(rd(WF))
    m = re.search(r"^( *)cp firmware/phone/gempa_renphone\.ino build_sketch/.*$", w, re.M)
    if not m: sys.exit("GAGAL: baris cp gempa_renphone.ino tidak ketemu di %s. Tidak ada berkas diubah." % WF)
    if "kapsul_renphone.ino" in w or "langit_renphone.ino" in w or "bangkit_renphone.ino" in w:
        sys.exit("GAGAL: berkas app baru sudah ada di workflow tapi penanda belum. Periksa manual.")
    ind = m.group(1)
    lines = [("daycal_core.h", "kalender sipil bersama"), ("kapsul_core.h", "inti Kapsul Waktu"), ("kapsul_renphone.ino", "app Kapsul Waktu"),
             ("bangkit_core.h", "inti Hari Bangkit"), ("bangkit_renphone.ino", "app Hari Bangkit"),
             ("langit_core.h", "inti Langit Malam"), ("langit_renphone.ino", "app Langit Malam"),
             ("backup_vault_renphone.ino", "vault: data app terenkripsi di Supabase")]
    add = "".join("\n%scp firmware/phone/%s build_sketch/   # KAPSUL_V1: %s" % (ind, n, d) for n, d in lines)
    w = w[:m.end()] + add + w[m.end():]

    new_pairs = [(k, v) for k, v in EN.items() if k not in have and k != v]
    pr = pr.rstrip("\n") + "\n# --- Kapsul Waktu / Hari Bangkit / Langit Malam (KAPSUL_V1) ---\n" + "\n".join("%s ::: %s" % kv for kv in new_pairs) + "\n"

    c, cnl = norm(rd(CL))
    entry = (
        "- New: three apps and an encrypted cloud store (KAPSUL_V1, BANGKIT_V1, LANGIT_V1, VAULT_V1). "
        "*Kapsul Waktu* (Time Capsule, icon `&`): write a message to your future self and lock it for 1 minute, 7 days, 30 days, 3 months, 6 months or 1 year; "
        "when the time comes a Dynamic Island notice appears and the message can be opened. It needs a synced clock (NTP), so a wrong clock cannot open a capsule early. "
        "It is a promise lock, not a safe: the text sits on the SD card (FFat without SD) in plain text, so someone who pulls the card can read it. "
        "*Hari Bangkit* (Rise Days, icon `^`): up to 6 daily habits with a tap to check today, current and best streak, 7 badges (3, 7, 14, 30, 60, 100, 365 days), "
        "a 12-week calendar and a gentle 20:00 reminder when a streak of 2+ days is still unchecked. One habit can be linked to GitHub: days with a public `PushEvent` "
        "(`api.github.com/users/<name>/events/public`, no key, 60 requests per hour per IP, last 90 days only) are checked automatically; the reply is read as a stream and never held whole. "
        "*Langit Malam* (Night Sky, icon `%`): all-sky map above the Weather city with ~90 bright stars, constellation lines, Sun, Moon and Mercury to Saturn, computed on the device from the NTP clock "
        "(accuracy about 1 degree for planets and the Moon, see `langit_core.h`); North is up and East is on the left; tap an object for its name, altitude and azimuth; the buttons shift time by 1 or 6 hours. "
        "Kapsul and Hari Bangkit are stored on the SD card and also in your own Supabase database: new `backup_vault_renphone.ino` and `supabase/vault.sql` (run it after `backup.sql`) "
        "use the same device code, token and encryption key as Cloud Backup, so the server only sees random bytes; the newer copy (by `savedAt`) wins, and everything keeps working offline. "
        "New files `daycal_core.h`, `kapsul_core.h`, `bangkit_core.h`, `langit_core.h`, the four `.ino` files (registered in `build-firmware.yml`), PC tests `tests/kapsul`, `tests/bangkit`, `tests/langit`, "
        "new `SCR_KAPSUL`, `SCR_BANGKIT`, `SCR_LANGIT` and three `apps[]` entries (`APP_COUNT` 53 -> 56), three icons, three poll calls in `featuresLoopPoll()` and @@N@@ new translation pairs. "
        "Not yet compiled on the real build or tested on a device: the pure logic is covered by the PC tests, and the `.ino` files were only syntax-checked against stub headers.\n").replace("@@N@@", str(len(new_pairs)))
    if "## Unreleased\n" in c:
        c = c.replace("## Unreleased\n", "## Unreleased\n" + entry, 1)
    else:
        c = sub(c, "# Changelog\n\n", "# Changelog\n\n## Unreleased\n" + entry + "\n", "changelog")

    d, dnl = norm(rd(DOC))
    d = d.rstrip("\n") + (
        "\n\n## Time Capsule, Rise Days and Night Sky (KAPSUL_V1, BANGKIT_V1, LANGIT_V1) `BETA`\n\n"
        "Not yet compiled on the real build or tested on a device.\n\n"
        "**Kapsul Waktu** keeps messages to your future self. Tap *+ Baru*, write the message, pick how long it stays locked (1 minute for testing, 7 days, 30 days, 3 months, 6 months, 1 year) and tap *Kunci kapsul*. "
        "Locked capsules show only a countdown; when the time comes you get a notice and can read the message. A synced clock is required to create or open a capsule. "
        "It is a promise lock, not a safe: the file `/kapsul.dat` on the SD card is plain text.\n\n"
        "**Hari Bangkit** tracks up to 6 daily habits. Tap the circle to check today, tap the row for streak, badges and a 12-week calendar. In *GitHub* you set a username; the habit marked *Centang otomatis dari GitHub* "
        "is then checked for every day with a public push (last 90 days). Private repositories do not appear in GitHub's public events.\n\n"
        "**Langit Malam** draws the sky above the city chosen in the Weather app. North is up, East is left. Tap a star or planet for its name, altitude and azimuth; the arrows shift time by 1 or 6 hours and *Sekarang* returns to now. "
        "Planet and Moon positions are accurate to about 1 degree, which is enough to answer \"what is that bright star?\", not for navigation.\n\n"
        "**Cloud storage for Kapsul and Hari Bangkit.** Both apps also keep their data in your Supabase project (table `device_vault`). Run `supabase/vault.sql` once in the SQL editor, after `setup.sql` and `backup.sql`. "
        "The data is encrypted on the phone with the same key as Cloud Backup, so the database only holds random bytes. Tap the status line at the bottom of an app to sync again. "
        "Without WiFi everything keeps working locally and syncs later; if both copies differ, the newer one wins.\n")

    wr(PH, p.replace("\n", pnl)); wr(FT, f.replace("\n", fnl)); wr(WF, w.replace("\n", wnl))
    wr(PAIRS, pr.replace("\n", prnl)); wr(CL, c.replace("\n", cnl)); wr(DOC, d.replace("\n", dnl))
    gen = os.path.join("tools", "gen_i18n.py")
    if os.path.exists(gen):
        subprocess.run([sys.executable, gen], check=False)
    print("OK: %s diterapkan." % MARK)

main()

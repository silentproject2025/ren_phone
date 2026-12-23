#!/usr/bin/env python3
# apply_webview_phone.py (WEB_PHONE_V1): browser teks `webview` bisa dipasang lewat Update Luckfox di HP dan dicoba
# dari layar Minecraft (tombol "Web (uji)"), tanpa adb. Jalankan dari root repo:  python3 apply_webview_phone.py
# Mengubah:
#   firmware/spi_link/luckfox/updater.sh      webview = program manual (path, vers, mkroom, apply), webcap (web.ok), $UP/WEB sekali pakai
#   firmware/phone/ota_check_renphone.ino     webview masuk daftar Update Luckfox
#   firmware/phone/doom_renphone.ino          tombol "Web (uji)" di layar Minecraft
#   .github/workflows/release-luckfox.yml     webview masuk info.txt rilis
#   tests/webview/test_launch.sh              uji $UP/WEB
#   firmware/spi_link/webview/README.md       cara pakai tanpa adb
import sys

TAG = "WEB_PHONE_V1"


def patch(path, pairs, marker=TAG):
    s = open(path, encoding="utf-8").read()
    if marker in s:
        print("lewati (sudah dipatch):", path)
        return
    for old, new in pairs:
        n = s.count(old)
        if n != 1:
            sys.exit("GAGAL %s: potongan ditemukan %d kali (harus 1):\n%s" % (path, n, old[:200]))
        s = s.replace(old, new)
    open(path, "w", encoding="utf-8").write(s)
    print("ok:", path)


UPD = "firmware/spi_link/luckfox/updater.sh"
OTA = "firmware/phone/ota_check_renphone.ino"
DM = "firmware/phone/doom_renphone.ino"
WF = ".github/workflows/release-luckfox.yml"
TL = "tests/webview/test_launch.sh"
RD = "firmware/spi_link/webview/README.md"

patch(UPD, [
    # 1. path_of: webview ada di $ROOT/.bin (seperti mc)
    ('emugba|emunes|vid|ffmpeg|mc) echo "$ROOT/.bin/$1" ;;',
     'emugba|emunes|vid|ffmpeg|mc|webview) echo "$ROOT/.bin/$1" ;;   # ' + TAG),
    # 2. versi yang dilaporkan ke HP
    ('for n in updater splfsd conf doom mc rgatest',
     'for n in updater splfsd conf doom mc webview rgatest'),
    # 3. AUTOFREE: program lama boleh dihapus bila ruang kurang
    ('    doom|mc|wpprep|rgatest|mapsrender|emugba|emunes|vid|ffmpeg)   # MC_LFX_V1',
     '    doom|mc|webview|wpprep|rgatest|mapsrender|emugba|emunes|vid|ffmpeg)   # MC_LFX_V1'),
    # 4. apply: program manual (tanpa uji coba / rollback)
    ('[ "$name" = vid ] || [ "$name" = ffmpeg ]; then   # MAPS_LFX_V1',
     '[ "$name" = vid ] || [ "$name" = ffmpeg ] || [ "$name" = webview ]; then   # MAPS_LFX_V1'),
    # 5. webcap + pembacaan $UP/WEB sekali pakai
    ('mcrun() {\n  { IFS= read -r sc; } <"$UP/MC"; rm -f "$UP/MC"',
     '# ' + TAG + ': $UP/web.ok ada bila $ROOT/.bin/webview terpasang (HP memeriksanya sebelum tombol "Web (uji)" jalan).\n'
     'webcap() {\n'
     '  if [ -f "$ROOT/.bin/webview" ]; then [ -f "$UP/web.ok" ] || echo 1 >"$UP/web.ok"; else rm -f "$UP/web.ok"; fi\n'
     '}\n'
     'mcrun() {\n  { IFS= read -r sc; } <"$UP/MC"; rm -f "$UP/MC"'),
    ('  if [ ! -f "$d" ]; then state playerr nofile mc; return; fi',
     '  # ' + TAG + ': HP menulis $UP/WEB (baris 1 = .web/<nama>.html) lalu $UP/MC. Sekali pakai: langsung dihapus. Nama di luar .web/ ditolak.\n'
     '  if [ -f "$UP/WEB" ]; then\n'
     '    { IFS= read -r ww; } <"$UP/WEB"; rm -f "$UP/WEB"; ww=$(printf %s "$ww" | tr -d \'\\r\')\n'
     '    case "$ww" in .web/*..*|.web/*/*) ww= ;; .web/*.html|.web/*.htm) ;; *) ww= ;; esac\n'
     '    [ -n "$ww" ] || ww=.web/test.html\n'
     '    if [ -f "$ROOT/.bin/webview" ]; then d=$ROOT/.bin/webview; wt=$ww; fi\n'
     '  fi\n'
     '  if [ ! -f "$d" ]; then state playerr nofile mc; return; fi'),
    ('  mccap\n  wppcap\n', '  mccap\n  webcap\n  wppcap\n'),
])

patch(OTA, [
    ('  { "mc",      "mc",          "", 0 },   // MC_LFX_V1: Minecraft clone\n',
     '  { "mc",      "mc",          "", 0 },   // MC_LFX_V1: Minecraft clone\n'
     '  { "webview", "webview",     "", 0 },   // ' + TAG + ': browser teks (uji dari layar Minecraft)\n'),
    ('!strcmp(it.name, "mc") ||', '!strcmp(it.name, "mc") || !strcmp(it.name, "webview") ||'),
    ('strcmp(it.name, "mc") == 0 ||', 'strcmp(it.name, "mc") == 0 || strcmp(it.name, "webview") == 0 ||'),
])

patch(WF, [
    ('mc:mc rgatest:rga_test', 'mc:mc webview:webview rgatest:rga_test'),
], marker="webview:webview")

patch(DM, [
    ('void drawMc(LGFX_Sprite& s){',
     '// ' + TAG + ': tombol "Web (uji)" -- menjalankan program `webview` di Luckfox lewat jalur yang sama dengan Minecraft.\n'
     '// Halaman uji lokal /.web/test.html ditulis bila belum ada; /.update/WEB (sekali pakai) memberi tahu updater.sh agar\n'
     '// menjalankan webview, bukan mc. Sisi S3 (unduh halaman internet) belum ada, jadi hanya halaman lokal.\n'
     'static const char MC_WEB_HTML[] =\n'
     '  "<html><head><title>Uji browser Accretion</title></head><body>\\n"\n'
     '  "<h1>Browser Accretion</h1>\\n"\n'
     '  "<p>Ini halaman uji lokal. Geser jari untuk gulir, tombol blok kiri/kanan memilih tautan.</p>\\n"\n'
     '  "<h2>Daftar</h2><ul><li>Satu</li><li>Dua</li><li>Tiga</li></ul>\\n"\n'
     '  "<p><a href=\\"https://example.com/\\">example.com</a> | <a href=\\"https://id.wikipedia.org/\\">Wikipedia</a></p>\\n"\n'
     '  "<hr><pre>pre: spasi   dan   kolom\\n  tetap</pre>\\n"\n'
     '  "</body></html>\\n";\n'
     'static int mcWebX(){ return 16 + (SCR_W - 32) * 3 / 5 + 4; }\n'
     'static void mcWebStart(){\n'
     '  if(!(sdReady && lfxSD.ping() && lfxSD.exists("/.update/web.ok"))){ showToast("Jalankan Update Luckfox dulu"); return; }\n'
     '  lfxSD.mkdir("/.web");\n'
     '  if(!lfxSD.exists("/.web/test.html")){\n'
     '    File h = lfxSD.open("/.web/test.html", "w");\n'
     '    if(!h){ showToast("Gagal menulis halaman uji"); return; }\n'
     '    h.print(MC_WEB_HTML); h.close();\n'
     '  }\n'
     '  lfxSD.mkdir("/.update"); lfxSD.remove("/.update/WEB.tmp");\n'
     '  File w = lfxSD.open("/.update/WEB.tmp", "w");\n'
     '  if(!w){ showToast("Gagal menghubungi Luckfox"); return; }\n'
     '  w.print(".web/test.html\\n"); w.close();\n'
     '  if(!lfxSD.rename("/.update/WEB.tmp", "/.update/WEB")){ showToast("Gagal menghubungi Luckfox"); return; }\n'
     '  emuRom[0] = 0; emuSys = 4;\n'
     '  vibTap();\n'
     '  navPush(SCR_DOOM);\n'
     '}\n\n'
     'void drawMc(LGFX_Sprite& s){'),
    ('  s.fillRoundRect(16, dy, SCR_W - 32, 30, 8, T().surface);\n'
     '  s.setTextSize(1); s.setTextColor(T().text);\n'
     '  { const char* t = mcDetail ? "Detail: Tajam (berat)" : "Detail: Ringan (cepat)"; s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, dy + 11); s.print(t); }\n',
     '  const int wx = mcWebX();   // ' + TAG + '\n'
     '  s.fillRoundRect(16, dy, wx - 20, 30, 8, T().surface);\n'
     '  s.fillRoundRect(wx, dy, SCR_W - 16 - wx, 30, 8, T().surface);\n'
     '  s.setTextSize(1); s.setTextColor(T().text);\n'
     '  { const char* t = mcDetail ? "Detail: Tajam" : "Detail: Ringan"; s.setCursor(16 + (wx - 20 - s.textWidth(t)) / 2, dy + 11); s.print(t); }\n'
     '  { const char* t = "Web (uji)"; s.setCursor(wx + (SCR_W - 16 - wx - s.textWidth(t)) / 2, dy + 11); s.print(t); }\n'),
    ('  if(mcDY >= mcDetY() - 4 && mcDY < mcDetY() + 34){\n    mcDetail = !mcDetail;',
     '  if(mcDY >= mcDetY() - 4 && mcDY < mcDetY() + 34){\n'
     '    if(mcDX >= mcWebX() - 2){ mcWebStart(); return; }   // ' + TAG + '\n'
     '    mcDetail = !mcDetail;'),
])

patch(TL, [
    ('kill $P; kill "$(cat "$PIDF")" 2>/dev/null; wait $P 2>/dev/null\necho "LULUS (mc <-> webview lewat WEBTEST)"; rm -rf "$T"',
     '# ' + TAG + ': $UP/WEB sekali pakai (tanpa WEBTEST), nama di luar .web/ ditolak\n'
     'sleep 2; echo ".web/y.html" >"$UP/WEB"; echo 2 >"$UP/MC"; waitcall "^webview -f .web/y.html -hs 54"\n'
     '[ ! -f "$UP/WEB" ] || die "WEB tidak dihapus setelah dipakai"\n'
     'sleep 2; echo "../../etc/passwd" >"$UP/WEB"; echo 2 >"$UP/MC"; waitcall "^webview -f .web/test.html -hs 54"\n'
     'sleep 2; echo 2 >"$UP/MC"; n=0; while [ $n -lt 12 ] && [ "$(grep -c "^mc -scale 2" "$T/calls")" -lt 2 ]; do sleep 1; n=$((n+1)); done\n'
     '[ "$(grep -c "^mc -scale 2" "$T/calls")" -ge 2 ] || die "mc tidak kembali setelah WEB sekali pakai"\n'
     'kill $P; kill "$(cat "$PIDF")" 2>/dev/null; wait $P 2>/dev/null\n'
     'echo "LULUS (mc <-> webview lewat WEBTEST dan WEB)"; rm -rf "$T"'),
])

patch(RD, [
    ('## Uji di perangkat sekarang (tanpa mengubah firmware HP)',
     '## Uji dari HP saja, tanpa adb (' + TAG + ')\n\n'
     '1. HP: *Daya/Update Luckfox*, ketuk dua kali sampai selesai. `webview` ikut terpasang bila rilis `luckfox-latest` memilikinya.\n'
     '2. Buka app Minecraft, ketuk **Web (uji)** di kanan baris Detail. HP menulis halaman uji `/.web/test.html` bila belum ada, lalu menjalankan `webview`.\n'
     '3. Keluar seperti keluar dari Minecraft (tombol Back). Sekali pakai: ketuk **Main** berikutnya kembali ke Minecraft.\n\n'
     '## Uji lewat adb (tanpa mengubah firmware HP)'),
])

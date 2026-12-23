#!/usr/bin/env python3
# apply_codec_modules.py -- hardware encoder (VENC) Luckfox: muat modul kernel setiap boot + diagnostik recmux.
#
# Masalah: /dev/mpi tidak ada setelah boot karena modul codec Rockchip tidak pernah di-insmod
# ("Failed to open /dev/mpi", "open mpp_vcodec failed", "Assertion dmaBase != RT_NULL").
# Urutan yang terbukti jalan di perangkat ini (rga3/rve/rknpu sudah ter-load otomatis oleh sistem):
#   rk_dvbm -> mpp_vcodec -> video_rkcif -> video_rkisp -> rockit
# (rockit.ko butuh simbol rkisp_rockit_* dari video_rkisp.ko, walaupun kamera tidak dipakai.)
#
# Patch 1: firmware/spi_link/luckfox/updater.sh  -> fungsi codecmods(), dipanggil sekali tiap updater start (saat boot).
#          Aman diulang: dilewati bila /dev/mpi/venc sudah ada; "File exists" dari insmod diabaikan.
# Patch 2: firmware/spi_link/recmux/recmux.c     -> pesan gagal lebih rinci (emit / rechw / mux / ffmpeg / rename)
#          supaya jelas tahap mana yang gagal. (Sebelumnya "rechw=0" membingungkan: itu kode keluar rechw = SUKSES;
#          yang gagal tahap sesudahnya.)
#
# Pakai: python3 apply_codec_modules.py [path/ke/repo]
# Setelah patch: build ulang recmux dan taruh updater.sh baru di /userdata (atau update lewat HP seperti biasa).
import sys, os

root = sys.argv[1] if len(sys.argv) > 1 else "."


def patch(rel, pairs, tag):
    p = os.path.join(root, *rel.split("/"))
    s = open(p, encoding="utf-8").read()
    if tag in s:
        print(rel, ": sudah terpasang")
        return
    for old, new in pairs:
        if s.count(old) != 1:
            print("GAGAL:", rel, "-> target tidak unik/tidak ada:", old.strip()[:70])
            sys.exit(1)
        s = s.replace(old, new)
    open(p, "w", encoding="utf-8").write(s)
    print("OK:", rel)


CODECMODS = r'''# CODEC_KO_V1: modul kernel encoder hardware (VENC) dimuat tiap boot. Tanpa ini /dev/mpi tidak ada dan rechw gagal.
# Urutan penting. rga3/rve/rknpu sudah ter-load sistem ("File exists" tidak apa-apa). KO bisa diganti: KO=/lokasi/ko
codecmods() {
  ko=${KO:-/oem/usr/ko}
  [ -e /dev/mpi/venc ] && return 0
  [ -d "$ko" ] || { echo "codec: folder $ko tidak ada" >>"$LOG"; return 0; }
  for m in rk_dvbm mpp_vcodec video_rkcif video_rkisp rockit; do
    [ -f "$ko/$m.ko" ] || { echo "codec: $m.ko tidak ada" >>"$LOG"; continue; }
    insmod "$ko/$m.ko" >>"$LOG" 2>&1 || echo "codec: insmod $m gagal (kode $?)" >>"$LOG"
  done
  n=0; while [ ! -e /dev/mpi/venc ] && [ $n -lt 10 ]; do sleep 1; n=$((n+1)); done   # node muncul sesaat sesudah rockit
  if [ -e /dev/mpi/venc ]; then echo "codec: /dev/mpi/venc siap" >>"$LOG"; else echo "codec: /dev/mpi/venc TIDAK muncul (cek dmesg | tail)" >>"$LOG"; fi
}
'''

patch("firmware/spi_link/luckfox/updater.sh", [
    ("wwmodel   # NYXWW_MODEL_V1: sebelum daemon jalan (model dibaca saat FS_WWFEED pertama)\n",
     CODECMODS +
     "codecmods   # CODEC_KO_V1: sebelum daemon/recmux jalan\n"
     "wwmodel   # NYXWW_MODEL_V1: sebelum daemon jalan (model dibaca saat FS_WWFEED pertama)\n"),
], "CODEC_KO_V1")

patch("firmware/spi_link/recmux/recmux.c", [
    ('      if (er == 0 && rc == 0 && (mux_hw(h264, pcmp, s.rate, dur, tmpout) == 0 || (pcmp && mux_hw(h264, NULL, s.rate, dur, tmpout) == 0))) { done = 1;',
     '      int mx = -99;   // REC_DIAG_V1: -99 = mux tidak dicoba\n'
     '      if (er == 0 && rc == 0) { mx = mux_hw(h264, pcmp, s.rate, dur, tmpout); if (mx != 0 && pcmp) mx = mux_hw(h264, NULL, s.rate, dur, tmpout); }\n'
     '      if (er == 0 && rc == 0 && mx == 0) { done = 1;'),
    ('else { printf("recmux: encoder hardware tidak berhasil (rechw=%d), pakai encode software\\n", rc); }',
     'else { printf("recmux: encoder hardware tidak berhasil (emit=%d rechw=%d mux=%d; 127=ffmpeg tak bisa jalan), pakai encode software\\n", er, rc, mx); }'),
    ('done = (er == 0 && rc == 0); if (done) printf(',
     'done = (er == 0 && rc == 0); if (!done) printf("recmux: encode software gagal (emit=%d ffmpeg=%d)\\n", er, rc); if (done) printf('),
    ('  unlink(tmpout);\n  die_msg("konversi gagal',
     '  if (done) printf("recmux: rename gagal: %s\\n", strerror(errno));   // REC_DIAG_V1\n'
     '  unlink(tmpout);\n  die_msg("konversi gagal'),
], "REC_DIAG_V1")

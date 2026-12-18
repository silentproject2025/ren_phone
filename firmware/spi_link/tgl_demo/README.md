# tgl: demo TinyGL di Luckfox (TGL_LFX_V1)

Kubus 3D berputar (lighting + z-buffer) dirender TinyGL di CPU Luckfox, diubah ke palet RGB332, tampil di ESP32-S3 lewat SPI link yang sama dengan DOOM / mc.

## Pasang lewat HP
Jalankan workflow *Release Luckfox* (CI meng-clone TinyGL dan membangun `tgl`), lalu **Update > Luckfox** di HP. `tgl` terpasang di `<folder SD>/.bin/tgl`.
Kalau langkah build tgl di CI gagal, rilis lain tetap jalan dan `tgl` tidak muncul di Update.

## Jalankan (SD sering tanpa izin eksekusi, jadi salin dulu)
    /etc/init.d/S99splfsd stop
    cp <folder SD>/.bin/tgl /tmp/tgl && chmod +x /tmp/tgl && cd /tmp && ./tgl -hs 54
Opsi: `-hs N` (GPIO handshake), `-spihz`, `-spidev`. Keluar: tombol QUIT dari HP, atau stop prosesnya. Log tiap 2 detik: `render+konversi=.. ms`, `kirim=.. fps`.

## App di HP (TGL_APP_V1)
App **TinyGL** ada di Home (kategori Game), sesudah Minecraft. Ketuk **Main**: HP menulis `/.update/MC` dengan baris 2 `tgl`,
`updater.sh` menjalankan `<folder SD>/.bin/tgl`, dan kubus tampil di layar main DOOM. Keluar: ketuk Back 2x.
Kalau tombol Main abu-abu: jalankan **Update > Luckfox** (muncul `/.update/tgl.ok`). Butuh firmware HP terbaru.

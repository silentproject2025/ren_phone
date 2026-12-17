# DOOM hanya lewat Luckfox (Accretion v3) -- DOOM_LFX_ONLY_V1

Di Accretion v3 DOOM jalan di Luckfox (`firmware/spi_link/accretion_doom`); ESP32-S3 hanya menampilkan frame dan
mengirim tombol. Karena itu engine Doom lokal (`third_party/esp_doom_core`) tidak lagi ikut di-build untuk varian
`accretion3`: hemat +-22 KB RAM internal statis (ram_report) dan sejumlah besar flash.

| Makro | Arti |
|---|---|
| `RP_DOOM_LOCAL=1` | engine Doom ESP32 ikut di-build (default semua varian lain) |
| `RP_DOOM_LOCAL=0` | hanya jalur Luckfox (default Accretion v3); butuh `RP_LFX_LINK=1` |

* Luckfox tidak siap (mati, updater lama, program `doom` belum ada, WAD tidak ada di folder SD Luckfox) ->
  app DOOM menampilkan pesan penjelasan. Tidak ada lagi fallback ke ESP32 di v3.
* CI (`build-firmware.yml`): varian `accretion3` hanya menyalin `IDoomInput.h` dan mengirim `-DRP_DOOM_LOCAL=0`;
  varian lain menyalin seluruh engine dan mengirim `-DRP_DOOM_LOCAL=1`.
* Kembali ke mode lama di v3: ubah dua tempat itu (`DOOM_LOCAL=1` di langkah penyalinan dan flag `-DRP_DOOM_LOCAL=1`).
* Suara efek di jalur Luckfox: `snd_luckfox.c` (LFX_SND_V1) lewat paket PCM ke HP. Musik belum ada. Varian lain: lihat DOOM_AUDIO_V1.

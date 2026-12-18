# galai -- pelabel foto Galeri dengan NPU Luckfox (GALAI_V1)

Luckfox Pico Mini B (RV1103) punya NPU kecil. Di sini dipakai untuk **mengenali isi foto** di Galeri: "anjing", "pizza", "pantai", dst.
Tanpa training: bobot MobileNetV2 (ImageNet, 1000 kelas) dikonversi ke INT8 `.rknn`.

```
GitHub Actions ──convert_model.py──▶ gal_cls.rknn + gal_cls_labels.txt          (sekali, tanpa PC)
Luckfox: wpprep -g  ── decode foto ──▶ 224x224 ──▶ NPU ──▶ kelas + persen ──▶ <data>/.gal/labels.bin
HP (ESP32-S3): Galeri > buka foto ──▶ baca labels.bin dari "SD" (RPC) ──▶ "Hewan: golden retriever 87%"
```

## Berkas
| Berkas | Isi |
|---|---|
| `convert_model.py` | torchvision MobileNetV2 -> ONNX -> RKNN INT8. Juga menghitung **kategori kasar** tiap kelas (Hewan, Makanan, Pemandangan, Kendaraan, Orang, Tumbuhan) dan menulis `gal_cls_labels.txt` berformat `<kategori>\t<nama>` |
| `galai_core.h` | Logika murni (diuji di PC): baca label, softmax -> kelas teratas, potong-tengah + skala ke 224x224, indeks label di RAM (urut, simpan/muat atomik, buang foto yang sudah tak ada) |
| `galai_npu.h` | Backend: `-DGALAI_RKNN` (NPU sungguhan, `rknn_api.h` + `librknnmrt.a`), `-DGALAI_MOCK` (tes PC), tanpa flag = tanpa NPU |
| `../wpprep/galprep.h` | Penyambung ke `wpprep -g` (dua putaran, lihat di bawah) |
| `../../phone/gallabel_core.h` | Format `labels.bin`, dipakai bersama HP dan Luckfox |
| `../../phone/gallery_renphone.ino` | Blok `GALLB_BEGIN..GALLB_END`: pembaca di HP + baris label di penampil foto |

## Memasang di Luckfox
1. Jalankan workflow **Build model NPU Galeri** (Actions > Run workflow). Unduh artifact `gal_cls`: `gal_cls.rknn` dan `gal_cls_labels.txt`.
   Workflow ini juga memeriksa label dan kategorinya (`tests/galai/test_cats.py`); kalau urutan kelas model berubah, ia gagal dan menyebut indeksnya.
2. Taruh keduanya di `<folder data>/.bin/` (di Accretion v3: `/userdata/accretion/.bin/` atau folder di SD yang dipakai `splfsd -r`), mis. lewat ADB.
3. Pasang `wpprep` terbaru (rilis Luckfox lewat update dari HP). Build rilis memakai NPU kalau `rknn_api.h` dan `librknnmrt.a` (uClibc) ketemu di `rknn_model_zoo`; kalau tidak, ia membangun tanpa NPU dan memberi peringatan.
4. Buka Galeri di HP. `wpprep -g` jalan di latar dan melabeli. Log `updater.sh` memuat baris `wpprep: GALAI: NPU aktif, N label tersimpan` lalu `GALAI: <nama> <persen>% (<ms> ms)` per foto.

Uji manual di Luckfox: `wpprep -g -r /userdata/accretion -v` (tambah `-m model.rknn -L labels.txt` bila di tempat lain).

## Cara kerja dan batas
* **Dua putaran.** Putaran 1 = putaran Galeri biasa; foto yang toh didecode (thumbnail baru, versi layar) langsung dilabeli. Putaran 2 hanya jalan bila NPU aktif: foto lama yang sudah bertumbuh thumbnail didecode *hanya* untuk dilabeli. Jadi thumbnail foto baru, yang ditunggu pengguna, tidak tertahan oleh pelabelan koleksi lama. Pertama kali, koleksi besar butuh waktu (decode JPEG di CPU yang dominan, bukan NPU).
* Foto di atas 6 MP atau yang gagal didecode dicatat "tak ada label" (`GL_NONE`) supaya tidak dicoba lagi sampai file-nya berubah (kunci = path + ukuran, sama dengan thumbnail).
* Label di bawah 30 % tidak ditampilkan. Nama kelas dalam bahasa Inggris (nama asli ImageNet, dipotong 27 huruf); kategorinya berbahasa Indonesia.
* ImageNet-1k bukan model "foto pribadi": kuat untuk hewan, makanan, kendaraan, pemandangan alam; lemah untuk orang, dokumen, layar, tangkapan layar.
* `labels.bin` dibaca HP sekali tiap Galeri dibuka (maks ~80 KB). Label baru muncul pada pembukaan Galeri berikutnya.
* Belum ada: album/pencarian berdasarkan label di HP (datanya sudah ada di `labels.bin`).

## Status pengujian
`bash tests/galai/run.sh` (PC, NPU tiruan): format, softmax, skala 224, indeks (urut, simpan/muat, rusak, penuh, buang), kategori, `wpprep -g` ujung-ke-ujung (foto lama, rusak, dihapus, diganti, tanpa model, tanpa NPU), dan pembaca HP (blok GALLB dikompilasi apa adanya dan membaca berkas nyata buatan `wpprep`).
**Belum diuji di papan:** panggilan RKNN di `galai_npu.h` (`rknn_init`, `rknn_create_mem`, `rknn_set_io_mem`, `rknn_run`) mengikuti contoh `rknn_model_zoo` untuk RV1106/RV1103 tetapi hanya bisa dibuktikan di Luckfox; dan tampilan baris label di layar HP.

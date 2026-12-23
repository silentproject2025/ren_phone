# PCB Accretion v3 rev B

55,5 x 98 mm (sama dengan PCB layar MSP3526), 4 layer, FR4 1,6 mm.

**Status:** pemeriksa DRC buatan sendiri lolos (0 short, 0 putus, jarak min 0,112 mm). Belum pernah diproduksi atau diuji.
Berkas KiCad dibuat otomatis dan belum pernah dibuka di KiCad. Patch firmware belum dikompilasi.
Daftar komponen BOM JLCPCB sudah lengkap dengan nomor LCSC (LED2 = C2874885, WS2812B-V5/W). Saklar samping belum dipilih dan tidak ikut PCBA.

## Isi folder

| Folder | Isi |
|---|---|
| `produksi/` | Gerber + drill (zip), BOM JLCPCB, BOM modul/solder tangan, CPL |
| `dokumen/` | `cetak_1banding1.pdf`, `KONEKSI.md`, `netlist.csv`, `preview.png` |
| `kicad/` | `accretion_v3.kicad_pcb` (tanpa skematik; tekan `B` untuk mengisi zona, lalu jalankan DRC KiCad) |
| `firmware/` | `apply_v3_pcb.py` (BELUM diterapkan; hanya untuk HP yang memakai PCB ini) |
| `generator/` | Skrip Python pembuat board (lihat `generator/README.md`) |

## WAJIB dicek sebelum order (cetak preview 1:1, tempel komponen/modul asli)
1. Header layar: jarak baris pin ke tepi atas diasumsikan 2,0 mm. Lubang baut 49,5 x 92 mm (datasheet).
2. ESP32-CAM: jarak antar baris 22,86 mm. Luckfox Mini B: 17,78 mm. Cocokkan label silk dengan modulmu.
3. Tombol samping (SW1-3) belum dipilih part-nya: pad 1,6 x 1,2 mm, jarak pusat 4,5 mm. Cadangan: header J12.
4. Inductor L1/L2: pad 3,0 x 2,2 mm, jarak pusat 5,6 mm.
5. Footprint digambar manual: cek semuanya di Gerber viewer dan preview JLC.
6. Di preview penempatan JLC, cek pin 1 / polaritas tiap IC, dioda, LED (rotasi CPL sering perlu diputar).

## Order (JLCPCB)
Upload produksi/gerber_accretion_v3_revB.zip. 4 layer, urutan: F_Cu (L1), In1_Cu_GND (L2), In2_Cu_PWR (L3), B_Cu (L4).
Minimum: track 0,15 mm, via 0,3/0,6 mm. PCBA: sisi atas saja; BOM_JLCPCB.csv + CPL_JLCPCB.csv.
Cek stok semua part saat order. SW1-3, header, modul, baterai: solder sendiri.

## Daya
- USB-C: data langsung ke USB native ESP32-S3 (GPIO19/20) sekaligus pengisian. CC 5,1k (tanpa USB-PD), input maks ~3 A bila adaptor mampu.
- BQ25892: cas 2 A (RP_CHG_MA). Baterai LiPo 1S, >=3000 mAh, berproteksi, sanggup >=5 A.
- Boost XR2981 5,07 V. Perkiraan 2-3 A, tergantung baterai, inductor, panas. Harus diukur.
- NTC tidak wajib (R6 10k sebagai pengganti). Untuk cas aman, ganti R6 dengan NTC 10k yang menempel di baterai.

## PERINGATAN: USB milik Luckfox
Kalau kabel USB Luckfox dicolok, 5V laptop bisa masuk ke rail 5V board lewat diode tubuh Q1.
Untuk ADB pakai kabel dengan VBUS diputus (data + GND saja), dengan HP menyala.

## Tombol
POWER (tengah sisi kanan): hidup dari mati total tahan ~1 dtk (hardware, QON); saat USB dicolok tahan ~1,5 dtk; tekan = kunci; tahan 1,2 dtk = menu Daya; tahan ~15 dtk (tanpa USB) = reset daya paksa.
VOL+ di atas, VOL- di bawahnya. Pemutus Luckfox: GPIO3 -> 2N7002 -> AO3401A (bawaan ON).

## Pin baru
PWR=GPIO1, VOL+=43, VOL-=44, Luckfox power=3. Lainnya sama dengan firmware v3. HS -> pin 16 Luckfox (GPIO 54). ATTN tidak dipakai.

## Belum SMD
Mikrofon pakai header J11 untuk modul INMP441 (footprint MEMS tidak bisa saya verifikasi). Speaker, motor: konektor.
Bootloader: hubungkan pad BOOT ke GND lalu sentuh EN ke GND.
Di Opsi Developer, set shunt INA219 = 10 mOhm.

## Firmware
Dari root repo: `python3 hardware/accretion-v3-pcb/firmware/apply_v3_pcb.py`  (jalankan hanya untuk firmware yang akan dipasang di PCB ini)

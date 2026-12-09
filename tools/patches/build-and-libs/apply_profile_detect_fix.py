#!/usr/bin/env python3
"""PROFILE_DETECT_V2  (perbaikan; susulan apply_profile_install.py)
Gejala: ganti profil malah mengunduh & memasang ulang, padahal profil lain sudah ada di slot lain.
Sebab: profil slot lain dibaca dari penanda .rodata_custom_desc, tapi penanda itu tidak dirujuk
kode mana pun -> linker (--gc-sections) membuangnya dari image -> terbaca "tak diketahui" -> dianggap
slot belum berisi profil lain -> unduh lagi.
Perbaikan (dua lapis):
  1) Penanda dirujuk dari kode, jadi tidak dibuang linker lagi.
  2) Cadangan yg tidak bergantung linker: tiap firmware mencatat dirinya di NVS "otaprof"
     (kunci = label slot app0/app1, isi = sidik jari esp_app_desc_t + profil) saat boot.
     Slot lain dikenali kalau sidik jari image di slot itu cocok dgn catatannya, jadi catatan
     basi (slot sudah ditimpa firmware lain) otomatis diabaikan.

Pakai (dari root repo, SETELAH 4 patch sebelumnya):  python3 apply_profile_detect_fix.py
Aman dijalankan ulang. Kalau ada potongan tak cocok -> berhenti TANPA mengubah file apa pun.
"""
import sys, pathlib

MARK = "PROFILE_DETECT_V2"
NEED = "PROFILE_INSTALL_V1"
OTA = pathlib.Path("firmware/phone/ota_check_renphone.ino")

OLD_FN = (
 'static int otaSlotProfile(const esp_partition_t* p) {\n'
 '  if (!p) return -1;\n'
 '  RpProfDesc d;\n'
 '  // esp_image_header_t (24) + esp_image_segment_header_t (8) + esp_app_desc_t (256)\n'
 '  if (esp_partition_read(p, 24 + 8 + 256, &d, sizeof(d)) != ESP_OK) return -1;\n'
 '  if (d.magic != RP_PROF_MAGIC || d.prof > 3) return -1;\n'
 '  return d.prof;\n'
 '}\n')

NEW_FN = (
 '// ' + MARK + ': sidik jari image = FNV-1a atas esp_app_desc_t (memuat sha256 ELF -> beda tiap build)\n'
 'static uint32_t otaDescFp(const esp_app_desc_t& a) {\n'
 '  const uint8_t* b = (const uint8_t*)&a; uint32_t h = 2166136261UL;\n'
 '  for (size_t i = 0; i < sizeof(a); i++) { h ^= b[i]; h *= 16777619UL; }\n'
 '  return h;\n'
 '}\n'
 '// Catat firmware yg SEDANG jalan: slot -> (sidik jari, profil). Tulis NVS hanya kalau berubah.\n'
 'static void otaProfRecordSelf() {\n'
 '  (void)*(volatile const uint8_t*)&rpProfDesc.prof;   // rujuk penanda -> tidak dibuang --gc-sections\n'
 '  const esp_partition_t* r = esp_ota_get_running_partition();\n'
 '  esp_app_desc_t a;\n'
 '  if (!r || esp_ota_get_partition_description(r, &a) != ESP_OK) return;\n'
 '  uint8_t rec[5]; uint32_t fp = otaDescFp(a);\n'
 '  memcpy(rec, &fp, 4); rec[4] = (uint8_t)RP_LIBS_PROFILE;\n'
 '  Preferences q;\n'
 '  if (!q.begin("otaprof", false)) return;\n'
 '  uint8_t old[5];\n'
 '  bool same = q.isKey(r->label) && q.getBytes(r->label, old, 5) == 5 && memcmp(old, rec, 5) == 0;\n'
 '  if (!same) q.putBytes(r->label, rec, 5);\n'
 '  q.end();\n'
 '}\n'
 'static int otaSlotProfile(const esp_partition_t* p) {\n'
 '  if (!p) return -1;\n'
 '  RpProfDesc d;\n'
 '  // 1) penanda di image: esp_image_header_t (24) + esp_image_segment_header_t (8) + esp_app_desc_t (256)\n'
 '  if (esp_partition_read(p, 24 + 8 + 256, &d, sizeof(d)) == ESP_OK && d.magic == RP_PROF_MAGIC && d.prof <= 3)\n'
 '    return d.prof;\n'
 '  // 2) cadangan: catatan NVS yg ditulis firmware di slot itu sendiri waktu ia jalan\n'
 '  esp_app_desc_t a;\n'
 '  if (esp_ota_get_partition_description(p, &a) != ESP_OK) return -1;\n'
 '  int prof = -1;\n'
 '  Preferences q;\n'
 '  if (q.begin("otaprof", true)) {\n'
 '    uint8_t rec[5]; uint32_t fp = otaDescFp(a);\n'
 '    if (q.isKey(p->label) && q.getBytes(p->label, rec, 5) == 5 && memcmp(rec, &fp, 4) == 0 && rec[4] <= 3)\n'
 '      prof = rec[4];\n'
 '    q.end();\n'
 '  }\n'
 '  return prof;\n'
 '}\n')

EDITS = [
 (OLD_FN, NEW_FN),
 ('  const esp_partition_t* o = nullptr;\n  otaRbReady = otaOtherSlotValid(&o);\n',
  '  otaProfRecordSelf();   // ' + MARK + '\n'
  '  const esp_partition_t* o = nullptr;\n  otaRbReady = otaOtherSlotValid(&o);\n'),
 ('void otaGuardBoot() {\n',
  'void otaGuardBoot() {\n'
  '  otaProfRecordSelf();   // ' + MARK + ': catat profil firmware ini utk slot-nya\n'),
]

def main():
    if not OTA.exists(): sys.exit(f"{OTA} tidak ada -- jalankan dari root repo")
    src = OTA.read_text(encoding="utf-8")
    if MARK in src: print(f"= {OTA}: sudah terpasang, dilewati"); return
    if NEED not in src: sys.exit("GAGAL: jalankan 4 patch sebelumnya dulu. Tidak ada file yang diubah.")
    out = src
    for i, (old, new) in enumerate(EDITS, 1):
        n = out.count(old)
        if n != 1:
            sys.exit(f"GAGAL {OTA}: potongan #{i} ditemukan {n}x (harus 1x):\n{old[:140]!r}\nTidak ada file yang diubah.")
        out = out.replace(old, new)
    OTA.write_text(out, encoding="utf-8"); print("+ patched", OTA)

if __name__ == "__main__":
    main()

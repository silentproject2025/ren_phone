#!/usr/bin/env python3
"""LIBS_PROFILE_BOTH_V1
Menambah opsi "both" (hemat-ram + high-performance sekaligus) pada:
  - .github/workflows/build-arduino-libs.yml  (input profile)
  - .github/workflows/build-firmware.yml      (input libs_profile)

Pakai (dari root repo):  python3 apply_libs_profile_both.py
Aman dijalankan ulang: kalau sudah terpasang, dilewati. Kalau ada potongan
yang tidak cocok, skrip berhenti TANPA mengubah file apa pun.
"""
import sys, pathlib

LIBS = pathlib.Path(".github/workflows/build-arduino-libs.yml")
FW = pathlib.Path(".github/workflows/build-firmware.yml")
MARK = "LIBS_PROFILE_BOTH_V1"

MATRIX_EXPR = "${{ fromJSON(inputs.%s == 'both' && '[\"hemat-ram\",\"high-performance\"]' || format('[\"{0}\"]', inputs.%s || 'custom')) }}"

def edits_libs():
    return [
        # 1. pilihan input
        ('        options: [ "custom", "hemat-ram", "high-performance" ]\n        default: "custom"\n      lib_builder_branch:',
         '        options: [ "custom", "hemat-ram", "high-performance", "both" ]\n        default: "custom"\n      lib_builder_branch:'),
        ('Dua profil terakhir MENGABAIKAN 8 pilihan tuning',
         'both = bangun hemat-ram DAN high-performance sekaligus (2 job paralel, 2 rilis; ' + MARK + '). Profil hemat/perf MENGABAIKAN 8 pilihan tuning'),
        # 2. job jadi matrix
        ('  libs:\n    runs-on: ubuntu-latest\n    timeout-minutes: 355\n',
         '  libs:\n    name: Libs (${{ matrix.profile }})   # ' + MARK + '\n    runs-on: ubuntu-latest\n    timeout-minutes: 355\n'
         '    strategy:\n      fail-fast: false\n      matrix:\n        profile: ' + (MATRIX_EXPR % ("profile", "profile")) + '\n'),
        # 3. baca profil dari matrix
        ('case "${{ inputs.profile }}" in', 'case "${{ matrix.profile }}" in'),
        ('echo "Profil: ${{ inputs.profile }} -> tag $TAG"', 'echo "Profil: ${{ matrix.profile }} -> tag $TAG"'),
    ]

def edits_fw():
    return [
        # 1. pilihan input
        ('        options: [ "custom", "hemat-ram", "high-performance" ]\n        default: "custom"\n      loop_core:',
         '        options: [ "custom", "hemat-ram", "high-performance", "both" ]\n        default: "custom"\n      loop_core:'),
        ('Rilisnya harus sudah dibangun;',
         'both = bangun firmware dgn hemat-ram DAN high-performance sekaligus (nama rilis/berkas/channel diberi akhiran -hemat / -perf; ' + MARK + '). Rilisnya harus sudah dibangun;'),
        # 2. nama job + matrix
        ('    name: Build (${{ matrix.variant }})\n',
         '    name: Build (${{ matrix.variant }}, ${{ matrix.libsp }})   # ' + MARK + '\n'),
        ('        variant: [ ili9341, st7796, aether, accretion3 ]\n',
         '        variant: [ ili9341, st7796, aether, accretion3 ]\n        libsp: ' + (MATRIX_EXPR % ("libs_profile", "libs_profile")) + '\n'),
        # 3. tag library + akhiran (akhiran hanya terisi pada mode both)
        ("      LIBS_TAG: ${{ inputs.libs_profile == 'hemat-ram' && 'arduino-libs-hemat' || inputs.libs_profile == 'high-performance' && 'arduino-libs-perf' || 'arduino-libs-custom' }}   # LIBS_PROFILE_V1\n",
         "      LIBS_TAG: ${{ matrix.libsp == 'hemat-ram' && 'arduino-libs-hemat' || matrix.libsp == 'high-performance' && 'arduino-libs-perf' || 'arduino-libs-custom' }}   # LIBS_PROFILE_V1\n"
         "      LIBS_SFX: ${{ inputs.libs_profile == 'both' && (matrix.libsp == 'hemat-ram' && '-hemat' || '-perf') || '' }}   # " + MARK + ": kosong = nama lama persis\n"),
        # 4. branch (ikut ke channel OTA & ke firmware lewat -DRP_BRANCH)
        ('          if [ "$VARIANT" = "accretion3" ]; then RP_BRANCH="${RP_BRANCH}-accretion3"; fi\n',
         '          if [ "$VARIANT" = "accretion3" ]; then RP_BRANCH="${RP_BRANCH}-accretion3"; fi\n'
         '          RP_BRANCH="${RP_BRANCH}${LIBS_SFX}"   # ' + MARK + '\n'),
        # 5. nama artifact unik per profil
        ('name: ram-report-${{ matrix.variant }}\n', 'name: ram-report-${{ matrix.variant }}${{ env.LIBS_SFX }}\n'),
        ('name: diagnostik-prototipe-${{ matrix.variant }}\n', 'name: diagnostik-prototipe-${{ matrix.variant }}${{ env.LIBS_SFX }}\n'),
        ('name: esp32-firmware-binaries-${{ matrix.variant }}\n', 'name: esp32-firmware-binaries-${{ matrix.variant }}${{ env.LIBS_SFX }}\n'),
        # 6. nama berkas merged
        ('          [ "$VARIANT" = "accretion3" ] && MERGED=ren_phone_s3_accretion3_merged.bin\n',
         '          [ "$VARIANT" = "accretion3" ] && MERGED=ren_phone_s3_accretion3_merged.bin\n'
         '          MERGED="${MERGED%_merged.bin}${LIBS_SFX//-/_}_merged.bin"   # ' + MARK + '\n'),
        # 7. tag rilis
        ('          if gh release view "$TAG" >/dev/null 2>&1; then\n            gh release upload "$TAG" $FILES --clobber\n',
         '          # ' + MARK + ': mode both -> tag/berkas diberi akhiran, selalu prerelease (tidak menimpa rilis biasa)\n'
         '          if [ -n "$LIBS_SFX" ]; then\n'
         '            TAG="${TAG}${LIBS_SFX}"; PRE="--prerelease"; TITLE="${TITLE} [${LIBS_SFX#-}]"\n'
         '            cp firmware.bin "firmware${LIBS_SFX}.bin"\n'
         '            FILES="firmware${LIBS_SFX}.bin $MERGED"\n'
         '          fi\n'
         '          if gh release view "$TAG" >/dev/null 2>&1; then\n            gh release upload "$TAG" $FILES --clobber\n'),
    ]

def patch(path, edits):
    src = path.read_text(encoding="utf-8")
    if MARK in src:
        print(f"= {path}: sudah terpasang, dilewati"); return None
    out = src
    for i, (old, new) in enumerate(edits, 1):
        n = out.count(old)
        if n != 1:
            sys.exit(f"GAGAL {path}: potongan #{i} ditemukan {n}x (harus 1x):\n{old[:120]!r}\nTidak ada file yang diubah.")
        out = out.replace(old, new)
    return out

def main():
    for p in (LIBS, FW):
        if not p.exists():
            sys.exit(f"{p} tidak ada -- jalankan dari root repo")
    new_libs, new_fw = patch(LIBS, edits_libs()), patch(FW, edits_fw())
    if new_libs is not None: LIBS.write_text(new_libs, encoding="utf-8"); print("+ patched", LIBS)
    if new_fw is not None: FW.write_text(new_fw, encoding="utf-8"); print("+ patched", FW)

if __name__ == "__main__":
    main()

#!/usr/bin/env python3
# KACCRETION_V1: kernel "Accretion" punya defconfig + DTS sendiri.
# Pakai di root repo ren_phone (sekali):  python3 apply_kernel_accretion.py
# Dipakai workflow (setelah tahap2/3):    python3 apply_kernel_accretion.py sdk
import sys, pathlib

def ganti(s, lama, baru):
    if s.count(lama) != 1:
        sys.exit("GAGAL: pola ketemu %d: %s" % (s.count(lama), lama.strip()))
    return s.replace(lama, baru)

if len(sys.argv) == 1:                      # ubah workflow di repo
    w = pathlib.Path(".github/workflows/build-luckfox-kernel.yml")
    s = w.read_text()
    if "apply_kernel_accretion.py" in s:
        sys.exit("GAGAL: patch sudah pernah dipasang")
    s = ganti(s, "'apply_kernel_tahap3.py']", "'apply_kernel_tahap3.py', 'apply_kernel_accretion.py']")
    s = ganti(s, "python3 apply_kernel_tahap3.py sdk\n",
                 "python3 apply_kernel_tahap3.py sdk\n          python3 apply_kernel_accretion.py sdk\n")
    s = ganti(s, "      - name: Build kernel\n",
                 "      - name: Build kernel\n        env:\n          KBUILD_BUILD_USER: accretion\n          KBUILD_BUILD_HOST: accretion-phone\n")
    w.write_text(s)
    print("ok", w)
    sys.exit()

sdk = pathlib.Path(sys.argv[1])             # ubah SDK saat build
K = sdk / "sysdrv/source/kernel/arch/arm"
dts = (K / "boot/dts/rv1103g-luckfox-pico-mini.dts").read_text()
# "model" SENGAJA tidak diganti: luckfox-config di rootfs membacanya.
dts += '\n/* KACCRETION_V1 */\n/ {\n\taccretion,name = "Accretion Phone";\n};\n'
(K / "boot/dts/rv1103g-accretion-phone.dts").write_text(dts)
(K / "configs/accretion_defconfig").write_text((K / "configs/luckfox_rv1106_linux_defconfig").read_text())
b = sdk / "project/cfg/BoardConfig_IPC/BoardConfig-SPI_NAND-Buildroot-RV1103_Luckfox_Pico_Mini-IPC.mk"
s = b.read_text()
s = ganti(s, "RK_KERNEL_DTS=rv1103g-luckfox-pico-mini.dts", "RK_KERNEL_DTS=rv1103g-accretion-phone.dts")
s = ganti(s, "RK_KERNEL_DEFCONFIG=luckfox_rv1106_linux_defconfig", "RK_KERNEL_DEFCONFIG=accretion_defconfig")
b.write_text(s)
print("ok kernel Accretion")

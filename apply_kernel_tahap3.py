#!/usr/bin/env python3
# KTAHAP3_V1: zram, kernel -O2, buffer spidev 32 KB, 1200 MHz bawaan, LED heartbeat, LED USER.
# Dijalankan SETELAH apply_kernel_tahap2.py.
# PREEMPT dan HZ sengaja tidak diubah: rockit.ko & mpp_vcodec.ko bawaan SDK sudah jadi (biner).
# Pakai: python3 apply_kernel_tahap3.py <folder sdk>
import sys, pathlib

K = pathlib.Path(sys.argv[1]) / "sysdrv/source/kernel"

def ganti(rel, lama, baru):
    p = K / rel
    s = p.read_text()
    n = s.count(lama)
    if n != 1:
        sys.exit("GAGAL %s: pola ketemu %d, harusnya 1" % (rel, n))
    p.write_text(s.replace(lama, baru))
    print("ok", rel)

dts = "arch/arm/boot/dts/rv1103g-luckfox-pico-mini.dts"
# 1200 MHz: tanpa turbo-mode, OPP ini aktif tanpa harus menyalakan boost
ganti(dts, "\t\tturbo-mode;\n", "")
ganti("drivers/spi/spidev.c", "static unsigned bufsiz = 4096;", "static unsigned bufsiz = 32768;")

with open(K / dts, "a") as f:
    f.write('\n/* KTAHAP3: LED kerja berdetak sebagai tanda sistem hidup */\n'
            '&work_led {\n\tlinux,default-trigger = "heartbeat";\n};\n')
print("ok led")

with open(K / dts, "a") as f:
    f.write('\n/* KTAHAP3: LED USER di GPIO1_A2 jadi /sys/class/leds/user (bawaan mati, diatur manual) */\n'
            '&leds {\n\tuser {\n\t\tgpios = <&gpio1 RK_PA2 GPIO_ACTIVE_HIGH>;\n'
            '\t\tdefault-state = "off";\n\t};\n};\n')
print("ok led user")

with open(K / "arch/arm/configs/luckfox_rv1106_linux_defconfig", "a") as f:
    f.write("\nCONFIG_ZSMALLOC=y\nCONFIG_ZRAM=y\n"
            "# CONFIG_CC_OPTIMIZE_FOR_SIZE is not set\nCONFIG_CC_OPTIMIZE_FOR_PERFORMANCE=y\n"
            "CONFIG_LEDS_TRIGGER_HEARTBEAT=y\n")
print("ok defconfig")

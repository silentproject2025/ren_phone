#!/usr/bin/env python3
# KTAHAP2_V1: spidev aktif bawaan, 1200 MHz opsional (boost), buang driver tak terpakai.
# NPU, RGA, rockit, DRM, media, dan USB gadget tidak disentuh.
# Pakai: python3 apply_kernel_tahap2.py <folder sdk>
import sys, re, pathlib

K = pathlib.Path(sys.argv[1]) / "sysdrv/source/kernel"
B = K / "arch/arm/boot/dts"

dts = B / "rv1103g-luckfox-pico-mini.dts"
if "KTAHAP2" in dts.read_text():
    sys.exit("GAGAL: patch sudah pernah dipasang")
with open(dts, "a") as f:
    f.write("""
/* KTAHAP2: /dev/spidev0.0 aktif dari boot; fbtft dimatikan karena rebutan CS0 */
&spi0 {
\tstatus = "okay";
\tfbtft@0 {
\t\tstatus = "disabled";
\t};
};

/* KTAHAP2: 1200 MHz hanya jalan kalau boost dinyalakan (default tetap 1104) */
&cpu0_opp_table {
\topp-1200000000 {
\t\topp-hz = /bits/ 64 <1200000000>;
\t\topp-microvolt = <850000 850000 1000000>;
\t\tclock-latency-ns = <40000>;
\t\tturbo-mode;
\t};
};
""")
print("ok dts")

cfg = K / "arch/arm/configs/luckfox_rv1106_linux_defconfig"
s = cfg.read_text()
for nama in ("STMMAC_ETH", "RK630_PHY", "NFS_FS", "NFS_V3_ACL", "NFS_V4",
             "SCSI_UFSHCD", "INPUT_TOUCHSCREEN", "TOUCHSCREEN_GOODIX",
             "TOUCHSCREEN_EDT_FT5X06", "USB_STORAGE", "USB_SERIAL",
             "USB_SERIAL_CH343", "USB_VIDEO_CLASS", "MEDIA_USB_SUPPORT",
             "SND_USB_AUDIO", "FB_TFT", "FB_TFT_ST7735R", "FB_TFT_ST7789V"):
    s, n = re.subn(r"(?m)^CONFIG_%s=[ym]$" % nama, "# CONFIG_%s is not set" % nama, s)
    if n != 1:
        sys.exit("GAGAL: CONFIG_%s ketemu %d" % (nama, n))
# KTAHAP2_BL_V1: FB_TFT dulu yang menarik BACKLIGHT_CLASS_DEVICE=y (lewat FB_BACKLIGHT).
# Tanpa baris ini link vmlinux gagal: rockchip_rgb.c -> of_find_backlight_by_node.
s += "\nCONFIG_BACKLIGHT_CLASS_DEVICE=y\n"
cfg.write_text(s)
print("ok defconfig")

#!/usr/bin/env python3
# KUSBHANG_V1: patch kernel SDK Luckfox untuk hang saat cabut-pasang USB.
# Pakai: python3 apply_kernel_usb_hang.py <folder sdk>
import sys, pathlib

K = pathlib.Path(sys.argv[1]) / "sysdrv/source/kernel"

def ganti(rel, lama, baru, jumlah=1):
    p = K / rel
    s = p.read_text()
    n = s.count(lama)
    if n != jumlah:
        sys.exit("GAGAL %s: pola ketemu %d, harusnya %d" % (rel, n, jumlah))
    p.write_text(s.replace(lama, baru))
    print("ok", rel)

# 1) flashdisk: endpoint mati (-ESHUTDOWN) jangan diulang terus (backport upstream)
ms = "drivers/usb/gadget/function/f_mass_storage.c"
for nama, ep, req, balik in (("in", "bulk_in", "inreq", "BUF_STATE_EMPTY"),
                             ("out", "bulk_out", "outreq", "BUF_STATE_FULL")):
    awal = "SENDING" if nama == "in" else "RECEIVING"
    ganti(ms,
          "\tbh->state = BUF_STATE_%s;\n"
          "\tif (start_transfer(common->fsg, common->fsg->%s, bh->%s))\n"
          "\t\tbh->state = %s;\n"
          "\treturn true;\n" % (awal, ep, req, balik),
          "\tbh->state = BUF_STATE_%s;\n"
          "\trc = start_transfer(common->fsg, common->fsg->%s, bh->%s);\n"
          "\tif (rc) {\n"
          "\t\tbh->state = %s;\n"
          "\t\tif (rc == -ESHUTDOWN) {\n"
          "\t\t\tcommon->running = 0;\n"
          "\t\t\treturn false;\n"
          "\t\t}\n"
          "\t}\n"
          "\treturn true;\n" % (awal, ep, req, balik))
    ganti(ms,
          "static bool start_%s_transfer(struct fsg_common *common, struct fsg_buffhd *bh)\n{\n" % nama,
          "static bool start_%s_transfer(struct fsg_common *common, struct fsg_buffhd *bh)\n{\n\tint rc;\n\n" % nama)

# 2) set_halt di endpoint yang sudah mati jangan sampai akses pointer NULL
ganti("drivers/usb/dwc3/gadget.c",
      "\tif (usb_endpoint_xfer_isoc(dep->endpoint.desc)) {\n\t\tdev_err(dwc->dev, \"%s is of Isochronous type\\n\", dep->name);",
      "\tif (!dep->endpoint.desc)\n\t\treturn -ESHUTDOWN;\n\n"
      "\tif (usb_endpoint_xfer_isoc(dep->endpoint.desc)) {\n\t\tdev_err(dwc->dev, \"%s is of Isochronous type\\n\", dep->name);")

# 3) kalau CPU tetap macet: panic lalu reboot sendiri (tidak perlu putus daya)
with open(K / "arch/arm/configs/luckfox_rv1106_linux_defconfig", "a") as f:
    f.write("\nCONFIG_DEBUG_KERNEL=y\nCONFIG_SOFTLOCKUP_DETECTOR=y\n"
            "CONFIG_BOOTPARAM_SOFTLOCKUP_PANIC=y\nCONFIG_PANIC_TIMEOUT=5\n")
print("ok defconfig")

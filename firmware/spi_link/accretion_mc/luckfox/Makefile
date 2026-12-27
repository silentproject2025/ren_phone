# LFX_NEON_V1
NEON = $(if $(findstring arm,$(CC)),-mcpu=cortex-a7 -mfpu=neon-vfpv4)
# Cross: make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static   (sama dengan langkah doom di release-luckfox.yml)
# MC3_DEP: mc.c memakai ../mc3_core.h (Luckfox saja). mc_core.h (v2) hanya untuk mode lokal ESP32-S3 dan TIDAK dipakai di sini.
CC ?= gcc
CFLAGS = -O3 -ffast-math -fno-math-errno -Wall -Wno-unused-function -Wno-misleading-indentation -fno-strict-aliasing -I../../accretion_doom/luckfox -I..

mc: mc.c ../mc3_core.h ../mc_tri.h ../../accretion_doom/luckfox/vtx.h ../../accretion_doom/luckfox/rec.h ../../accretion_doom/luckfox/recfmt.h ../../agpu/vtx_hd.h ../../agpu/aqc.h ../../agpu/aqct.h
	$(CC) $(NEON) $(CFLAGS) -o $@ mc.c $(LDFLAGS) -lm -lpthread
# MC_PGO_V1: bangun -> jalankan `mc -bench` (di CI lewat qemu-arm) -> bangun ulang memakai profilnya
QEMU ?=
pgo:
	rm -f mc *.gcda
	$(CC) $(NEON) $(CFLAGS) -fprofile-generate -o mc mc.c $(LDFLAGS) -lm -lpthread
	$(QEMU) ./mc -bench
	$(CC) $(NEON) $(CFLAGS) -fprofile-use -o mc mc.c $(LDFLAGS) -lm -lpthread
clean:
	rm -f mc *.gcda

# MC_TRI_V1: benchmark perender segitiga
mctri: tribench.c ../mc3_core.h
	$(CC) $(NEON) $(CFLAGS) -o $@ tribench.c $(LDFLAGS) -lm

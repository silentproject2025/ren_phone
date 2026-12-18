# Cross: make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static   (sama dengan langkah doom di release-luckfox.yml)
# MC3_DEP: mc.c memakai ../mc3_core.h (Luckfox saja). mc_core.h (v2) hanya untuk mode lokal ESP32-S3 dan TIDAK dipakai di sini.
CC ?= gcc
CFLAGS = -O3 -ffast-math -fno-math-errno -Wall -Wno-unused-function -Wno-misleading-indentation -fno-strict-aliasing -I../../accretion_doom/luckfox -I..

mc: mc.c ../mc3_core.h
	$(CC) $(CFLAGS) -o $@ mc.c $(LDFLAGS) -lm -lpthread
clean:
	rm -f mc

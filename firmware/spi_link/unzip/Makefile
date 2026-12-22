# LFX_NEON_V1
NEON = $(if $(findstring arm,$(CC)),-mcpu=cortex-a7 -mfpu=neon-vfpv4)
# LFXUNZIP_V1. Lokal: make    Cross (CI): make CC=arm-rockchip830-linux-uclibcgnueabihf-gcc LDFLAGS=-static
CC     ?= gcc
CFLAGS ?= -O3 -Wall -Wextra
lfxunzip: lfxunzip.c
	$(CC) $(NEON) $(CFLAGS) -o $@ lfxunzip.c $(LDFLAGS)
clean:
	rm -f lfxunzip

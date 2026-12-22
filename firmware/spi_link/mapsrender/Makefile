# LFX_NEON_V1
NEON = $(if $(findstring arm,$(CC)),-mcpu=cortex-a7 -mfpu=neon-vfpv4)
# Lokal:        make
# Cross (CI):   make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static
CC     ?= gcc
CFLAGS ?= -Os -Wall -Wextra
mapsrender: mapsrender.c
	$(CC) $(NEON) $(CFLAGS) -o $@ mapsrender.c $(LDFLAGS)
clean:
	rm -f mapsrender

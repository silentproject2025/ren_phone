# LFX_NEON_V1
NEON = $(if $(findstring arm,$(CC)),-mcpu=cortex-a7 -mfpu=neon-vfpv4)
# VID_LFX_V1. Cross: make CC=arm-rockchip830-linux-uclibcgnueabihf-gcc LDFLAGS=-static
CC ?= gcc
D = ../accretion_doom/luckfox
vid: vid.c vaud.h $(D)/vtx.h $(D)/rec.h $(D)/recfmt.h $(D)/vframe.h $(D)/splink.h
	$(CC) $(NEON) -O3 -Wall -Wno-unused-function -I$(D) -o $@ vid.c $(LDFLAGS) -lm -lpthread
clean:
	rm -f vid

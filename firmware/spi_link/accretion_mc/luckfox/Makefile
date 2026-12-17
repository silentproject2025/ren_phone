# Cross: make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static   (sama dengan langkah doom di release-luckfox.yml)
CC ?= gcc
CFLAGS = -O3 -Wall -Wno-unused-function -Wno-misleading-indentation -fno-strict-aliasing -I../../accretion_doom/luckfox -I..

mc: mc.c ../mc_core.h
	$(CC) $(CFLAGS) -o $@ mc.c $(LDFLAGS) -lm -lpthread
clean:
	rm -f mc

# LFXUNZIP_V1. Lokal: make    Cross (CI): make CC=arm-rockchip830-linux-uclibcgnueabihf-gcc LDFLAGS=-static
CC     ?= gcc
CFLAGS ?= -O2 -Wall -Wextra
lfxunzip: lfxunzip.c
	$(CC) $(CFLAGS) -o $@ lfxunzip.c $(LDFLAGS)
clean:
	rm -f lfxunzip

# Lokal:        make
# Cross (CI):   make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static
CC     ?= gcc
CFLAGS ?= -Os -Wall -Wextra
mapsrender: mapsrender.c
	$(CC) $(CFLAGS) -o $@ mapsrender.c $(LDFLAGS)
clean:
	rm -f mapsrender

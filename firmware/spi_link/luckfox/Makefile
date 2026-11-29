# Lokal:        make
# Cross (CI):   make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static
CC     ?= gcc
CFLAGS ?= -O2 -Wall -Wextra
spi_master_test: spi_master_test.c splink.h
	$(CC) $(CFLAGS) -o $@ spi_master_test.c $(LDFLAGS)
clean:
	rm -f spi_master_test

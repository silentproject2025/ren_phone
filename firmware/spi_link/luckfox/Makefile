# Lokal:        make
# Cross (CI):   make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static
CC     ?= gcc
CFLAGS ?= -O2 -Wall -Wextra
all: spi_master_test splfsd
spi_master_test: spi_master_test.c splink.h
	$(CC) $(CFLAGS) -o $@ spi_master_test.c $(LDFLAGS)
clean:
	rm -f spi_master_test splfsd nyxww.o nyxww_bench
# NYXWW_LFX_V1: nyxww.c dibangun lebih agresif (-O3 + NEON bila cross ke ARM); 'ffast-math' hanya mengubah skor ~1e-6.
WWOPT ?= -O3 -ffast-math
ifneq (,$(findstring arm-,$(CC)))
WWOPT += -mcpu=cortex-a7 -mfpu=neon-vfpv4
endif
nyxww.o: nyxww.c nyxww.h
	$(CC) $(WWOPT) $(NPUF) -Wall -c -o $@ nyxww.c   # NYXWW_NPU_V1: NPUF="-DNYXWW_RKNN -I<dir rknn_api.h>"
splfsd: splfsd.c splfs_server.h splfs.h splink.h nyxww.o nyxww.h
	$(CC) $(CFLAGS) -DLFX_WW_V1 -o $@ splfsd.c nyxww.o $(NPUL) $(LDFLAGS) -lm -lpthread   # NPUL=librknnmrt.a
nyxww_bench: nyxww_bench.c nyxww.o nyxww.h
	$(CC) $(CFLAGS) -o $@ nyxww_bench.c nyxww.o $(NPUL) $(LDFLAGS) -lm -lpthread

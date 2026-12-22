# LFX_NEON_V1
NEON = $(if $(findstring arm,$(CC)),-mcpu=cortex-a7 -mfpu=neon-vfpv4)
# recmux: statis, seperti program Luckfox lain.   make CC=arm-rockchip830-linux-uclibcgnueabihf-gcc LDFLAGS=-static
# rechw : DINAMIS terhadap SDK Luckfox (librockit). Bangun dengan SDK=<folder luckfox_pico_rkmpi_example> (lihat workflow release-luckfox.yml).
CC ?= gcc
D = ../accretion_doom/luckfox
recmux: recmux.c $(D)/recfmt.h
	$(CC) $(NEON) -O3 -Wall -o $@ recmux.c $(LDFLAGS)
rechw: rechw.c
	$(CC) $(NEON) -O3 -Wall -I$(SDK)/include -DISP_HW_V30 -DRKPLATFORM=ON -DROCKIVA -DUAPI2 -o $@ rechw.c \
	  -Wl,-rpath-link,$(SDK)/lib/uclibc -L$(SDK)/lib/uclibc -lrockit -lrockchip_mpp -lrkaiq -lrga -lpthread
clean:
	rm -f recmux rechw

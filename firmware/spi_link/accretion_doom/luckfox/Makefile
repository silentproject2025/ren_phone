# LFX_NEON_V1
NEON = $(if $(findstring arm,$(CC)),-mcpu=cortex-a7 -mfpu=neon-vfpv4)
# Cross: make CC=arm-rockchip830-linux-uclibcgnueabihf-gcc LDFLAGS=-static
CC ?= gcc
CFLAGS = -O3 -w -fsigned-char -fno-strict-aliasing -fcommon -DCMAP256 -DLFX_SOUND -DDOOM_SWAP_RB=0 -Desp32_wad_file=stdc_wad_file -Ishim -Icore -I. -include esp_heap_caps.h

doom: dg_luckfox.c port_files.c snd_luckfox.c vtx.h rec.h recfmt.h vframe.h splink.h core/*.c core/*.h
	$(CC) $(NEON) $(CFLAGS) -o $@ dg_luckfox.c port_files.c snd_luckfox.c core/*.c $(LDFLAGS) -lm -lpthread
clean:
	rm -f doom

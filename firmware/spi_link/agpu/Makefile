CC ?= gcc
NEON = $(if $(findstring arm,$(CC)),-mcpu=cortex-a7 -mfpu=neon-vfpv4)
VTX = ../accretion_doom/luckfox
agpu: app.c agpu_core.h vtx_hd.h $(VTX)/vframe.h $(VTX)/vtx.h $(VTX)/rec.h
	$(CC) $(NEON) -O3 -ffast-math -fno-strict-aliasing -Wall -I$(VTX) -I.. -o $@ app.c $(LDFLAGS) -lm -lpthread
contoh: contoh.c agpu.c agpu.h agpu_core.h
	$(CC) $(NEON) -O3 -ffast-math -fno-strict-aliasing -I$(VTX) -I.. -o $@ contoh.c agpu.c $(LDFLAGS) -lm -lpthread

CC ?= gcc
NEON = $(if $(findstring arm,$(CC)),-mcpu=cortex-a7 -mfpu=neon-vfpv4)
VTX = .
agpu: app.c agpu.c agpu.h batu.c agpu_core.h vtx_hd.h aqc.h aqct.h gulir.h lapp.h font6x11.h $(VTX)/vframe.h $(VTX)/vtx.h $(VTX)/rec.h
	$(CC) $(NEON) -O3 -ffast-math -fno-strict-aliasing -Wall -I$(VTX) -I.. -o $@ app.c agpu.c batu.c $(LDFLAGS) -lm -lpthread
contoh: contoh.c agpu.c agpu.h agpu_core.h
	$(CC) $(NEON) -O3 -ffast-math -fno-strict-aliasing -I$(VTX) -I.. -o $@ contoh.c agpu.c $(LDFLAGS) -lm -lpthread

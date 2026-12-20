# EMU_LFX_V1. Cross: make CC=arm-linux-gnueabihf-gcc CXX=arm-linux-gnueabihf-g++ AR=arm-linux-gnueabihf-ar
CC ?= gcc
CXX ?= g++
AR ?= ar
ARCH = -marm -mcpu=cortex-a7 -mfpu=neon-vfpv4
GPSP_REV = 6d362f608b1ea758062c8a0720f921946229ecf6
GPSP_MEM = -DROM_BUFFER_SIZE=6 -DSMALL_TRANSLATION_CACHE   # GBA_SMALLBUF_V1: RAM Luckfox sempit (lihat apply_gba_smallbuf.py)
QN_REV = 26bb785c9deddb66a17717b21bb4e328f03ade32

all: emugba emunes

gpsp:
	git init -q gpsp && git -C gpsp fetch -q --depth 1 https://github.com/libretro/gpsp $(GPSP_REV) && git -C gpsp checkout -q FETCH_HEAD
qn:
	git init -q qn && git -C qn fetch -q --depth 1 https://github.com/libretro/QuickNES_Core $(QN_REV) && git -C qn checkout -q FETCH_HEAD

# keluaran core dengan STATIC_LINKING=1 bernama .so tetapi isinya arsip ar
gpsp.a: | gpsp
	$(MAKE) -C gpsp platform=unix STATIC_LINKING=1 HAVE_DYNAREC=1 CPU_ARCH=arm MMAP_JIT_CACHE=1 CC="$(CC) $(ARCH) $(GPSP_MEM)" CXX="$(CXX) $(ARCH) $(GPSP_MEM)" AR=$(AR)
	cp gpsp/gpsp_libretro.so $@
qn.a: | qn
	$(MAKE) -C qn platform=unix STATIC_LINKING=1 CC="$(CC) $(ARCH)" CXX="$(CXX) $(ARCH)" AR=$(AR)
	cp qn/quicknes_libretro.so $@

D = ../accretion_doom/luckfox
emu.o: emu.c $(D)/vtx.h $(D)/rec.h $(D)/recfmt.h $(D)/vframe.h $(D)/splink.h | gpsp
	$(CC) $(ARCH) -O2 -Wall -Wno-unused-function -I$(D) -Igpsp/libretro/libretro-common/include -c -o $@ emu.c
emugba: emu.o gpsp.a
	$(CXX) $(ARCH) -o $@ emu.o gpsp.a $(LDFLAGS) -lm -lpthread
emunes: emu.o qn.a
	$(CXX) $(ARCH) -o $@ emu.o qn.a $(LDFLAGS) -lm -lpthread
clean:
	rm -rf emugba emunes emu.o gpsp.a qn.a gpsp qn

# EMU_LFX_V1. Cross: make CC=arm-linux-gnueabihf-gcc CXX=arm-linux-gnueabihf-g++ AR=arm-linux-gnueabihf-ar
CC ?= gcc
CXX ?= g++
AR ?= ar
ARCH = -marm -mcpu=cortex-a7 -mfpu=neon-vfpv4
GPSP_REV = 6d362f608b1ea758062c8a0720f921946229ecf6
GPSP_MEM = -DROM_BUFFER_SIZE=6 -DSMALL_TRANSLATION_CACHE   # GBA_SMALLBUF_V1: RAM Luckfox sempit (lihat apply_gba_smallbuf.py)
QN_REV = 26bb785c9deddb66a17717b21bb4e328f03ade32

NJ_REV = fc787db9561b955bd0946bfe950a9aaf1f4e1b72
NJ_B = nj/build-lfx

PS_REV = e18c57469424764a191275868fa292da5899cb42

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
# J2ME_LFX_V1: nano_j2me (C99, MIT). Butuh cmake. CC harus compiler cross (nama atau path lengkap).
nj:
	git init -q nj && git -C nj fetch -q --depth 1 https://github.com/lucinhu/nano_j2me $(NJ_REV) && git -C nj checkout -q FETCH_HEAD
$(NJ_B)/libretro/nano_j2me_libretro.so: | nj
	LDFLAGS= cmake -S nj -B $(NJ_B) -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=arm -DCMAKE_C_COMPILER=$(CC) -DCMAKE_C_FLAGS="$(ARCH) -D_GNU_SOURCE" -DCMAKE_BUILD_TYPE=Release -DNJ_BUILD_TESTS=OFF -DNJ_BUILD_CLI=OFF -DNJ_BUILD_SDL2=OFF
	cmake --build $(NJ_B) --target nano_j2me_libretro
emu_j2me.o: emu.c $(D)/vtx.h $(D)/rec.h $(D)/recfmt.h $(D)/vframe.h $(D)/splink.h | gpsp
	$(CC) $(ARCH) -O2 -Wall -Wno-unused-function -DEMU_J2ME -I$(D) -Igpsp/libretro/libretro-common/include -c -o $@ emu.c
# core ditaut statis: objek frontend libretro + libnj2me.a
emuj2me: emu_j2me.o $(NJ_B)/libretro/nano_j2me_libretro.so
	$(CC) $(ARCH) -o $@ emu_j2me.o $(NJ_B)/CMakeFiles/nano_j2me_libretro.dir/src/port/libretro/nj_port_libretro.c.o $(NJ_B)/libnj2me.a $(LDFLAGS) -Wl,--wrap=malloc -lm -lpthread
# PS1_LFX_V1: PCSX-ReARMed (GPL-2.0), dynarec ARM + GPU NEON
ps:
	git init -q ps && git -C ps fetch -q --depth 1 https://github.com/libretro/pcsx_rearmed $(PS_REV) && git -C ps checkout -q FETCH_HEAD
ps.a: | ps
	$(MAKE) -C ps -f Makefile.libretro platform=unix ARCH=arm DYNAREC=ari64 BUILTIN_GPU=neon HAVE_NEON=1 HAVE_PHYSICAL_CDROM=0 USE_ASYNC_CDROM=0 USE_ASYNC_GPU=0 USE_ASYNC_SPU=0 USE_LIBRETRO_VFS=0 NDRC_THREAD=0 STATIC_LINKING=1 CC="$(CC) $(ARCH)" CXX="$(CXX) $(ARCH)" AR=$(AR)
	cp ps/pcsx_rearmed_libretro.so $@
emu_ps1.o: emu.c $(D)/vtx.h $(D)/rec.h $(D)/recfmt.h $(D)/vframe.h $(D)/splink.h | gpsp
	$(CC) $(ARCH) -O2 -Wall -Wno-unused-function -DEMU_PS1 -I$(D) -Igpsp/libretro/libretro-common/include -c -o $@ emu.c
emups1: emu_ps1.o ps.a
	$(CC) $(ARCH) -o $@ emu_ps1.o ps.a $(LDFLAGS) -lm -lpthread -ldl -lrt

clean:
	rm -rf emugba emunes emuj2me emups1 emu.o emu_j2me.o emu_ps1.o gpsp.a qn.a ps.a gpsp qn nj ps

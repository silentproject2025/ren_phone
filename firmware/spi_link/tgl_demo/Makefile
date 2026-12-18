# TGL_LFX_V1 (+ TGL_FIX1: bit render mengikuti fork TinyGL, tidak dipaksa). Source TinyGL diambil CI ke ./tinygl (git clone, tidak disimpan di repo). Lokal: git clone --depth 1 https://github.com/C-Chads/tinygl tinygl
# Cross: make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static     (TinyGL asli Bellard: CFLAGS_EXTRA=-DTGL_BELLARD)
CC ?= gcc
TGL ?= tinygl
CFLAGS = -O3 -Wall -Wno-unused-function -Wno-misleading-indentation -fno-strict-aliasing -I../accretion_doom/luckfox -I$(TGL)/include -I$(TGL)/src $(CFLAGS_EXTRA)
SRCS = tgl_demo.c $(wildcard $(TGL)/src/*.c)

tgl: $(SRCS)
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(LDFLAGS) -lm -lpthread
clean:
	rm -f tgl

# Cross: make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static   (sama dengan langkah mc/doom di release-luckfox.yml)
CC ?= gcc
CFLAGS = -O2 -Wall -Wextra -Wno-unused-function -fno-strict-aliasing -I../accretion_doom/luckfox -I../luckfox -I.

webview: webview.c webtext.h webdraw.h font6x9.h ../luckfox/splweb.h ../accretion_doom/luckfox/vtx.h ../accretion_doom/luckfox/rec.h ../accretion_doom/luckfox/recfmt.h
	$(CC) $(CFLAGS) -o $@ webview.c $(LDFLAGS) -lpthread
clean:
	rm -f webview

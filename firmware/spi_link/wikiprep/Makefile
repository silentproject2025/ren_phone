CC ?= gcc
wikiprep: wikiprep.c ../../phone/stb_image.h
	$(CC) -O2 -Wall -o $@ wikiprep.c $(LDFLAGS) -lm
clean:
	rm -f wikiprep

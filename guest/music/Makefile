# Builds the music player and PicOS's own songs. Needs guest/build-extras.sh first.
HOST = ../build/extras/host/bin
XMP = ../build/games/libxmp
CFLAGS = -march=pentium4 -mfpmath=sse -O2 -ffast-math -std=gnu11 -Wall -DLIBXMP_STATIC -I$(XMP)/include/libxmp-lite
all: build/play build/songs
build/play: play.c midi.c midi.h ../screen/audio.c ../screen/audio.h $(XMP)/lib/libxmp-lite.a
	mkdir -p build
	$(HOST)/i686-linux-gcc $(CFLAGS) -s -Wl,--build-id=none play.c midi.c ../screen/audio.c $(XMP)/lib/libxmp-lite.a -lmpg123 -lm -o $@
build/songs: songs.py
	python3 songs.py $@
	touch $@
.PHONY: all

# Builds the Game Boy player, with the toolchain guest/build.sh sets up (musl libc).
CC = ../build/out/host/bin/i686-linux-gcc
CFLAGS = -m32 -march=pentium4 -O2 -std=gnu11 -Wall -Wno-deprecated-declarations -I../build/games/peanut
build/gameboy: gameboy.c sound.c sound.h ../screen/screen.c ../screen/audio.c ../build/games/peanut/peanut_gb.h
	mkdir -p build
	$(CC) $(CFLAGS) -static -s -Wl,--build-id=none gameboy.c sound.c ../screen/screen.c ../screen/audio.c -o $@

# Builds a static 32-bit Doom with the toolchain guest/build.sh sets up (musl libc).
CC = ../build/out/host/bin/i686-linux-gcc
CFLAGS = -m32 -march=i686 -O2 -std=gnu11 -w -Isrc -Imusic -DNORMALUNIX -DLINUX -D_DEFAULT_SOURCE \
         -DFEATURE_SOUND -Dmusic_opl_module=DG_music_module -pthread \
         -DSDL_SwapBE32=__builtin_bswap32 -DSDL_SwapBE16=__builtin_bswap16 \
         -DCMAP256 -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 -ffunction-sections -fdata-sections
OBJ = $(patsubst %.c,build/%.o,$(notdir $(wildcard src/*.c music/*.c)) picos.c sound.c net.c vga.c)

doom: $(OBJ)
	$(CC) -m32 -static -s -pthread -Wl,--gc-sections,--build-id=none $(OBJ) -lm -o $@
build/%.o: src/%.c | build
	$(CC) $(CFLAGS) -c $< -o $@
build/%.o: music/%.c | build
	$(CC) $(CFLAGS) -c $< -o $@
build/picos.o build/sound.o build/net.o: build/%.o: %.c | build
	$(CC) $(CFLAGS) -Wall -c $< -o $@
build/vga.o: ../screen/screen.c ../screen/screen.h | build
	$(CC) $(CFLAGS) -Wall -c $< -o $@
build:
	mkdir -p build
clean:
	rm -rf build doom
.PHONY: clean

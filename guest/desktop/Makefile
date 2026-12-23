# Builds the PicOS desktop, with the toolchain guest/build.sh sets up (musl libc).
CC = ../build/out/host/bin/i686-linux-gcc
CFLAGS = -m32 -march=pentium4 -O2 -std=gnu11 -Wall -Ibuild
SRC = desktop.c draw.c terminal.c files.c write.c windows.c ../screen/screen.c
desktop: $(SRC) desktop.h ../screen/screen.h build/font_6x10.h build/artwork.h
	$(CC) $(CFLAGS) -static -s -Wl,--build-id=none $(SRC) -lm -o $@
build/font_6x10.h:
	mkdir -p build
	{ echo "static const unsigned char font_6x10[2560] = {"; sed '1,/FONTDATAMAX, 0/d; /^} }/,$$d; /^}/,$$d' ../build/linux-clean-*/lib/fonts/font_6x10.c; echo "};"; } > $@
build/artwork.h: wallpaper.py ../../art.py
	mkdir -p build
	python3 wallpaper.py > $@.new
	mv $@.new $@

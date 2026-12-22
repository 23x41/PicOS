# Builds PicOS's own small games and tools, with the toolchain guest/build.sh sets up (musl libc).
CC = ../build/out/host/bin/i686-linux-gcc
CFLAGS = -m32 -march=pentium4 -mfpmath=sse -O2 -ffast-math -std=gnu11 -Wall -Ibuild
SRC = kit.c blocks.c snake.c floe.c tracker.c pictures.c ../screen/screen.c ../screen/audio.c
STB = https://raw.githubusercontent.com/nothings/stb/f0569113c93ad095470c54bf34a17b36646bbbb5
arcade: $(SRC) kit.h ../screen/screen.h ../screen/audio.h build/small_font.h build/stb_image.h build/stb_image_write.h
	$(CC) $(CFLAGS) -static -s -Wl,--build-id=none $(SRC) -lm -o $@
build/small_font.h:
	mkdir -p build
	{ echo "static const unsigned char small_font[2048] = {"; sed '1,/FONTDATAMAX, 0/d; /^} }/,$$d' ../build/linux-clean-*/lib/fonts/font_6x8.c; echo "};"; } > $@
build/%.h:
	mkdir -p build
	curl -fL -o $@.new $(STB)/$*.h
	grep "  $*.h$$" stb.sha256 | sed 's/$$/.new/' | (cd build && sha256sum -c)
	mv $@.new $@

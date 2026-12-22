# Builds TyrQuake's software renderer for PicOS, with the toolchain guest/build.sh
# sets up (musl libc). SRC is TyrQuake's source folder.
SRC = ../build/games/tyrquake
OUT = build
CC = ../build/out/host/bin/i686-linux-gcc
# v86 runs SSE much faster than the older x87 floating point.
FLOAT = -march=pentium4 -mfpmath=sse
CFLAGS = -m32 $(FLOAT) -O2 -ffast-math -fno-strict-aliasing -fcommon -std=gnu11 -w -DNDEBUG -DELF -DNQ_HACK \
         -DTYR_VERSION=0.71 -DTYR_VERSION_TIME=0LL -DQBASEDIR=/usr/share/quake \
         -iquote $(SRC)/include -iquote $(SRC)/NQ -iquote $(SRC)/external -iquote $(OUT) -ffunction-sections -fdata-sections
OBJ = $(addprefix $(OUT)/,$(addsuffix .o, \
      buildinfo cmd common crc cvar mathlib model rb_tree shell zone \
      alias_model cd_common cl_demo cl_input cl_main cl_parse cl_tent console developer keys menu pcx r_lerp r_efrag \
      r_light r_model r_part sbar screen snd_dma snd_mem snd_mix snd_music sprite_model vid_mode view wad \
      pr_cmds pr_edict pr_exec sv_main sv_move sv_phys sv_user \
      chase host host_cmd net_common net_dgrm net_loop net_main world net_udp net_bsd sys_unix \
      d_edge d_fill d_init d_modech d_part d_polyse d_scan d_sky d_sprite d_surf d_vars draw \
      r_aclip r_alias r_bsp r_draw r_edge r_main r_misc r_sky r_sprite r_surf r_vars \
      cd_null snd_oss picos vga))

$(OUT)/quake: $(OBJ)
	$(CC) -m32 -static -s -Wl,--gc-sections,--build-id=none $(OBJ) -lm -o $@
$(OUT)/%.o: $(SRC)/common/%.c | $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/%.o: $(SRC)/NQ/%.c | $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/picos.o: picos.c ../screen/screen.h | $(OUT)
	$(CC) $(CFLAGS) -Wall -c $< -o $@
$(OUT)/vga.o: ../screen/screen.c ../screen/screen.h | $(OUT)
	$(CC) $(CFLAGS) -Wall -c $< -o $@
$(OUT):
	mkdir -p $@
clean:
	rm -rf build
.PHONY: clean

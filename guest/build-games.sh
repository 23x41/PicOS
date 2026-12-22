#!/bin/sh
# Builds Doom, and the Full edition's games, music and compiler. What the Full edition
# gets ends up in guest/build/data/root, laid out as in Linux.
# Run guest/build.sh and guest/build-extras.sh first: this uses their compilers.
set -e
here=$(cd "$(dirname "$0")" && pwd)
work=$here/build
tools=$work/extras/host/bin/i686-linux-
root=$work/data/root
rm -rf "$root"
mkdir -p "$work/dl-games" "$work/games" "$root"
cd "$work/dl-games"
fetch() { # file, sha256, address
    [ -s "$1" ] || curl -fL -o "$1" "$3"
    echo "$2  $1" | sha256sum -c
}
fetch tyrquake.tar.gz ccdfed38e6258af4778b9f03f6a9e9d323b00548927aba7e7afb0959d8f263d3 \
    https://disenchant.net/files/engine/tyrquake-0.71.tar.gz
fetch librequake-lite.zip 428e736b2f01d953e09a08c60bee975bdc4a0ac2219e97fa095c8af41754da83 \
    https://github.com/lavenderdotpet/LibreQuake/releases/download/v0.09-beta/lite.zip
fetch freedoom-0.13.0.zip 3f9b264f3e3ce503b4fb7f6bdcb1f419d93c7b546f4df3e874dd878db9688f59 \
    https://github.com/freedoom/freedoom/releases/download/v0.13.0/freedoom-0.13.0.zip
fetch frotz.tar.gz ba39c07bdd00968f411a281e33916f37cd21c804c45a7bfbdf962cef73c24eef \
    https://gitlab.com/DavidGriffith/frotz/-/archive/2.54/frotz-2.54.tar.gz
fetch nethack.tgz 98cf67df6debf9668a61745aa84c09bcab362e5d33f5b944ec5155d44d2aacb2 \
    https://www.nethack.org/download/3.6.7/nethack-367-src.tgz
fetch tcc.tar.bz2 de23af78fca90ce32dff2dd45b3432b2334740bb9bb7b05bf60fdbfc396ceb9c \
    https://download.savannah.gnu.org/releases/tinycc/tcc-0.9.27.tar.bz2
fetch libxmp.tar.gz f4d03ea076c4beecd1c834d07cf7adadb6e680ae45dcc9cf8aff279c4748d003 \
    https://github.com/libxmp/libxmp/releases/download/libxmp-4.6.2/libxmp-lite-4.6.2.tar.gz
fetch peanut.h cf7777068492474d084f7dca0b00724d4dcdeab7f9a6c91a5d3a82e60d1cf728 \
    https://raw.githubusercontent.com/deltabeard/Peanut-GB/d0bcca771c83a2638c93a9ae61f3d51f226dc905/peanut_gb.h
fetch libbet.gb 3607412031c8287cf878299ce96e581e85b852dde703806343b95576fa3ff1a9 \
    https://github.com/pinobatch/libbet/releases/download/v0.08/libbet.gb
zork=https://raw.githubusercontent.com/historicalsource
fetch zork1.z3 37084966477dff679282de42974b2077156b1bd68fad92a65d4ea94d8eb64d79 \
    $zork/zork1/97b7b3d68c075dd9af7da499c3e9690ada3471fd/COMPILED/zork1.z3
fetch zork2.z3 3ae7d5558943e9721f3e4b273c8a7faec1a03a604e1ae4ee1cde472c21cb24ac \
    $zork/zork2/3da9661098809788a99cef00f00c865c6c204f96/COMPILED/zork2.z3
fetch zork3.z3 b637a242865d059890184164ce8dec28554cc80901dcbf26c740b2d1ed0d4eb8 \
    $zork/zork3/3ec9ed412b5f3cafe65d83c727d07db1fe4a86a8/COMPILED/zork3.z3

unpack() { # archive, folder
    rm -rf "$work/games/$2"
    mkdir -p "$work/games/$2"
    tar xf "$1" -C "$work/games/$2" --strip-components=1
}
put() { install -D -m "$1" "$2" "$root/$3"; } # mode, file, where it goes

make -C "$here/doom"

unpack tyrquake.tar.gz tyrquake
patch -d "$work/games/tyrquake" -p1 < "$here/quake/tyrquake.patch"
make -C "$here/quake"
python3 "$here/quake/pack.py" librequake-lite.zip "$work/data/pak0.pak"
put 755 "$here/quake/launch" usr/bin/quake
put 755 "$here/quake/build/quake" usr/lib/picos/quake
put 644 "$work/data/pak0.pak" usr/share/quake/id1/pak0.pak

unzip -p freedoom-0.13.0.zip '*/freedoom1.wad' > "$work/data/freedoom1.wad"
put 755 "$here/doom/freedoom" usr/bin/freedoom
put 644 "$work/data/freedoom1.wad" usr/share/doom/freedoom1.wad

mkdir -p "$work/games/peanut"
cp peanut.h "$work/games/peanut/peanut_gb.h"
make -C "$here/gameboy"
put 755 "$here/gameboy/build/gameboy" usr/bin/gameboy
put 644 libbet.gb usr/share/gameboy/libbet.gb

# Text adventures
unpack frotz.tar.gz frotz
patch -d "$work/games/frotz" -p1 < "$here/adventure/frotz.patch"
make -C "$work/games/frotz" curses CC="${tools}gcc" AR="${tools}ar" RANLIB="${tools}ranlib" \
    PKG_CONFIG="$work/extras/host/bin/pkg-config" SOUND_TYPE=none PREFIX=/usr NO_EXECINFO_H=yes
"${tools}strip" "$work/games/frotz/frotz"
put 755 "$work/games/frotz/frotz" usr/bin/frotz
put 755 "$here/adventure/launch" usr/bin/adventure
for n in 1 2 3; do put 644 zork$n.z3 usr/share/adventure/zork$n.z3; done

# NetHack. Its data is made by helper programs that run here, so those are static.
unpack nethack.tgz nethack
cd "$work/games/nethack"
cp "$here/nethack/hints" sys/unix/hints/picos
(cd sys/unix && sh setup.sh hints/picos)
make -C util TOOLS="$tools" LFLAGS=-static makedefs dgn_comp lev_comp dlb recover
make TOOLS="$tools" all
"${tools}strip" src/nethack
put 755 src/nethack usr/lib/picos/nethack
put 755 "$here/nethack/launch" usr/bin/nethack
put 644 "$here/nethack/sysconf" usr/share/nethack/sysconf
for f in nhdat license symbols; do put 644 dat/$f usr/share/nethack/$f; done
cd "$work/dl-games"

# The music player, and songs made here
unpack libxmp.tar.gz libxmp
(cd "$work/games/libxmp" && ./configure --host=i686-linux CC="${tools}gcc" AR="${tools}ar" RANLIB="${tools}ranlib" \
    --enable-static --disable-shared CFLAGS="-O2 -march=pentium4 -mfpmath=sse" && make)
make -C "$here/music"
put 755 "$here/music/build/play" usr/bin/play
for song in "$here"/music/build/songs/*; do put 644 "$song" "usr/share/music/${song##*/}"; done

# A C compiler, with the C library's headers. It helps to build itself, so it is static
# at first. Then it is linked again, as "tcc -run" has to load the C library.
unpack tcc.tar.bz2 tcc
patch -d "$work/games/tcc" -p1 < "$here/tcc/tcc.patch"
(cd "$work/games/tcc" && ./configure --cpu=i386 --cross-prefix="$tools" --prefix=/usr --config-musl \
    --elfinterp=/lib/ld-musl-i386.so.1 --extra-cflags="-O2 -std=gnu11 -w -fcommon" --extra-ldflags=-static \
    && make tcc libtcc1.a && rm tcc && make tcc LDFLAGS=)
"${tools}strip" "$work/games/tcc/tcc"
put 755 "$work/games/tcc/tcc" usr/bin/tcc
put 644 "$work/games/tcc/libtcc1.a" usr/lib/tcc/libtcc1.a
for f in "$work"/games/tcc/include/*.h; do put 644 "$f" "usr/lib/tcc/include/${f##*/}"; done
libc=$(echo "$work"/extras/host/opt/ext-toolchain/*/sysroot)
for f in crt1.o crti.o crtn.o libm.a libpthread.a libdl.a; do put 644 "$libc/lib/$f" usr/lib/$f; done
ln -s /lib/ld-musl-i386.so.1 "$root/usr/lib/libc.so"
ln -s tcc "$root/usr/bin/cc"
mkdir -p "$root/usr/include"
cp -r "$libc"/usr/include/*.h "$root/usr/include"
for d in arpa asm asm-generic bits net netinet netpacket sys; do cp -r "$libc/usr/include/$d" "$root/usr/include"; done
mkdir -p "$root/usr/include/linux"
cp "$libc"/usr/include/linux/*.h "$root/usr/include/linux"

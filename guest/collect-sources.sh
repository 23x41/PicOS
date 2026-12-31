#!/bin/sh
# Makes guest/build/picos-sources.tar, the source that goes with a release.
# Run guest/build.sh, guest/build-extras.sh and guest/build-games.sh first.
set -e
here=$(cd "$(dirname "$0")" && pwd)
work=$here/build
export BR2_DL_DIR=$work/dl
v86=https://raw.githubusercontent.com/copy/v86/3d290f2fcdde31e41a70374fc87fc6ba19bc6849/bios
syslinux=http://http.kali.org/kali/pool/main/s/syslinux
fetch() { [ -s "$1" ] || curl -fsSL --max-time 120 -o "$1" "$2"; }

make -C "$work/out" legal-info
make -C "$work/extras" legal-info
mkdir -p "$work/src/seabios" "$work/src/syslinux"
cd "$work/src/seabios"
if [ ! -s seabios-rel-1.16.2.tar.gz ]; then
    git clone --depth 1 -b rel-1.16.2 https://git.seabios.org/seabios.git git
    git -C git archive --prefix=seabios-1.16.2/ -o ../seabios-rel-1.16.2.tar.gz HEAD
fi
fetch seabios.config $v86/seabios.config
fetch fetch-and-build-seabios.sh $v86/fetch-and-build-seabios.sh
cd "$work/src/syslinux"
for part in 1-3.2.dsc 1.orig.tar.xz 1-3.2.debian.tar.xz; do
    name="syslinux_6.04~git20190206.bf6db5b4+dfsg$part"
    fetch "$name" "$syslinux/$name"
done
mkdir -p "$work/src/grub"
cd "$work/src/grub"
fetch grub2-kali-2.14-2+kali1.tar.gz "https://gitlab.com/kalilinux/packages/grub2/-/archive/kali/2.14-2+kali1/grub2-kali-2.14-2+kali1.tar.gz"
# LibreQuake's data is free to pass on, but its game code (progs.dat) is GPL.
librequake=d1515ca9bc01e590f2d54dc496f55c9a4ed72369
if [ ! -s "$work/src/librequake-code.tar.gz" ]; then
    rm -rf "$work/src/librequake"
    git clone -q --depth 1 -b v0.09-beta --filter=blob:none --no-checkout \
        https://github.com/lavenderdotpet/LibreQuake.git "$work/src/librequake"
    git -C "$work/src/librequake" archive --prefix=librequake-0.09/ -o ../librequake-code.tar.gz $librequake \
        README.md build.py qcsrc docs/misc-docs lq1/gfx/pop.lmp lq1/gfx/pop.lmp.readme.txt
fi

top=$work/picos-sources
rm -rf "$top"
mkdir -p "$top/seabios" "$top/syslinux" "$top/grub"
cd "$work/out/legal-info/sources"
cp -r busybox-* linux-* lua-* "$top"
cp "$work"/buildroot-*.tar.xz "$here/../SOURCES.md" "$top"
cp -r "$here/../LICENSES" "$top"
# The Full edition: Buildroot's packages with its patches, and the games.
mkdir -p "$top/full" "$top/games"
cp -r "$work"/extras/legal-info/sources/* "$top/full"
rm -r "$top"/full/toolchain-external-*
cd "$work/dl-games"
cp tyrquake.tar.gz frotz.tar.gz nethack.tgz tcc.tar.bz2 libxmp.tar.gz peanut.h "$work/src/librequake-code.tar.gz" "$top/games"
cd "$work/src"
cp seabios/seabios-rel-1.16.2.tar.gz seabios/seabios.config seabios/fetch-and-build-seabios.sh "$top/seabios"
cp syslinux/syslinux_* "$top/syslinux"
cp grub/grub2-kali-* "$top/grub"
tar --owner=0 --group=0 --numeric-owner -C "$work" -cf "$work/picos-sources.tar" picos-sources

#!/bin/sh
# Builds the PicOS kernel, with its root filesystem inside, as vendor/bzimage.bin.
# Needs the usual build tools plus bc, cpio, rsync and unzip.
set -e
version=2026.08.3
sha256=f4ca60492fc974baa8dce2208dc456c91ae7e8a86005034ec5d13fdd16f35fa9
here=$(cd "$(dirname "$0")" && pwd)
work=$here/build
export BR2_DL_DIR=$work/dl
# Name the builder neutrally, not after whoever runs this.
export KBUILD_BUILD_USER=picos KBUILD_BUILD_HOST=picos
mkdir -p "$work/br" "$work/out" "$BR2_DL_DIR"
cd "$work"
[ -f buildroot-$version.tar.xz ] || wget https://buildroot.org/downloads/buildroot-$version.tar.xz
echo "$sha256  buildroot-$version.tar.xz" | sha256sum -c
[ -f br/Makefile ] || tar xJf buildroot-$version.tar.xz -C br --strip-components=1
make -C br O="$work/out" BR2_EXTERNAL="$here" BR2_DEFCONFIG="$here/buildroot.config" defconfig
# Buildroot does not notice changed kernel and BusyBox settings by itself.
if [ -f out/build/linux-*/.config ]; then make -C out busybox-reconfigure linux-reconfigure; fi
make -C out
cp out/images/bzImage "$here/../vendor/bzimage.bin"
cd "$here/../vendor"
sha256sum libv86.js v86.wasm seabios.bin vgabios.bin bzimage.bin isolinux.bin ldlinux.c32 isohdpfx.bin > SHA256SUMS

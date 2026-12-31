#!/bin/sh
# Builds the disc's own kernel, vendor/bzimage-pc.bin: the browser's, with the drivers real
# computers need (linux-pc.fragment) and the same system inside. Run guest/build.sh first.
set -e
here=$(cd "$(dirname "$0")" && pwd)
version=$(sed -n 's/^BR2_LINUX_KERNEL_CUSTOM_VERSION_VALUE="\(.*\)"/\1/p' "$here/buildroot.config")
export KBUILD_BUILD_USER=picos KBUILD_BUILD_HOST=picos ARCH=i386
export CROSS_COMPILE=$here/build/out/host/bin/i686-linux-
source=$here/build/linux-pc-$version
out=$here/build/linux-pc
if [ ! -f "$source/.unpacked" ]; then
    mkdir -p "$source"
    tar xJf "$here/build/dl/linux/linux-$version.tar.xz" -C "$source" --strip-components=1
    for patch in "$here"/patches/linux/*.patch; do patch -d "$source" -p1 < "$patch"; done
    touch "$source/.unpacked"
fi
mkdir -p "$out"
make -s -C "$source" O="$out" tinyconfig
echo "CONFIG_INITRAMFS_SOURCE=\"$here/build/out/images/rootfs.cpio\"" > "$out/system.fragment"
cd "$source"
scripts/kconfig/merge_config.sh -O "$out" "$out/.config" "$here/linux.fragment" "$here/linux-pc.fragment" "$out/system.fragment"
# The build folder's path stays out of the settings kept here.
sed 's/^\(CONFIG_INITRAMFS_SOURCE=\).*/\1""/' "$out/.config" > "$here/linux-pc.config"
make -C "$source" O="$out" -j"${JOBS:-$(nproc)}" bzImage
cp "$out/arch/x86/boot/bzImage" "$here/../vendor/bzimage-pc.bin"
"$here/sums.sh"

#!/bin/sh
# Regenerates linux.config from the kernel's tinyconfig plus linux.fragment.
# Run guest/build.sh once first, which downloads the kernel source.
set -e
here=$(cd "$(dirname "$0")" && pwd)
version=$(sed -n 's/^BR2_LINUX_KERNEL_CUSTOM_VERSION_VALUE="\(.*\)"/\1/p' "$here/buildroot.config")
# A clean copy: the kernel will not configure from a tree it was built in.
source=$here/build/linux-clean-$version
out=$here/build/linux-config
if [ ! -f "$source/.unpacked" ]; then
    mkdir -p "$source"
    tar xJf "$here/build/dl/linux/linux-$version.tar.xz" -C "$source" --strip-components=1
    touch "$source/.unpacked"
fi
mkdir -p "$out"
make -s -C "$source" O="$out" ARCH=i386 tinyconfig
cd "$source"
ARCH=i386 scripts/kconfig/merge_config.sh -O "$out" "$out/.config" "$here/linux.fragment"
cp "$out/.config" "$here/linux.config"

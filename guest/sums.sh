#!/bin/sh
# Writes down the checksums that build.py compares, after a file in vendor/ was built again.
cd "$(dirname "$0")/../vendor"
sha256sum libv86.js v86.wasm seabios.bin vgabios.bin bzimage.bin isolinux.bin ldlinux.c32 isohdpfx.bin efi.img bzimage-pc.bin > SHA256SUMS

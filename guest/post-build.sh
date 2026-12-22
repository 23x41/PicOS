#!/bin/sh
# Drops toolchain libraries nothing in PicOS uses (it is all plain C), to save space.
set -e
cd "$1"
rm -f lib/libgcc_s.so* usr/lib/libgcc_s.so* usr/lib/libstdc++.so* usr/lib/libgomp.so* usr/lib/libatomic.so* lib/libatomic.so* lib/libstdc++.so* lib/libgomp.so* usr/bin/luac

#!/bin/sh
# Builds the extra programs for the Full edition in guest/build/extras/target.
# Run guest/build.sh first: this uses the same Buildroot and downloads.
set -e
here=$(cd "$(dirname "$0")" && pwd)
work=$here/build
export BR2_DL_DIR=$work/dl
mkdir -p "$work/extras"
make -C "$work/br" O="$work/extras" BR2_EXTERNAL="$here" BR2_DEFCONFIG="$here/extras.config" defconfig
make -C "$work/extras"

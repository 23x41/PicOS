#!/bin/sh
# Builds Doom, and Quake with the game data for the Full edition.
# Run guest/build.sh first: this uses its compiler.
set -e
here=$(cd "$(dirname "$0")" && pwd)
work=$here/build
mkdir -p "$work/dl-games" "$work/games" "$work/data"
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

make -C "$here/doom"

rm -rf "$work/games/tyrquake"
mkdir -p "$work/games/tyrquake"
tar xzf tyrquake.tar.gz -C "$work/games/tyrquake" --strip-components=1
patch -d "$work/games/tyrquake" -p1 < "$here/quake/tyrquake.patch"
make -C "$here/quake"

python3 "$here/quake/pack.py" librequake-lite.zip "$work/data/pak0.pak"
unzip -p freedoom-0.13.0.zip '*/freedoom1.wad' > "$work/data/freedoom1.wad"

# Source code for the programs in PicOS

`dist/`, `vendor/` and the Full edition contain programs under the GPL and LGPL.
Their complete source is `picos-sources.tar`, attached to this repository's release,
together with what is in the repository itself. All license texts are in `LICENSES/`.

## Every edition

| Program | Source |
|---|---|
| Linux 6.18.65 | `picos-sources.tar`: `linux-6.18.65/`. Configuration: `guest/linux.config`, patches: `guest/patches/` |
| BusyBox 1.38.0 | `picos-sources.tar`: `busybox-1.38.0/`, with Buildroot's patches |
| Lua 5.4.8 | `picos-sources.tar`: `lua-5.4.8/`, with Buildroot's patches |
| Build system | `picos-sources.tar`: Buildroot 2026.08.3. Settings and scripts: `guest/` |
| SeaBIOS and its VGA BIOS 1.16.2 | `picos-sources.tar`: `seabios/`, with v86's configuration and build script |
| The ISO's own Linux 6.18.65 | the same source and patches. Configuration: `guest/linux-pc.config`, script: `guest/build-pc.sh` |
| GRUB 2.14 (starts the ISO by UEFI), GPL-3.0-or-later | Kali's package 2.14-2+kali1, complete: https://gitlab.com/kalilinux/packages/grub2/-/archive/kali/2.14-2+kali1/grub2-kali-2.14-2+kali1.tar.gz (commit ed9f115). Script: `guest/build-efi.sh` |
| ISOLINUX 6.04 | `picos-sources.tar`: `syslinux/`, Debian's source package |
| Doom, its music player and drivers | `guest/doom/`, `guest/screen/` |
| Our own games and tools (`arcade`) | `guest/arcade/`, `guest/screen/`, GPL-2.0-or-later. Its small font is the Linux kernel's 6x8 font, and it reads and writes pictures with the stb libraries (public domain or MIT). `maker` has Lua (MIT) inside; its examples are in `guest/gamemaker/`, and their songs come from `guest/music/songs.py` |
| `gameboy` | our own, with Peanut-GB (MIT): `guest/gameboy/`, and `games/peanut.h` in `picos-sources.tar` |
| The desktop | `guest/desktop/`, `guest/screen/`, GPL-2.0-or-later. Its terminals use the Linux kernel's 6x10 font |

v86 (BSD-2-Clause), musl and Lua (MIT) only need their notices. `doom1.wad` is id
Software's shareware episode: free to pass on unmodified, not to sell.

## The Full edition adds

| Program | License | Source |
|---|---|---|
| git, gnuchess, htop, irssi, links, mc, nano | GPL | `picos-sources.tar`: `full/` |
| mpg123, glib, alsa-lib | LGPL-2.1 | `picos-sources.tar`: `full/` |
| dropbear, micropython, sqlite, tmux, OpenSSL, ncurses and other libraries | permissive | `picos-sources.tar`: `full/` |
| Quake engine (TyrQuake 0.71) | GPL-2.0-or-later | `picos-sources.tar`: `games/tyrquake.tar.gz`. Changes: `guest/quake/` |
| LibreQuake 0.09 beta (lite) | game code and `pop.lmp` GPL-2.0, the rest BSD-3-Clause | game code: `games/librequake-code.tar.gz`. `guest/quake/pack.py` makes our smaller data file |
| Freedoom 0.13.0 | BSD-3-Clause | https://github.com/freedoom/freedoom |
| Frotz 2.54 | GPL-2.0-or-later | `games/frotz.tar.gz`. Changes: `guest/adventure/` |
| NetHack 3.6.7 | NetHack General Public License | `games/nethack.tgz`. Settings: `guest/nethack/` |
| TinyCC 0.9.27 | LGPL-2.1 | `games/tcc.tar.bz2`. Changes: `guest/tcc/` |
| `play`, the music player | our own, with libxmp-lite (MIT) and mpg123 (LGPL-2.1) | `guest/music/`, `games/libxmp.tar.gz` |
| Libbet and the Magic Floor 0.08 | Zlib | https://github.com/pinobatch/libbet |
| Zork I, II and III | MIT, Microsoft | https://github.com/historicalsource |

## Rebuilding

`guest/build.sh`, `guest/build-pc.sh` and `guest/build-efi.sh`, then `make -C guest/doom`, `make -C guest/arcade`, `make -C guest/desktop` and `python3 build.py`.
For the Full edition also `guest/build-extras.sh`, `guest/build-games.sh` and
`python3 build.py --full`. `guest/collect-sources.sh` makes `picos-sources.tar`.
The compiler is Bootlin's `x86-i686--musl--stable-2025.08-1`, which Buildroot
downloads from https://toolchains.bootlin.com.

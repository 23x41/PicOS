# Source code for the programs in PicOS

`dist/` and `vendor/` contain programs under the GPL and LGPL. Their complete
source is `picos-sources.tar`, attached to this repository's release, together with
what is in the repository itself.

| Program | Source |
|---|---|
| Linux 6.18.65 | `picos-sources.tar`: `linux-6.18.65/`. Configuration: `guest/linux.config` |
| BusyBox 1.38.0 | `picos-sources.tar`: `busybox-1.38.0/`, with Buildroot's patches |
| Lua 5.4.8 | `picos-sources.tar`: `lua-5.4.8/`, with Buildroot's patches |
| Build system | `picos-sources.tar`: Buildroot 2026.08.3. Settings and scripts: `guest/` |
| SeaBIOS and its VGA BIOS 1.16.2 | `picos-sources.tar`: `seabios/`, with v86's configuration and build script |
| ISOLINUX 6.04 | `picos-sources.tar`: `syslinux/`, Debian's source package |
| Doom, its music player and drivers | `guest/doom/` |

To rebuild: `guest/build.sh`, then `make -C guest/doom`, then `python3 build.py`.
The compiler is Bootlin's `x86-i686--musl--stable-2025.08-1`, which Buildroot
downloads from https://toolchains.bootlin.com.

v86 (BSD-2-Clause), musl and Lua (MIT) only need their notices. All license texts
are in `LICENSES/`. `doom1.wad` is id Software's shareware episode: free to pass on
unmodified, not to sell.

# Parts PicOS starts from

| File | Source | License |
|---|---|---|
| `libv86.js`, `v86.wasm` | npm `v86@0.5.494`, unmodified | BSD-2-Clause |
| `seabios.bin`, `vgabios.bin` | github.com/copy/v86, `bios/`, commit 3d290f2fcdde31e41a70374fc87fc6ba19bc6849, unmodified | LGPL-3.0 |
| `bzimage.bin` | built here by `guest/build.sh` (Linux, BusyBox, musl, Lua) | GPL-2.0, MIT |
| `isolinux.bin`, `ldlinux.c32`, `isohdpfx.bin` | Debian `isolinux` and `syslinux-common` 6.04~git20190206.bf6db5b4+dfsg1-3.2, unmodified | GPL-2.0-or-later |

Check them with `sha256sum -c SHA256SUMS`.

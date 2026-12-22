# PicOS

A picture that boots Linux, and plays Doom. It comes in three forms, all in `dist/`:

| File | Opens as | Named `.html` | Named `.zip` |
|---|---|---|---|
| `picos.png` | a picture | boots Linux in the browser, offline | unpacks its parts |
| `picos.gif` | an animated picture | the same | the same |
| `picos.iso` | a disc that boots Linux by itself | the same | the same |

Browsers: Chromium and Firefox. The ISO starts in a virtual machine (give it 128 MB
of memory or more), or from a CD or USB stick on a PC with a legacy (BIOS) boot
mode. It does not support UEFI-only PCs, and has no USB keyboard driver of its own.
There, nothing is saved after switching off. Sites that re-encode images strip
Linux out of the PNG and GIF, so pass on the original file.

See [PLAN.md](PLAN.md) for the design and [vendor/README.md](vendor/README.md) for
third-party sources and licenses.

## Tests

Needs Chromium, Firefox, their drivers, and Python with Selenium.
Each test runs both browsers at once; name one to run just that one.

    python3 test/test_1_plain.py [chromium|firefox]
    python3 test/test_2_pack.py
    python3 test/test_3_load.py [chromium|firefox]
    python3 test/test_4_boot.py [chromium|firefox]
    python3 test/test_5_doom.py [chromium|firefox]
    python3 test/test_6_save.py [chromium|firefox]
    python3 test/test_7_sound.py [chromium|firefox]
    python3 test/test_8_formats.py [chromium|firefox]
    python3 test/test_9_disc.py          # needs qemu-system-i386

## Doom

Type `doom` at the prompt. Arrows move, Ctrl fires, Space opens doors, Shift runs,
Esc is the menu, F10 quits. Effects and music
play once you have pressed a key; `doom -nomusic` or `doom -nosound` turns them off.

It is [doomgeneric](https://github.com/ozkl/doomgeneric) (commit e257a09, GPL-2.0)
with our own VGA and keyboard driver, `guest/doom/picos.c`, and sound driver,
`guest/doom/sound.c`. Music goes through Chocolate Doom 2.1.0's player and
DOSBox's FM synthesizer (`guest/doom/music`, GPL-2.0). `doom1.wad` is id
Software's shareware episode, unmodified: free to pass on, not to sell. To
rebuild the program: `make -C guest/doom`, after `guest/build.sh` has run once.

## Saved files

Everything in `/mnt`, including Doom's saved games and settings, is stored in
the browser (IndexedDB) moments after it changes. It stays with that browser:
clearing site data removes it, and in Firefox a page opened from disk loses
sight of it if the file is moved or renamed. Files elsewhere in Linux are not kept.

## Linux

Linux 6.18.65 with BusyBox and Lua, built by `guest/build.sh` from Buildroot
2026.08.3 (downloads about 270 MB into `guest/build/` and grows to a few GB, no root needed). Settings:

- `guest/buildroot.config`: what goes in the system
- `guest/linux.fragment`: kernel options over the kernel's smallest default;
  `guest/make_linux_config.sh` turns it into `guest/linux.config`
- `guest/inittab`, `guest/profile`: startup and banner. These, like Doom, are
  added by `build.py`, so changing them does not need a kernel rebuild.

If you pass PicOS on, pass on its source as well: see [SOURCES.md](SOURCES.md).

## Build

    python3 build.py     # writes dist/picos.png, .gif and .iso; needs Pillow and xorriso

The built files are committed in `dist/`. `art.py` draws the penguin: `art.png` for
the PNG (any other PNG can replace it) and the frames for the GIF.

## License

The code written for PicOS and the penguin are under the [MIT license](LICENSE),
except `guest/doom/`, which is GPL-2.0-or-later. The files in `vendor/` and the
programs inside `dist/` keep their own licenses: see [SOURCES.md](SOURCES.md),
[vendor/README.md](vendor/README.md) and `LICENSES/`.

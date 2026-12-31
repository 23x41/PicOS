# PicOS

A picture that boots Linux, and plays Doom. **[Start it in your browser](https://23x41.github.io/PicOS/)**,
or download it. It comes in three forms, all in `dist/`
and on the [releases page](https://github.com/23x41/PicOS/releases):

| File | Opens as | Named `.html` | Named `.zip` |
|---|---|---|---|
| `picos.png` | a picture | boots Linux in the browser, offline | unpacks its parts |
| `picos.gif` | an animated picture | the same | the same |
| `picos.iso` | a disc that boots Linux by itself | the same | the same |

Browsers: Chromium and Firefox. The ISO starts in a virtual machine (give it 256 MB
of memory or more, and the Full edition 512), or from a CD or USB stick on a PC, by UEFI
(64-bit, with Secure Boot off) or legacy BIOS. It has drivers for USB keyboards and mice and for common sound cards.
Files there last until you switch off, unless you choose Programs, "Keep files on this
stick" (or type `stick`). It asks first, then keeps `/mnt` in the stick's empty space, from
256 MB on, where other computers can read it too, and where it survives writing a newer
PicOS to the stick. Choose "Switch off" before pulling the stick out. Sites that re-encode images strip
Linux out of the PNG and GIF, so pass on the original file.

See [PLAN.md](PLAN.md) for the design and [vendor/README.md](vendor/README.md) for
third-party sources and licenses.

There are two editions. **PicOS** (about 6 MB) is the one in `dist/`. **PicOS Full**
(about 46 MB, the ISO 52, `picos-full.png`, `.gif` and `.iso`) is only on the releases page.

## What is in it

PicOS starts with a menu: arrows and Enter choose, `q` leaves it for the shell, and
`menu` brings it back.

| | Both editions | Full edition only |
|---|---|---|
| Games | Doom, also for two to four players; Penguin Floe (3D), falling blocks, penguin line; a player for Game Boy games | Quake (LibreQuake), Freedoom and other Doom levels, NetHack, Zork I to III, chess, a Game Boy game |
| Music | `tracker`, to write songs | `play`: MOD, XM, S3M, IT, MP3 and MIDI |
| Make | `maker`, to make games; `paint`, `view` for pictures, `sheet` for tables (CSV) | |
| Programs | BusyBox (with vi), Lua | nano, mc, htop, tmux, MicroPython, SQLite, git, a C compiler (`cc`) |
| Network | `share` and `get` between tabs | links (web), irssi (chat), ssh |

The menu's "Desktop" (or typing `desktop`) opens windows with a mouse: terminals, a file
manager, Write for plain text, a calculator, and a Start menu with everything above. Games
take the whole screen and then give it back. In a browser, click the screen to hand the
mouse over, and Esc gets it back. Everything also works with the keyboard: Alt+F1 opens
the Start menu, Alt+` goes to the next window, Alt+Q closes one. "Settings and help" on
the desktop lists the keys. PicOS can start with the desktop: Settings, Start with.

Buttons around the screen open the settings (volume, looks, touch buttons, memory,
network), the files, and freeze the whole machine to go on later. Drop files on the
page to put them in `/mnt`; a `.picpack` file there is an add-on, installed at each start.

## Your picture as the cover

Press "Picture", or drop one photo on the page, and PicOS makes a new `.png` that shows your
photo and starts this same PicOS when it is named `.html`. It is made in your browser and sent
nowhere. Photos are made smaller (1280 pixels at most), and what the camera noted in them, such
as the place, is left out. So are your files and settings.

## Make a game

Choose Make, "Make a game" (or type `maker`), then "New game". You get a small game in Lua that
already works: F5 plays it, F1 explains everything, F3 opens its sprites in Paint and F4 its song
in the tracker. After a mistake you are back at the line that has it. Three examples are there to
take apart: Fish rain, Snowball fight and Ice climb.

F7 packs the game into one `.picgame` file, which can become a cartridge. Games run apart from the
rest: they cannot reach your files or start programs. Each is a folder in `/mnt/gamemaker`.

## Game cartridges

A cartridge is a picture with a game inside. Drop one on the page, and PicOS asks before it
plays. To make one, put a game in `/mnt` (drop it on the page), then choose Files, "Cartridge":
give it a title and, if you like, a label picture. Your own games (`.picgame`) and
Game Boy games (`.gb`) work in both editions;
text adventures (`.z3`, `.z5`, `.z8`) and Doom levels (`.wad`) need the Full edition.

Send a cartridge as a file: apps that shrink pictures take the game out. Named `.zip` it unpacks:
the game, and `cartridge.json` with its title and checksum. Only pass on games that you may.

## Secret notes

A picture can also hide a note and files behind a password. Press "Picture" (or drop a picture on
the page), then "Hide a note...": out comes a `.png` that looks the same. Whoever gets it drops it
on PicOS, chooses "Open a note..." and types the password. About 4 MB fits at most; a small
picture is made larger when it has to be.

The contents are encrypted (AES-GCM, the key made with PBKDF2) and spread over the lowest bit of
every colour. Nobody sees that by eye, but do not count on it against an expert, and do not share
the original picture too. The password is what protects the note: tell it some other way, and
choose a long one. Send the picture as a file, as apps that shrink or convert it destroy the note.

## Send a frozen machine

"Send" makes a picture of your screen with the whole running computer in it: programs, memory and
`/mnt`. Whoever drops it on PicOS goes on exactly where you were. Everything goes along, also what
was typed or opened since the start, perhaps passwords, and the picture is not encrypted. So only
send it to someone who may see all that, and send it as a file.

A machine from someone else runs apart from your own PicOS: it has no network and cannot see your
files. "Leave" goes back. Nothing of the visitor is kept unless you save it, from Files or with
"Send". The other PicOS must have the same version of the emulator (v86); the edition may differ.

## Doom with others

Set Network to "Between PicOS tabs in this browser" in the settings of each tab. Then
`doom -host` in one (`doom -host 3` for three players) and `doom -join` in the others.

## Internet

A web page may not open ordinary connections, so PicOS needs a helper: take
`picos-relay.py` out of the picture (rename it to `.zip`) or from here, run it with
Python 3.9 or later, and paste the address it prints into Settings, Network. It keeps
PicOS away from your own computer and local network unless you add `--allow-lan`.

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
    python3 test/test_9_disc.py          # needs qemu-system-x86 and ovmf
    python3 test/test_j_stick.py         # the same, and mtools and dosfstools
    python3 test/test_c_full.py [chromium|firefox] [programs|games|music]   # the Full edition

These load `dist/picos.html`, a copy of `dist/picos.png`:

    python3 test/test_a_page.py [chromium|firefox]       # menu, settings, files, freezing
    python3 test/test_b_network.py [chromium|firefox]
    python3 test/test_d_doom_net.py [chromium|firefox]
    python3 test/test_e_arcade.py [chromium|firefox]
    python3 test/test_f_tools.py [chromium|firefox]
    python3 test/test_g_lock.py [chromium|firefox]
    python3 test/test_h_desktop.py [chromium|firefox] [terminal|write|files|rest]
    python3 test/test_k_picture.py [chromium|firefox]    # your picture as the cover; needs unzip
    python3 test/test_l_cartridge.py [chromium|firefox]  # with "full" too: the Full edition's kinds of game
    python3 test/test_m_secret.py [chromium|firefox]     # notes hidden in a picture
    python3 test/test_n_machine.py [chromium|firefox]    # frozen there, continued in the other browser
    python3 test/test_o_maker.py [chromium|firefox] [write|play]    # the game maker, and bad games

This one needs `python3 site/make.py` first:

    python3 test/test_i_site.py [chromium|firefox]       # the website

`pip install -r test/requirements.txt` gets the Python parts. On a busy computer, `PICOS_SLOW=3` makes them wait three times as long.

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

Files, Password... encrypts them, and any frozen machine, with a password that PicOS
then asks for at every start. Nobody can recover a forgotten password: the files are
lost. Keep a copy of anything that matters ("Save all as one .tar").

## Linux

Linux 6.18.65 with BusyBox and Lua, built by `guest/build.sh` from Buildroot
2026.08.3 (downloads about 270 MB into `guest/build/` and grows to a few GB, no root needed). Settings:

- `guest/buildroot.config`: what goes in the system
- `guest/linux.fragment`: kernel options over the kernel's smallest default;
  `guest/make_linux_config.sh` turns it into `guest/linux.config`
- `guest/linux-pc.fragment`: what the ISO's own kernel has on top, for real computers.
  `guest/build-pc.sh` builds that kernel, and `guest/build-efi.sh` what starts it by UEFI
- `guest/inittab`, `guest/profile`: startup and banner. These, like Doom, are
  added by `build.py`, so changing them does not need a kernel rebuild.

If you pass PicOS on, pass on its source as well: see [SOURCES.md](SOURCES.md).

## Build

    python3 build.py     # writes dist/picos.png, .gif and .iso; needs Pillow and xorriso

    python3 build.py --full     # the Full edition; first run guest/build-extras.sh and guest/build-games.sh

The built files are committed in `dist/`, except the Full edition's. `art.py` draws the penguin: `art.png` for
the PNG (any other PNG can replace it) and the frames for the GIF.

## Website and automatic tests

`.github/workflows/build.yml` runs on GitHub for each push: it packs the regular edition, runs its tests
in Chrome, Firefox and QEMU, and, on `main`, puts it on the website if all of them passed. It uses the kernel and
programs committed here, and does not compile those or test the Full edition. The page itself is
in `site/`, and `site/make.py` puts the website together in `dist/site/`.

## License

The code written for PicOS and the penguin are under the [MIT license](LICENSE),
except `guest/doom/` and the files elsewhere that say GPL-2.0-or-later. The files in `vendor/` and the
programs inside `dist/` keep their own licenses: see [SOURCES.md](SOURCES.md),
[vendor/README.md](vendor/README.md) and `LICENSES/`.

# PICOS: a picture that boots Linux

**Goal:** one file, `picos.png`. It opens as a picture; renamed to `.html`, it boots Linux offline by double-click; renamed to `.zip`, it unpacks.

**Approach:** v86 (x86 VM, BSD-2-Clause), a small Linux, and our own packer and loader. No code copied from Dope OS, as I found no license for its VM or page code.

## Steps
1. **Boot plain.** Pin v86 0.5.494 from npm and get its SeaBIOS and VGA BIOS files. Boot v86's ready-made Buildroot kernel in an ordinary page.
2. **Pack.** `build.py` writes the PNG: header, text chunk holding the page, image data, end marker, then a ZIP of the parts.
3. **Load.** `loader.js` recovers the file's bytes: `fetch` over http, or `windows-1252` + `<plaintext>` from disk, with a table to restore line endings and NULs.
4. **Verify.** The loader unpacks with the browser's `DecompressionStream`, checks SHA-256, then starts v86 from memory.
5. **Make it ours.** Build our own kernel and BusyBox root with Buildroot in Docker: boot banner, your programs, your artwork as the picture.
6. **Extras, if wanted.** Doom, saved files (IndexedDB), sound, GIF and ISO versions.

## Files, in this folder
- `build.py`, `loader.js`, `page.js`, `art.png`
- `vendor/` (v86, BIOS), `guest/` (Buildroot config, programs)
- `test/`, `dist/picos.png`, `LICENSES/`

## Checks
- Bytes recovered from `file://` match the original exactly, including CR, LF, CRLF and NUL.
- The PNG opens in an image library; `unzip -t` passes.
- Headless Chromium boots it from `file://` and http, types a command and sees the output. Firefox is tested too.

## Risks
- **Size:** may exceed Dope OS's 4 MB, since we use deflate rather than LZMA. Measure after step 2.
- **Speed:** v86 is 32-bit x86, so Doom may be slow. Test before promising it.
- **Uploads:** sites that re-encode images will strip the hidden data. Share the original file.
- **Licenses:** if you publish it, include the GPL source for Linux and BusyBox.

## Decisions for you
- Artwork: your own image, or one I generate? Default: generated.
- Guest: text shell first, or Doom in version one? Default: shell first.
- Later: replace v86 with our own RISC-V emulator in Rust? Default: not in this plan.

**Stop point:** after step 4 you have a working bootable picture to try before we customize it.

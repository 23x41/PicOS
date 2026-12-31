#!/usr/bin/env python3
"""Packs dist/picos.png, picos.gif and picos.iso.

Each is one file that is a picture (or bootable disc), a web page and a ZIP.

PNG layout: PNG signature, IHDR, tEXt chunk holding the page, the artwork's other
chunks (IEND last), then a ZIP whose offsets count from the start of the file.

The page ends in <plaintext>, so a browser reads everything after it as one
text node. The loader turns that text back into bytes. HTML parsing folds CR
and CRLF into LF, so the page carries a table saying what each LF really was.
"""
import base64, gzip, hashlib, io, json, re, struct, subprocess, sys, tarfile, tempfile, zipfile, zlib
from pathlib import Path

from PIL import GifImagePlugin, Image

import art as artwork
from guest.music import songs

ROOT = Path(__file__).resolve().parent
VENDOR = ["libv86.js", "v86.wasm", "seabios.bin", "vgabios.bin", "bzimage.bin"]
# Our additions to the guest: (path in Linux, file here, mode)
OVERLAY = [
    ("etc/inittab", "guest/inittab", 0o644),
    ("etc/profile", "guest/profile", 0o644),
    ("usr/sbin/startup", "guest/startup", 0o755),
    ("usr/sbin/serial-shell", "guest/serial-shell", 0o755),
    ("usr/bin/menu", "guest/menu.lua", 0o755),
    ("usr/share/picos/menu.conf", "guest/menu.conf", 0o644),
    ("usr/bin/packs", "guest/packs", 0o755),
    ("usr/share/picos/stick", "guest/stick", 0o755),
    ("usr/share/picos/switch-off", "guest/switch-off", 0o755),
    ("usr/bin/cartridge", "guest/cartridge", 0o755),
    ("usr/bin/gameboy", "guest/gameboy/build/gameboy", 0o755),
    ("usr/bin/share", "guest/share", 0o755),
    ("usr/bin/get", "guest/get", 0o755),
    ("usr/sbin/network", "guest/network", 0o755),
    ("usr/bin/doom", "guest/doom/doom", 0o755),
    ("usr/bin/arcade", "guest/arcade/arcade", 0o755),
    ("usr/bin/desktop", "guest/desktop/desktop", 0o755),
    ("usr/share/doom/doom1.wad", "guest/doom/doom1.wad", 0o644),
    ("usr/bin/sheet", "guest/sheet.lua", 0o755),
    ("usr/share/gamemaker/guide.txt", "guest/gamemaker/guide.txt", 0o644),
]
# Other names for guest/arcade's one program
ARCADE = ["volume", "tracker", "paint", "view", "maker"]
# The game maker's examples, and what a new game starts with: a folder in guest/gamemaker, and its song
GAMES = {"new": None, "Fish rain": "waddle", "Ice climb": "ice-floe", "Snowball fight": None}
# The Full edition adds everything in guest/build/data/root, from guest/build-games.sh, and
# these from guest/build-extras.sh. The libraries they need come along by themselves.
EXTRA_PROGRAMS = ["usr/bin/" + name for name in (
    "git git-receive-pack git-upload-pack gnuchess htop irssi links mc mcedit mcview micropython mpg123 nano "
    "scp sqlite3 ssh dropbearkey tmux").split()]
EXTRA_DATA = ["usr/lib/mpg123", "usr/libexec/mc", "usr/share/mc", "etc/mc", "usr/share/irssi/themes", "usr/share/terminfo",
              "usr/share/gnuchess", "etc/ssl"]
# Only on the disc: what starts it, by BIOS and by UEFI, and a kernel with real computers' drivers
BOOTLOADER = ["isolinux.bin", "ldlinux.c32", "isohdpfx.bin", "efi.img", "bzimage-pc.bin"]
PNG_MAGIC = b"\x89PNG\r\n\x1a\n"
SECTOR = 2048
# Opens near the front of the GIF and ISO: names the encoding early, as browsers
# need, then hides everything up to the page in a comment.
HIDE = b"<meta charset=windows-1252><!--"
SHOW = b"-->"
TAG = rb"<[A-Za-z/!?]"  # what a browser takes for a tag


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def png_chunks(png):
    """Split a PNG into raw chunks, stopping after IEND."""
    assert png.startswith(PNG_MAGIC), "artwork is not a PNG"
    pos, chunks = 8, []
    while True:
        size = struct.unpack_from(">I", png, pos)[0] + 12
        chunks.append(png[pos:pos + size])
        pos += size
        if chunks[-1][4:8] == b"IEND":
            return chunks


def make_zip(parts, offset):
    """A reproducible ZIP that will sit `offset` bytes into the file."""
    out = io.BytesIO()
    out.write(bytes(offset))
    with zipfile.ZipFile(out, "a", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name, data in parts.items():
            info = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
            info.external_attr = 0o644 << 16
            small = len(zlib.compress(data, 9)) < len(data)
            z.writestr(info, data, zipfile.ZIP_DEFLATED if small else zipfile.ZIP_STORED)
    return out.getvalue()[offset:]


def make_cpio(files):
    """An initramfs that Linux unpacks over the one built into the kernel.

    A file's data may also be a string: then it is a symbolic link to there."""
    out = bytearray()

    def add(name, mode, data=b"", links=1):
        raw = name.encode() + b"\0"
        inode = 0 if name == "TRAILER!!!" else len(out) + 1
        fields = (inode, mode, 0, 0, links, 0, len(data), 0, 0, 0, 0, len(raw), 0)
        out.extend(b"070701" + b"".join(b"%08X" % f for f in fields) + raw)
        out.extend(bytes(-len(out) % 4))
        out.extend(data)
        out.extend(bytes(-len(out) % 4))

    made = set()
    for path, data, mode in files:
        for parent in reversed(Path(path).parents[:-1]):
            if parent not in made:
                made.add(parent)
                add(str(parent), 0o040755, links=2)
        if isinstance(data, str):
            add(path, 0o120777, data.encode())
        else:
            add(path, 0o100000 | mode, data)
    add("TRAILER!!!", 0)
    return bytes(out)


def neutral(data):
    """Take the build folder's path out of a built file, as it names whoever built it."""
    build = str(ROOT / "guest/build").encode()
    if data[:4] == b"\x7fELF":
        return data.replace(build, b"/build".ljust(len(build), b"/"))  # offsets must stay the same
    return data.replace(build + b"/extras/host/bin/", b"/usr/bin/").replace(build, b"/build")


def extra_files():
    """What the Full edition adds, as (path in Linux, data or link target, mode)."""
    extras, games = ROOT / "guest/build/extras/target", ROOT / "guest/build/data/root"
    found = {}

    def take(path, top=extras):
        path = Path(path)
        file = top / path
        if str(path) in found:
            return
        if file.is_symlink():
            target = str(file.readlink())
            found[str(path)] = target, 0o777
            if top == games:
                return  # it may point to what the kernel has
            where = Path(target.lstrip("/")) if target.startswith("/") else path.parent / target
            take(file.resolve().relative_to(top.resolve()) if where.name else where)
        elif file.is_dir():
            for inside in sorted(file.iterdir()):
                take(path / inside.name, top)
        else:
            data = neutral(file.read_bytes())
            found[str(path)] = data, 0o755 if file.stat().st_mode & 0o100 else 0o644
            if data[:4] == b"\x7fELF":
                listing = subprocess.run(["readelf", "-d", file], capture_output=True, text=True, check=True).stdout
                for library in re.findall(r"\(NEEDED\).*\[(.*)\]", listing):
                    if not library.startswith(("libc.so", "ld-musl")):  # the kernel's own files have these
                        take(next(d / library for d in (Path("usr/lib"), Path("lib")) if (extras / d / library).exists()))

    for path in EXTRA_PROGRAMS + EXTRA_DATA:
        take(path)
    take("usr", games)
    # Git comes as several identical programs: keep one, and link the rest to it.
    first = {}
    for path, (data, mode) in sorted(found.items()):
        if data[:4] == b"\x7fELF" and first.setdefault(data, path) != path:
            found[path] = "/" + first[data], 0o777
    files = [(path, data, mode) for path, (data, mode) in sorted(found.items())]
    # Nothing may give away whose computer this was built on.
    for path, data, _ in files:
        assert str(Path.home()) not in str(data) if isinstance(data, str) else str(Path.home()).encode() not in data, \
            f"{path} names the home folder"
    return files


def sprites():
    """guest/gamemaker/sprites.txt as a picture, in the size and the colours that Paint has"""
    # Paint's colours: 8 greys, and 8 hues, from dark to pale
    colours = [(v, v, v) for v in (0, 36, 73, 109, 146, 182, 219, 255)]
    hues = [(235, 50, 45), (245, 135, 30), (250, 215, 50), (70, 185, 70), (50, 190, 200), (50, 100, 225), (140, 70, 205), (235, 95, 165)]
    for dark, pale in (0.45, 0), (0.72, 0), (1, 0), (1, 0.6):
        colours += [tuple(int(v * dark + (255 - v) * pale) for v in hue) for hue in hues]
    letters = dict(zip(".kDgsW" "ncfN" "royGb" "RYCBP", [1, 0, 2, 4, 6, 7] + [9, 20, 19, 17] + [24, 25, 26, 27, 29] + [32, 34, 36, 37, 39]))
    picture = Image.new("RGB", (272, 172), colours[1])
    lines = (ROOT / "guest/gamemaker/sprites.txt").read_text().splitlines()
    for n in range(len(lines) // 17):
        assert lines[n * 17].split()[0] == str(n + 1)
        for y, line in enumerate(lines[n * 17 + 1:n * 17 + 17]):
            assert len(line) == 16, lines[n * 17]
            for x, letter in enumerate(line):
                picture.putpixel((n % 17 * 16 + x, n // 17 * 16 + y), colours[letters[letter]])
    out = io.BytesIO()
    picture.save(out, "PNG", optimize=True)
    return out.getvalue()


def make_games():
    """The game maker's games, packed as guest/arcade/maker.c does it: (path in Linux, data, mode)"""
    for name, song in GAMES.items():
        out = io.BytesIO()
        with tarfile.open(fileobj=out, mode="w", format=tarfile.USTAR_FORMAT) as tar:
            files = {"game.lua": (ROOT / "guest/gamemaker" / name / "game.lua").read_bytes(), "sprites.png": sprites()}
            if song:
                files["song.mod"] = songs.SONGS[song]
            for file, data in files.items():
                info = tarfile.TarInfo(file)
                info.size = len(data)
                tar.addfile(info, io.BytesIO(data))
        yield f"usr/share/gamemaker/{name}" + ".picgame" * (name != "new"), out.getvalue(), 0o644


def load_parts(full=False):
    """Everything that goes in the ZIP, by name."""
    parts = {n: (ROOT / "vendor" / n).read_bytes() for n in VENDOR + BOOTLOADER}
    for line in (ROOT / "vendor/SHA256SUMS").read_text().splitlines():
        digest, name = line.split()
        assert hashlib.sha256(parts[name]).hexdigest() == digest, f"{name} changed"
    for name in BOOTLOADER:
        del parts[name]  # only the ISO has it, outside the ZIP
    cpio = make_cpio([(p, (ROOT / f).read_bytes(), m) for p, f, m in OVERLAY]
                     + [("usr/bin/" + name, "arcade", 0o777) for name in ARCADE] + list(make_games()))
    parts["overlay.cpio.gz"] = gzip.compress(cpio, 9, mtime=0)
    if full:
        parts["extras.cpio.gz"] = gzip.compress(make_cpio(extra_files()), 9, mtime=0)
    parts["page.html"] = page_template()
    parts["picos-relay.py"] = (ROOT / "picos-relay.py").read_bytes()
    return parts


def newline_table(data):
    """One bit per decoded newline (1 = CR), plus the indexes that were CRLF."""
    bits, crlf = bytearray(), []
    for i, m in enumerate(re.finditer(rb"\r\n|\r|\n", data)):
        if i % 8 == 0:
            bits.append(0)
        if m[0] == b"\r":
            bits[-1] |= 1 << i % 8
        elif m[0] == b"\r\n":
            crlf.append(i)
    return {"cr": base64.b64encode(bytes(bits)).decode(), "crlf": crlf}


def page_template():
    """The page with everything but its data. It is in the ZIP too, for picture.js."""
    script = "\n".join((ROOT / f).read_text() for f in ("storage.js", "lock.js", "ui.js", "picture.js", "cartridge.js", "secret.js", "machine.js", "page.js", "loader.js"))
    assert "</script" not in script and "<!--" not in script
    page = (ROOT / "page.html").read_text().rstrip("\n")
    page = page.replace("/*CSS*/", (ROOT / "page.css").read_text())
    return page.replace("/*SCRIPT*/", script).encode("ascii")


def render_page(data):
    return page_template().replace(b"/*DATA*/", json.dumps(data, separators=(",", ":")).encode(), 1)


def page_data(parts):
    return {"sha256": {n: hashlib.sha256(d).hexdigest() for n, d in parts.items()}}


def padded_page(data, room):
    page = render_page(data)
    assert len(page) <= room, "newline table outgrew its padding"
    return page.replace(b"<plaintext", b" " * (room - len(page)) + b"<plaintext")


def build(parts, art):
    ihdr, *rest = png_chunks(art)
    image = b"".join(rest)
    data = page_data(parts)

    # ZIP offsets depend on the page's length, and the page holds a table about
    # the ZIP. Fix the page's length up front and pad to it.
    guess = make_zip(parts, 0)
    data["newlines"] = newline_table(image + guess)
    room = len(render_page(data)) + 4096
    head = len(PNG_MAGIC) + len(ihdr)
    archive = make_zip(parts, head + 12 + len(b"PicOS\0") + room + len(image))
    data["newlines"] = newline_table(image + archive)

    # The chunk's CRC lands inside the recovered text, just before the bytes the
    # table describes. Vary a nonce until the CRC has no newline bytes.
    for nonce in range(1000):
        data["nonce"] = nonce
        text = chunk(b"tEXt", b"PicOS\0" + padded_page(data, room))
        if not re.search(rb"[\r\n]", text[-4:]):
            break
    else:
        raise AssertionError("no usable nonce")
    front = PNG_MAGIC + ihdr + text[:8]
    assert b"<" not in front, "a header byte would open an HTML tag; pad the page"
    return PNG_MAGIC + ihdr + text + image + archive


def make_gif():
    """The animated artwork, with HIDE in a comment right after the 13-byte header."""
    pictures = artwork.frames()
    # One palette for all frames, sent with each: a shared one up front would push
    # HIDE too far in, and its colours could look like HTML.
    colors = sorted({color for picture, _ in pictures for _, color in picture.getcolors(256)})
    index = {color: i for i, color in enumerate(colors)}

    size = struct.pack("<HH", artwork.W * artwork.SCALE, artwork.H * artwork.SCALE)
    out = b"GIF89a" + size + b"\x70\0\0"
    out += b"\x21\xfe" + bytes([len(HIDE)]) + HIDE + b"\0"
    out += b"\x21\xff\x0bNETSCAPE2.0\x03\x01\0\0\0"  # loop forever
    before = None
    for picture, delay in pictures:
        frame = Image.new("P", picture.size)
        frame.putpalette(bytes(value for color in colors for value in color))
        frame.putdata([index[color] for color in picture.get_flattened_data()])
        # Later frames hold only the rectangle that changed.
        box = (0, 0, *picture.size)
        if before:
            box = artwork.ImageChops.difference(picture, before).getbbox() or (0, 0, 1, 1)
        out += b"\x21\xf9\x04\x04" + struct.pack("<H", delay) + b"\0\0"
        corner = box[0] * artwork.SCALE, box[1] * artwork.SCALE
        out += b"".join(GifImagePlugin.getdata(artwork.enlarge(frame.crop(box)), corner, include_color_table=True))
        before = picture
    return out + b";"


def assert_hidden(raw):
    """Nothing may end the comment early, or open a tag before it."""
    start = raw.index(HIDE)
    assert not re.search(TAG, raw[:start]) and start + len(HIDE) < 1024
    assert not re.search(rb"--!?>", raw[start + len(HIDE):]) and raw[start + len(HIDE)] not in b">-"


def build_gif(parts):
    """GIF readers stop at its end marker, so the page and ZIP simply follow."""
    front = make_gif()
    assert_hidden(front)
    front += SHOW
    data = page_data(parts)
    data["newlines"] = newline_table(make_zip(parts, 0))
    room = len(render_page(data)) + 4096
    archive = make_zip(parts, len(front) + room)
    data["newlines"] = newline_table(archive)
    return front + padded_page(data, room) + archive


def zip_entry(name, data, stored):
    """(local header, body, function giving the directory entry for an offset)"""
    body = data
    if not stored:
        deflate = zlib.compressobj(9, zlib.DEFLATED, -15)
        body = deflate.compress(data) + deflate.flush()
    # version, flags, method, time, date (2026-01-01), CRC, sizes, name, no extra
    common = struct.pack("<HHHHHIIIHH", 20, 0, 0 if stored else 8, 0, 46 << 9 | 1 << 5 | 1,
                         zlib.crc32(data), len(body), len(data), len(name), 0)
    raw = name.encode()

    def directory(offset):
        return (b"PK\x01\x02" + struct.pack("<H", 3 << 8 | 20) + common
                + struct.pack("<HHHII", 0, 0, 0, 0o100644 << 16, offset) + raw)

    return b"PK\x03\x04" + common + raw, body, directory


def build_iso(parts):
    """A disc that boots Linux by itself, from CD or a USB stick, on BIOS and UEFI PCs.

    The disc is laid out so its own files serve the other two formats:
      sector 0        USB boot code, then HIDE
      bootloader      still inside the HTML comment
      page.html       SHOW and the page, ending exactly on a sector boundary
      zip1, kernel    a sector ending in a ZIP header, so the kernel is also a ZIP entry
      zip2, overlay   the same for Doom and our settings
      zip3, extras    the same for what the Full edition adds
      bzimage-pc.bin  the kernel that the disc itself starts
      efi.img         as a second partition, for UEFI. The partition table is the old kind, as
                      the new one (GPT) would sit where HIDE is
    After the disc's end come the ZIP's other entries and its directory.
    """
    on_disc = {"bzimage.bin": "bzimage.bin", "overlay.cpio.gz": "overlay.gz"}
    if "extras.cpio.gz" in parts:
        on_disc["extras.cpio.gz"] = "extras.gz"
    entries = {n: zip_entry(n, d, stored=n in on_disc) for n, d in parts.items()}
    initrds = ",".join("/" + name for name in list(on_disc.values())[1:])
    # This kernel would otherwise only find a Sound Blaster 16 that is "plug and play".
    config = f"default picos\nlabel picos\n  linux /bzimage-pc.bin\n  append initrd={initrds} snd_sb16.isapnp=0\n"

    def sector_ending_in(header):
        return bytes(SECTOR - len(header)) + header

    def make_disc(page):
        contents = [("boot.cat", None), ("isolinux.bin", None), ("ldlinux.c32", None), ("isolinux.cfg", config.encode()),
                    ("page.html", page)]
        for n, (part, name) in enumerate(on_disc.items(), 1):
            contents += [(f"zip{n}", sector_ending_in(entries[part][0])), (name, parts[part])]
        contents.append(("bzimage-pc.bin", None))
        with tempfile.TemporaryDirectory() as tmp:
            tree = Path(tmp) / "disc"
            tree.mkdir()
            weights = []
            for n, (name, data) in enumerate(contents):
                if name != "boot.cat":
                    (tree / name).write_bytes((ROOT / "vendor" / name).read_bytes() if data is None else data)
                    weights += ["--sort-weight", str(1000 - n), "/" + name]
            iso = Path(tmp) / "picos.iso"
            date = "2026010100000000"
            subprocess.run(
                ["xorriso", "-as", "mkisofs", "-quiet", "-o", iso, "-V", "PICOS", "-R", "-r",
                 "--modification-date=" + date, "--set_all_file_dates", date,
                 "-b", "isolinux.bin", "-c", "boot.cat", "-no-emul-boot", "-boot-load-size", "4", "-boot-info-table",
                 "-isohybrid-mbr", ROOT / "vendor/isohdpfx.bin", "-partition_cyl_align", "off", "-no-pad",
                 "-append_partition", "2", "0xef", ROOT / "vendor/efi.img",
                 "-eltorito-alt-boot", "-e", "--interval:appended_partition_2:all::", "-no-emul-boot",
                 *weights, tree], check=True)
            return bytearray(iso.read_bytes())

    def split(disc, page):
        """Offsets of the page and of what follows it, checking the layout held."""
        at = disc.index(page)
        assert disc.count(page) == 1 and at % SECTOR == 0
        for part in on_disc:
            head = entries[part][0]
            where = disc.index(head)
            assert where > at and disc[where + len(head):where + len(head) + len(parts[part])] == parts[part], part
        return at, at + len(page)

    data = page_data(parts)
    data["newlines"] = newline_table(b"".join(h + b for h, b, _ in entries.values())
                                     + b"".join((ROOT / "vendor" / name).read_bytes() for name in ("bzimage-pc.bin", "efi.img")))
    size = -(-(len(SHOW) + len(render_page(data)) + 4096) // SECTOR) * SECTOR
    # The partition table holds the disc's size, which may happen to look like a tag. Then take a larger one.
    for size in range(size, size + 16 * SECTOR, SECTOR):
        stand_in = b"PicOS page goes here".ljust(size, b".")
        disc = make_disc(stand_in)
        if not re.search(TAG, disc[:512]):
            break
    at, after = split(disc, stand_in)
    assert not any(disc[512:512 + len(HIDE)]), "the boot sector is in the way"
    disc[512:512 + len(HIDE)] = HIDE
    assert_hidden(bytes(disc[:at]))

    tail, directory = bytearray(), b""
    for name, (header, body, entry) in entries.items():
        if name in on_disc:
            directory += entry(disc.index(header))
        else:
            directory += entry(len(disc) + len(tail))
            tail += header + body
    end = struct.pack("<4sHHHHIIH", b"PK\x05\x06", 0, 0, len(entries), len(entries), len(directory), len(disc) + len(tail), 0)
    tail += directory + end
    data["newlines"] = newline_table(bytes(disc[after:]) + tail)
    disc[at:after] = SHOW + padded_page(data, size - len(SHOW))
    return bytes(disc + tail)


def build_all(full=False):
    parts = load_parts(full)
    name = "picos-full" if full else "picos"
    return {
        name + ".png": build(parts, (ROOT / "art.png").read_bytes()),
        name + ".gif": build_gif(parts),
        name + ".iso": build_iso(parts),
    }


def main():
    dist = ROOT / "dist"
    dist.mkdir(exist_ok=True)
    full = "--full" in sys.argv[1:]  # also needs guest/build-extras.sh and guest/build-games.sh
    if not full:
        (dist / "overlay.cpio.gz").write_bytes(load_parts()["overlay.cpio.gz"])  # for boot.html
    for name, raw in build_all(full).items():
        (dist / name).write_bytes(raw)
        print(f"{dist / name}: {len(raw) / 1e6:.2f} MB")


if __name__ == "__main__":
    main()

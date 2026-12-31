"""A note and files, hidden in the colours of a picture behind a password, and found again.

Python reads and writes such pictures here on its own, so both sides are checked against
the format that secret.js describes. Pictures come from strangers: bad ones must do no harm."""
import base64, hashlib, io, os, random, struct, tarfile, tempfile, time, unicodedata
from pathlib import Path
from cryptography.exceptions import InvalidTag
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from PIL import Image, ImageChops

from browser import ROOT, SLOW, browser, for_each_browser, page, run, wait_shell
from test_a_page import click, close_panel, wait_page
from test_l_cartridge import drop, notice, shot

NOTE = "Meet me at the iceberg.\n<img src=x onerror=\"window.evil=1\"> \N{PENGUIN} caf\u00e9"
PASSWORD = "h\u00e9rring & ice"


def photo(width, height):
    rnd = random.Random(width)
    small = Image.frombytes("RGB", (16, 12), rnd.randbytes(16 * 12 * 3))
    return small.resize((width, height), Image.Resampling.BICUBIC)


def png(picture, **more):
    out = io.BytesIO()
    picture.save(out, "PNG", **more)
    return out.getvalue()


def key(password, salt):
    return hashlib.pbkdf2_hmac("sha256", unicodedata.normalize("NFC", password).encode(), salt, 600000, 64)[:32]


def read(raw, password):
    """{ path: data } from a picture"""
    colours = Image.open(io.BytesIO(raw)).convert("RGB").tobytes()
    bits = int("".join(str(c & 1) for c in reversed(colours[:len(colours) // 8 * 8])), 2)
    box = bits.to_bytes(len(colours) // 8, "little")
    inside = AESGCM(key(password, box[:16])).decrypt(box[16:28], box[28:], b"secret note")
    size = struct.unpack(">I", inside[:4])[0]
    assert not any(inside[4 + size:]), "not filled up with zeros"
    with tarfile.open(fileobj=io.BytesIO(inside[4:4 + size])) as tar:
        return {m.name: tar.extractfile(m).read() for m in tar}


def write(picture, password, files):
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode="w", format=tarfile.USTAR_FORMAT) as tar:
        for name, data in files:
            info = tarfile.TarInfo(name)
            info.size = len(data)
            tar.addfile(info, io.BytesIO(data))
    colours = bytearray(picture.tobytes())
    inside = struct.pack(">I", len(out.getvalue())) + out.getvalue()
    inside += bytes(len(colours) // 8 - 44 - len(inside))
    salt, iv = os.urandom(16), os.urandom(12)
    for i, byte in enumerate(salt + iv + AESGCM(key(password, salt)).encrypt(iv, inside, b"secret note")):
        for bit in range(8):
            colours[i * 8 + bit] = colours[i * 8 + bit] & 254 | byte >> bit & 1
    return png(Image.frombytes("RGB", picture.size, bytes(colours)))


def said(d, words, what):
    end = time.time() + 60 * SLOW
    while words not in (text := d.execute_script("return document.querySelector('#made').textContent")):
        assert time.time() < end, f"{what}: {text!r}"
        time.sleep(0.2)


def fill(d, name, value):
    d.execute_script("document.querySelector(`dialog [name=${arguments[0]}]`).value = arguments[1]", name, value)


def pick(d, name, *files):
    d.find_element("css selector", f"dialog [name={name}]").send_keys("\n".join(map(str, files)))


def hide(d, note, password, again=None):
    """Fill in the open panel, and press the button."""
    page(d, "window.made64 = ''; picosUI.download = (name, data) => { const r = new FileReader();"
            "r.onload = () => { window.made64 = name + ',' + r.result.split(',')[1]; }; r.readAsDataURL(new Blob([data])); }; 0")
    fill(d, "note", note)
    fill(d, "one", password)
    fill(d, "two", password if again is None else again)
    click(d, "#make")


def made(d):
    said(d, "Saved as", "nothing was made")
    name, _, data = wait_page(d, "window.eval('made64')", "no download").partition(",")
    return name, base64.b64decode(data)


def look(d, picture, password):
    pick(d, "picture", picture)
    fill(d, "password", password)
    click(d, "#open-it")


def check(name):
    with tempfile.TemporaryDirectory() as tmp, browser(name) as d:
        tmp = Path(tmp)

        def keep(file, data):
            (tmp / file).write_bytes(data)
            return tmp / file

        d.get((ROOT / "dist/picos.html").as_uri())
        wait_shell(d)
        cover, map_file = photo(640, 480), keep("map.bin", random.Random(1).randbytes(20000))

        # Hide a note and a file, from the panel that a dropped picture opens
        drop(d, "holiday.png", png(cover))
        wait_page(d, "document.querySelector('#hide-note')", "no way to hide a note")
        shot(d, "secret-picture-" + name)
        click(d, "#hide-note")
        wait_page(d, "document.querySelector('dialog [name=picture]')?.files.length", "the picture was forgotten")
        hide(d, "", PASSWORD)
        said(d, "Write a note", "an empty note")
        hide(d, NOTE, "short")
        said(d, "8 characters", "a short password")
        hide(d, NOTE, PASSWORD, "something else")
        said(d, "not the same", "two passwords")
        pick(d, "files", map_file)
        hide(d, NOTE, PASSWORD)
        as_name, first = made(d)
        shot(d, "secret-hide-" + name)
        assert as_name == "holiday.png", as_name

        # It is a plain picture that looks the same, and holds just that
        assert first.count(b"IDAT") == 1 and first[-12:-4] == b"\0\0\0\0IEND" and b"note" not in first
        result = Image.open(io.BytesIO(first))
        assert result.mode == "RGB" and result.size == cover.size, result
        most = max(high for _, high in ImageChops.difference(result, cover).getextrema())
        assert most == 1, f"colours changed by {most}"
        assert read(first, PASSWORD) == {"note.txt": NOTE.encode(), "files/map.bin": map_file.read_bytes()}
        try:
            read(first, PASSWORD + "s")
            raise AssertionError("any password opens it")
        except InvalidTag:
            pass

        # A long file in a small picture makes the picture larger, up to a limit
        long = keep("long.bin", random.Random(2).randbytes(1000000))
        d.execute_script("document.querySelector('dialog [name=files]').value = ''")
        pick(d, "picture", keep("small.png", png(photo(300, 200))))
        pick(d, "files", long)
        hide(d, "", PASSWORD)
        _, large = made(d)
        assert 1280 < Image.open(io.BytesIO(large)).width <= 4096 and read(large, PASSWORD)["files/long.bin"] == long.read_bytes()
        d.execute_script("document.querySelector('dialog [name=files]').value = ''")
        pick(d, "files", keep("huge.bin", bytes(9000000)))
        hide(d, "", PASSWORD)
        said(d, "too much for this picture", "a file that cannot fit")
        close_panel(d)

        # Open it, also after another program saved the same colours in its own way
        page(d, "picosPicture.panel(); 0")
        click(d, "#open-note")
        look(d, keep("first.png", first), PASSWORD + "s")
        said(d, "Nothing opens", "a wrong password")
        for file, data in ("first.png", first), ("again.png", png(result.convert("RGBA"), optimize=True)):
            look(d, keep(file, data), PASSWORD)
            wait_page(d, "document.querySelector('#secret pre')", f"{file} does not open")
            assert d.execute_script("return document.querySelector('#secret pre').textContent") == NOTE
            assert "map.bin (20,000 bytes)" in d.execute_script("return document.querySelector('#secret li').textContent")
        shot(d, "secret-open-" + name)
        click(d, "#keep-all")
        said(d, "They are in", "the files were not kept")

        # One that Python wrote, with names and a note that try to do harm
        evil = write(photo(200, 150), PASSWORD, [("note.txt", b"<script>window.evil=1</script>"), ("files/map.bin", b"another"),
                                                 ("files/../../etc/evil", b"1"), ("files/.profile", b"2"), ("files/a\nb", b"3")])
        look(d, keep("evil.png", evil), PASSWORD)
        wait_page(d, "document.querySelectorAll('#secret li').length === 4", "Python's picture does not open")
        click(d, "#keep-all")
        said(d, "They are in", "the files were not kept")
        assert page(d, "window.evil === undefined")

        # Pictures without a note, changed ones, and ones that lie about their size
        broken = bytearray(result.tobytes())
        broken[len(broken) // 2] ^= 1
        jpeg = io.BytesIO()
        result.save(jpeg, "JPEG", quality=95)
        lying = bytearray(first)
        lying[16:24] = struct.pack(">II", 4000, 4000)
        endless = bytearray(first)
        endless[16:24] = struct.pack(">II", 2 ** 32 - 1, 2 ** 32 - 1)
        for file, data, words in (("jpeg.jpg", jpeg.getvalue(), "not a PNG"), ("plain.png", png(cover), "Nothing opens"),
                                  ("dot.png", png(photo(3, 3)), "Nothing opens"), ("cut.png", first[:5000], "Nothing opens"),
                                  ("bit.png", png(Image.frombytes("RGB", result.size, bytes(broken))), "Nothing opens"),
                                  ("lying.png", bytes(lying), "Nothing opens"), ("endless.png", bytes(endless), "Nothing opens")):
            look(d, keep(file, data), PASSWORD)
            said(d, words, file)
            assert not d.find_elements("css selector", "#secret *"), f"{file}: something opened"
        close_panel(d)
        found = run(d, "cd /mnt/secret; ls -A | cat -v; cmp map.bin /mnt/map.bin; cat 'map 2.bin'; ls /etc/evil /mnt/etc")
        assert "map.bin\n" in found and "another" in found and "a_b\n" in found and "evil\n" in found and "\nprofile\n" in found, found
        assert found.count("No such file") == 3 and ".profile" not in found, found
        return f"PASS secret, {name}: hidden, looks the same, read by Python and back; wrong, changed and hostile ones did nothing"


if __name__ == "__main__":
    for_each_browser(check)

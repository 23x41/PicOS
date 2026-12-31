"""A game becomes a picture of a cartridge, and plays when that picture is dropped on PicOS.

Cartridges come from strangers, so damaged and hostile ones must do no harm.
"full" tests the Full edition's text adventures and Doom levels instead."""
import base64, hashlib, io, json, os, struct, sys, tempfile, time, zipfile
from pathlib import Path
from PIL import Image

from browser import ROOT, SLOW, ActionChains, Keys, browser, for_each_browser, page, press, run, type_line, wait_screen, wait_shell, wait_view
from test_a_page import DROP, click, close_panel, wait_page

FULL = "full" in sys.argv[1:]
DROP_AS = DROP.replace("arguments[0])", "arguments[0], { type: arguments[2] })")


def game():
    """A Game Boy game of our own: stripes, which change colour while a button is down."""
    code = bytes.fromhex("F3"                    # no interrupts
                         "F044 FE90 20FA"        # wait for the bottom line, then
                         "AF E040"               # screen off
                         "210080 0608"           # the first tile: 8 rows of
                         "3E33 22 3E0F 22 05 20F7"  # stripes in all four shades
                         "3EE4 E047 3E91 E040"   # colours, screen on
                         "3E10 E000 F000 E60F FE0F"  # over and over: read the buttons, and
                         "3EE4 2802 3E1B E047 18EC")  # take other colours while one is down
    rom = bytearray(32768)
    rom[0x100:0x104] = b"\x00\xC3\x50\x01"
    rom[0x134:0x13A] = b"STRIPE"
    rom[0x150:0x150 + len(code)] = code
    rom[0x14D] = -sum(b + 1 for b in rom[0x134:0x14D]) & 255
    return bytes(rom)


def by_hand(title, name, data, **more):
    """A cartridge that PicOS did not make itself"""
    out = io.BytesIO()
    Image.new("RGB", (64, 72), "navy").save(out, "PNG")
    with zipfile.ZipFile(out, "a", zipfile.ZIP_DEFLATED) as z:
        z.writestr("cartridge.json", json.dumps({"picos": 1, "title": title, "file": name, "sha256": hashlib.sha256(data).hexdigest(), **more}))
        z.writestr(name, data)
    return out.getvalue()


def notice(d, words):
    wait_page(d, f"[...document.querySelectorAll('.notice')].some(n => n.textContent.includes({words!r}))", f"no notice with {words!r}")
    page(d, "document.querySelectorAll('.notice').forEach(n => n.remove())")


def drop(d, name, data):
    d.execute_script(DROP_AS, name, list(data), "image/png" if name.endswith(".png") else "")


def shot(d, name):
    if os.environ.get("SHOTS"):
        d.save_screenshot(f"{os.environ['SHOTS']}/{name}.png")


def make(d, title, label=None):
    """Files, Cartridge, Make it: the bytes that would be downloaded"""
    page(d, "window.made64 = ''; picosUI.download = (name, data) => { const r = new FileReader();"
            "r.onload = () => { window.made64 = name + ',' + r.result.split(',')[1]; }; r.readAsDataURL(new Blob([data])); }; 0")
    click(d, "#b-files")
    wait_page(d, "document.querySelector('.to-cartridge')", "no Cartridge button")
    click(d, ".to-cartridge")
    wait_page(d, "document.querySelector('dialog canvas')", "no preview")
    d.execute_script("const t = document.querySelector('dialog [name=title]'); t.value = arguments[0]; t.dispatchEvent(new Event('input'));", title)
    if label:
        d.find_element("css selector", "dialog [name=label]").send_keys(str(label))
        time.sleep(1)
    shot(d, f"cartridge-make-{title}")
    click(d, "#make")
    end = time.time() + 30 * SLOW
    while not (made := page(d, "window.made64")):
        assert time.time() < end, d.execute_script("return document.querySelector('#made').textContent")
        time.sleep(0.2)
    close_panel(d)
    name, _, data = made.partition(",")
    return name, base64.b64decode(data)


def play(d, name, data, colours):
    drop(d, name, data)
    wait_page(d, "document.querySelector('#play-it')", "PicOS does not offer to play it")
    shot(d, "cartridge-ask-" + name)
    click(d, "#play-it")
    return wait_view(d, lambda v: v[0] and v[1] >= colours, name)


def regular(d, name, tmp):
    rom = game()
    d.get((ROOT / "dist/picos.html").as_uri())
    # A list with nothing in it says so, and goes back
    wait_screen(d, "PicOS menu")
    press(d, Keys.ENTER)
    lines = [line.strip() for line in wait_screen(d, "Game Boy").split("\n")]
    items = lines[lines.index("Penguin Floe"):]
    press(d, *[Keys.ARROW_DOWN] * items.index("Game Boy"), Keys.ENTER)
    wait_screen(d, "Nothing here yet")
    press(d, "q", "q")
    wait_shell(d)

    # Make one: it is a picture, and a ZIP with the game
    drop(d, "stripes.gb", rom)
    notice(d, "stripes.gb")
    cover = Path(tmp) / "label.png"
    Image.new("RGB", (400, 400), (250, 30, 30)).save(cover)
    as_name, made = make(d, "Stripes & Co", cover)
    assert as_name == "Stripes Co.png", as_name
    picture = Image.open(io.BytesIO(made)).convert("RGB")
    assert picture.size == (640, 720) and picture.getpixel((320, 300)) == (250, 30, 30), "the label is not on it"
    with zipfile.ZipFile(io.BytesIO(made)) as z:
        assert z.testzip() is None and z.read("Stripes Co.gb") == rom, z.namelist()

    # Drop it: it asks, plays, listens to keys, and gives the menu back
    type_line(d, "menu", "PicOS menu")
    before = play(d, as_name, made, 5)
    d.execute_script("document.activeElement?.blur()")
    ActionChains(d, duration=20).key_down("x").perform()
    wait_view(d, lambda v: v[2] != before[2], "the button does nothing")
    ActionChains(d, duration=20).key_up("x").perform()
    shot(d, "cartridge-plays-" + name)
    press(d, Keys.ESCAPE)
    wait_view(d, lambda v: not v[0], "back to text")
    wait_screen(d, "PicOS menu")
    press(d, "q")
    wait_screen(d, "~% ")
    assert "same" in run(d, "cmp /mnt/stripes.gb '/mnt/gameboy/Stripes Co.gb' && echo same")

    # The same one again is not kept twice. While another game is on, it only waits in the menu
    type_line(d, "arcade blocks")
    wait_view(d, lambda v: v[0], "blocks")
    drop(d, as_name, made)
    wait_page(d, "document.querySelector('#play-it')", "no question")
    click(d, "#play-it")
    notice(d, "Something else has the screen")
    kept = run(d, "ls /mnt/gameboy | cat")
    assert kept == "Stripes Co.gb\n", kept
    press(d, Keys.ESCAPE)
    if d.execute_script("return getComputedStyle(document.querySelector('#screen canvas')).display") != "none":
        press(d, Keys.ESCAPE)
    wait_view(d, lambda v: not v[0], "back to text")

    # Hostile ones: wrong contents, a title that is a command and HTML, a name with a path, a huge file
    drop(d, "bad.png", by_hand("Bad", "a.gb", rom, sha256="0" * 64))
    notice(d, "damaged")
    evil = "../../a'; touch /tmp/evil; '<img src=x onerror=\"window.evil=1\">"
    drop(d, "evil.png", by_hand(evil, "../../../etc/evil.gb", rom))
    wait_page(d, "document.querySelector('#keep-it')", "no question")
    assert d.execute_script("return document.querySelector('dialog h2').textContent") == evil[:60]
    click(d, "#play-it")
    wait_view(d, lambda v: v[0], "plays all the same")
    press(d, Keys.ESCAPE)
    wait_view(d, lambda v: not v[0], "back to text")
    assert page(d, "window.evil === undefined")
    out = run(d, "ls /tmp/evil /etc/evil.gb /mnt/etc 2>&1 | grep -vc 'No such file'; ls /mnt/gameboy | cat")
    assert out.split("\n")[0] == "0" and out.count(".gb") == 2, out
    drop(d, "huge.png", by_hand("Huge", "a.gb", bytes(100 << 20)))
    wait_page(d, "document.querySelector('#cover')", "a cartridge that is too large should count as a plain picture")
    close_panel(d)

    # What this edition cannot play, it says
    drop(d, "story.png", by_hand("A story", "story.z5", b"\5" * 2000))
    wait_page(d, "document.querySelector('dialog')?.textContent.includes('PicOS Full')", "no word about the Full edition")
    assert not d.find_elements("css selector", "#play-it")
    close_panel(d)
    return "made, asked, played and gave the screen back; damaged and hostile ones did nothing"


def levels():
    """Freedoom's second level as a file of its own, in place of the first"""
    wad = (ROOT / "guest/build/data/freedoom1.wad").read_bytes()
    count, at = struct.unpack_from("<ii", wad, 4)
    lumps = [struct.unpack_from("<ii8s", wad, at + i * 16) for i in range(count)]
    first = next(i for i, lump in enumerate(lumps) if lump[2].rstrip(b"\0") == b"E1M2")
    body, lines = b"", b""
    for i, (where, size, lump) in enumerate(lumps[first:first + 11]):
        lines += struct.pack("<ii8s", 12 + len(body), size, b"E1M1" if i == 0 else lump)
        body += wad[where:where + size]
    return struct.pack("<4sii", b"PWAD", 11, 12 + len(body)) + body + lines


def full(d, name, tmp):
    file = Path(tmp) / "picos.html"
    file.write_bytes((ROOT / "dist/picos-full.png").read_bytes())
    d.get(file.as_uri())
    wait_shell(d, 60)
    drop(d, "zork.png", by_hand("Zork", "zork1.z3", (ROOT / "guest/build/dl-games/zork1.z3").read_bytes()))
    wait_page(d, "document.querySelector('#play-it')", "no question")
    click(d, "#play-it")
    wait_screen(d, "West of House")
    type_line(d, "open mailbox", "leaflet")
    type_line(d, "quit")
    type_line(d, "y", "Hit any key")
    press(d, Keys.ENTER)
    wait_screen(d, "~% ")
    play(d, "levels.png", by_hand("More levels", "more.wad", levels()), 30)
    press(d, Keys.F10, "y")
    wait_view(d, lambda v: not v[0], "back to text")
    assert "yes" in run(d, "[ -f '/mnt/wads/More levels.wad' ] && echo yes")
    return "a text adventure and Doom levels play from cartridges"


def check(name):
    with tempfile.TemporaryDirectory() as tmp, browser(name) as d:
        return f"PASS cartridge{', full' if FULL else ''}, {name}: " + (full if FULL else regular)(d, name, tmp)


if __name__ == "__main__":
    sys.argv = [a for a in sys.argv if a != "full"]
    for_each_browser(check)

"""The game maker: a new game is written, played and packed, and becomes a cartridge that
someone else can play and take apart. Mistakes come back to the editor, and a game from a
stranger gets no files, no endless loops and no more than its share of memory."""
import io, sys, tarfile, time
from concurrent.futures import ThreadPoolExecutor

from browser import ROOT, SHIFTED, SLOW, ActionChains, Keys, browser, page, press, run, type_line, wait_screen, wait_shell, wait_view
from test_a_page import DROP, click, wait_page
from test_l_cartridge import by_hand, drop, make, notice, shot

SAID = "cat /tmp/maker-said"
WIDTH = "return document.querySelector('#screen canvas').width"
BOTTOM = """const c = document.querySelector('#screen canvas'), from = c.height * 0.8 | 0;
return c.getContext('2d').getImageData(0, from, c.width, c.height - from).data.join()"""


def keys(d, text, held=None):
    for k in text:
        shift = k in SHIFTED or k.isascii() and k.isupper()
        chain = ActionChains(d, duration=20)
        for h in [held] * bool(held) + [Keys.SHIFT] * shift:
            chain.key_down(h)
        chain.pause(0.1 if held else 0)  # paint and the tracker look at the keys 50 times a second
        chain.send_keys(SHIFTED.get(k, k.lower()))
        chain.pause(0.1 if held else 0)
        for h in [Keys.SHIFT] * shift + [held] * bool(held):
            chain.key_up(h)
        chain.perform()
    time.sleep(0.4)


def until(d, command, wanted, timeout=15):
    """Ask Linux until the answer has these words."""
    end = time.time() + timeout * SLOW
    while wanted not in (got := run(d, command)):
        assert time.time() < end, f"{command}: {got!r}, without {wanted!r}"
        time.sleep(0.3)
    return got


def width(d, wanted, what):
    """The editor's picture is 640 wide, and a game's 320."""
    end = time.time() + 20 * SLOW
    while not (wait_view(d, lambda v: v[0], what) and d.execute_script(WIDTH) == wanted):
        assert time.time() < end, what
        time.sleep(0.2)


def packed(code, **more):
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode="w", format=tarfile.USTAR_FORMAT) as tar:
        for name, data in {"game.lua": code.encode(), **more}.items():
            info = tarfile.TarInfo(name)
            info.size = len(data)
            tar.addfile(info, io.BytesIO(data))
    return out.getvalue()


def play_mistake(d, code, wanted):
    """Play a game in the way the editor does, and read what it reports. It must end by itself."""
    d.execute_script(DROP, "bad.picgame", list(packed(code)))
    notice(d, "bad.picgame")
    run(d, "rm -f /tmp/maker-said")
    type_line(d, "maker play /mnt/bad.picgame --to-editor")
    said = until(d, SAID + " 2>/dev/null", "\n", 30)
    assert wanted in said, f"{code!r}: {said!r}, without {wanted!r}"
    until(d, "pidof maker || echo gone", "gone")


def write(d, name):
    type_line(d, "maker")
    width(d, 640, "the list of games")
    shot(d, f"maker-list-{name}")
    press(d, Keys.ENTER)
    keys(d, "Bear 1")
    press(d, Keys.ENTER)
    folder = "'/mnt/gamemaker/Bear 1'"
    until(d, f"ls {folder}", "sprites.png")
    shot(d, f"maker-editor-{name}")

    # Write a small game from nothing. The editor indents, and moves "end" back
    keys(d, "a", held=Keys.CONTROL)
    press(d, Keys.DELETE)
    for line in "x = 1", "function draw()", "clear(red)", 'if key("right") then', "x = x + 9", "end", "sprite(8, x, 90)", "print(\"at\", x > 1)", "end":
        keys(d, line)
        press(d, Keys.ENTER)
    keys(d, "s", held=Keys.CONTROL)
    text = until(d, f"cat {folder}/game.lua", "print")
    assert text == ('x = 1\nfunction draw()\n  clear(red)\n  if key("right") then\n    x = x + 9\n  end\n'
                    '  sprite(8, x, 90)\n  print("at", x > 1)\nend\n'), text
    shot(d, f"maker-written-{name}")

    # Undo, copy and paste, find
    keys(d, "zzz")
    keys(d, "z", held=Keys.CONTROL)
    keys(d, "f", held=Keys.CONTROL)
    keys(d, "red")
    press(d, Keys.ENTER)
    keys(d, "blue")
    keys(d, "s", held=Keys.CONTROL)
    assert until(d, f"cat {folder}/game.lua", "blue") == text.replace("red", "blue")

    # Play it: the bear moves, and what it printed comes back
    press(d, Keys.F5)
    width(d, 320, "the game")
    before = wait_view(d, lambda v: v[1] >= 4, "a bear")
    press(d, Keys.ARROW_RIGHT, hold=0.4)
    wait_view(d, lambda v: v[2] != before[2], "the bear stays")
    shot(d, f"maker-plays-{name}")
    press(d, Keys.ESCAPE)
    width(d, 640, "the editor again")
    assert run(d, SAID) == "Pat  true\n", run(d, SAID)

    # A mistake: the editor shows it, and the cursor waits on that line
    keys(d, "f", held=Keys.CONTROL)
    press(d, *[Keys.BACKSPACE] * 3)
    keys(d, "sprite")
    press(d, Keys.ENTER)
    keys(d, "spritt")
    press(d, Keys.HOME, Keys.HOME, Keys.F5)
    until(d, SAID, "Egame.lua:7: attempt to call a nil value (global 'spritt')")
    width(d, 640, "the editor after a mistake")
    shot(d, f"maker-mistake-{name}")
    keys(d, "--")
    keys(d, "s", held=Keys.CONTROL)
    until(d, f"sed -n 7p {folder}/game.lua", "  --spritt(8, x, 90)")

    # Sprites and a song: paint and the tracker open the game's own, and come back
    before = run(d, f"md5sum {folder}/sprites.png")
    press(d, Keys.F3)
    width(d, 320, "paint")
    shot(d, f"maker-paint-{name}")
    press(d, "b", Keys.SPACE)
    keys(d, "s", held=Keys.CONTROL)
    end = time.time() + 15 * SLOW
    while run(d, f"md5sum {folder}/sprites.png") == before:
        assert time.time() < end, "paint did not keep the sprites"
    press(d, Keys.ESCAPE)
    width(d, 640, "the editor after paint")
    press(d, Keys.F4)
    width(d, 320, "the tracker")
    press(d, "q")
    keys(d, "s", held=Keys.CONTROL)
    until(d, f"ls {folder}", "song.mod")
    press(d, Keys.ESCAPE)
    width(d, 640, "the editor after the tracker")
    press(d, Keys.F1)
    shot(d, f"maker-guide-{name}")
    press(d, Keys.ESCAPE, Keys.F7)
    until(d, "ls /mnt/gamemaker", "Bear 1.picgame")
    assert run(d, "tar tf '/mnt/gamemaker/Bear 1.picgame'") == "game.lua\nsprites.png\nsong.mod\n"
    press(d, Keys.ESCAPE, Keys.ESCAPE)
    wait_view(d, lambda v: not v[0], "the maker ends")


    # It becomes a cartridge, and plays when that is dropped on the page
    as_name, cartridge = make(d, "Bear 1")
    run(d, "rm -r /mnt/gamemaker")
    drop(d, as_name, cartridge)
    wait_page(d, "document.querySelector('#play-it')", "PicOS does not ask")
    click(d, "#play-it")
    width(d, 320, "the cartridge")
    press(d, Keys.ESCAPE)
    wait_view(d, lambda v: not v[0], "the cartridge ends")
    run(d, "cp '/mnt/gamemaker/Bear 1.picgame' /mnt/bear.picgame")
    type_line(d, "maker /mnt/bear.picgame")
    until(d, "ls /mnt/gamemaker/bear", "song.mod")
    press(d, Keys.ESCAPE, Keys.ESCAPE)
    wait_view(d, lambda v: not v[0], "the maker ends")
    assert run(d, "ls /tmp | grep -c maker\\\\.") == "0\n", "a game stays in /tmp"

    return "written, played, painted, packed, sent as a cartridge, and taken apart"


def play(d, name):
    # The examples play, with music
    for game, press_this in (("Fish rain", Keys.ARROW_LEFT), ("Ice climb", Keys.ARROW_RIGHT), ("Snowball fight", Keys.ARROW_UP)):
        loud = page(d, "loud")
        run(d, f"cp '/usr/share/gamemaker/{game}.picgame' /tmp/g.picgame")
        type_line(d, "maker play /tmp/g.picgame")
        before = wait_view(d, lambda v: v[0] and v[1] >= 5, game), d.execute_script(BOTTOM)
        press(d, press_this, hold=0.4)
        if game == "Snowball fight":
            wait_view(d, lambda v: v[2] != before[0][2], game + " moves")
        else:
            assert d.execute_script(BOTTOM) != before[1], game + ": the penguin stays where it is"
        press(d, Keys.SPACE)
        shot(d, f"maker-{game}-{name}")
        time.sleep(2)
        assert page(d, "loud") > loud + 500, game + " is silent"
        press(d, Keys.ESCAPE)
        wait_view(d, lambda v: not v[0], game + " ends")

    # What a stranger's game may not do
    for code, wanted in (
            ("x = 1\nwhile true do end", "Egame.lua:2: this goes on and on"),
            ("function draw() while true do pcall(function() while true do end end) end end", "this goes on and on"),
            ("local s = 'x'\nwhile true do s = s .. s end", "no memory left"),
            ("print(io, os, debug, package, require, load, dofile, loadfile) stop()", "Pnil  nil  nil  nil  nil  nil  nil  nil"),
            ("print(pcall(string.dump, print), sprite) stop()", "P"),
            ("sprite(1, 2, 3)", "there are no sprites"),
            ("x = = 2", "Egame.lua:1:"),
            ("key('spce')", 'no key called "spce"'),
            ("for i = 1, 30 do colour(i, 0, 0) end", "a game can mix 20 colours"),
            ("error({})", "Etable"),
            ("n = 0/0 box(n, n, n, n, red) circle(1e300, -1e300, 9999, red) line(-1/0, n, 1/0, 5, red) write(n, 1e9, n, red)"
             " dot(n, n, red) small('x', -3, 198, red) big('x', 1e9, red) print('fine') stop()", "Pfine"),
            ("\x1bLua", "attempt to load a binary chunk")):
        play_mistake(d, code, wanted)
    evil = tarfile_with_paths()
    d.execute_script(DROP, "evil.picgame", list(evil))
    notice(d, "evil.picgame")
    type_line(d, "clear; maker play /mnt/evil.picgame; echo over", "there is no game in")
    assert run(d, "ls /tmp/evil /etc/evil 2>&1 | grep -c 'No such'") == "2\n"

    # Without the editor, the game itself says what is wrong
    drop(d, "broken.png", by_hand("Broken", "b.picgame", packed("x = nil + 1")))
    wait_page(d, "document.querySelector('#play-it')", "PicOS does not ask")
    click(d, "#play-it")
    width(d, 320, "the mistake on the screen")
    shot(d, f"maker-broken-{name}")
    press(d, Keys.ENTER)
    wait_view(d, lambda v: not v[0], "the broken game ends")
    return "the examples play with sound, and bad games did no harm"


def tarfile_with_paths():
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode="w", format=tarfile.USTAR_FORMAT) as tar:
        for name in "../evil", "/etc/evil", "../../etc/evil", "game.lua/../../evil":
            info = tarfile.TarInfo(name)
            info.size = 4
            tar.addfile(info, io.BytesIO(b"evil"))
    return out.getvalue()


def check(name, part):
    with browser(name) as d:
        d.get((ROOT / "dist/picos.html").as_uri())
        wait_shell(d, 60)
        page(d, "window.loud = 0; emulator.add_listener('dac-send-data', x => { for (const v of x[0]) if (Math.abs(v) > 0.01) loud++; }); 0")
        try:
            return f"PASS maker, {name}: {part(d, name)}"
        except Exception:
            shot(d, f"maker-failed-{part.__name__}-{name}")
            raise


# test_o_maker.py [chromium] [firefox] [write] [play]: all of them when none is named
if __name__ == "__main__":
    parts = [p for p in (write, play) if p.__name__ in sys.argv[1:]] or [write, play]
    names = [n for n in ("chromium", "firefox") if n in sys.argv[1:]] or ["chromium", "firefox"]
    with ThreadPoolExecutor(4) as pool:
        jobs = [pool.submit(check, n, p) for p in parts for n in names]
    for job in jobs:
        print(f"FAIL {job.exception()!r}"[:3000] if job.exception() else job.result())
    sys.exit(any(job.exception() for job in jobs))

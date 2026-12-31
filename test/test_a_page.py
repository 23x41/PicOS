"""The controls around the screen: menu, settings, files in and out, packs, touch buttons,
mouse, freezing."""
import io, tarfile, time

from browser import ActionChains, Keys, ROOT, SLOW, browser, for_each_browser, page, press, run, server, type_line, wait_screen, wait_shell, wait_view

DROP = """const t = new DataTransfer();
t.items.add(new File([new Uint8Array(arguments[1])], arguments[0]));
dispatchEvent(new DragEvent("drop", { dataTransfer: t, bubbles: true, cancelable: true }));"""


def click(d, name):
    d.execute_script(f"document.querySelector({name!r}).click()")


def wait_page(d, script, what, timeout=30):
    end = time.time() + timeout * SLOW
    while not (value := d.execute_script("return " + script)):
        assert time.time() < end, what
        time.sleep(0.2)
    return value


def close_panel(d):
    """Linux gets the keyboard back once the panel is really gone."""
    click(d, "dialog .done")
    wait_page(d, "!document.querySelector('dialog')", "the panel stays")


def choose(d, name, value):
    d.execute_script("const s = document.querySelector(`dialog [name=${arguments[0]}]`); s.value = arguments[1];"
                     "s.dispatchEvent(new Event('input')); s.dispatchEvent(new Event('change'));", name, value)


def pack():
    """An add-on pack holding one program."""
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode="w:gz") as tar:
        info = tarfile.TarInfo("usr/bin/hello")
        program = b"#!/bin/sh\necho hello from a pack\n"
        info.size, info.mode = len(program), 0o755
        tar.addfile(info, io.BytesIO(program))
    return list(out.getvalue())


def touch(d, label):
    button = next(b for b in d.find_elements("css selector", "#touch button") if b.text == label)
    ActionChains(d, duration=20).click_and_hold(button).pause(0.1).release().perform()
    time.sleep(0.3)


# How much of the 3D view differs from the last time this ran, from 0 to 1. Lights flicker, so never quite 0.
CHANGED = """const c = document.querySelector('#screen canvas');
const now = new Uint32Array(c.getContext('2d').getImageData(0, 0, c.width, c.height * 0.8 | 0).data.buffer), old = document.oldView;
document.oldView = now;
return old ? now.reduce((n, x, i) => n + (x !== old[i]), 0) / now.length : 1;"""


def turn(d):
    """Doom turns when the mouse moves, and the browser hands it over on a click."""
    type_line(d, "doom -warp 1 1 -nomonsters")
    wait_view(d, lambda v: v[0] and v[1] > 30, "level 1")
    time.sleep(2)
    canvas = d.find_element("css selector", "#screen canvas")
    ActionChains(d, duration=20).move_to_element(canvas).click().perform()
    time.sleep(1)
    d.execute_script(CHANGED)
    time.sleep(0.5)
    still = d.execute_script(CHANGED)
    ActionChains(d, duration=100).move_by_offset(60, 0).perform()
    time.sleep(0.5)
    turned = d.execute_script(CHANGED)
    assert still < 0.3 and turned > still + 0.3, f"the mouse does not turn Doom: {still:.2f} still, {turned:.2f} moved"
    press(d, Keys.F10, "y")
    wait_view(d, lambda v: not v[0], "back to text")
    d.execute_script("document.exitPointerLock()")


def check(name):
    with server(ROOT / "dist") as url, browser(name) as d:
        d.get(url + "/picos.html")
        # The menu moves with the arrows, opens a page and comes back
        lines = wait_screen(d, "q opens the shell").split("\n")
        for item in ("Games", "Make", "Programs", "Shell"):
            assert any(line.startswith("    " + item) for line in lines), "the menu is not lined up:\n" + "\n".join(lines)
        press(d, Keys.ARROW_DOWN, Keys.ARROW_DOWN, Keys.ENTER)
        wait_screen(d, "Lua")
        press(d, "q")
        wait_shell(d)

        # Settings apply, and keys typed in a panel stay out of Linux
        click(d, "#b-settings")
        choose(d, "volume", "40")
        choose(d, "look", "amber")
        ActionChains(d, duration=20).send_keys("zzzz").perform()
        choose(d, "memory", "128")
        assert page(d, "picosVolume.level + document.documentElement.dataset.look") == "0.4amber"
        close_panel(d)
        assert "zzzz" not in type_line(d, "expr 1000 - 1", "999"), "keys leaked out of the panel"

        # A dropped file reaches Linux, and Linux's files come back out
        d.execute_script(DROP, "note.txt", list(b"from outside\n"))
        wait_page(d, "document.querySelector('.notice')?.textContent.includes('note.txt')", "no notice")
        type_line(d, "cat /mnt/note.txt", "from outside")
        run(d, "mkdir /mnt/a; cp /bin/busybox /mnt/a/bb")
        page(d, """void (async () => {
                const all = await picosStore.list(), back = picosUntar(picosTar([...all.values()].filter(f => !f.dir)));
                return back.length + ":" + back.every(f => { const o = all.get(f.path); return o.data.length === f.data.length && o.data.every((x, i) => x === f.data[i]); });
            })().then(r => window.same = r, e => window.same = String(e))""")
        same = wait_page(d, "window.eval('window.same')", "export did not finish")
        assert same == "2:true", same

        # A pack installs, and is there again after a restart (below)
        d.execute_script(DROP, "hello.picpack", pack())
        wait_page(d, "document.querySelector('.notice')?.textContent.includes('hello.picpack')", "no notice for the pack")
        assert "Installed hello.picpack" in run(d, "packs")
        assert run(d, "hello") == "hello from a pack\n"

        # Touch buttons work the menu
        click(d, "#b-settings")
        choose(d, "touch", "on")
        close_panel(d)
        page(d, "picosNotice('A notice must not cover the buttons')")
        assert d.execute_script("""return [...document.querySelectorAll('#touch button')].every(b => {
            const r = b.getBoundingClientRect(); return document.elementFromPoint(r.x + r.width / 2, r.y + r.height / 2) === b; })"""), \
            "something covers the touch buttons"
        d.set_window_size(500, 800)
        assert d.execute_script("const r = document.querySelector('#bar').getBoundingClientRect(); return r.left >= 0 && r.right <= innerWidth"), \
            "the buttons do not fit a narrow screen"
        d.set_window_size(1280, 900)
        type_line(d, "menu", "PicOS menu")
        touch(d, "\u2193")
        touch(d, "\u2193")
        touch(d, "Enter")
        wait_screen(d, "Lua")
        touch(d, "\u2190")
        press(d, "q")
        wait_screen(d, "~% ")
        turn(d)

        # Restart with 128 MB, freeze with a value only memory holds, change a file, continue
        page(d, "void picosUI.restart()")
        time.sleep(1)
        wait_shell(d)
        assert run(d, "hello") == "hello from a pack\n", "the pack did not come back"
        run(d, "x=only-in-memory")
        page(d, "void picosUI.freeze().then(() => window.froze = 'ok', e => window.froze = String(e))")
        froze = wait_page(d, "window.eval('window.froze')", "did not freeze", 60)
        assert froze == "ok", froze
        d.execute_script(DROP, "note.txt", list(b"changed later\n"))
        time.sleep(1.5)
        d.refresh()
        wait_page(d, "document.querySelector('#continue')", "no offer to continue")
        started = time.time()
        click(d, "#continue")
        wait_page(d, "window.emulator?.is_running()", "did not continue")
        took = time.time() - started
        time.sleep(0.5)
        assert run(d, "echo $x") == "only-in-memory\n"
        assert run(d, "cat /mnt/note.txt") == "changed later\n"
        return f"PASS page, {name}: menu, settings, files both ways, packs, touch, mouse, continued a frozen machine in {took:.1f}s"


if __name__ == "__main__":
    for_each_browser(check)

"""The controls around the screen: menu, settings, files in and out, freezing."""
import time

from browser import ActionChains, Keys, ROOT, SLOW, browser, for_each_browser, page, press, run, server, type_line, wait_screen, wait_shell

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


def choose(d, name, value):
    d.execute_script("const s = document.querySelector(`dialog [name=${arguments[0]}]`); s.value = arguments[1];"
                     "s.dispatchEvent(new Event('input')); s.dispatchEvent(new Event('change'));", name, value)


def check(name):
    with server(ROOT / "dist") as url, browser(name) as d:
        d.get(url + "/picos.html")
        # The menu moves with the arrows, opens a page and comes back
        wait_screen(d, "PicOS menu")
        press(d, Keys.ARROW_DOWN, Keys.ENTER)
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
        click(d, "dialog .done")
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

        # Restart with 128 MB, freeze with a value only memory holds, change a file, continue
        page(d, "void picosUI.restart()")
        time.sleep(1)
        wait_shell(d)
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
        return f"PASS page, {name}: menu, settings, files both ways, continued a frozen machine in {took:.1f}s"


for_each_browser(check)

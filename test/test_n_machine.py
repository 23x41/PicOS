"""A running machine leaves as a picture, and goes on in someone else's PicOS, in the other browser.

There it must be exactly as it was, and must not touch that person's own files. "full" sends
a machine from the Full edition to the regular one."""
import base64, io, json, os, sys, tempfile, time, zipfile
from pathlib import Path
from PIL import Image

from browser import ROOT, SLOW, Keys, browser, for_each_browser, page, press, run, type_line, wait_screen, wait_shell, wait_view
from test_a_page import DROP, click, close_panel, wait_page
from test_l_cartridge import notice, shot

FULL = "full" in sys.argv[1:]
OTHER = {"chromium": "firefox", "firefox": "chromium"}


def drop_file(d, path):
    """Drop a file that is too large to pass through WebDriver as numbers."""
    d.execute_script("const i = document.createElement('input'); i.type = 'file'; i.id = 'dropper'; document.body.append(i);")
    d.find_element("css selector", "#dropper").send_keys(str(path))
    d.execute_script("""const i = document.querySelector('#dropper'), t = new DataTransfer();
        t.items.add(i.files[0]); i.remove();
        dispatchEvent(new DragEvent('drop', { dataTransfer: t, bubbles: true, cancelable: true }));""")


def send(d):
    """Send, Make it: the picture's bytes, fetched in pieces"""
    page(d, "window.made = null; picosUI.download = (name, data) => { const r = new FileReader();"
            "r.onload = () => { window.made = r.result.slice(r.result.indexOf(',') + 1); }; r.readAsDataURL(new Blob([data])); }; 0")
    click(d, "#b-send")
    wait_page(d, "document.querySelector('#make')", "no panel")
    click(d, "#make")
    end = time.time() + 90 * SLOW
    while not (size := page(d, "window.made?.length")):
        assert time.time() < end, d.execute_script("return document.querySelector('#made').textContent")
        time.sleep(0.3)
    step = 8 << 20
    raw = base64.b64decode("".join(page(d, f"made.slice({at}, {at + step})") for at in range(0, size, step)))
    close_panel(d)
    return raw


def visit(d, path):
    drop_file(d, path)
    wait_page(d, "document.querySelector('#visit')", "PicOS does not ask", 60)
    click(d, "#visit")
    wait_page(d, "document.querySelector('#b-home') && window.emulator?.is_running()", "the machine did not start", 60)
    time.sleep(0.5)


def change(raw, about=None, damage=False):
    """The same picture with other claims, or with a wrong byte in the machine"""
    out = io.BytesIO()
    Image.open(io.BytesIO(raw)).save(out, "PNG")
    with zipfile.ZipFile(io.BytesIO(raw)) as old, zipfile.ZipFile(out, "a") as new:
        state = bytearray(old.read("state.gz"))
        if damage:
            state[len(state) // 2] ^= 255
        new.writestr("machine.json", json.dumps({**json.loads(old.read("machine.json")), **(about or {})}))
        new.writestr("state.gz", bytes(state))
    return out.getvalue()


def check(name):
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)

        def keep(file, data):
            (tmp / file).write_bytes(data)
            return tmp / file

        own = (ROOT / "dist/picos.html").as_uri()
        start = keep("full.html", (ROOT / "dist/picos-full.png").read_bytes()).as_uri() if FULL else own
        with browser(name) as d:
            # Change the memory without a restart: a frozen machine must still be offered, and go on
            d.get(start)
            wait_shell(d, 60)
            run(d, "x=first")
            page(d, "picosSettings.set('memory', 1024); void picosUI.freeze().then(() => window.froze = 'ok', e => window.froze = String(e))")
            assert (froze := wait_page(d, "window.eval('window.froze')", "did not freeze", 60)) == "ok", froze
            d.refresh()
            wait_page(d, "document.querySelector('#continue')", "no offer after a change of memory")
            click(d, "#continue")
            wait_page(d, "window.emulator?.is_running()", "did not continue")
            time.sleep(0.5)
            assert run(d, "echo $x") == "first\n"

            # Send one that has something in memory, in /mnt and on the screen
            d.execute_script(DROP, "diary.txt", list(b"dear diary\n"))
            notice(d, "diary.txt")
            run(d, "x=only-in-memory; echo hi > /tmp/there")
            type_line(d, "cat /tmp/there", "\nhi ")  # not the one in "this browser"
            raw = send(d)
            assert run(d, "echo $x") == "only-in-memory\n", "sending broke the machine"
        about = json.loads(zipfile.ZipFile(io.BytesIO(raw)).read("machine.json"))
        picture = Image.open(io.BytesIO(raw)).convert("RGB")
        assert picture.size == (720, 620) and about["memory"] == (512 if FULL else 256), (picture.size, about)
        assert len(set(picture.crop((40, 42, 680, 522)).get_flattened_data())) > 20, "the screen is not on it"
        assert zipfile.ZipFile(io.BytesIO(raw)).testzip() is None
        if os.environ.get("SHOTS"):
            keep_in = Path(os.environ["SHOTS"]) / f"machine-{name}{'-full' if FULL else ''}.png"
            picture.save(keep_in)

        with browser(OTHER[name]) as d:
            d.get(own)
            wait_shell(d)
            d.execute_script(DROP, "mine.txt", list(b"my own\n"))
            notice(d, "mine.txt")
            time.sleep(1)

            # Ones that cannot go on: said so, and nothing happens
            for file, bad, words in (("old.png", change(raw, {"fits": "1 a b"}), "another version"),
                                     ("huge.png", change(raw, {"memory": 1 << 20}), "is damaged"),
                                     ("odd.png", change(raw, {"fits": None}), "is damaged")):
                drop_file(d, keep(file, bad))
                notice(d, words)
            drop_file(d, keep("broken.png", change(raw, damage=True)))
            wait_page(d, "document.querySelector('#visit')", "PicOS does not ask", 60)
            shot(d, f"machine-ask-{name}")
            click(d, "#visit")
            wait_page(d, "[...document.querySelectorAll('.notice')].some(n => n.textContent.includes('That frozen machine is damaged'))", "no word about damage", 60)
            wait_shell(d)
            assert "mine.txt" in run(d, "ls /mnt")

            # The real one goes on where it was, without this person's files or network
            page(d, "picosSettings.set('network', 'web')")
            visit(d, keep("machine.png", raw))
            assert "\nhi " in wait_screen(d, "cat /tmp/there")
            shot(d, f"machine-visits-{name}")
            assert run(d, "echo $x; cat /mnt/diary.txt; ls /mnt | cat") == "only-in-memory\ndear diary\ndiary.txt\n"
            assert page(d, "emulator.network_adapter === undefined || emulator.network_adapter === null"), "it has a network"
            assert not d.find_elements("css selector", "#b-freeze")
            type_line(d, "arcade blocks")
            wait_view(d, lambda v: v[0], "blocks")
            press(d, Keys.ESCAPE)
            if d.execute_script("return getComputedStyle(document.querySelector('#screen canvas')).display") != "none":
                press(d, Keys.ESCAPE)
            wait_view(d, lambda v: not v[0], "back to text")

            # Nothing it does is kept, not even on purpose
            run(d, "echo x > /mnt/visitor.txt; rm /mnt/diary.txt; sleep 1")
            click(d, "#b-files")
            wait_page(d, "document.querySelector('dialog li')?.textContent.includes('visitor.txt')", "its files are not shown")
            assert not d.find_elements("css selector", "#b-lock")
            close_panel(d)
            for risky in "picosUI.freeze()", "picosLock.change('a password')", "picosLock.change(null)":
                page(d, f"window.said = ''; void {risky}.then(() => window.said = 'done', e => window.said = String(e))")
                answer = wait_page(d, "window.eval('window.said')", risky, 60)
                assert "visitor" in answer, f"{risky}: {answer}"

            # It can be sent on, and then this person's own PicOS is back as it was
            again = send(d)
            click(d, "#b-home")
            time.sleep(1)
            wait_shell(d)
            assert not d.find_elements("css selector", "#b-home, #continue")
            assert run(d, "ls /mnt | cat; cat /mnt/mine.txt") == "mine.txt\nmy own\n"
            visit(d, keep("again.png", again))
            assert run(d, "echo $x; ls /mnt | cat") == "only-in-memory\nvisitor.txt\n"
            d.refresh()
            wait_shell(d)
            assert run(d, "ls /mnt | cat") == "mine.txt\n"
    return (f"PASS machine{', full' if FULL else ''}, {name}: {len(raw) / 1e6:.0f} MB, went on in {OTHER[name]} as it was, "
            "kept apart from the files there, and left nothing behind")


if __name__ == "__main__":
    sys.argv = [a for a in sys.argv if a != "full"]
    for_each_browser(check)

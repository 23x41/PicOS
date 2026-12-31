"""The desktop: windows, Start menu, terminal, files, writing, a game on the whole screen, and back.
Uses the mouse and the keyboard like a person, and checks the results from inside Linux.

test_h_desktop.py [chromium|firefox] [terminal|write|files|rest]: all of them at once by default."""
import os, sys, time
from concurrent.futures import ThreadPoolExecutor
from selenium.webdriver.common.action_chains import ActionChains
from selenium.webdriver.common.keys import Keys

from browser import ROOT, SLOW, browser, page, press, run, server, type_line, wait_screen, wait_shell, wait_view

BAR = 466  # the middle of the taskbar
# WebDriver types these without pressing Shift, and then Linux sees another key.
SHIFTED = dict(zip('~!@#$%^&*()_+{}|:"<>?', "`1234567890-=[]\\;',./"))


class Desk:
    def __init__(self, d, name):
        self.d, self.name = d, name

    def shot(self, what):
        if os.environ.get("SHOTS"):
            self.d.save_screenshot(f"{os.environ['SHOTS']}/desktop-{self.name}-{what}.png")

    def move(self, x, y):
        """The mouse only tells how far it moved, so start from the corner."""
        self.by(-700, -500)
        self.by(x, y)

    def by(self, x, y):
        while x or y:
            dx, dy = max(-100, min(100, x)), max(-100, min(100, y))
            page(self.d, f"emulator.bus.send('mouse-delta', [{dx}, {-dy}])")
            x, y = x - dx, y - dy
            time.sleep(0.03)  # the emulated mouse only keeps eight movements waiting
        time.sleep(0.15)

    def button(self, down):
        page(self.d, f"emulator.bus.send('mouse-click', [{str(down).lower()}, false, false])")
        time.sleep(0.1)

    def click(self, x, y, times=1):
        self.move(x, y)
        # All at once: with a pause of 0.45 seconds between them, two clicks are no double click
        page(self.d, "for (let i = 0; i < %d; i++) for (const down of [true, false]) "
                     "emulator.bus.send('mouse-click', [down, false, false])" % times)
        time.sleep(0.4)

    def drag(self, x, y, dx, dy):
        self.move(x, y)
        self.button(True)
        self.by(dx, dy)
        self.button(False)
        time.sleep(0.3)

    def keys(self, *keys, held=None):
        for k in [k for text in keys for k in text]:
            shift = k in SHIFTED or k.isascii() and k.isupper()
            chain = ActionChains(self.d, duration=20)
            if held:
                chain.key_down(held)
            if shift:
                chain.key_down(Keys.SHIFT)
            chain.send_keys(SHIFTED.get(k, k.lower()))
            if shift:
                chain.key_up(Keys.SHIFT)
            if held:
                chain.key_up(held)
            chain.perform()
        time.sleep(0.4)

    def linux(self, command, wanted, timeout=8):
        """Ask Linux until the answer is there."""
        end = time.time() + timeout * SLOW
        while (got := run(self.d, command).strip()) != wanted:
            assert time.time() < end, f"{command}: {got!r}, not {wanted!r}"
            time.sleep(0.3)


def terminal(d, desk):
    # A terminal from its icon: a real one, 80 by 25, that keeps programs' output apart
    desk.click(42, 150, times=2)
    time.sleep(1)
    desk.keys("stty size > /tmp/size; tty > /tmp/tty", Keys.ENTER)
    desk.linux("cat /tmp/size", "25 80")
    assert "/dev/pts/" in run(d, "cat /tmp/tty")
    # Doom cannot draw in a window, and says where to find it
    desk.keys("doom 2> /tmp/why", Keys.ENTER)
    desk.linux("grep -c 'Start menu' /tmp/why", "1")
    # Filling the screen makes the letters larger; pulling the corner makes the window smaller
    desk.keys(Keys.F10, held=Keys.ALT)
    desk.keys("stty size > /tmp/size", Keys.ENTER)
    desk.linux("cat /tmp/size", "26 80")
    desk.shot("filled")
    desk.keys(Keys.F10, held=Keys.ALT)
    desk.drag(96 + 486, 14 + 275, -120, -50)
    desk.keys("stty size > /tmp/size", Keys.ENTER)
    desk.linux("cat /tmp/size", "20 60")
    # vi works there: arrows, Esc, and the cursor in the right place
    desk.keys("vi /tmp/vi.txt", Keys.ENTER)
    desk.keys("ione", Keys.ENTER, "two", Keys.ESCAPE)
    desk.shot("vi")
    desk.keys("0")
    time.sleep(SLOW)  # with the next key already waiting, BusyBox's vi goes up to the column it was in before
    desk.keys(Keys.ARROW_UP, "xZZ")
    desk.linux("cat /tmp/vi.txt | tr '\\n' ' '", "ne two")
    # Move the window by its title, then close it with the button that moved along
    desk.drag(200, 25, 60, 40)
    desk.click(96 + 60 + 370 - 12, 14 + 40 + 11)
    desk.linux("ps | grep -c '[0-9] -sh'", "0")


def write(d, desk):
    # Write a page, and save it under a name
    desk.click(42, 90, times=2)
    desk.keys("hello from the penguin", Keys.ENTER, "second line")
    desk.keys("a", held=Keys.CONTROL)
    desk.keys("c", held=Keys.CONTROL)
    desk.keys(Keys.END)
    desk.keys(Keys.ENTER)
    desk.keys("v", held=Keys.CONTROL)
    desk.keys("z", held=Keys.CONTROL)
    desk.keys("third")
    desk.shot("write")
    desk.keys("s", held=Keys.CONTROL)
    desk.keys(*[Keys.BACKSPACE] * 8, "note.txt", Keys.ENTER)
    desk.linux("cat /mnt/note.txt | tr '\\n' '|'", "hello from the penguin|second line|third")
    # Closing with changes asks first; Esc goes back, and the page is still there
    desk.keys("!")
    desk.keys("q", held=Keys.ALT)
    desk.shot("question")
    desk.keys(Keys.ESCAPE)
    desk.keys("s", held=Keys.CONTROL)
    desk.linux("tail -c 6 /mnt/note.txt", "third!")
    desk.keys("q", held=Keys.ALT)


def files(d, desk):
    # Files: a letter that needs two bytes, a file only to be read, rename, copy, delete
    run(d, "mkdir -p /mnt/box; printf 'caf\\303\\251\\r\\n' > /mnt/box/a.txt; printf '\\344\\275\\240' > /mnt/box/b.txt; chmod 755 /mnt/box/a.txt; echo '=1+1' > /mnt/box/c.csv")
    desk.click(42, 28, times=2)
    desk.keys("b", Keys.ENTER)
    time.sleep(0.5)
    desk.shot("files")
    desk.keys(Keys.ENTER)
    time.sleep(0.5)
    desk.keys(Keys.END, "x", held=None)
    desk.keys("s", held=Keys.CONTROL)
    desk.linux("cat /mnt/box/a.txt | hexdump -C | head -1 | cut -c11-34", "63 61 66 c3 a9 78 0d 0a")
    assert run(d, "ls -l /mnt/box/a.txt").startswith("-rwxr-xr-x"), "saving lost the file's mode"
    desk.keys("q", held=Keys.ALT)
    desk.keys("b", Keys.ENTER)
    time.sleep(0.5)
    desk.keys("zz")
    desk.keys("s", held=Keys.CONTROL)
    desk.shot("only-read")
    desk.keys(Keys.ENTER)
    desk.keys("q", held=Keys.ALT)
    assert run(d, "hexdump -C /mnt/box/b.txt | head -1 | cut -c11-18").strip() == "e4 bd a0", "a file Write cannot show was changed"
    desk.keys("a", Keys.F2)
    desk.keys(*[Keys.BACKSPACE] * 5, "it's.txt", Keys.ENTER)
    desk.linux("ls /mnt/box | tr '\\n' ' '", "b.txt c.csv it's.txt")
    desk.keys("c", held=Keys.CONTROL)
    desk.keys("v", held=Keys.CONTROL)
    desk.linux("ls /mnt/box | tr '\\n' '|'", "b.txt|c.csv|it's 2.txt|it's.txt|")
    # While it asks, the file above goes away: the right one must still be deleted
    desk.keys(Keys.DELETE)
    run(d, "rm /mnt/box/b.txt")
    time.sleep(1.5)
    desk.keys(Keys.ENTER)
    desk.linux("ls /mnt/box | tr '\\n' '|'", "c.csv|it's.txt|")
    # A table opens in the spreadsheet, in a window
    desk.keys("c", Keys.ENTER)
    time.sleep(1)
    desk.shot("sheet")
    assert "sheet" in run(d, "ps | grep '[s]heet'")
    desk.keys(Keys.ESCAPE)
    desk.linux("ps | grep -c '[l]ua'", "0")
    desk.keys("q", held=Keys.ALT)


def rest(d, desk):
    # The calculator, by mouse: 7 * 8 =
    desk.click(40, BAR)
    desk.shot("menu")
    desk.keys(*[Keys.ARROW_DOWN] * 3, Keys.ENTER)
    desk.keys("7*8=")
    desk.shot("sums")
    desk.keys("q", held=Keys.ALT)

    # A game takes the whole screen and gives it back
    desk.click(42, 28 + 4 * 62, times=2)
    wait_view(d, lambda v: v[0] and page(d, "document.querySelector('#screen canvas').height") < 480, "Penguin Floe")
    time.sleep(1)
    press(d, Keys.F10)
    wait_view(d, lambda v: v[1] >= 12 and page(d, "document.querySelector('#screen canvas').height") == 480, "the desktop is back")
    time.sleep(1)

    # Settings are kept
    desk.click(42, 28 + 6 * 62, times=2)
    time.sleep(SLOW)  # the window must be open before the keys come
    desk.keys(Keys.ARROW_DOWN, Keys.ARROW_RIGHT)
    desk.linux("cat /mnt/.desktop", "background 1")
    desk.shot("settings")
    desk.keys(Keys.ESCAPE)

    # Leaving with an unsaved page asks; dropping it goes on to the text screen, in good order
    desk.click(42, 90, times=2)
    desk.keys("unsaved")
    desk.click(40, BAR)
    desk.keys(Keys.ARROW_UP, Keys.ENTER)
    desk.keys(Keys.TAB, Keys.ENTER)
    wait_view(d, lambda v: not v[0], "back to text")
    wait_screen(d, "~% ")
    assert run(d, "ps | grep -c '[d]esktop'").strip() == "0"

    # It can also be what PicOS starts with
    page(d, "picosSettings.set('start', 'desktop'); void picosUI.restart()")
    time.sleep(1)
    wait_view(d, lambda v: v[0] and v[1] >= 8, "the desktop at the start")
    desk.shot("start")


PARTS = {"terminal": terminal, "write": write, "files": files, "rest": rest}


def check(name, part):
    with server(ROOT / "dist") as url, browser(name) as d:
        d.get(url + "/picos.html")
        wait_shell(d, 60)
        desk = Desk(d, f"{name}-{part}")
        type_line(d, "desktop")
        wait_view(d, lambda v: v[0] and v[1] >= 12, "the desktop")
        size = d.execute_script("const c = document.querySelector('#screen canvas'); return [c.width, c.height]")
        assert size == [640, 480], size
        try:
            PARTS[part](d, desk)
        except Exception:
            desk.shot("failed")
            raise
    return f"PASS desktop, {name}: {part}"


names = [a for a in sys.argv[1:] if a not in PARTS] or ["chromium", "firefox"]
parts = [a for a in sys.argv[1:] if a in PARTS] or list(PARTS)
with ThreadPoolExecutor() as pool:
    jobs = {(n, p): pool.submit(check, n, p) for n in names for p in parts}
failed = [job for job, result in jobs.items() if result.exception()]
for job, result in jobs.items():
    print(result.result() if job not in failed else f"FAIL desktop, {', '.join(job)}: {result.exception()}")
sys.exit(bool(failed))

"""Shared helpers: headless browsers, a local web server, and a boot check."""
import contextlib, functools, http.server, os, re, shutil, sys, threading, time
from pathlib import Path
from selenium import webdriver
from selenium.webdriver.common.action_chains import ActionChains
from selenium.webdriver.common.keys import Keys
from selenium.webdriver.chrome.service import Service as ChromeService
from selenium.webdriver.firefox.service import Service as FirefoxService

SLOW = float(os.environ.get("PICOS_SLOW", 1))  # multiplies every timeout, for a busy computer
ROOT = Path(__file__).resolve().parent.parent
SCREEN = "return window.emulator?.screen_adapter?.get_text_screen().join('\\n') ?? ''"
# WebDriver does not press Shift by itself: what to press with it, on an American keyboard
SHIFTED = dict(zip('~!@#$%^&*()_+{}|:"<>?', "`1234567890-=[]\\;',./"))
STATUS = "return document.getElementById('status')?.textContent ?? ''"


def program(folder, *names):
    """Where a browser or driver is. GitHub's computers name the drivers' folders in variables."""
    found = next(filter(None, map(shutil.which, names)), None)
    if folder in os.environ:
        found = os.path.join(os.environ[folder], names[0])
    assert found, f"{names[0]} is not installed"
    return found


@contextlib.contextmanager
def browser(name, profile=None):
    if name == "chromium":
        o = webdriver.ChromeOptions()
        o.binary_location = program("", "google-chrome", "chromium")
        o.add_argument("--headless=new")
        if profile:
            o.add_argument(f"--user-data-dir={profile}")
        d = webdriver.Chrome(options=o, service=ChromeService(program("CHROMEWEBDRIVER", "chromedriver")))
    else:
        o = webdriver.FirefoxOptions()
        o.add_argument("-headless")
        if profile:
            o.add_argument("-profile")
            o.add_argument(str(profile))
        o.binary_location = program("", "firefox")
        d = webdriver.Firefox(options=o, service=FirefoxService(program("GECKOWEBDRIVER", "geckodriver")))
    try:
        d.set_page_load_timeout(45 * SLOW)
        yield d
    finally:
        d.quit()


@contextlib.contextmanager
def server(directory):
    class Quiet(http.server.SimpleHTTPRequestHandler):
        def log_message(self, *a): pass
    s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory=str(directory)))
    threading.Thread(target=s.serve_forever, daemon=True).start()
    try:
        yield f"http://127.0.0.1:{s.server_port}"
    finally:
        s.shutdown()


def wait_screen(d, wanted, timeout=30):
    end = time.time() + timeout * SLOW
    while time.time() < end:
        text = d.execute_script(SCREEN) or ""
        if wanted in text:
            return text
        time.sleep(0.5)
    raise AssertionError(f"{wanted!r} never appeared.\nstatus: {d.execute_script(STATUS)}\nscreen:\n{text}")


def wait_shell(d, timeout=30):
    """Wait for the menu that opens at boot, and leave it for the shell."""
    wait_screen(d, "PicOS menu", timeout)
    ActionChains(d, duration=20).send_keys("q").perform()
    return wait_screen(d, "~% ")


def page(d, script):
    """Evaluate in the page itself: Firefox runs WebDriver scripts apart from it."""
    return d.execute_script("return window.eval(arguments[0])", script)


def run(d, command, timeout=30):
    """Run a command on the guest's serial shell and return what it printed."""
    d.execute_script("""if (!window.serialOn) {
        const s = document.createElement("script");
        s.textContent = "window.serialOut = ''; window.serialOn = true;"
            + "emulator.add_listener('serial0-output-byte', b => { serialOut += String.fromCharCode(b); });";
        document.head.append(s);
    }""")
    # The markers are split, so the shell's echo of the command does not match them.
    d.execute_script("window.eval('serialOut = \"\"'); emulator.serial0_send(arguments[0])", f"echo STA''RT; {command}; echo EN''D:$?\n")
    end = time.time() + timeout * SLOW
    while not (m := re.search(r"END:(\d+)", out := d.execute_script("return window.eval('serialOut')"))):
        assert time.time() < end, f"{command!r} did not finish: {out[-600:]!r}"
        time.sleep(0.2)
    return out[:m.start()].replace("\r", "").partition("START\n")[2]


def type_line(d, text, wanted=None, timeout=20):
    """Type a command (no shifted characters) and wait for its answer."""
    ActionChains(d, duration=20).send_keys(text).send_keys(Keys.ENTER).perform()
    return wait_screen(d, wanted, timeout) if wanted else None


def check_boot(d):
    """Wait for the shell, type on the keyboard, and check what Linux answers."""
    start = time.time()
    wait_shell(d)
    booted = time.time() - start
    # No shifted characters: WebDriver sends those without pressing Shift.
    # The typed line never contains "1764", so only real shell output matches.
    ActionChains(d, duration=20).send_keys("uname -s; expr 1800 - 36").send_keys(Keys.ENTER).perform()
    text = wait_screen(d, "1764", 15)
    assert "\nLinux" in text, text
    return booted


# [showing graphics?, number of colours, checksum of the 3D view without the status bar]
VIEW = """const c = document.querySelector('#screen canvas');
if (getComputedStyle(c).display === 'none') return [false, 0, 0];
const p = new Uint32Array(c.getContext('2d').getImageData(0, 0, c.width, c.height * 0.8 | 0).data.buffer);
let h = 0; for (const x of p) h = Math.imul(h, 31) + x | 0;
return [true, new Set(p).size, h];"""


def wait_view(d, ok, what):
    end = time.time() + 20 * SLOW
    while not ok(v := d.execute_script(VIEW)):
        assert time.time() < end, f"{what}: {v}\n{d.execute_script(SCREEN)}"
        time.sleep(0.3)
    return v


def press(d, *keys, hold=0.12):
    for k in keys:
        ActionChains(d, duration=20).key_down(k).pause(hold).key_up(k).perform()
        time.sleep(0.35)


def for_each_browser(check):
    """Run check(name) in the browsers named on the command line, or both at once."""
    from concurrent.futures import ThreadPoolExecutor
    names = sys.argv[1:] or ["chromium", "firefox"]
    with ThreadPoolExecutor() as pool:
        for line in pool.map(check, names):
            print(line)

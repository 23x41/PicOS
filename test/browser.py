"""Shared helpers: headless browsers, a local web server, and a boot check."""
import contextlib, functools, http.server, sys, threading, time
from pathlib import Path
from selenium import webdriver
from selenium.webdriver.common.action_chains import ActionChains
from selenium.webdriver.common.keys import Keys
from selenium.webdriver.chrome.service import Service as ChromeService
from selenium.webdriver.firefox.service import Service as FirefoxService

ROOT = Path(__file__).resolve().parent.parent
SCREEN = "return window.emulator?.screen_adapter?.get_text_screen().join('\\n') ?? ''"
STATUS = "return document.getElementById('status')?.textContent ?? ''"


@contextlib.contextmanager
def browser(name, profile=None):
    if name == "chromium":
        o = webdriver.ChromeOptions()
        o.binary_location = "/usr/bin/chromium"
        o.add_argument("--headless=new")
        if profile:
            o.add_argument(f"--user-data-dir={profile}")
        d = webdriver.Chrome(options=o, service=ChromeService("/usr/bin/chromedriver"))
    else:
        o = webdriver.FirefoxOptions()
        o.add_argument("-headless")
        if profile:
            o.add_argument("-profile")
            o.add_argument(str(profile))
        o.binary_location = "/usr/bin/firefox"
        d = webdriver.Firefox(options=o, service=FirefoxService("/usr/bin/geckodriver"))
    try:
        d.set_page_load_timeout(45)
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
    end = time.time() + timeout
    while time.time() < end:
        text = d.execute_script(SCREEN) or ""
        if wanted in text:
            return text
        time.sleep(0.5)
    raise AssertionError(f"{wanted!r} never appeared.\nstatus: {d.execute_script(STATUS)}\nscreen:\n{text}")


def check_boot(d):
    """Wait for the shell, type on the keyboard, and check what Linux answers."""
    start = time.time()
    wait_screen(d, "~% ")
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
    end = time.time() + 20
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

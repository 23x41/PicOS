"""The website: its links work, and its Start button boots PicOS. Run site/make.py first.

Served as GitHub Pages does it: in a folder, and with every page called UTF-8."""
import contextlib, functools, http.server, os, re, threading, urllib.request
from browser import ROOT, browser, check_boot, for_each_browser

SITE = ROOT / "dist/site"


@contextlib.contextmanager
def pages():
    class Pages(http.server.SimpleHTTPRequestHandler):
        extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map, ".html": "text/html; charset=utf-8"}

        def translate_path(self, path):
            return super().translate_path(path.removeprefix("/PicOS") if path.startswith("/PicOS/") else "/missing")

        def log_message(self, *a): pass
    s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Pages, directory=str(SITE)))
    threading.Thread(target=s.serve_forever, daemon=True).start()
    try:
        yield f"http://127.0.0.1:{s.server_port}/PicOS/"
    finally:
        s.shutdown()


def check(name):
    with pages() as url, browser(name) as d:
        for link in set(re.findall(r'(?:href|src)="([^":]+)"', (SITE / "index.html").read_text())):
            with urllib.request.urlopen(url + link) as answer:  # raises when it is missing
                assert answer.read(), link
        d.get(url)
        if os.environ.get("SHOTS"):
            d.save_screenshot(f"{os.environ['SHOTS']}/site-{name}.png")
        d.execute_script("document.getElementById('play').click()")
        took = check_boot(d)
        assert d.current_url == url + "play.html", d.current_url
        return f"PASS website, {name}: links work, shell {took:.1f}s after Start"


for_each_browser(check)

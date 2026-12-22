"""The GIF and ISO also boot as web pages, from disk and over http, and recover
their own bytes exactly."""
import hashlib, os, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from browser import ROOT, browser, check_boot, for_each_browser, server

SOURCE = "const s = window.picosSource; return [s.how, s.bytes.length, picosSha256(s.bytes)]"
MARK = b"<plaintext hidden>"
tmp = tempfile.TemporaryDirectory()
site = Path(tmp.name)
files = {kind: (ROOT / f"dist/picos.{kind}").read_bytes() for kind in ("gif", "iso")}
for kind, raw in files.items():
    (site / f"{kind}.html").write_bytes(raw)


def check(name):
    def one(kind):
        raw, lines = files[kind], []
        assert raw.count(MARK) == 1
        with server(site) as url, browser(name) as d:
            for how, base, want in (("text", site.as_uri(), raw[raw.index(MARK) + len(MARK):]), ("fetch", url, raw)):
                d.get(f"{base}/{kind}.html#test")
                took = check_boot(d)
                got = d.execute_script(SOURCE)
                assert got == [how, len(want), hashlib.sha256(want).hexdigest()], (got, len(want))
                lines.append(f"PASS {kind} in {name} via {how}: bytes exact, shell after {took:.1f}s")
            if os.environ.get("SHOTS"):
                d.save_screenshot(f"{os.environ['SHOTS']}/{kind}-{name}.png")
        return "\n".join(lines)

    with ThreadPoolExecutor() as pool:
        return "\n".join(pool.map(one, files))


for_each_browser(check)
tmp.cleanup()

"""Step 3: the page recovers its own bytes exactly, from disk and over http.

Also uses a hostile build whose artwork carries every pair of bytes and long
runs of CR, LF, NUL and HTML-looking text.
"""
import hashlib, random, sys, tempfile, time
from pathlib import Path
from browser import ROOT, SLOW, browser, for_each_browser, server
sys.path.insert(0, str(ROOT))
import build

SOURCE = """const s = window.picosSource;
return s ? [s.how, s.bytes.length, picosSha256(s.bytes)] : null"""


def hostile():
    rnd = random.Random(1)
    pairs = b"".join(bytes((a, b)) for a in range(256) for b in range(256))
    runs = b"".join(rnd.choices([b"\r", b"\n", b"\r\n", b"\0", b"\x1a", b"</plaintext>", b"<!--", b"&amp;", b"\xff\xfe", b"\x81"], k=60000))
    first, *rest = build.png_chunks((ROOT / "art.png").read_bytes())
    art = build.PNG_MAGIC + first + build.chunk(b"tsTt", pairs + runs) + b"".join(rest)
    return build.build({"noise": rnd.randbytes(300000)}, art)


tmp = tempfile.TemporaryDirectory()
site = Path(tmp.name)
files = {"picos.html": (ROOT / "dist/picos.png").read_bytes(), "hostile.html": hostile()}
for n, raw in files.items():
    (site / n).write_bytes(raw)


def recovered(d, link):
    d.get("about:blank")
    d.get(link + "#test")
    end = time.time() + 30 * SLOW
    while time.time() < end:
        got = d.execute_script(SOURCE)
        if got:
            return got
        time.sleep(0.2)
    raise AssertionError("nothing recovered from " + link)


def check(name):
    lines = []
    with server(site) as url, browser(name) as d:
        for n, raw in files.items():
            mark = b"<plaintext hidden>"
            assert raw.count(mark) == 1
            after = raw[raw.index(mark) + len(mark):]
            for link, how, want in (((site / n).as_uri(), "text", after), (f"{url}/{n}", "fetch", raw)):
                got = recovered(d, link)
                assert got == [how, len(want), hashlib.sha256(want).hexdigest()], (name, link, got, len(want))
                lines.append(f"PASS {name}: {n} via {how}, {len(want)} bytes exact")
    return "\n".join(lines)


for_each_browser(check)
tmp.cleanup()

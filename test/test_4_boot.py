"""Step 4: the finished picture boots Linux from disk and over http, alone and
without network requests, and a damaged copy refuses to start."""
import os, tempfile, time, zipfile
from pathlib import Path
from browser import ROOT, SLOW, STATUS, browser, check_boot, for_each_browser, server

tmp = tempfile.TemporaryDirectory()
site = Path(tmp.name)
raw = (ROOT / "dist/picos.png").read_bytes()
(site / "picos.html").write_bytes(raw)
bad = bytearray(raw)
spot = zipfile.ZipFile(site / "picos.html").getinfo("bzimage.bin").header_offset + 2_000_000
while {raw[spot], raw[spot] ^ 0x55} & {10, 13}:  # keep the newline table valid
    spot += 1
bad[spot] ^= 0x55
(site / "damaged.html").write_bytes(bad)


def check(name):
    lines = []
    with server(site) as url:
        for how, base in (("file://", site.as_uri()), ("http", url)):
            with browser(name) as d:
                d.get(base + "/picos.html")
                took = check_boot(d)
                fetched = d.execute_script("return performance.getEntriesByType('resource').map(e => e.name)")
                allowed = [] if how == "file://" else [base + "/picos.html"]
                extra = [f for f in fetched if f not in allowed and not f.startswith("blob:") and not f.endswith("/favicon.ico")]
                assert not extra, extra
                lines.append(f"PASS {name} {how}: shell {took:.1f}s after load, no outside requests")
                if os.environ.get("SHOTS"):
                    d.save_screenshot(f"{os.environ["SHOTS"]}/{name}-{how[:4]}.png")

                d.get(base + "/damaged.html")
                end = time.time() + 20 * SLOW
                while "damaged" not in (status := d.execute_script(STATUS)) and time.time() < end:
                    time.sleep(0.2)
                assert "bzimage.bin is damaged" in status, status
                assert d.execute_script("return typeof window.emulator") == "undefined"
                lines.append(f"PASS {name} {how}: damaged copy refused")
    return "\n".join(lines)


for_each_browser(check)
tmp.cleanup()

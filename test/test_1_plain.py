"""Step 1: v86 boots Linux in an ordinary page and runs a typed command."""
from browser import ROOT, browser, check_boot, for_each_browser, server


def check(name):
    with server(ROOT) as url, browser(name) as d:
        d.get(url + "/boot.html")
        return f"PASS plain page, {name}: shell after {check_boot(d):.1f}s"


for_each_browser(check)

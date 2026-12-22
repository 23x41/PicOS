"""Doom: start a game, walk, quit back to a working shell, then time a demo."""
import os, re, tempfile, time
from pathlib import Path
from selenium.webdriver.common.action_chains import ActionChains
from selenium.webdriver.common.keys import Keys
from browser import ROOT, VIEW, browser, check_boot, for_each_browser, press, wait_screen, wait_view

tmp = tempfile.TemporaryDirectory()
page = Path(tmp.name) / "picos.html"
page.write_bytes((ROOT / "dist/picos.png").read_bytes())

def shot(d, name, what):
    if os.environ.get("SHOTS"):
        d.save_screenshot(f"{os.environ['SHOTS']}/doom-{name}-{what}.png")


def check(name):
    with browser(name) as d:
        d.get(page.as_uri())
        check_boot(d)
        shot(d, name, "0")
        press(d, *"doom", Keys.ENTER)
        wait_view(d, lambda v: v[0] and v[1] > 30, "title screen")
        time.sleep(2)
        press(d, Keys.ESCAPE, Keys.ENTER, Keys.ENTER, Keys.ENTER)  # new game, episode 1, default skill
        time.sleep(3)
        before = d.execute_script(VIEW)
        press(d, Keys.ARROW_UP, hold=1)
        wait_view(d, lambda v: v[1] > 30 and v[2] != before[2], "walking")
        shot(d, name, "1")
        press(d, Keys.F10, "y")
        wait_view(d, lambda v: not v[0], "back to text after quitting")
        shot(d, name, "2")
        # The known length of demo3 proves the game logic ran correctly.
        press(d, *"clear", Keys.ENTER)
        ActionChains(d, duration=20).send_keys("doom -timedemo demo3").send_keys(Keys.ENTER).perform()
        text = wait_screen(d, "realtics", 90).replace("\n", "")
        ticks, fps = re.search(r"timed (\d+) gametics in \d+ realtics \(([\d.]+)", text).groups()
        assert ticks == "2134", ticks
        slow = "" if float(fps) >= 35 else " (below the 35 Doom needs; is this computer busy?)"
        return f"PASS doom, {name}: played, quit cleanly, demo ran at {float(fps):.0f} fps{slow}"


for_each_browser(check)
tmp.cleanup()

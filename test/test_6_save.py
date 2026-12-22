"""Files in /mnt and Doom's saved games survive closing the whole browser."""
import os, tempfile, time
from pathlib import Path
from selenium.webdriver.common.action_chains import ActionChains
from selenium.webdriver.common.keys import Keys
from browser import ROOT, SLOW, browser, for_each_browser, press, wait_screen, wait_shell, wait_view

IDLE = "return !picosStore.timer && !picosStore.busy"


def shell(d, command, wanted):
    ActionChains(d, duration=20).send_keys("clear; " + command).send_keys(Keys.ENTER).perform()
    return wait_screen(d, wanted)


def md5(d):
    text = shell(d, "md5sum /mnt/doom/.savegame/doomsav0.dsg; expr 1800 - 36", "1764")
    return next(line.split()[0] for line in text.splitlines() if line.rstrip().endswith("doomsav0.dsg") and "md5sum" not in line)


def check(name):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        page, profile = Path(tmp) / "picos.html", Path(tmp) / "profile"
        page.write_bytes((ROOT / "dist/picos.png").read_bytes())
        profile.mkdir()

        with browser(name, profile) as d:
            d.get(page.as_uri())
            wait_shell(d)
            shell(d, "mkdir /mnt/a; cp /etc/profile /mnt/a/keep; cp /etc/profile /mnt/gone; expr 1800 - 36", "1764")
            time.sleep(1)  # let "gone" reach the browser, so deleting it means something
            shell(d, "rm /mnt/gone; expr 1800 - 37", "1763")
            ActionChains(d, duration=20).send_keys("doom -warp 1 2").send_keys(Keys.ENTER).perform()
            wait_view(d, lambda v: v[0] and v[1] > 30, "level 2")
            time.sleep(2)
            press(d, Keys.F2, Keys.ENTER, *"hi", Keys.ENTER)
            time.sleep(1)
            press(d, Keys.F10, "y")
            wait_view(d, lambda v: not v[0], "back to text")
            saved = md5(d)
            end = time.time() + 10 * SLOW
            while not d.execute_script(IDLE):
                assert time.time() < end, "never finished saving"
                time.sleep(0.1)

        with browser(name, profile) as d:
            d.get(page.as_uri())
            wait_shell(d)
            assert md5(d) == saved
            text = shell(d, "cmp /etc/profile /mnt/a/keep; echo same $?; ls /mnt".replace("$?", ""), "same")
            text = wait_screen(d, "doom")
            assert "differ" not in text and "No such" not in text and "gone" not in text, text
            # Load it from the menu: level 2 again, though Doom starts at the title.
            press(d, *"doom", Keys.ENTER)
            wait_view(d, lambda v: v[0] and v[1] > 30, "title")
            time.sleep(2)
            press(d, Keys.F3, Keys.ENTER)
            time.sleep(3)
            if os.environ.get("SHOTS"):
                d.save_screenshot(f"{os.environ['SHOTS']}/save-{name}.png")
            press(d, Keys.F10, "y")
            wait_view(d, lambda v: not v[0], "back to text")
    return f"PASS saves, {name}: files, deletions and a Doom game survived a browser restart"


for_each_browser(check)

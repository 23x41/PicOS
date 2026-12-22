"""Paint, the picture viewer, the tracker, the spreadsheet and the volume command."""
import os, time
from selenium.webdriver.common.action_chains import ActionChains
from selenium.webdriver.common.keys import Keys

from browser import ROOT, VIEW, browser, for_each_browser, page, press, run, server, type_line, wait_screen, wait_shell, wait_view


def with_control(d, key):
    ActionChains(d, duration=20).key_down(Keys.CONTROL).pause(0.1).send_keys(key).pause(0.1).key_up(Keys.CONTROL).perform()
    time.sleep(0.5)


def check(name):
    with server(ROOT / "dist") as url, browser(name) as d:
        def shot(what):
            if os.environ.get("SHOTS"):
                d.save_screenshot(f"{os.environ['SHOTS']}/tools-{name}-{what}.png")

        d.get(url + "/picos.html")
        wait_shell(d, 60)
        page(d, "window.loud = 0; emulator.add_listener('dac-send-data', x => { for (const v of x[0]) if (Math.abs(v) > 0.01) loud++; })")

        assert run(d, "volume").strip() == "100"
        assert run(d, "volume 40; volume; cat /mnt/.volume; volume 100").split() == ["40", "40"]
        assert "Usage" in run(d, "volume 101 2>&1")

        type_line(d, "paint")
        wait_view(d, lambda v: v[0] and v[1] >= 5, "paint starts")
        before = d.execute_script(VIEW)
        press(d, "b", "r")
        ActionChains(d).key_down(Keys.SPACE).pause(0.2).key_down(Keys.ARROW_RIGHT).pause(0.6).key_up(Keys.ARROW_RIGHT).key_down(Keys.ARROW_DOWN).pause(0.5)\
            .key_up(Keys.ARROW_DOWN).key_up(Keys.SPACE).perform()
        wait_view(d, lambda v: v[2] != before[2], "paint draws")
        with_control(d, "s")
        shot("paint")
        press(d, Keys.ESCAPE)
        wait_view(d, lambda v: not v[0], "paint ends")
        assert "PNG" in run(d, "head -c 8 /mnt/pictures/picture1.png")
        type_line(d, "view /mnt/pictures/picture1.png")
        wait_view(d, lambda v: v[0] and v[1] > 1, "view shows it")
        press(d, "q")
        wait_view(d, lambda v: not v[0], "view ends")

        type_line(d, "tracker")
        wait_view(d, lambda v: v[0] and v[1] >= 5, "tracker starts")
        press(d, "q", "e", "t")
        with_control(d, "s")
        before = page(d, "loud")
        press(d, Keys.HOME, Keys.ENTER)
        time.sleep(2)
        shot("tracker")
        assert page(d, "loud") > before + 1000, "the tracker is silent"
        press(d, Keys.ENTER, Keys.ESCAPE)
        wait_view(d, lambda v: not v[0], "tracker ends")
        # C, D# and G... as typed: q, e and t are C, E and G of the higher octave
        song = run(d, "hexdump -C /mnt/music/song1.mod | grep 0000043")
        assert "4d 2e 4b 2e" in song.lower(), song

        type_line(d, "sheet /tmp/a.csv", "Type to fill")
        press(d, *"20", Keys.ENTER, *"22", Keys.ENTER)
        press(d, "=", *"a1-0-a2", Keys.ENTER)
        wait_screen(d, "-2")
        with_control(d, "s")
        wait_screen(d, "Saved")
        shot("sheet")
        press(d, Keys.ESCAPE)
        wait_screen(d, "~% ")
        assert run(d, "cat /tmp/a.csv").split() == ["20", "22", "=a1-0-a2"]
        run(d, "echo '=sum(A1:A2)' >> /tmp/a.csv")
        assert run(d, "sheet /tmp/a.csv --print").split() == ["20", "22", "-2", "42"]
    return f"PASS tools, {name}: paint, view, tracker, spreadsheet and volume"


for_each_browser(check)

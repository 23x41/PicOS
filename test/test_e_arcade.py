"""PicOS's own games: each starts from the shell, moves, makes sound, and leaves a working shell."""
import os, time
from selenium.webdriver.common.keys import Keys

from browser import ROOT, VIEW, browser, for_each_browser, page, press, run, server, type_line, wait_shell, wait_view

GAMES = {"floe": (Keys.ARROW_RIGHT, Keys.ARROW_UP, Keys.CONTROL), "blocks": (Keys.ARROW_LEFT, Keys.ARROW_UP, Keys.SPACE),
         "snake": (Keys.ARROW_UP, Keys.ARROW_LEFT)}


def check(name):
    with server(ROOT / "dist") as url, browser(name) as d:
        d.get(url + "/picos.html")
        wait_shell(d, 60)
        page(d, "window.loud = 0; emulator.add_listener('dac-send-data', x => { for (const v of x[0]) if (Math.abs(v) > 0.01) loud++; })")
        for game, keys in GAMES.items():
            loud = page(d, "loud")
            type_line(d, "arcade " + game)
            wait_view(d, lambda v: v[0] and v[1] >= 5, game + " starts")
            time.sleep(1)
            press(d, Keys.ENTER)
            time.sleep(1)
            for key in keys:
                before = d.execute_script(VIEW)
                press(d, key, hold=0.4)
                wait_view(d, lambda v: v[0] and v[2] != before[2], f"{game} answers {key!r}")
            if os.environ.get("SHOTS"):
                d.save_screenshot(f"{os.environ['SHOTS']}/arcade-{name}-{game}.png")
            time.sleep(6)  # long enough for the penguins to bump into the edge
            assert page(d, "loud") > loud + 500, game + " is silent"
            press(d, Keys.F10)
            wait_view(d, lambda v: not v[0], game + " ends")
        assert "42" in run(d, "expr 6 '*' 7")
    return f"PASS arcade, {name}: Penguin Floe, blocks and snake play with sound"


for_each_browser(check)

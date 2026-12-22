"""Doom for two: two PicOS windows find each other, play one game, and one goes on alone."""
import os, time
from selenium.webdriver.common.keys import Keys

from browser import ROOT, VIEW, browser, for_each_browser, press, server, type_line, wait_screen, wait_view
from test_b_network import address, start


def check(name):
    # Two separate windows of one browser: hidden tabs would run too slowly to play.
    with server(ROOT / "dist") as url, browser(name) as d:
        start(d, url, network="tabs")
        host = d.current_window_handle
        address(d)
        d.switch_to.new_window("window")
        start(d, url, network="tabs")
        guest = d.current_window_handle
        address(d)

        d.switch_to.window(host)
        type_line(d, "doom -host -warp 1 1 -skill 1 -nomonsters", "Waiting for players")
        d.switch_to.window(guest)
        type_line(d, "doom -join", "with 2 players")
        d.switch_to.window(host)
        wait_screen(d, "Player 2 is here")
        press(d, Keys.ENTER)
        views = {}
        for window in (host, guest):
            d.switch_to.window(window)
            views[window] = wait_view(d, lambda v: v[0] and v[1] > 30, "the game starts")
        time.sleep(5)

        def shot(what):
            if os.environ.get("SHOTS"):
                d.save_screenshot(f"{os.environ['SHOTS']}/doomnet-{name}-{what}.png")

        # What one says, both must see: it travels as part of the moves.
        d.switch_to.window(guest)
        before = d.execute_script(VIEW)
        press(d, Keys.ARROW_UP, hold=1)
        wait_view(d, lambda v: v[2] != before[2], "the guest walks")
        shot("guest")
        d.switch_to.window(host)
        before = d.execute_script(VIEW)
        press(d, Keys.ARROW_RIGHT, hold=0.6)
        wait_view(d, lambda v: v[2] != before[2], "the host turns")
        shot("host")
        # A minute's worth of moves would show any difference: Doom compares both games.
        time.sleep(20)
        for window in (host, guest):
            d.switch_to.window(window)
            assert d.execute_script(VIEW)[0], "the game ended by itself: " + screen(d)

        press(d, Keys.F10, "y")
        wait_view(d, lambda v: not v[0], "the guest leaves")
        d.switch_to.window(host)
        time.sleep(1)
        before = d.execute_script(VIEW)
        press(d, Keys.ARROW_UP, hold=1)
        wait_view(d, lambda v: v[0] and v[2] != before[2], "the host plays on")
        press(d, Keys.F10, "y")
        wait_view(d, lambda v: not v[0], "the host leaves")
    return f"PASS Doom for two, {name}: found each other, played in step, and one played on alone"


def screen(d):
    return d.execute_script("return window.emulator?.screen_adapter?.get_text_screen().join('\\n') ?? ''")


if __name__ == "__main__":
    for_each_browser(check)

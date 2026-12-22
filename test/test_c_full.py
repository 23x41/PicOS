"""The Full edition: it starts, its programs run, and the games and music play with sound.

Needs dist/picos-full.png, from: python3 build.py --full"""
import os, tempfile, time
from pathlib import Path

from browser import ROOT, SCREEN, Keys, browser, for_each_browser, page, press, run, type_line, wait_screen, wait_shell, wait_view

# What to run in Linux, and what it must print
PROGRAMS = [
    ("git init -q /tmp/r && cd /tmp/r && echo hi > a && git add a && git -c user.name=t -c user.email=t@t commit -qm first && git log --format=%s; cd", "first"),
    ("echo 'print(6*7)' > /tmp/a.py && micropython /tmp/a.py", "42"),
    ("sqlite3 /tmp/a.db 'create table t(x); insert into t values(20),(22); select sum(x) from t'", "42"),
    ("printf 'e2e4\\nquit\\n' | gnuchess -x", "e4"),
    ("echo '<h1>Hello</h1>' > /tmp/a.html && links -dump /tmp/a.html", "Hello"),
    ("mpg123 --version", "mpg123"),
    ("irssi --version", "irssi"),
    ("tmux -V", "tmux"),
    ("tmux new -d 'nano /tmp/new' && sleep 2 && tmux capture-pane -p", "GNU nano"),
    ("tmux new -d htop && sleep 3 && tmux capture-pane -p", "Load average"),
    ("tmux new -d mc && sleep 3 && tmux capture-pane -p", "Quit"),
    ("dropbearkey -t ed25519 -f /tmp/key", "ssh-ed25519"),
    ("ssh -V", "Dropbear"),
    ("printf '#include <stdio.h>\\n#include <math.h>\\nint main(void) { printf(\"%%.3f\\\\n\", sqrt(2)); }\\n' > /tmp/a.c"
     " && cc -o /tmp/a /tmp/a.c && /tmp/a && tcc -run /tmp/a.c", "1.414\n1.414"),
    ("tmux new -d 'adventure /usr/share/adventure/zork1.z3' && sleep 2 && tmux send-keys 'open mailbox' Enter && sleep 1"
     " && tmux capture-pane -p", "leaflet"),
    ("tmux new -d 'nethack -u test -p Valkyrie -r dwarf' && sleep 3 && tmux send-keys y && sleep 1 && tmux send-keys ' ' && sleep 1"
     " && tmux send-keys ' ' && sleep 1 && tmux capture-pane -p", "Dlvl:1"),
]


def check(name):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp, browser(name) as d:
        file = Path(tmp) / "picos.html"
        file.write_bytes((ROOT / "dist/picos-full.png").read_bytes())
        started = time.time()
        d.get(file.as_uri())
        wait_shell(d, 60)
        took = time.time() - started
        free = int(run(d, "free -m").split("Mem:")[1].split("\n")[0].split()[-1])
        wrong = []
        for command, wanted in PROGRAMS:
            out = run(d, f"export TERM=linux; {command} 2>&1", 60)
            if wanted not in out:
                wrong.append(f"{command}: {out[-300:]!r}")
            run(d, "tmux kill-server 2>/dev/null; true")
        assert not wrong, "\n".join(wrong)

        page(d, "window.loud = 0; emulator.add_listener('dac-send-data', x => { for (const v of x[0]) if (Math.abs(v) > 0.01) loud++; })")
        # Typed keys cannot have shift, so Quake's + goes in a file.
        run(d, "echo 'quake +map start' > /tmp/quake-start")
        for command, fire, leave in (("sh /tmp/quake-start", Keys.CONTROL, [Keys.F10, "y"]),
                                     ("freedoom -warp 1 1", Keys.CONTROL, [Keys.F10, "y"]),
                                     ("gameboy /usr/share/gameboy/libbet.gb", Keys.ENTER, [Keys.ESCAPE])):
            before = page(d, "loud")
            type_line(d, command)
            view = wait_view(d, lambda v: v[0] and v[1] >= (4 if "gameboy" in command else 30), command)
            time.sleep(6)
            press(d, fire, fire, fire)
            wait_view(d, lambda v: v[0] and v[2] != view[2], command + " moves")
            time.sleep(2)
            assert page(d, "loud") > before + 1000, command + " is silent"
            if os.environ.get("SHOTS"):
                d.save_screenshot(f"{os.environ['SHOTS']}/{name}-{command.split('/')[-1]}.png")
            press(d, *leave)
            wait_view(d, lambda v: not v[0], command + " ends")

        # The music player, from the menu
        before = page(d, "loud")
        type_line(d, "menu", "PicOS menu")
        press(d, Keys.ARROW_DOWN, Keys.ENTER)
        wait_screen(d, "Choose a song")
        press(d, Keys.ENTER)
        wait_screen(d, "4 channels, song 1 of 2")
        time.sleep(5)
        screen = d.execute_script(SCREEN)
        assert "##" in screen and page(d, "loud") > before + 1000, "no music\n" + screen
        press(d, "n")
        wait_screen(d, "song 2 of 2")
        press(d, "q")
        wait_screen(d, "Choose a song")
    return f"PASS full, {name}: shell after {took:.1f}s, {free} MB free, {len(PROGRAMS)} programs, Quake, Freedoom, Game Boy and music"


for_each_browser(check)

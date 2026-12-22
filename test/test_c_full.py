"""The Full edition: it starts, its programs run, and the games and music play with sound.

Needs dist/picos-full.png, from: python3 build.py --full"""
import os, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from browser import ROOT, SLOW, Keys, browser, page, press, run, type_line, wait_screen, wait_shell, wait_view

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


def start(d, tmp):
    file = Path(tmp) / "picos.html"
    file.write_bytes((ROOT / "dist/picos-full.png").read_bytes())
    d.get(file.as_uri())
    wait_shell(d, 60)
    page(d, "window.sides = [0, 0]; emulator.add_listener('dac-send-data',"
         " x => x.forEach((side, i) => { for (const v of side) if (Math.abs(v) > 0.01) sides[i]++; }))")


def loud(d):
    """How many samples were loud so far, in the quieter of the two speakers"""
    return page(d, "Math.min(...sides)")


def shot(d, name):
    if os.environ.get("SHOTS"):
        d.save_screenshot(f"{os.environ['SHOTS']}/{name}.png")


def programs(d, name):
    free = int(run(d, "free -m").split("Mem:")[1].split("\n")[0].split()[-1])
    wrong = []
    for command, wanted in PROGRAMS:
        out = run(d, f"export TERM=linux; {command} 2>&1", 60)
        end = time.time() + 20 * SLOW
        while "capture-pane" in command and wanted not in out and time.time() < end:
            time.sleep(1)
            out = run(d, "tmux capture-pane -p")
        if wanted not in out:
            wrong.append(f"{command}: {out[-300:]!r}")
        run(d, "tmux kill-server 2>/dev/null; true")
    assert not wrong, "\n".join(wrong)
    return f"{len(PROGRAMS)} programs work, {free} MB free"


def games(d, name):
    # Typed keys cannot have shift, so Quake's + goes in a file.
    run(d, "echo 'quake +map start' > /tmp/quake-start")
    for command, fire, leave in (("sh /tmp/quake-start", Keys.CONTROL, [Keys.F10, "y"]),
                                 ("freedoom -warp 1 1", Keys.CONTROL, [Keys.F10, "y"]),
                                 ("gameboy /usr/share/gameboy/libbet.gb", Keys.ENTER, [Keys.ESCAPE])):
        before = loud(d)
        type_line(d, command)
        view = wait_view(d, lambda v: v[0] and v[1] >= (4 if "gameboy" in command else 30), command)
        time.sleep(6)
        press(d, fire, fire, fire)
        wait_view(d, lambda v: v[0] and v[2] != view[2], command + " moves")
        time.sleep(2)
        shot(d, f"{name}-{command.split('/')[-1]}")
        # On a busy computer a game may still be loading: fire until it is heard.
        end = time.time() + 30 * SLOW
        while (heard := loud(d) - before) <= 1000 and time.time() < end:
            press(d, fire)
            time.sleep(1)
        assert heard > 1000, f"{command} is silent: {heard}"
        press(d, *leave)
        wait_view(d, lambda v: not v[0], command + " ends")
    return "Quake, Freedoom and Game Boy play with sound"


def midi():
    """A MIDI file: a title, then sixteen notes on a piano, half a second each"""
    track = b"\0\xff\x03\x05Scale\0\xc0\0"
    for note in (60, 62, 64, 65, 67, 69, 71, 72) * 2:
        track += bytes([0, 0x90, note, 100, 96, 0x80, note, 0])
    track += b"\0\xff\x2f\0"
    return b"MThd\0\0\0\x06\0\0\0\x01\0\x60" + b"MTrk" + len(track).to_bytes(4, "big") + track


def music(d, name):
    """The music player: a MIDI file, then PicOS's own songs from the menu"""
    run(d, "printf '" + "".join(f"\\{b:03o}" for b in midi()) + "' > /tmp/scale.mid")
    type_line(d, "play /tmp/scale.mid", "MIDI, song 1 of 1")
    text = wait_screen(d, "##")
    assert "Scale" in text, text
    time.sleep(2)
    assert loud(d) > 1000, "MIDI is silent"
    press(d, "q")
    page(d, "sides = [0, 0]")
    type_line(d, "menu", "PicOS menu")
    press(d, Keys.ARROW_DOWN, Keys.ENTER)
    wait_screen(d, "Choose a song")
    press(d, Keys.ARROW_DOWN, Keys.ENTER)
    wait_screen(d, "ice-floe.mod")
    press(d, Keys.ENTER)
    wait_screen(d, "4 channels, song 1 of 1")
    wait_screen(d, "##")
    time.sleep(5)
    shot(d, f"{name}-music")
    heard = loud(d)
    assert heard > 1000, f"no music: {heard}\n" + wait_screen(d, "")
    press(d, "q")
    wait_screen(d, "waddle.mod")
    press(d, "q", Keys.ARROW_UP, Keys.ENTER)
    wait_screen(d, "song 1 of 2")
    press(d, "n")
    wait_screen(d, "song 2 of 2")
    press(d, "q")
    wait_screen(d, "Choose a song")
    return "the music player plays MIDI, one song, or all"


def check(job):
    name, part = job
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp, browser(name) as d:
        start(d, tmp)
        return f"PASS full, {name}: {part(d, name)}"


# test_c_full.py [chromium] [firefox] [programs] [games] [music]: all of them when none is named
asked = sys.argv[1:]
parts = [p for p in (programs, games, music) if p.__name__ in asked] or [programs, games, music]
names = [n for n in ("chromium", "firefox") if n in asked] or ["chromium", "firefox"]
with ThreadPoolExecutor(3) as pool:
    jobs = [pool.submit(check, (n, p)) for p in parts for n in names]
    failed = False
    for job in jobs:
        try:
            print(job.result(), flush=True)
        except Exception as e:
            failed = True
            print(f"FAIL {type(e).__name__}: {e}", flush=True)
sys.exit(failed)

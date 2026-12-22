#!/usr/bin/env python3
"""Writes PicOS's own songs as MOD files: songs.py FOLDER. The sounds are made here too."""
import math, random, struct, sys
from pathlib import Path

NOTES = "C C#D D#E F F#G G#A A#B "
PERIODS = [856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453]  # octave 1; each octave up halves it
C3 = 8287  # samples a second at C of octave 2


def period(note):  # "C-2", "F#3"
    return round(PERIODS[NOTES.index(note[:2].replace("-", " ")) // 2] / 2 ** (int(note[2]) - 1))


def sample(f, seconds, decay):
    n = int(C3 * seconds) // 2 * 2
    return bytes(round(max(-1, min(1, f(i / C3, i) * math.exp(-i / C3 * decay))) * 110) & 255 for i in range(n))


def wave(shape, size=32):  # one looping cycle: C-2 is 259 Hz, or half that with 64 samples
    return bytes(round(shape(i / size) * 100) & 255 for i in range(size))


def instruments():
    rnd = random.Random(7)
    noise = [rnd.uniform(-1, 1) for _ in range(8192)]
    pluck = lambda t, i: sum(math.sin(2 * math.pi * 259 * k * t) / k * math.exp(-t * k * 3) for k in range(1, 7)) * 0.6
    bell = lambda t, i: math.sin(2 * math.pi * 518 * t + 2 * math.exp(-t * 6) * math.sin(2 * math.pi * 1813 * t)) * 0.8
    return [  # name, data, volume, loops?
        ("pluck", sample(pluck, 1.0, 3), 48, False),
        ("round bass", wave(lambda x: math.sin(2 * math.pi * x) * 0.8 + math.sin(4 * math.pi * x) * 0.2, 64), 56, True),
        ("ice bell", sample(bell, 1.2, 3.5), 34, False),
        ("reed", wave(lambda x: 0.6 if x < 0.25 else -0.2), 26, True),
        ("kick", sample(lambda t, i: math.sin(2 * math.pi * (45 * t + 4 * (1 - math.exp(-t * 30)))), 0.25, 12), 64, False),
        ("snare", sample(lambda t, i: noise[i % 8192] * 0.8 + math.sin(2 * math.pi * 190 * t) * 0.4, 0.2, 18), 44, False),
        ("hat", sample(lambda t, i: noise[i % 8192] - noise[(i + 1) % 8192], 0.06, 60), 22, False),
    ]


PLUCK, BASS, BELL, REED, KICK, SNARE, HAT = range(1, 8)
CHORDS = {"C": "C-2 E-2 G-2", "Am": "A-1 C-2 E-2", "F": "F-1 A-1 C-2", "G": "G-1 B-1 D-2", "Dm": "D-2 F-2 A-2",
          "Em": "E-2 G-2 B-2", "Bb": "A#1 D-2 F-2"}


def lift(note, octaves):
    return note[:2] + str(int(note[2]) + octaves)


def pattern(chords, melody, drums, lead, swing):
    """Four bars of 16 rows. Channels: drums, bass, broken chords, melody."""
    rows = [[None] * 4 for _ in range(64)]
    for bar, chord in enumerate(chords):
        notes = CHORDS[chord].split()
        root = lift(notes[0], 0 if notes[0][2] == "1" else -1)
        for step in range(16):
            row = rows[bar * 16 + step]
            if drums:
                hit = {0: KICK, 8: KICK, 4: SNARE, 12: SNARE, 10: KICK if bar % 2 else HAT}.get(step, HAT if step % 2 == 0 else None)
                row[0] = hit and ("C-2", hit)
            if step in ((0, 6, 8, 14) if swing else (0, 3, 8, 11)):
                row[1] = (root, BASS)
            elif step in (5, 13):
                row[1] = ("off", BASS)
            if step % 2 == 0:
                order = (0, 1, 2, 1, 0, 2, 1, 2) if swing else (0, 2, 1, 2, 0, 1, 2, 1)
                row[2] = (lift(notes[order[step // 2]], 1), PLUCK)
    for i, note in enumerate(melody.split()):
        if note != ".":
            rows[i * 2][3] = ("off" if note == "x" else note, lead)
    return rows


def mod(title, speed, bpm, patterns, order):
    out = title.encode().ljust(20, b"\0")
    kit = instruments()
    for name, data, volume, loops in kit:
        out += name.encode().ljust(22, b"\0") + struct.pack(">HBBHH", len(data) // 2, 0, volume, 0, len(data) // 2 if loops else 1)
    out += (bytes(22) + struct.pack(">HBBHH", 0, 0, 0, 0, 1)) * (31 - len(kit))
    out += bytes([len(order), 127]) + bytes(order).ljust(128, b"\0") + b"M.K."
    for number, rows in enumerate(patterns):
        for at, row in enumerate(rows):
            for channel, cell in enumerate(row):
                pitch = instrument = effect = value = 0
                if cell and cell[0] == "off":
                    effect, value = 0xC, 0
                elif cell:
                    pitch, instrument = period(cell[0]), cell[1]
                if number == order[0] and at == 0 and channel < 2 and not effect:
                    effect, value = 0xF, (speed, bpm)[channel]
                out += bytes([instrument & 0xF0 | pitch >> 8, pitch & 255, (instrument & 15) << 4 | effect, value])
    return out + b"".join(data for _, data, _, _ in kit)


REST = " ".join(["."] * 32)
SONGS = {
    "waddle": mod("Waddle", 6, 132, [
        pattern(["C", "Am", "F", "G"], REST, True, REED, True),
        pattern(["C", "Am", "F", "G"],
                "E-3 . G-3 . E-3 D-3 C-3 .  C-3 . E-3 . A-2 . x .  A-2 . C-3 . F-3 E-3 C-3 .  D-3 . B-2 . G-2 . x .", True, REED, True),
        pattern(["C", "Am", "Dm", "G"],
                "G-3 . E-3 . G-3 A-3 G-3 .  E-3 . C-3 . E-3 . x .  F-3 . A-3 . F-3 E-3 D-3 .  G-3 F-3 D-3 B-2 G-2 . x .", True, REED, True),
        pattern(["F", "G", "Em", "Am"],
                "A-3 . . C-3 F-3 . A-3 .  G-3 . . D-3 G-3 . B-3 .  B-3 . G-3 . E-3 . G-3 .  A-3 . E-3 . C-3 . x .", True, BELL, True),
    ], [0, 1, 2, 1, 2, 3, 3, 1, 2, 0]),
    "ice-floe": mod("Ice floe", 7, 100, [
        pattern(["Am", "F", "C", "G"], REST, False, BELL, False),
        pattern(["Am", "F", "C", "G"],
                "E-3 . . . C-3 . B-2 .  A-2 . . . C-3 . . .  G-3 . . . E-3 . D-3 .  D-3 . . . B-2 . . .", False, BELL, False),
        pattern(["Am", "F", "C", "G"],
                "A-3 . . G-3 E-3 . . .  F-3 . . E-3 C-3 . . .  E-3 . . D-3 C-3 . E-3 .  D-3 . . . . . . .", True, BELL, False),
        pattern(["Dm", "Am", "Bb", "G"],
                "F-3 . . . A-3 . . .  E-3 . . . C-3 . . .  D-3 . . . F-3 . . .  G-3 . F-3 . D-3 . B-2 .", True, BELL, False),
    ], [0, 1, 1, 2, 2, 3, 3, 2, 1, 0]),
}


if __name__ == "__main__":
    folder = Path(sys.argv[1])
    folder.mkdir(parents=True, exist_ok=True)
    for name, data in SONGS.items():
        (folder / f"{name}.mod").write_bytes(data)

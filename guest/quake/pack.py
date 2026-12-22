#!/usr/bin/env python3
"""Makes PicOS's smaller LibreQuake data: pack.py librequake-lite.zip out.pak

Joins the two data files and leaves out coloured lights and QuakeWorld, which this
Quake cannot use. Sounds become 11 kHz and 8 bit, as in the original Quake. Our keys
go at the end of default.cfg, where the player's own config.cfg still overrides them."""
import array, struct, sys, zipfile
from pathlib import Path

RATE = 11025


def entries(pak):
    magic, at, size = struct.unpack("<4sII", pak[:12])
    assert magic == b"PACK"
    for i in range(at, at + size, 64):
        start, length = struct.unpack_from("<II", pak, i + 56)
        yield pak[i:i + 56].split(b"\0")[0].decode(), pak[start:start + length]


def smaller_sound(wav):
    chunks, at = {}, 12
    while at + 8 <= len(wav):
        kind, size = struct.unpack_from("<4sI", wav, at)
        chunks.setdefault(kind, wav[at + 8:at + 8 + size])
        at += 8 + size + size % 2
    form, channels, rate, _, _, bits = struct.unpack_from("<HHIIHH", chunks[b"fmt "])
    assert form == 1 and channels == 1 and bits in (8, 16)
    data = chunks[b"data"]
    if bits == 8:
        samples = [(x - 128) * 256 for x in data]
    else:
        samples = array.array("h", data[:len(data) // 2 * 2])
    step = rate / RATE
    out = bytearray()
    for i in range(int(len(samples) / step)):
        part = samples[int(i * step):max(int((i + 1) * step), int(i * step) + 1)]
        out.append(max(0, min(255, round(sum(part) / len(part) / 256) + 128)))
    body = b"fmt " + struct.pack("<IHHIIHH", 16, 1, 1, RATE, RATE, 1, 8)
    if b"cue " in chunks:  # a looping sound: where to go back to
        loop = round(struct.unpack_from("<I", chunks[b"cue "], 24)[0] / step)
        body += b"cue " + struct.pack("<IIII4sIII", 28, 1, 1, loop, b"data", 0, 0, loop)
    body += b"data" + struct.pack("<I", len(out)) + out + b"\0" * (len(out) % 2)
    return b"RIFF" + struct.pack("<I", 4 + len(body)) + b"WAVE" + body


def main(source, target):
    files = {}
    with zipfile.ZipFile(source) as z:
        for name in ("lite/id1/pak0.pak", "lite/id1/pak1.pak"):
            files.update(entries(z.read(name)))
    out, directory = bytearray(12), b""
    for name, data in files.items():
        if name.endswith(".lit") or name == "qwprogs.dat":
            continue
        if name.endswith(".wav"):
            data = smaller_sound(data)
        if name == "default.cfg":
            data += (Path(__file__).parent / "keys.cfg").read_bytes()
        directory += name.encode().ljust(56, b"\0") + struct.pack("<II", len(out), len(data))
        out += data + bytes(-len(data) % 4)
    out[:12] = struct.pack("<4sII", b"PACK", len(out), len(directory))
    Path(target).write_bytes(out + directory)


main(*sys.argv[1:])

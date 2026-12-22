"""The built files are valid pictures and valid ZIPs with the right parts."""
import subprocess, sys, zipfile
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
import art as artwork
import build

path = ROOT / "dist/picos.png"
parts = build.load_parts()

img = Image.open(path)
img.load()
still = Image.open(ROOT / "art.png")
assert img.size == still.size and img.convert("RGB").tobytes() == still.convert("RGB").tobytes()
Image.open(path).verify()
print("PASS opens as the artwork, chunk checksums good")

gif = Image.open(ROOT / "dist/picos.gif")
frames = artwork.frames()
assert gif.n_frames == len(frames) and gif.info["loop"] == 0
for n, (picture, delay) in enumerate(frames):
    gif.seek(n)
    assert gif.convert("RGB").tobytes() == artwork.enlarge(picture).tobytes(), f"frame {n}"
    assert gif.info["duration"] == delay * 10
print(f"PASS GIF plays all {len(frames)} frames exactly")

for name in ("picos.png", "picos.gif", "picos.iso"):
    file = ROOT / "dist" / name
    r = subprocess.run(["unzip", "-t", str(file)], capture_output=True, text=True)
    assert r.returncode == 0 and "warning" not in (r.stdout + r.stderr).lower(), r.stdout + r.stderr
    with zipfile.ZipFile(file) as z:
        assert sorted(z.namelist()) == sorted(parts)
        for n in parts:
            assert z.read(n) == parts[n], n
    print(f"PASS {name}: unzip -t clean, parts identical to their sources")

for name, again in build.build_all().items():
    assert again == (ROOT / "dist" / name).read_bytes(), name
print("PASS builds are reproducible")

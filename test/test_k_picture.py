"""A person's own photo becomes the cover of a PicOS that is still a picture, a page and a ZIP.

The new file starts from disk and over http, and makes another one in its turn."""
import base64, io, random, subprocess, sys, tempfile, time, zipfile
from pathlib import Path
from PIL import Image

from browser import ROOT, SLOW, browser, check_boot, for_each_browser, page, server, wait_shell
from test_a_page import DROP, click, close_panel, wait_page

sys.path.insert(0, str(ROOT))
import build


def photo(width, height, kind="JPEG", **more):
    """Noise over a slope, so that the file has every kind of byte. The left side is red."""
    rnd = random.Random(width)
    small = Image.frombytes("RGB", (64, 48), bytes(
        v for y in range(48) for x in range(64) for v in ((250, 20, 20) if x < 16 else (rnd.randrange(256), y * 5, x * 4))))
    out = io.BytesIO()
    small.resize((width, height)).save(out, kind, **more)
    return list(out.getvalue())


def make(d, name, data):
    """Drop a picture on the page, press the button, and catch what would be downloaded."""
    page(d, "window.madeName = window.made64 = ''; picosUI.download = (name, data) => { const r = new FileReader();"
            "r.onload = () => { window.madeName = name; window.made64 = r.result.split(',')[1]; }; r.readAsDataURL(new Blob([data])); }; 0")
    d.execute_script(DROP.replace("arguments[0])", "arguments[0], { type: arguments[2] })"), name, data,
                     "image/" + name.rsplit(".", 1)[1].replace("jpg", "jpeg"))
    wait_page(d, "document.querySelector('#cover')?.naturalWidth", "no preview")
    click(d, "#make")
    end = time.time() + 60 * SLOW
    while not (made := page(d, "window.made64")):
        assert time.time() < end, d.execute_script("return document.querySelector('#made').textContent")
        time.sleep(0.3)
    said = d.execute_script("return document.querySelector('#made').textContent")
    assert page(d, "window.madeName") == name.rsplit(".", 1)[0] + "-picos.png" and "Saved as" in said, said
    close_panel(d)
    return base64.b64decode(made)


def inspect(raw, size):
    """It opens as the photo, without the camera's notes, and as a complete ZIP."""
    Image.open(io.BytesIO(raw)).verify()
    picture = Image.open(io.BytesIO(raw))
    picture.load()
    assert picture.size == size, picture.size
    assert not picture.getexif() and b"SECRET PLACE" not in raw
    assert b"<" not in raw[:41], "a tag could open before the page"
    parts = build.load_parts()
    with zipfile.ZipFile(io.BytesIO(raw)) as z:
        assert sorted(z.namelist()) == sorted(parts)
        for n in parts:
            assert z.read(n) == parts[n], n
    return picture.convert("RGB")


def check(name):
    with tempfile.TemporaryDirectory() as tmp, server(tmp) as url, browser(name) as d:
        d.get((ROOT / "dist/picos.html").as_uri())
        wait_shell(d)
        # A photo lying on its side, as phones take them, and larger than a cover gets
        exif = Image.Exif()
        exif[0x0112], exif[0x010E] = 6, "SECRET PLACE"
        first = make(d, "holiday.jpg", photo(3000, 2000, exif=exif))
        picture = inspect(first, (853, 1280))
        red = picture.getpixel((400, 60))
        assert red[0] > 200 and red[1] < 60, f"the photo is not upright: {red}"
        # 60 pixels: that number is "<" in the file
        second = make(d, "tiny.png", photo(60, 60, "PNG"))
        inspect(second, (59, 59))

        file = Path(tmp) / "holiday-picos.html"
        file.write_bytes(first)
        r = subprocess.run(["unzip", "-t", file], capture_output=True, text=True)
        assert r.returncode == 0 and "warning" not in (r.stdout + r.stderr).lower(), r.stdout + r.stderr
        d.get(file.as_uri())
        disk = check_boot(d)
        third = make(d, "again.png", photo(200, 100, "PNG"))
        inspect(third, (200, 100))
        (Path(tmp) / "again.html").write_bytes(third)
        d.get(url + "/again.html")
        http = check_boot(d)
        # A picture can still go to Linux instead
        d.execute_script(DROP.replace("arguments[0])", "arguments[0], { type: 'image/png' })"), "keep.png", photo(20, 20, "PNG"))
        wait_page(d, "document.querySelector('#keep')", "no choice")
        click(d, "#keep")
        wait_page(d, "document.querySelector('.notice')?.textContent.includes('/mnt/keep.png')", "not in /mnt")
        return f"PASS picture, {name}: upright, no camera notes, started from disk in {disk:.1f}s and over http in {http:.1f}s, made another"


if __name__ == "__main__":
    for_each_browser(check)

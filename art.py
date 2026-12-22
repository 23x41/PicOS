"""Draws the artwork, a penguin under a big moon: art.png, and frames for the GIF."""
import math, random
from pathlib import Path
from PIL import Image, ImageChops, ImageDraw

W, H, SCALE = 240, 150, 5


def draw(wave=0, blink=False, twinkle=None):
    """One picture. wave: 0 flipper down, 1 half up, 2 up. twinkle: a number picks which stars dim."""
    rnd = random.Random(23)
    img = Image.new("RGB", (W, H))
    px = img.load()
    d = ImageDraw.Draw(img)

    SKY = [(11, 13, 26), (22, 20, 48), (42, 28, 74), (78, 38, 98), (128, 54, 110), (190, 84, 110), (240, 136, 104)]
    BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]
    for y in range(H):
        t = min(y / 112, 1) ** 1.3 * (len(SKY) - 1)
        for x in range(W):
            i = int(t) + (t % 1 > (BAYER[y % 4][x % 4] + .5) / 16)
            px[x, y] = SKY[min(i, len(SKY) - 1)]
    for star in range(110):
        color = rnd.choice([(255, 255, 255), (160, 170, 220), (110, 110, 170)])
        at = rnd.randrange(W), int(rnd.random() ** 1.6 * 80)
        px[at] = (78, 38, 98) if twinkle is not None and star % 9 == twinkle else color

    d.ellipse((132, 16, 192, 76), fill=(255, 236, 190))
    for x, y, r in ((150, 34, 6), (172, 48, 8), (155, 60, 4), (174, 28, 3)):
        d.ellipse((x - r, y - r, x + r, y + r), fill=(240, 208, 160))

    def ridge(base, height, color, seed, cap=None):
        r = random.Random(seed)
        waves = [(r.uniform(.02, .16), r.uniform(0, 6.3), r.uniform(.3, 1)) for _ in range(6)]
        for x in range(W):
            top = base - height * sum(a * abs(math.sin(f * x / 2 + p)) for f, p, a in waves) / 3
            d.line((x, top, x, H), fill=color)
            if cap:
                d.line((x, top, x, top + 2 + (x * 7 % 3)), fill=cap)

    ridge(112, 38, (70, 44, 104), 4, (214, 160, 190))
    ridge(118, 20, (38, 28, 70), 9)
    d.rectangle((0, 121, W, H), fill=(188, 206, 236))
    for y in range(121, H):
        for x in range(W):
            if (y - 121) / 34 * 16 > BAYER[y % 4][x % 4] + 3:
                px[x, y] = (132, 152, 206)

    # Penguin
    BLACK, WHITE, ORANGE = (14, 14, 28), (244, 246, 255), (255, 170, 50)
    d.ellipse((50, 130, 100, 138), fill=(96, 112, 172))
    d.ellipse((56, 127, 73, 135), fill=ORANGE)
    d.ellipse((77, 127, 94, 135), fill=ORANGE)
    d.ellipse((52, 80, 98, 133), fill=BLACK)
    d.polygon([(56, 92), (43, 118), (47, 121), (60, 108)], fill=BLACK)
    d.polygon([[(94, 92), (107, 118), (103, 121), (90, 108)],
               [(92, 90), (117, 98), (116, 103), (91, 106)],
               [(88, 98), (113, 73), (117, 77), (94, 111)]][wave], fill=BLACK)
    d.ellipse((60, 92, 90, 131), fill=WHITE)
    d.ellipse((58, 60, 92, 96), fill=BLACK)
    d.ellipse((64, 69, 75, 84), fill=WHITE)
    d.ellipse((75, 69, 86, 84), fill=WHITE)
    d.rectangle((70, 75, 72, 79), fill=BLACK)
    d.rectangle((78, 75, 80, 79), fill=BLACK)
    if blink:
        d.rectangle((64, 69, 86, 82), fill=BLACK)
        d.line((67, 77, 72, 77), fill=WHITE)
        d.line((78, 77, 83, 77), fill=WHITE)
    d.polygon([(68, 83), (82, 83), (75, 91)], fill=ORANGE)
    return img


def frames():
    """The GIF's loop, as (picture, hundredths of a second)."""
    rest = [(draw(twinkle=t), 45) for t in range(4)]
    return (rest + [(draw(blink=True, twinkle=4), 12), (draw(twinkle=4), 60)]
            + [(draw(wave=w, twinkle=5 + n // 3), 14) for n, w in enumerate([1, 2, 1, 2, 1, 2, 1])]
            + [(draw(twinkle=8), 60), (draw(blink=True, twinkle=8), 12), (draw(), 60)])


def enlarge(img):
    return img.resize((img.width * SCALE, img.height * SCALE), Image.NEAREST)


if __name__ == "__main__":
    enlarge(draw()).quantize(64, dither=Image.Dither.NONE).save(Path(__file__).with_name("art.png"), optimize=True)

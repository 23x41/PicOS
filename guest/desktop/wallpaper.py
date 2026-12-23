"""Turns PicOS's artwork into the desktop's background: 4 bits a pixel, as a C array."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import art

# The same colours as in desktop.h and draw.c
COLOURS = [(14, 14, 28), (190, 60, 72), (58, 158, 92), (232, 146, 48), (48, 38, 88), (124, 56, 112), (44, 150, 176), (190, 206, 236),
           (88, 98, 146), (238, 112, 104), (128, 222, 134), (255, 236, 190), (130, 152, 208), (218, 162, 194), (128, 228, 238), (244, 246, 255)]
BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]
W, H = 214, 150  # shown three times as large


def distance(a, b):
    return sum((x - y) ** 2 * weight for x, y, weight in zip(a, b, (3, 5, 2)))


def mix(color):
    """The two colours that come closest to this one when mixed, and how much of the second (0 to 16)."""
    best = min(range(16), key=lambda i: distance(COLOURS[i], color))
    if distance(COLOURS[best], color) < 500:
        return best, best, 0
    options = ((distance([x + (y - x) * n / 16 for x, y in zip(COLOURS[a], COLOURS[b])], color) + distance(COLOURS[a], COLOURS[b]) / 12, a, b, n)
               for a in range(16) for b in range(a + 1, 16) for n in range(0, 17, 2))
    return min(options)[1:]


picture, known, pixels = art.draw(), {}, []
for y in range(H):
    for x in range(W):
        color = picture.getpixel((x, y))
        a, b, n = known.get(color) or known.setdefault(color, mix(color))
        pixels.append(b if BAYER[y % 4][x % 4] < n else a)
print("static const unsigned char artwork[%d] = {" % (W * H // 2))
packed = [str(pixels[i] | pixels[i + 1] << 4) for i in range(0, len(pixels), 2)]
for i in range(0, len(packed), 32):
    print(",".join(packed[i:i + 32]) + ",")
print("};")

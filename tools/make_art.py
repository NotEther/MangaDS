"""Draws the HOME Menu icon and banner in the app's own print style, and cuts the banner jingle
from the menu tune. Usage: make_art.py FONT.ttf SOUND.raw   (raw 22050 Hz from the core test)"""
import sys, wave, array
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

BG, TONE, PAPER, INK = (18, 32, 42), (44, 74, 90), (244, 248, 243), (18, 32, 42)
PINK, CYAN = (255, 92, 122), (79, 190, 196)
out = Path(__file__).parent.parent / "assets"
S = 8  # drawn large, then scaled down for smooth edges

def halftone(d, x0, y0, x1, y1, step, color):
    for row, y in enumerate(range(y0, y1, step)):
        for x in range(x0 + (step if row % 2 else 0), x1, step * 2):
            r = step * 0.95 * ((x - x0) + (y - y0)) / ((x1 - x0) + (y1 - y0))
            d.ellipse((x - r, y - r, x + r, y + r), fill=color)

def pages(d, x, y, w, h, u):
    """An open book whose two pages are also the two screens."""
    lean = u * 2
    def panel(a, b, c, e, fill): d.polygon([(a + lean, b), (c + lean, b), (c, e), (a, e)], fill=fill)
    panel(x + u * 1.5, y + u * 1.5, x + w + u * 1.5, y + h + u * 1.5, CYAN)   # misprinted colour
    panel(x, y, x + w, y + h, PINK)
    g = u * 1.6
    panel(x + g, y + g, x + w - g, y + h / 2 - g / 3, PAPER)
    mid = x + w * 0.46
    panel(x + g, y + h / 2 + g / 3, mid - g / 3, y + h - g, PAPER)
    panel(mid + g / 3, y + h / 2 + g / 3, x + w - g, y + h - g, PAPER)
    # A speech bubble and speed lines, drawn as simple ink shapes.
    bx, by = x + w * 0.60, y + h * 0.25
    d.ellipse((bx - w * .22, by - h * .13, bx + w * .22, by + h * .13), outline=INK, width=int(u * 1.1))
    for i in (-1, 0, 1): d.ellipse((bx + i * w * .11 - u * .9, by - u * .9, bx + i * w * .11 + u * .9, by + u * .9), fill=INK)
    for i in range(5):
        yy = y + h * 0.60 + i * h * 0.066
        d.line((mid + g * 1.2, yy, x + w - g * 1.6, yy - h * .03), fill=INK, width=int(u * .8))
    d.polygon([(x + g * 1.5, y + h - g * 1.5), (x + w * .24, y + h * .60), (mid - g, y + h - g * 1.5)], fill=INK)

im = Image.new("RGB", (48 * S, 48 * S), BG); d = ImageDraw.Draw(im)
halftone(d, 0, 0, 48 * S, 48 * S, 3 * S, TONE)
pages(d, 8 * S, 6 * S, 29 * S, 35 * S, S)
im.resize((48, 48), Image.LANCZOS).save(out / "icon.png")

S = 4
im = Image.new("RGBA", (256 * S, 128 * S), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
d.polygon([(14 * S, 8 * S), (252 * S, 8 * S), (242 * S, 120 * S), (4 * S, 120 * S)], fill=BG + (255,))
mask = im.split()[3].copy()
dots = Image.new("RGBA", im.size, (0, 0, 0, 0))
halftone(ImageDraw.Draw(dots), 80 * S, 20 * S, 256 * S, 124 * S, 4 * S, TONE + (255,))
im.paste(dots, (0, 0), Image.composite(dots.split()[3], Image.new("L", im.size, 0), mask))
pages(d, 22 * S, 18 * S, 66 * S, 88 * S, 2 * S)
f = ImageFont.truetype(sys.argv[1], 26 * S)
for dx, c in ((2, CYAN), (0, PAPER)): d.text((172 * S + dx * S, 56 * S + dx * S), "MangaDS", font=f, fill=c + (255,), anchor="mm")
d.polygon([(113 * S, 78 * S), (231 * S, 78 * S), (230.6 * S, 82 * S), (112.6 * S, 82 * S)], fill=PINK + (255,))
im.resize((256, 128), Image.LANCZOS).save(out / "banner.png")

pcm = array.array("h", Path(sys.argv[2]).read_bytes()[:int(22050 * 2.6) * 2])
n = len(pcm)
for i in range(n): pcm[i] = int(pcm[i] * min(1, (n - i) / (22050 * 1.2)))
with wave.open(str(out / "banner.wav"), "wb") as w:
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(22050); w.writeframes(pcm.tobytes())

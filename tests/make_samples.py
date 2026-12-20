"""Creates synthetic manga-like CBZ files for tests. Usage: make_samples.py OUTDIR"""
import io, sys, zipfile
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

out = Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
LINES = ["I CAN'T BELIEVE", "YOU READ THIS", "ON A 3DS!"]

def page(n, w=1100, h=1650, mode="L"):
    im = Image.new("RGB", (w, h), "white"); d = ImageDraw.Draw(im)
    font = ImageFont.load_default(size=h * 11 // 700)  # capitals ~1.1% of page height
    m = w // 22
    for b in [(m, m, w-m, h//3), (m, h//3+20, w//2-10, h*2//3),
              (w//2+10, h//3+20, w-m, h*2//3), (m, h*2//3+20, w-m, h-m)]:
        d.rectangle(b, outline="black", width=6)
        for x in range(b[0]+20, b[2]-80, 12):
            d.line((x, b[3]-140, x+60, b[3]-12), fill=(110, 110, 110), width=2)
        cx, cy = (b[0]+b[2])//2, b[1]+h//11
        d.ellipse((cx-w//6, cy-h//16, cx+w//6, cy+h//16), fill="white", outline="black", width=4)
        for i, t in enumerate(LINES):
            d.text((cx, cy+(i-1)*h//45), t, fill="black", font=font, anchor="mm")
    d.text((w//2, h-m//2), f"PAGE {n}", fill="black", font=font, anchor="mm")
    return im.convert(mode)

def enc(im, fmt, **k):
    b = io.BytesIO(); im.save(b, fmt, **k); return b.getvalue()

with zipfile.ZipFile(out/"sample.cbz", "w") as z:
    z.writestr("ComicInfo.xml", "<x/>"); z.writestr("__MACOSX/._page1.jpg", "junk")
    z.writestr("page10.jpg", enc(page(10), "JPEG", quality=88))
    z.writestr("page2.jpg", enc(page(2, mode="RGB"), "JPEG", quality=88))
    z.writestr("page1.jpg", enc(page(1), "JPEG", quality=88))
    z.writestr("page3.png", enc(page(3), "PNG"), zipfile.ZIP_DEFLATED)
    z.writestr("page4.webp", enc(page(4, mode="RGB"), "WEBP", quality=85))
    z.writestr("page5.png", enc(page(5, mode="RGBA"), "PNG"))
    z.writestr("page6.jpg", enc(page(6, 2200, 1650), "JPEG"))  # double spread
    z.writestr("page7.jpg", enc(page(7, 1100, 1900), "JPEG"))  # taller than the screens
    z.writestr("page8.jpg", enc(page(8, 2000, 3000), "JPEG", progressive=True, quality=92))
    z.writestr("page9.jpg", b"\xff\xd8broken")
good = (out/"sample.cbz").read_bytes()
(out/"truncated.cbz").write_bytes(good[:len(good)//2])
(out/"notzip.cbz").write_bytes(b"Rar!" + b"\0"*500)

# A small library for the interface test.
import shutil
lib = out/"lib"/"manga"
shutil.rmtree(out/"lib", ignore_errors=True)
def cover(title, hue, w=1100, h=1600):
    im = Image.new("HSV", (w, h), (hue, 150, 225)).convert("RGB"); d = ImageDraw.Draw(im)
    d.polygon([(0, h), (w, h//3), (w, h)], fill=Image.new("HSV", (1, 1), ((hue+110) % 256, 170, 120)).convert("RGB").getpixel((0, 0)))
    d.ellipse((w//4, h//3, w*3//4, h*2//3), fill="white", outline="black", width=14)
    d.text((w//2, h//7), title, fill="white", stroke_width=10, stroke_fill="black",
           font=ImageFont.load_default(size=170), anchor="mm")
    return im
books = ["Akira 1", "Blue Box", "Blame! Master Edition Volume 1 Long Title", "Dorohedoro 3", "Frieren 2",
         "Monster 10", "Monster 9", "Planetes", "Yotsuba 4", "Vinland 1", "Pluto 2", "Nana 7"]
files = {f"{b}.cbz": b for b in books} | {f"Berserk/Berserk Volume {i}.cbz": f"Vol {i}" for i in (1, 2)}
for k, (path, title) in enumerate(files.items()):
    (lib/path).parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(lib/path, "w") as z:
        z.writestr("000.jpg", enc(cover(title[:8], k*37 % 256), "JPEG", quality=90))
        for n in (1, 2, 3): z.writestr(f"{n:03}.png", enc(page(n), "PNG"))
(lib/"Empty").mkdir()

# A long-strip book, like a webtoon chapter: tall pages of different heights.
def strip(n, w, h):
    im = Image.new("RGB", (w, h), "white"); d = ImageDraw.Draw(im)
    for y in range(0, h, 150):
        d.rectangle((40, y + 20, w - 40, y + 130), outline="black", width=5)
        d.text((w // 2, y + 75), f"{n}.{y // 150}", fill="black", font=ImageFont.load_default(size=60), anchor="mm")
    return im
with zipfile.ZipFile(out/"lib"/"strip.cbz", "w") as z:
    for n, (w, h) in enumerate([(800, 2400), (800, 3200), (800, 1600), (720, 2400), (800, 9000), (800, 2000)], 1):
        z.writestr(f"{n:02}.jpg", enc(strip(n, w, h), "JPEG", quality=80))
(lib/"zz broken.cbz").write_bytes(b"not a zip" * 50)

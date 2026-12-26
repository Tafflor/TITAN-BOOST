"""Erzeugt assets/titanboost.ico. Aufruf: python scripts/make_icon.py"""
from pathlib import Path
from PIL import Image, ImageDraw

S = 1024
grad = Image.new("RGB", (S, S))
px = grad.load()
a, b = (57, 135, 229), (124, 77, 255)
for y in range(S):
    for x in range(S):
        t = (x + y) / (2 * S)
        px[x, y] = tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(3))
img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
d = ImageDraw.Draw(img)
d.rounded_rectangle((32, 32, S - 32, S - 32), 220, fill=(20, 23, 30, 255))
mask = Image.new("L", (S, S), 0)
ImageDraw.Draw(mask).polygon([(600, 140), (270, 570), (480, 570), (420, 884), (754, 440), (540, 440)], fill=255)
img.paste(grad, (0, 0), mask)
out = Path(__file__).resolve().parent.parent / "assets"
img.save(out / "titanboost.ico", sizes=[(n, n) for n in (16, 20, 24, 32, 40, 48, 64, 128, 256)])
img.resize((256, 256), Image.LANCZOS).save(out / "titanboost.png")

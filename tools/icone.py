#!/usr/bin/env python3
"""Icône d'OpenTP (dessin original : grande roue et chapiteau sur un ciel). Écrit res/icone.png (1024 × 1024)."""
import math, os
from PIL import Image, ImageDraw
S = 1024
img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
sky = Image.new("RGBA", (S, S))
for y in range(S):                                   # ciel : bleu vers orange
    t = y / S
    sky.paste((int(70 + 180 * t), int(150 + 60 * t), int(235 - 120 * t), 255), (0, y, S, y + 1))
mask = Image.new("L", (S, S), 0)
ImageDraw.Draw(mask).rounded_rectangle((40, 40, S - 40, S - 40), 200, fill=255)
img.paste(sky, (0, 0), mask)
d = ImageDraw.Draw(img)
d.ellipse((620, 120, 780, 280), fill=(255, 236, 150, 255))                       # soleil
cx, cy, R = 380, 470, 270                            # grande roue
d.line((cx, cy, cx - 170, 860), fill=(90, 70, 60, 255), width=26)
d.line((cx, cy, cx + 170, 860), fill=(90, 70, 60, 255), width=26)
d.ellipse((cx - R, cy - R, cx + R, cy + R), outline=(245, 245, 250, 255), width=22)
cols = [(230, 60, 60), (250, 190, 40), (60, 170, 80), (60, 120, 220), (200, 80, 200), (240, 120, 40), (40, 190, 200), (230, 80, 130)]
for k in range(8):
    a = k * math.pi / 4
    x, y = cx + R * math.cos(a), cy + R * math.sin(a)
    d.line((cx, cy, x, y), fill=(245, 245, 250, 255), width=10)
    d.rounded_rectangle((x - 42, y - 10, x + 42, y + 62), 14, fill=cols[k] + (255,), outline=(60, 40, 40, 255), width=6)
d.ellipse((cx - 36, cy - 36, cx + 36, cy + 36), fill=(200, 60, 60, 255))
d.rectangle((40, 840, S - 40, S - 40), fill=(80, 170, 70, 255))                 # pelouse
d.rounded_rectangle((40, 840, S - 40, S - 40), 0, fill=(80, 170, 70, 255))
img.putalpha(Image.composite(img.getchannel("A"), Image.new("L", (S, S), 0), mask))
tx, ty, w = 735, 610, 195                            # chapiteau rayé
for k in range(8):
    c = (230, 50, 50, 255) if k % 2 == 0 else (250, 245, 235, 255)
    x0 = tx - w + k * w / 4
    d.polygon([(tx, ty), (x0, ty + 150), (x0 + w / 4, ty + 150)], fill=c)
    d.rectangle((x0, ty + 150, x0 + w / 4, 880), fill=c)
d.polygon([(tx - 50, 880), (tx, 760), (tx + 50, 880)], fill=(60, 30, 30, 255))
d.line((tx, ty, tx, ty - 70), fill=(90, 70, 60, 255), width=10)
d.polygon([(tx, ty - 70), (tx + 70, ty - 50), (tx, ty - 30)], fill=(250, 190, 40, 255))
out = os.path.join(os.path.dirname(__file__), "..", "res", "icone.png")
img.save(out)
print("écrit", os.path.normpath(out))

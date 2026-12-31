"""Draws src/backdrop.ico: two overlapping screens, drawn afresh at every size so small ones stay sharp."""
import sys
from pathlib import Path
from PIL import Image, ImageDraw

SIZES = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256]
BACK, FRONT, LINE = (200, 146, 216, 255), (255, 255, 255, 255), (29, 29, 31, 255)


def icon(n):
    k = 16                                             # drawn 16 times larger, then shrunk
    im = Image.new("RGBA", (n * k, n * k), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    u = n / 20                                         # the logo is drawn on a 20-unit grid
    snap = lambda v: round(v * u) * k                  # edges land on whole pixels
    line = max(1, round(1.2 * u)) * k
    r = 2.2 * u * k
    d.rounded_rectangle([snap(1), snap(2), snap(14.5) - 1, snap(12.5) - 1], r, fill=BACK)
    x0, y0, x1, y1 = snap(5.5), snap(7), snap(19), snap(18)
    d.rounded_rectangle([x0, y0, x1 - 1, y1 - 1], r + line / 2, fill=LINE)
    d.rounded_rectangle([x0 + line, y0 + line, x1 - line - 1, y1 - line - 1], max(1, r - line / 2), fill=FRONT)
    return im.resize((n, n), Image.BOX)


here = Path(__file__).resolve().parent.parent
all_ = [icon(n) for n in SIZES]
all_[-1].save(here / "src" / "backdrop.ico", sizes=[(n, n) for n in SIZES], append_images=all_[:-1])
if len(sys.argv) > 1:                                  # a sheet to look at: every size on a dark and a light strip
    w = sum(n + 12 for n in SIZES) + 12
    sheet = Image.new("RGBA", (w, 560), (32, 32, 32, 255))
    sheet.paste((243, 243, 243, 255), (0, 280, w, 560))
    x = 12
    for im in all_:
        for y in (12, 292):
            sheet.alpha_composite(im, (x, y))
        x += im.width + 12
    sheet.save(sys.argv[1])

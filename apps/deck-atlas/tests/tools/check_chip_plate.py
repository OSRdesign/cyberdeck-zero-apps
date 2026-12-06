#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The GPS chip's plate is one even fill (0.3.1~draft.2): no darker or lighter rectangle behind a part of it.

    python3 check_chip_plate.py <headless out dir>      (needs Pillow)

For every size of every scene qa-chip-*, in 01-map.png: the plate's exact colour (0x2B2B2B, an opaque fill) is looked for in the chip's corner
(the left 45 % under the header); its bounding box is taken; the first and the last row of that colour (inside the outline), between the corners, must
hold that colour and nothing else along the whole width. A plate drawn at less than full opacity shows the map through it, and a tile
edge or a road under the chip then reads as a darker rectangle (seen on the seveninch with the 80 % plate of 0.3.0 and 0.3.1~draft.1);
a child object with its own background behind the sign would fail the same way. Exit status 1 on a miss."""
import glob, os, sys
from PIL import Image

PLATE = (0x2B, 0x2B, 0x2B)


def check(path):
    im = Image.open(path).convert("RGB")
    w, h = im.size
    px = im.load()
    top, bot, right = int(h * 0.08), int(h * 0.45), int(w * 0.45)
    rows = {}   # y -> the x of its plate-coloured pixels
    for y in range(top, bot):
        r = [x for x in range(right) if px[x, y] == PLATE]
        if len(r) >= 20:
            rows[y] = r
    if not rows:
        return "no plate colour found"
    ys_sorted = sorted(rows)
    last = [ys_sorted[-1]]   # the chip is the lowest block of rows (the "overzoom" badge above it has the same colour)
    for y in reversed(ys_sorted[:-1]):
        if y == last[-1] - 1:
            last.append(y)
        else:
            break
    y0, y1 = min(last), max(last)
    xs = [x for y in last for x in rows[y]]
    x0, x1 = min(xs), max(xs)
    if x1 - x0 < 60 or y1 - y0 < 16:
        return "the plate's box is only %dx%d" % (x1 - x0 + 1, y1 - y0 + 1)
    inset = max(12, (y1 - y0) // 3)
    for row in (y0, y1):   # the first and last rows inside the outline: no glyph reaches them
        bad = [x for x in range(x0 + inset, x1 - inset + 1) if max(abs(px[x, row][i] - PLATE[i]) for i in range(3)) > 3]   # 3 levels: an antialiased edge of a glyph
        if bad:
            return "row %d of the plate is not one fill: %d of %d pixels differ (first at x=%d: %s)" % (
                row, len(bad), x1 - x0 - 2 * inset + 1, bad[0], px[bad[0], row])
    return ""


def main():
    out = sys.argv[1]
    fails = 0
    n = 0
    for path in sorted(glob.glob(os.path.join(out, "qa-chip-*", "*x*", "01-map.png"))):
        n += 1
        msg = check(path)
        name = os.path.relpath(path, out)
        if msg:
            fails += 1
            print("FAIL %s: %s" % (name, msg))
    print("chip plate: %d shot(s), %d failure(s)" % (n, fails))
    return 1 if fails or n == 0 else 0


if __name__ == "__main__":
    sys.exit(main())

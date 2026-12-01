#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Pixel check of the shots of the Music folders scenes (0.8.3). Standard library only.

qa-folders-line*.scene (480x320): the buttons are one line of equal buttons 8 px apart, and the selected row's highlight is as
high as a row and wholly between the heading and the buttons (or the share's bar).

qa-folders-reveal*.scene (every size): the selected row's highlight, in a column at the panel's left edge, is one block as high
as in the scene's first shot (a row cut by the list's end is lower, a hidden one is not there). The shots named *browse*
follow a drag, where the row may be anywhere; they are not checked.

    python3 tests/check_folders_line.py <the harness's out folder>
"""
import glob
import os
import struct
import sys
import zlib

LIST_BG, ROW_SEL, CREAM = (0x1B, 0x1E, 0x1E), (0x2A, 0x2A, 0x2A), (0xDC, 0xD4, 0xBD)
PANEL_X0, PANEL_X1 = 8, 472
LIST_TOP, LIST_BOTTOM = 74, 262          # the list above the button line
BAR_TOP, BAR_LIST_BOTTOM = 254, 248      # a selected share: its bar, the list above it
BUTTON_TOP, BUTTON_H = 270, 34
ROW_H = 44                               # two-line rows (a share is listed)
HEADER_H = 40


def read_png(path):
    data = open(path, "rb").read()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", path
    pos, idat, head = 8, b"", None
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            head = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    w, h, depth, colour = head[:4]
    assert depth == 8 and colour in (2, 6) and head[6] == 0, "unexpected PNG format: %s" % path
    bpp = 3 if colour == 2 else 4
    raw, rows, prev = zlib.decompress(idat), [], bytearray(w * bpp)
    for y in range(h):
        start = y * (w * bpp + 1)
        f, line = raw[start], bytearray(raw[start + 1:start + 1 + w * bpp])
        for i in range(len(line)):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + b) & 255
            elif f == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append([tuple(line[x * bpp:x * bpp + 3]) for x in range(w)])
        prev = line
    return w, h, rows


def near(a, b, off=2):  # the harness draws in 32 bit; a dimmed button is only 5 levels off the panel
    return all(abs(x - y) <= off for x, y in zip(a, b))


def runs(flags, first):
    out, start = [], None
    for i, on in enumerate(list(flags) + [False]):
        if on and start is None:
            start = i
        elif not on and start is not None:
            out.append((first + start, i - start))
            start = None
    return out


def check(path):
    w, h, px = read_png(path)
    errors = []
    if (w, h) != (480, 320):
        return ["not 480x320"]
    bar = near(px[BAR_TOP + 4][PANEL_X0 + 14], CREAM) and near(px[BAR_TOP + 4][240], CREAM)
    bottom = BAR_LIST_BOTTOM if bar else LIST_BOTTOM
    # the highlight, down a column left of every text and button
    sel = runs([near(px[y][PANEL_X0 + 2], ROW_SEL) for y in range(LIST_TOP, h)], LIST_TOP)
    if len(sel) != 1:
        errors.append("selected row: %d highlights %s" % (len(sel), sel))
    else:
        y, n = sel[0]
        if n != ROW_H or y + n > bottom:
            errors.append("selected row not whole: y %d..%d, the list ends at %d" % (y, y + n, bottom))
    if not bar:
        # a line across the buttons above their words, inside their rounded corners' height
        y = BUTTON_TOP + 7
        boxes = [r for r in runs([not near(px[y][x], LIST_BG) for x in range(PANEL_X0 + 2, PANEL_X1 - 2)], PANEL_X0 + 2)]
        n = len(boxes)
        if n not in (2, 3):
            errors.append("buttons: %d boxes %s" % (n, boxes))
        else:
            if max(b[1] for b in boxes) - min(b[1] for b in boxes) > 1:
                errors.append("buttons not equal: %s" % boxes)
            for a, b in zip(boxes, boxes[1:]):
                if abs(b[0] - (a[0] + a[1]) - 8) > 1:
                    errors.append("gap not 8 px: %s" % boxes)
        # one line only: the panel is empty between the list and the buttons, and under them
        for y0, y1 in ((LIST_BOTTOM, BUTTON_TOP), (BUTTON_TOP + BUTTON_H, 310)):
            for yy in range(y0, y1):
                if any(not near(px[yy][x], LIST_BG) for x in range(PANEL_X0 + 12, PANEL_X1 - 12)):
                    errors.append("something drawn at y %d, outside the one button line" % yy)
                    break
    return errors


def highlights(path):
    w, h, px = read_png(path)
    # the panel's left edge: the first column of the list's colour or the highlight's, halfway down the screen's upper half
    left = next(x for x in range(w) if near(px[h // 4][x], LIST_BG) or near(px[h // 4][x], ROW_SEL))
    return runs([near(px[y][left + 2], ROW_SEL) for y in range(HEADER_H, h)], HEADER_H)  # under the header (its Esc)


def check_reveal(folder):
    """One scene at one size: (path, errors) of every checked shot."""
    shots = sorted(p for p in glob.glob(os.path.join(folder, "*.png")) if "browse" not in os.path.basename(p))
    first = highlights(shots[0])
    if len(first) != 1:
        return [(shots[0], ["first entry: %d highlights %s" % (len(first), first)])]
    row = first[0][1]
    out = []
    for p in shots:
        found = highlights(p)
        ok = len(found) == 1 and found[0][1] == row
        out.append((p, [] if ok else ["selected row not whole: a row is %d px high, found %s" % (row, found)]))
    return out


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    shots = sorted(glob.glob(os.path.join(sys.argv[1], "qa-folders-line*", "480x320", "*.png")))
    reveal = sorted(glob.glob(os.path.join(sys.argv[1], "qa-folders-reveal*", "*x*", "")))
    if not shots or not reveal:
        sys.exit("shots of qa-folders-line* or qa-folders-reveal* are missing under %s" % sys.argv[1])
    results = [(p, check(p)) for p in shots]
    for folder in reveal:
        results += check_reveal(folder)
    failed = 0
    for p, errors in results:
        failed += bool(errors)
        print("%s %s %s" % ("FAIL" if errors else "PASS", os.path.relpath(p, sys.argv[1]), "; ".join(errors)))
    print("%d shots, %d failed" % (len(results), failed))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()

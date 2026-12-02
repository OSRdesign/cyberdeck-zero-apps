#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Writes the design QA variants of the scenes (the launcher's docs/dev/checklists/app-design-scenes.md) into a folder:

    python3 qa_scenes.py DEST SCENE...

qa-NAME.scene        the walk at the qa sizes: 640x480 800x480 480x480 720x720 480x800 480x640 (a scene of the
                     handwriting band keeps its portrait sizes);
qa-small-NAME.scene  the same walk at 480x320 at the 3.5in panel's density (ppmm 630); no band scene (a landscape
                     canvas has no band).

A step that a scene runs at named sizes only (`@640x480,... key|tap ...`) runs at 480x480 and 720x720 too when it runs
at 640x480: the walk is the same there. Assertions keep their own sizes. The compact320* scenes (already at that
density) are left out.
"""
import os
import re
import sys

QA = "640x480 800x480 480x480 720x720 480x800 480x640"


def main():
    dest = sys.argv[1]
    os.makedirs(dest, exist_ok=True)
    for path in sys.argv[2:]:
        name = os.path.basename(path)[:-len(".scene")]
        if name.startswith("compact320"):
            continue
        lines = open(path, encoding="utf-8").read().split("\n")
        band = any(l.strip() == "band" for l in lines)
        own = any(l.startswith("@") and "480x480" in l.split(" ")[0] for l in lines)  # the scene tells 480x480 itself
        big, small = [], []
        for l in lines:
            if l.startswith("sizes "):
                big.append(l if band else "sizes " + QA)
                small += ["ppmm 630", "sizes 480x320"]
                continue
            if l.startswith("ppmm "):
                continue
            m = re.match(r"@(\S+)( +(?:key|tap|tapkey|type|wait|shot) .*)$", l)
            if m and not own and "640x480" in m.group(1).split(","):
                big.append("@" + m.group(1) + ",480x480,720x720" + m.group(2))
            else:
                big.append(l)
            small.append(l)
        for prefix, body in (("qa-", big), ("qa-small-", None if band else small)):
            if body is None:
                continue
            with open(os.path.join(dest, prefix + name + ".scene"), "w", encoding="utf-8", newline="\n") as f:
                f.write("\n".join(body))


if __name__ == "__main__":
    main()

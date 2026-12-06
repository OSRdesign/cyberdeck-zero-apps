/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the GPS chip's measures, from its height (pure, unit tested; atlas_chip.cpp draws with them). Everything follows H, the
 * height inside the plate: the dish is H high, the bars, the gaps and the "!" are fractions of H, the Bluetooth rune is drawn with ONE
 * scale on both axes (its 16 x 24 drawing, 90 % of H high). The plate's width is the sum of the parts and their padding.
 *
 * Why it is a function of the height only (0.3.1): in 0.3.0 the width came from the zoom buttons (1.5 plates, plus a fixed room for
 * the sign), and the dish took what the bars, the "!" and the sign left over (a few pixels on a 7 inch panel), while the rune was
 * scaled by 3/8 of H across and by H down, a rune squeezed to 56 % of its width.
 */
#pragma once

namespace atlas {

struct ChipGeom {
    int vp = 0, hp = 0, H = 0;         /* the plate's padding, the height inside it */
    int bw = 0, bgap = 0, g = 0;       /* a bar's width, the gap between bars, the gap between the parts */
    int bars_w = 0, ex_w = 0, sl = 0;  /* the three bars, the "!" bar, the slot kept for the "!" at the right end */
    int bt_h = 0, bt_w = 0, bt_k10 = 0, stroke = 0;   /* the rune: height, width, scale x 10 of its 16 x 24 drawing, line width */
    int content = 0, w = 0;            /* dish + bars (+ sign) + slot, and the plate's width */
};

ChipGeom chip_geom(int chip_h, int pad, bool bluetooth);

} // namespace atlas

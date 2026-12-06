/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the GPS chip's measures (see chip_geom.hpp).
 */
#include "chip_geom.hpp"

#include <algorithm>

namespace atlas {

ChipGeom chip_geom(int chip_h, int pad, bool bt)
{
    ChipGeom c;
    c.vp = std::max(pad / 2, 2);
    c.H = std::max(chip_h - 2 * c.vp, 8);
    c.hp = c.vp + c.H / 8;
    c.g = std::max(c.H / 4, 3);
    c.bw = std::max(c.H / 5, 3);
    c.bgap = std::max(c.H / 10, 1);
    c.bars_w = 3 * c.bw + 2 * c.bgap;
    c.ex_w = std::max(c.bw * 2 / 3, 2);
    c.sl = c.ex_w + c.g / 2;
    c.stroke = std::max(c.H / 10, 2);
    /* the rune is drawn uniformly (one scale for both axes) in a box 90 % of H high; the path spans 10 of its 16 units across */
    c.bt_h = std::max(c.H * 9 / 10, 8);
    c.bt_k10 = c.bt_h * 10 / 24;
    c.bt_w = bt ? (10 * c.bt_k10 + 5) / 10 + c.stroke : 0;
    c.content = c.H + c.g + c.bars_w + (bt ? c.g + c.bt_w : 0) + c.sl;
    c.w = c.content + 2 * c.hp;
    return c;
}

} // namespace atlas

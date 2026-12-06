/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests: the GPS chip's measures (src/core/chip_geom.*): the dish as high as the plate allows, the Bluetooth rune drawn with
 * one scale on both axes (0.3.0 squeezed it to 56 % of its width), parts that add up to the plate, a plate that grows with its height.
 */
#include "check.hpp"
#include "chip_geom.hpp"

#include <cmath>

using namespace atlas;

void test_chip_geom()
{
    for (const int pad : {4, 8, 12}) {
        int last_w = 0;
        for (int h = 24; h <= 80; h += 2) {
            const ChipGeom p = chip_geom(h, pad, false), b = chip_geom(h, pad, true);
            /* the dish: the whole height inside the plate, and that is most of the plate */
            CHECK_EQ(p.H, h - 2 * p.vp);
            CHECK(p.H * 10 >= h * 6 || h < 30);
            CHECK(p.H >= 8);
            CHECK_EQ(b.H, p.H);
            /* the parts add up */
            CHECK_EQ(p.content, p.H + p.g + p.bars_w + p.sl);
            CHECK_EQ(b.content, b.H + b.g + b.bars_w + b.g + b.bt_w + b.sl);
            CHECK_EQ(p.w, p.content + 2 * p.hp);
            CHECK_EQ(b.w, b.content + 2 * b.hp);
            CHECK(b.w > p.w);
            CHECK_EQ(p.bt_w, 0);
            /* the rune: its 10 x 20 units drawn at one scale, so its width is half its height (the line width is added across) */
            const double drawn_h = 20.0 * b.bt_k10 / 10.0, drawn_w = 10.0 * b.bt_k10 / 10.0;
            CHECK_NEAR(drawn_w / drawn_h, 0.5, 1e-9);
            CHECK(std::fabs((b.bt_w - b.stroke) / drawn_h - 0.5) < 0.1);
            CHECK(b.bt_h <= b.H && b.bt_h * 10 >= b.H * 8);
            CHECK(b.stroke >= 2 && b.stroke * 5 <= b.H);
            /* the proportions of the plate stay those of a pill, whatever the density */
            if (h >= 28) {
                CHECK(b.w * 10 >= h * 20);
                CHECK(b.w * 10 <= h * 40);
            }
            /* a taller plate is a wider one */
            CHECK(b.w >= last_w);
            last_w = b.w;
        }
    }
    /* the seveninch (1.5x scale, 7 mm hit squares): a plate 27 px high gives a dish of 19 px or more; the deck: 36 px */
    CHECK(chip_geom(27, 8, true).H >= 19);
    CHECK(chip_geom(36, 8, true).H >= 28);
    /* 480x320 and 320x480 at 6.3 px/mm: the touch square is 44 px, the plate three quarters of it */
    CHECK(chip_geom(33, 8, true).H >= 25);
}

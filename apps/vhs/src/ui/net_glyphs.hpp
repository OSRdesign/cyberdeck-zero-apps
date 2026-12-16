/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.9.0 (report 066, task V8): the network camera's small drawings, as the owner's mockups draw them (approved 2026-12-15).
 *   - The Wi-Fi bars glyph (D3): four bars 4 wide and 2 apart at 16 px, heights 5, 9, 13 and 16 of 16, bottom aligned; the lit ones
 *     grey (#9A9D9A) in a list, white over a picture and on the camera page's Signal row (`hi`), the others #444. Drawn at any height.
 *   - The pill tags of the Add camera page: "New" green (#2D4A33, text #9FE3AB), "Saved" grey (#333, text #DDD).
 * LVGL thread only.
 */
#pragma once

#include "lvgl/lvgl.h"

#include <string>

namespace vhs {
namespace ui {

int wifi_bars_w(int h);
/* lit 0-4 */
lv_obj_t *make_wifi_bars(lv_obj_t *parent, int h, int lit, bool hi);
void set_wifi_bars(lv_obj_t *glyph, int lit, bool hi);

int net_tag_w(const std::string &text, int px);
int net_tag_h(int px);
lv_obj_t *make_net_tag(lv_obj_t *parent, const std::string &text, int px, bool fresh);

} // namespace ui
} // namespace vhs

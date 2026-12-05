/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0: the text sizes of every list row of the app, pure (unit-tested, LVGL-free). One rule, the owner's of 2026-12-04
 * ("Comfortable everywhere"): every list row takes its sizes from the toolkit's comfortable list layout (cp0_ui_list_layout with
 * CP0_UI_LIST_COMFORTABLE), so the same kind of row has the same px on every page at one screen size:
 *   label              text_px      (a row's name; the Edit page's control name and its Auto label)
 *   value, detail      value_px     (the grey text at the right, the second line of a two-line row, the warning line)
 *   section head       section_px
 *   badge, mark        value_px, and never under CAPTION (small_px: the CAPTION token, 14 px at least)
 *   range, small text  small_px     (the Edit page's range, minimum / maximum, caption)
 * A label that does not fit its room is made smaller only then, down to value_px (fit_px below, the one helper of every page); it
 * is cut with dots only when even that does not fit. src/ui/list_text.hpp fills the struct from the toolkit and measures with LVGL.
 */
#pragma once

#include <algorithm>
#include <string>
#include <vector>

namespace vhs {

struct ListText {
    int text_px = 18;    /* label */
    int value_px = 16;   /* value, detail, second line, warning line */
    int section_px = 13; /* section head */
    int small_px = 14;   /* the CAPTION token, 14 px at least: the smallest type of the app */

    int badge_px() const { return std::max(value_px, small_px); } /* badge and mark */
    int detail_floor() const { return std::min(value_px, small_px); } /* a detail line shrinks no further */
    int label_floor() const { return std::min(text_px, value_px); }   /* a label shrinks no further */
};

constexpr int kMinCaptionPx = 14;

/* from the toolkit's comfortable list sizes and the CAPTION token */
inline ListText make_list_text(int text_px, int value_px, int section_px, int caption_px)
{
    ListText t;
    t.text_px = std::max(1, text_px);
    t.value_px = std::max(1, value_px);
    t.section_px = std::max(1, section_px);
    t.small_px = std::max(kMinCaptionPx, caption_px);
    return t;
}

inline int line_of(int px)
{
    return px * 5 / 4;
}

/* The largest size from `px` down to `floor_px` at which `text` fits `room`; width(text, px) measures it (the page's own metric, LVGL's
 * in the app). `floor_px` when none does: the text is cut with dots then. */
template <class Width>
int fit_px(const Width &width, const std::string &text, int px, int floor_px, int room)
{
    const int lo = std::min(px, floor_px);
    int p = px;
    while (p > lo && width(text, p) + 2 > room) --p;
    return p;
}

/* Wraps `text` into lines of at most `room` px (width(text, px) measures), breaking only at spaces: a word is never split, so "H.264" or
 * "720p" stay whole (LVGL's own wrap also breaks after a '.' or a '-'; owner, 2026-12-04, "Yes, wrap"). A word wider than the room has a
 * line of its own. Greedy; runs of spaces count as one. */
template <class Width>
std::vector<std::string> wrap_at_spaces(const Width &width, const std::string &text, int px, int room)
{
    std::vector<std::string> lines;
    std::string cur;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && text[i] == ' ') ++i;
        std::size_t j = i;
        while (j < text.size() && text[j] != ' ') ++j;
        if (j == i) break;
        const std::string word = text.substr(i, j - i);
        i = j;
        if (cur.empty()) {
            cur = word;
            continue;
        }
        const std::string cand = cur + " " + word;
        if (width(cand, px) <= room) {
            cur = cand;
        } else {
            lines.push_back(cur);
            cur = word;
        }
    }
    if (!cur.empty() || lines.empty()) lines.push_back(cur);
    return lines;
}

inline std::string join_lines(const std::vector<std::string> &lines)
{
    std::string out;
    for (std::size_t i = 0; i < lines.size(); ++i) out += (i ? "\n" : "") + lines[i];
    return out;
}

} // namespace vhs

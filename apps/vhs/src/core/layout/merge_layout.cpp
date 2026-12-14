/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: merge mode's geometry and rows (see merge_layout.hpp).
 */
#include "merge_layout.hpp"

#include "app/edit_flow.hpp"
#include "edit/texts.hpp"

#include <algorithm>
#include <cmath>

namespace vhs {

MergeLayout merge_layout(const MergeIn &in, const TextWidth &width)
{
    const CaptureLayout c = capture_layout(in.base);
    MergeLayout o;
    o.u = c.u;
    o.k = c.k;
    o.square = c.square;
    o.panel = c.panel;
    const int T = in.base.target;
    const int cap = std::max(12, in.base.caption);
    const double u = o.u, k = o.k;
    auto R = [u](double v) { return std::max(1, static_cast<int>(std::floor(v * u + 0.5))); };
    auto S = [k](double v) { return std::max(1, static_cast<int>(std::floor(v * k + 0.5))); };
    auto F = [k](double v) { return std::max(12, static_cast<int>(std::floor(v * k + 0.5))); };
    auto line = [](int px) { return (px * 5 + 3) / 4; }; /* a line of text: 5/4 of its size (the Scenes page's rule) */
    const int px = o.panel.x, py = o.panel.y, pw = o.panel.w, ph = o.panel.h;
    o.portrait = !o.square && (in.base.h > in.base.w || pw < R(400));

    int pad, gap, btn_pad, strip_min, vpad, badge_d, badge_l, text_gap;
    if (o.square) {
        /* the Scenes list's square sizes (canvas vhs-square-layout times k) */
        pad = S(8);
        gap = S(10);
        btn_pad = S(28);
        strip_min = S(88);
        vpad = S(10);
        badge_d = S(52);
        badge_l = S(14);
        text_gap = S(16);
        o.name_px = F(26);
        o.meta_px = F(20);
        o.badge_px = F(24);
        o.strip_px = F(22);
        o.btn_px = F(26);
        o.row_radius = S(14);
        o.btn_radius = S(14);
        o.ring = std::max(2, S(4));
        o.badge_ring = std::max(2, S(4));
        o.toast_px = F(24);
    } else {
        pad = R(8);
        gap = R(8);
        btn_pad = R(18);
        strip_min = R(52);
        vpad = R(3);
        badge_d = R(25);
        badge_l = R(10);
        text_gap = R(10);
        o.name_px = std::max(cap, R(16.5));
        o.meta_px = std::max(cap, R(11));
        o.badge_px = std::max(cap, R(14.5));
        o.strip_px = std::max(cap, R(15));
        o.btn_px = std::max(cap, R(16.5));
        o.row_radius = R(7);
        o.btn_radius = R(8);
        o.ring = std::max(2, R(2));
        o.badge_ring = std::max(2, R(2));
        o.toast_px = std::max(cap, R(12));
    }

    /* the strip: the line at the left, Cancel and Merge at the right (each as wide as its words, TARGET at least) */
    const int btn_h = std::max(T, o.square ? S(56) : R(36));
    const int cw = std::max(T, width(kMergeCancel, o.btn_px) + 2 * btn_pad);
    const int mw = std::max(T, width(kMergeTitle, o.btn_px) + 2 * btn_pad);
    const int sline = line(o.strip_px);
    const int room = pw - 2 * pad - cw - mw - 2 * gap;
    o.strip_stacked = room < width(kMergeStripSample, o.strip_px);
    if (!o.strip_stacked) {
        const int sh = std::max(strip_min, btn_h + 2 * pad);
        o.strip = Rect{px, py + ph - sh, pw, sh};
        const int by = o.strip.y + (sh - btn_h) / 2;
        o.merge = Rect{px + pw - pad - mw, by, mw, btn_h};
        o.cancel = Rect{o.merge.x - gap - cw, by, cw, btn_h};
        o.strip_text = Rect{px + pad + (o.square ? S(6) : R(6)), o.strip.y + (sh - sline) / 2, std::max(1, o.cancel.x - gap - (px + pad)), sline};
    } else {
        const int sh = pad + sline + gap / 2 + btn_h + pad;
        o.strip = Rect{px, py + ph - sh, pw, sh};
        o.strip_text = Rect{px + pad, o.strip.y + pad, pw - 2 * pad, sline};
        const int half = (pw - 2 * pad - gap) / 2;
        const int by = o.strip_text.y + sline + gap / 2;
        o.cancel = Rect{px + pad, by, half, btn_h};
        o.merge = Rect{px + pw - pad - half, by, half, btn_h};
    }

    /* the list above it */
    const int top = o.square ? S(8) : R(4);
    o.list = Rect{px + pad / 2, py + top, pw - pad, std::max(0, o.strip.y - (py + top) - (o.square ? S(4) : R(2)))};
    o.name_line = line(o.name_px);
    o.meta_line = line(o.meta_px);
    o.text_x = badge_l + badge_d + text_gap;
    o.text_w = std::max(1, o.list.w - o.text_x - (o.square ? S(16) : R(10)));
    /* the grey line: two lines where a long reason does not fit one (320 px; a reason must stay readable) */
    o.meta_lines = width(kMergeReasonSample, o.meta_px) > o.text_w ? 2 : 1;
    const int lines_h = o.name_line + (o.square ? S(4) : R(2)) + o.meta_lines * o.meta_line;
    o.row_h = std::max(T, std::max(o.square ? S(96) : R(45), lines_h + 2 * vpad));
    o.badge = Rect{badge_l, (o.row_h - badge_d) / 2, badge_d, badge_d};
    o.name_y = (o.row_h - lines_h) / 2;
    o.meta_y = o.name_y + o.name_line + (o.square ? S(4) : R(2));

    /* the toast over the list's bottom, clear of the strip (as the Scenes page's) */
    const int toast_h = o.square ? S(56) : R(30);
    const int inset = o.square ? S(24) : R(24);
    o.toast = Rect{px + inset, o.strip.y - toast_h - (o.square ? S(8) : R(6)), pw - 2 * inset, toast_h};
    return o;
}

std::vector<MergeItem> merge_items(const std::vector<SceneRow> &rows, const MergeView &v)
{
    std::vector<MergeItem> out;
    for (const SceneRow &r : rows) {
        if (r.queue || r.e.kind != SceneKind::Movie) continue;
        MergeItem it;
        it.name = r.e.name;
        it.label = r.label;
        it.meta = r.meta;
        const MergeRowState *s = nullptr;
        for (const MergeRowState &m : v.rows)
            if (m.name == r.e.name) {
                s = &m;
                break;
            }
        if (s) {
            it.number = s->number;
            it.available = s->available;
            it.line = s->available ? r.meta : merge_row_line(*s);
        } else {
            it.line = kMergeUnknown;
        }
        out.push_back(it);
    }
    return out;
}

int merge_index_of(const std::vector<MergeItem> &items, const std::string &name)
{
    for (std::size_t i = 0; i < items.size(); ++i)
        if (items[i].name == name) return static_cast<int>(i);
    return -1;
}

} // namespace vhs

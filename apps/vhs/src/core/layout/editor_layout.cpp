/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the Edit page's geometry (see editor_layout.hpp).
 */
#include "editor_layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vhs {
namespace {

/* The canvas draws the triangles U+25C0 / U+25B6; the toolkit's built-in Montserrat has neither (they render as boxes), so the
 * nearest glyphs it has are used: LVGL's LV_SYMBOL_LEFT / LV_SYMBOL_RIGHT (U+F053 / U+F054, the chevrons). */
const char *const kBack = "\xEF\x81\x93";
const char *const kFwd = "\xEF\x81\x94";

int widest(const TextWidth &width, const std::vector<std::string> &t, int px)
{
    int w = 0;
    for (const std::string &s : t) w = std::max(w, width(s, px));
    return w;
}

std::vector<std::string> words_of(const StepLabels &s)
{
    return {s.back_s, s.back_f, s.fwd_f, s.fwd_s};
}

/* the action row's words at their widest ("Split" reads "Remove" on a mark; "Pieces (9)", or "Pieces" where that does not fit) */
std::vector<std::string> action_words(bool with_pieces, bool pieces_short = false)
{
    std::vector<std::string> w = {"Start", "Split", "Remove", "End", "Save"};
    if (with_pieces) w.push_back(pieces_short ? std::string(kPiecesShort) : editor_pieces_label(9));
    return w;
}


/* the largest size from px down to floor at which every word fits `room` (floor when none does) */
int fit_all(const TextWidth &width, const std::vector<std::string> &words, int px, int floor_px, int room)
{
    int p = px;
    while (p > floor_px && widest(width, words, p) + 2 > room) --p;
    return p;
}

bool fits(const TextWidth &width, const std::vector<std::string> &words, int px, int room)
{
    return widest(width, words, px) + 2 <= room;
}

/* the action row's size with the Pieces button: "Pieces (n)" at px or smaller down to floor, else "Pieces" */
int fit_actions(EditorLayout &o, const TextWidth &width, int px, int floor_px, int room)
{
    int p = fit_all(width, action_words(true), px, floor_px, room);
    o.pieces_short = !fits(width, action_words(true), p, room);
    if (o.pieces_short) p = fit_all(width, action_words(true, true), px, floor_px, room);
    return p;
}

/* n buttons across [x, x + w) with gap g; the last takes the rest */
std::vector<Rect> across(int x, int y, int w, int h, int n, int g)
{
    std::vector<Rect> r;
    const int bw = (w - (n - 1) * g) / n;
    for (int i = 0; i < n; ++i) {
        const int bx = x + i * (bw + g);
        r.push_back(Rect{bx, y, i == n - 1 ? x + w - bx : bw, h});
    }
    return r;
}

/* the step set and its size for a button `room` px wide: the first set that fits at px or smaller (down to floor) */
void pick_steps_sized(EditorLayout &o, const std::vector<StepLabels> &sets, const TextWidth &width, int px, int floor_px, int room)
{
    for (const StepLabels &s : sets) {
        const int p = fit_all(width, words_of(s), px, floor_px, room);
        if (fits(width, words_of(s), p, room)) {
            o.labels = s;
            o.step_px = p;
            return;
        }
    }
    o.labels = sets.back();
    o.step_px = floor_px;
}

} // namespace

std::string editor_pieces_label(int n)
{
    return "Pieces (" + std::to_string(std::max(0, n)) + ")";
}

std::vector<StepLabels> editor_step_sets(EditorForm form, bool keyframes)
{
    const std::string L = kBack, F = kFwd;
    if (keyframes) {
        switch (form) {
        case EditorForm::Compact:
            return {{L + " 1 s", L + " key frame", "key frame " + F, "1 s " + F},
                    {L + " 1 s", L + " key", "key " + F, "1 s " + F},
                    {L + "1s", L + "key", "key" + F, "1s" + F}};
        case EditorForm::Wide:
        case EditorForm::Square:
            return {{"-1 s", "-key frame", "+key frame", "+1 s"}, {"-1 s", "-key", "+key", "+1 s"}, {"-1s", "-key", "+key", "+1s"}};
        case EditorForm::Rows:
            return {{"-1 s", "-key", "+key", "+1 s"}, {"-1s", "-key", "+key", "+1s"}, {"-1s", "-k", "+k", "+1s"}};
        }
    }
    switch (form) {
    case EditorForm::Compact:
        return {{L + " 1 s", L + " frame", "frame " + F, "1 s " + F}, {L + "1s", L + "f", "f" + F, "1s" + F}};
    case EditorForm::Wide:
    case EditorForm::Square:
    case EditorForm::Rows:
        break;
    }
    return {{"-1 s", "-frame", "+frame", "+1 s"}, {"-1s", "-f", "+f", "+1s"}};
}

StepLabels editor_pick_steps(const std::vector<StepLabels> &sets, const TextWidth &width, int px, int room)
{
    for (const StepLabels &s : sets)
        if (fits(width, words_of(s), px, room)) return s;
    return sets.empty() ? StepLabels() : sets.back();
}

EditorLayout editor_layout(const EditorIn &in, const TextWidth &width)
{
    EditorLayout o;
    const int T = std::max(1, in.target);
    const int ROW = std::max(1, in.row);
    /* the smallest type: CAPTION; the Square class's type scales with the panel and is not held to CAPTION (D-53, left open; as the
     * Capture and Playback pages' Square forms), 14 px at least */
    const int cap = in.square ? kMinCaptionPx : std::max(kMinCaptionPx, in.caption);
    if (in.square) {
        o.k = square_scale(in.w, in.h);
        o.u = 2 * o.k;
    } else {
        o.u = T / 44.0;
    }
    const double u = o.u, k = o.k;
    auto R = [u](double v) { return std::max(1, static_cast<int>(std::floor(v * u + 1e-9))); };
    auto P = [u, cap](double v) { return std::max(cap, static_cast<int>(std::floor(v * u + 0.5))); }; /* type: CAPTION at least */
    auto S = [k](double v) { return std::max(1, static_cast<int>(std::floor(v * k + 0.5))); };
    auto F = [k, cap](double v) { return std::max(cap, static_cast<int>(std::floor(v * k + 0.5))); };
    const bool landscape = !in.square && in.w > in.h;
    o.portrait = !in.square && in.h > in.w;

    o.gap = in.square ? std::max(4, S(10)) : std::max(4, R(6));
    o.radius = in.square ? S(12) : R(8);
    o.ring = std::max(2, in.square ? S(3) : R(2));
    o.tick_w = std::max(2, in.square ? S(4) : static_cast<int>(std::floor(2.75 * u + 0.5)));
    o.head_w = std::max(3, in.square ? S(6) : R(4));
    o.head_over = std::max(1, in.square ? S(2) : static_cast<int>(std::floor(1.4 * u + 0.5)));
    const int g = o.gap;
    const int m = in.square ? S(16) : R(8);
    o.panel = Rect{m, in.body_y + (in.square ? S(8) : R(4)), in.w - 2 * m, in.h - in.body_y - (in.square ? S(8) : R(4)) - m};
    const int pad = in.square ? S(16) : R(8);
    const Rect inr{o.panel.x + pad, o.panel.y + pad, o.panel.w - 2 * pad, o.panel.h - 2 * pad};
    const int side = std::max(4, in.square ? S(8) : R(4)); /* a button's words keep this far off its sides */
    o.list_row = ROW;

    /* ---- which form */
    const int wide_bar = R(27), compact_bar = R(26);
    if (in.square) {
        o.form = EditorForm::Square;
    } else if (landscape && 3 * T + 3 * g + line_of(P(10.5)) + R(3) + 2 * ROW <= inr.h) {
        o.form = EditorForm::Wide;
    } else if (landscape && 3 * T + 2 * g + g + compact_bar + R(2) + line_of(P(16)) + g + T <= inr.h) {
        o.form = EditorForm::Compact;
    } else {
        o.form = EditorForm::Rows;
    }
    const std::vector<StepLabels> sets = editor_step_sets(o.form, in.keyframes);
    /* the picture is sized by the MJPEG words (an H.264 scene's page has the same picture; its words take what fits there) */
    const std::vector<StepLabels> base = editor_step_sets(o.form, false);

    if (o.form == EditorForm::Wide) {
        /* canvas A: picture | column; the column: steps, Play, Start | Split | End | Save, PIECES and the list */
        o.step_px = P(11);
        o.play_px = P(14.5);
        o.act_px = P(12.5);
        o.time_px = P(15);
        o.readout_px = P(13);
        o.note_px = P(11);
        o.chip_px = P(12.5);
        o.list_px = P(11);
        o.list_head_px = P(10.5);
        const int colgap = R(11);
        const int bar_h = wide_bar;
        const int left_fixed = g + bar_h + R(2) + line_of(o.time_px) + R(3) + line_of(o.note_px);
        int pw = floor16(std::min(static_cast<int>((inr.h - left_fixed) * 16 / 9), static_cast<int>(inr.w * 0.62)));
        const int pw_min = floor16(static_cast<int>(inr.w * 0.4));
        const std::vector<std::string> acts = action_words(false);
        for (;; pw -= 16) {
            const int cw = inr.w - pw - colgap;
            const int room = (cw - 3 * g) / 4 - 2 * side;
            const int ap = fit_all(width, acts, P(12.5), cap, room);
            pick_steps_sized(o, base, width, P(11), cap, room);
            if ((fits(width, acts, ap, room) && fits(width, words_of(o.labels), o.step_px, room) && o.labels == base.front()) || pw <= pw_min) {
                o.act_px = ap;
                pick_steps_sized(o, sets, width, P(11), cap, room);
                break;
            }
        }
        o.picture = Rect{inr.x, inr.y, pw, pw * 9 / 16};
        o.bar = Rect{inr.x, o.picture.bottom() + g, pw, bar_h};
        o.readout = Rect{inr.x, o.bar.bottom() + R(2), pw, line_of(o.time_px)};
        const int ny = o.readout.bottom() + R(3);
        o.note_lines = std::max(0, std::min(3, (inr.bottom() - ny) / line_of(o.note_px)));
        o.note = Rect{inr.x, ny, pw, o.note_lines * line_of(o.note_px)};
        const int hh = std::max(ROW, bar_h);
        o.bar_hit = Rect{inr.x, o.bar.y + bar_h / 2 - hh / 2, pw, hh};
        const int cx = o.picture.right() + colgap, cw = inr.right() - cx;
        std::vector<Rect> r = across(cx, inr.y, cw, T, 4, g);
        o.back_s = r[0];
        o.back_f = r[1];
        o.fwd_f = r[2];
        o.fwd_s = r[3];
        o.play = Rect{cx, inr.y + T + g, cw, T};
        r = across(cx, o.play.bottom() + g, cw, T, 4, g);
        o.start = r[0];
        o.split = r[1];
        o.end = r[2];
        o.save = r[3];
        o.list_inline = true;
        o.list_head = Rect{cx + R(2), o.save.bottom() + g, cw - R(2), line_of(o.list_head_px)};
        o.list = Rect{cx, o.list_head.bottom() + R(3), cw, inr.bottom() - (o.list_head.bottom() + R(3))};
        o.chip = Rect{o.picture.x + R(6), o.picture.y + R(6), o.picture.w - 2 * R(6), line_of(o.chip_px) + 2 * R(3)};
    } else if (o.form == EditorForm::Compact) {
        /* canvas C: picture | column (Play, the frame pair, the second pair); the bar, the readout; one action row of five */
        o.step_px = P(15);
        o.play_px = P(17);
        o.act_px = P(16);
        o.time_px = P(16);
        o.readout_px = P(14);
        const int colgap = R(10);
        const int bar_h = compact_bar;
        const int col_h = 3 * T + 2 * g;
        const int top_h = inr.h - (g + bar_h + R(2) + line_of(o.time_px) + g + T);
        int pw = floor16(std::min(static_cast<int>(top_h * 16 / 9), static_cast<int>(inr.w * 0.6)));
        const int pw_min = floor16(static_cast<int>(inr.w * 0.4));
        for (;; pw -= 16) {
            const int cw = inr.w - pw - colgap;
            const int room = (cw - g) / 2 - 2 * side;
            pick_steps_sized(o, base, width, P(15), cap, room);
            if (o.labels == base.front() || pw <= pw_min) {
                pick_steps_sized(o, sets, width, P(15), cap, room);
                break;
            }
        }
        o.picture = Rect{inr.x, inr.y, pw, pw * 9 / 16};
        const int cx = o.picture.right() + colgap, cw = inr.right() - cx;
        o.play = Rect{cx, inr.y, cw, T};
        std::vector<Rect> r = across(cx, o.play.bottom() + g, cw, T, 2, g);
        o.back_f = r[0];
        o.fwd_f = r[1];
        r = across(cx, o.back_f.bottom() + g, cw, T, 2, g);
        o.back_s = r[0];
        o.fwd_s = r[1];
        const int col_bottom = inr.y + col_h;
        const int y = std::max(o.picture.bottom(), col_bottom) + g;
        o.bar = Rect{inr.x, y, inr.w, bar_h};
        o.readout = Rect{inr.x, o.bar.bottom() + R(2), inr.w, line_of(o.time_px)};
        const int ay = inr.bottom() - T;
        r = across(inr.x, ay, inr.w, T, 5, g);
        o.start = r[0];
        o.split = r[1];
        o.end = r[2];
        o.pieces = r[3];
        o.save = r[4];
        o.act_px = fit_actions(o, width, P(16), cap, r[0].w - 2 * side);
        /* the touch box: under the column, over the action row, ROW high where it can be */
        const int top = col_bottom + 1;
        const int bot = std::min(ay - 1, std::max(top + ROW, o.bar.y + bar_h / 2 + ROW / 2));
        o.bar_hit = Rect{inr.x, std::max(top, bot - std::max(ROW, bar_h)), inr.w, 0};
        o.bar_hit.h = bot - o.bar_hit.y;
        const int ny = o.readout.bottom() + R(2);
        o.note_px = P(12);
        o.note_lines = std::max(0, std::min(2, (ay - g - ny) / line_of(o.note_px)));
        o.note = Rect{inr.x, ny, inr.w, o.note_lines * line_of(o.note_px)};
    } else if (o.form == EditorForm::Rows && landscape) {
        /* 640x480: picture | readout and note; the bar; the row of five; the action row of five */
        o.step_px = P(13);
        o.play_px = P(14);
        o.act_px = P(14);
        o.time_px = P(14);
        o.readout_px = P(12);
        o.note_px = P(10.5);
        o.chip_px = P(11);
        const int bar_h = R(20);
        const int ay = inr.bottom() - T;
        const int sy = ay - g - T;
        o.bar = Rect{inr.x, sy - g - bar_h, inr.w, bar_h};
        const int top_h = o.bar.y - g - inr.y;
        const int pw = floor16(std::min(static_cast<int>(top_h * 16 / 9), static_cast<int>(inr.w * 0.55)));
        o.picture = Rect{inr.x, inr.y, pw, pw * 9 / 16};
        const int tx = o.picture.right() + R(10), tw = inr.right() - tx;
        o.readout = Rect{tx, inr.y, tw, line_of(o.time_px) + line_of(o.readout_px)};
        const int ny = o.readout.bottom() + g;
        o.note_lines = std::max(0, std::min(5, (o.bar.y - g - ny) / line_of(o.note_px)));
        o.note = Rect{tx, ny, tw, o.note_lines * line_of(o.note_px)};
        o.bar_hit = Rect{inr.x, std::max(inr.y, sy - 1 - std::max(ROW, bar_h)), inr.w, 0};
        o.bar_hit.h = sy - 1 - o.bar_hit.y;
        std::vector<Rect> r = across(inr.x, sy, inr.w, T, 5, g);
        o.back_s = r[0];
        o.back_f = r[1];
        o.play = r[2];
        o.fwd_f = r[3];
        o.fwd_s = r[4];
        pick_steps_sized(o, sets, width, P(13), cap, r[0].w - 2 * side);
        r = across(inr.x, ay, inr.w, T, 5, g);
        o.start = r[0];
        o.split = r[1];
        o.end = r[2];
        o.pieces = r[3];
        o.save = r[4];
        o.act_px = fit_actions(o, width, P(14), cap, r[0].w - 2 * side);
        o.chip = Rect{o.picture.x + R(5), o.picture.y + R(5), o.picture.w - 2 * R(5), line_of(o.chip_px) + 2 * R(3)};
    } else {
        /* portrait (canvas D) and Square: the picture across, the bar, the readout, the note, the row of five, the action row(s) */
        const bool sq = o.form == EditorForm::Square;
        o.step_px = sq ? F(24) : P(14);
        o.play_px = sq ? F(26) : P(14);
        o.act_px = sq ? F(24) : P(15);
        o.time_px = sq ? F(26) : P(13);
        o.readout_px = sq ? F(22) : P(13);
        o.note_px = sq ? F(20) : P(12);
        o.chip_px = F(22);
        o.list_px = P(13);
        o.list_head_px = P(11);
        const int H = sq ? std::max(T, S(80)) : T;
        const int bar_h = sq ? S(40) : R(22);
        const int bar_gap = sq ? S(3) : R(2);
        const int full_w = floor16(inr.w);
        const int full_h = full_w * 9 / 16;
        const int base = g + bar_h + bar_gap + line_of(o.time_px) + g + H + g + H; /* under the picture: bar, readout, steps, one action row */
        const int note1 = g + line_of(o.note_px);
        const int head = g + line_of(o.list_head_px) + R(3);
        const int five_room = (inr.w - 4 * g) / 5 - 2 * side;
        const bool five_fit = fits(width, action_words(true, true), cap, five_room);
        int note_lines = 0, rows_extra = 0;
        if (!sq && full_h + base + note1 + head + 2 * ROW <= inr.h) {
            o.list_inline = true; /* Save in the action row, the list under it */
            note_lines = full_h + base + g + 2 * line_of(o.note_px) + head + 2 * ROW <= inr.h ? 2 : 1;
        } else {
            rows_extra = five_fit ? 0 : g + H; /* Start | Split | End, then Pieces (n) | Save (canvas D) */
            note_lines = 2;
        }
        int pic_h = full_h;
        for (;; --note_lines) {
            const int note_h = note_lines > 0 ? g + note_lines * line_of(o.note_px) : 0;
            const int list_h = o.list_inline ? head + 2 * ROW : 0;
            pic_h = std::min(full_h, inr.h - base - rows_extra - note_h - list_h);
            if (note_lines == 0 || pic_h * 16 / 9 >= full_w * (sq ? 6 : 7) / 10) break;
        }
        int pw = std::min(full_w, floor16(pic_h * 16 / 9));
        pw = std::max(16, pw);
        o.picture = Rect{inr.x + (inr.w - pw) / 2, inr.y, pw, pw * 9 / 16};
        int y = o.picture.bottom() + g;
        o.bar = Rect{inr.x, y, inr.w, bar_h};
        o.readout = Rect{inr.x, o.bar.bottom() + bar_gap, inr.w, line_of(o.time_px)};
        y = o.readout.bottom();
        o.note_lines = note_lines;
        if (note_lines > 0) {
            o.note = Rect{inr.x, y + g, inr.w, note_lines * line_of(o.note_px)};
            y = o.note.bottom();
        } else {
            o.note = Rect{inr.x, y, inr.w, 0};
        }
        const int sy = y + g;
        std::vector<Rect> r = across(inr.x, sy, inr.w, H, 5, g);
        o.back_s = r[0];
        o.back_f = r[1];
        o.play = r[2];
        o.fwd_f = r[3];
        o.fwd_s = r[4];
        pick_steps_sized(o, sets, width, o.step_px, cap, r[0].w - 2 * side);
        const int hh = std::max(ROW, bar_h);
        const int hb = sy - 1;
        o.bar_hit = Rect{inr.x, std::max(o.picture.bottom() - hh / 2, std::min(o.bar.y + bar_h / 2 - hh / 2, hb - hh)), inr.w, 0};
        o.bar_hit.h = std::min(hb, o.bar_hit.y + hh) - o.bar_hit.y;
        const int ay = sy + H + g;
        if (o.list_inline) {
            r = across(inr.x, ay, inr.w, H, 4, g);
            o.start = r[0];
            o.split = r[1];
            o.end = r[2];
            o.save = r[3];
            o.act_px = fit_all(width, action_words(false), o.act_px, cap, r[0].w - 2 * side);
            o.list_head = Rect{inr.x + R(2), o.save.bottom() + g, inr.w - R(2), line_of(o.list_head_px)};
            o.list = Rect{inr.x, o.list_head.bottom() + R(3), inr.w, inr.bottom() - (o.list_head.bottom() + R(3))};
        } else if (rows_extra == 0) {
            r = across(inr.x, ay, inr.w, H, 5, g);
            o.start = r[0];
            o.split = r[1];
            o.end = r[2];
            o.pieces = r[3];
            o.save = r[4];
            o.act_px = fit_actions(o, width, o.act_px, cap, r[0].w - 2 * side);
        } else {
            r = across(inr.x, ay, inr.w, H, 3, g);
            o.start = r[0];
            o.split = r[1];
            o.end = r[2];
            r = across(inr.x, ay + H + g, inr.w, H, 2, g);
            o.pieces = r[0];
            o.save = r[1];
            o.act_px = fit_actions(o, width, o.act_px, cap, o.start.w - 2 * side);
        }
        if (sq) o.chip = Rect{o.picture.x + S(12), o.picture.y + S(12), o.picture.w - 2 * S(12), line_of(o.chip_px) + 2 * S(6)};
    }
    o.toast_px = in.square ? F(24) : std::max(cap, R(12));
    const int th = std::max(line_of(o.toast_px) + R(8), R(30));
    o.toast = Rect{o.picture.x + R(8), o.picture.bottom() - th - R(8), o.picture.w - 2 * R(8), th};
    return o;
}

EditorSheet editor_sheet(const EditorLayout &l, const EditorIn &in, int pieces)
{
    EditorSheet s;
    const double u = l.u;
    const int cap = in.square ? kMinCaptionPx : std::max(kMinCaptionPx, in.caption);
    auto R = [u](double v) { return std::max(1, static_cast<int>(std::floor(v * u + 1e-9))); };
    auto P = [u, cap](double v) { return std::max(cap, static_cast<int>(std::floor(v * u + 0.5))); };
    const int T = std::max(1, in.target);
    s.row = std::max(1, in.row);
    s.pad = R(8);
    s.radius = R(12);
    s.head_px = l.form == EditorForm::Square ? std::max(cap, static_cast<int>(std::floor(22 * l.k + 0.5))) : P(15);
    s.row_px = l.form == EditorForm::Square ? std::max(cap, static_cast<int>(std::floor(24 * l.k + 0.5))) : P(16);
    s.btn_px = l.form == EditorForm::Square ? std::max(cap, static_cast<int>(std::floor(24 * l.k + 0.5))) : P(16);
    const int g = l.gap;
    const int w = std::min(in.w - 2 * R(16), std::max(R(300), std::min(R(420), in.w - 2 * R(30))));
    const int x = (in.w - w) / 2;
    const int top = in.body_y + R(6), bottom = in.h - R(6);
    const int head = line_of(s.head_px);
    const int fixed = s.pad + head + R(3) + g + T + s.pad;
    const int can = std::max(1, (bottom - top - fixed) / s.row);
    s.rows_shown = std::max(1, std::min(std::max(1, pieces), can));
    const int h = fixed + s.rows_shown * s.row;
    const int y = top + std::max(0, (bottom - top - h) / 2);
    s.box = Rect{x, y, w, h};
    s.head = Rect{x + s.pad + R(6), y + s.pad, w - 2 * s.pad - R(6), head};
    s.list = Rect{x + s.pad, s.head.bottom() + R(3), w - 2 * s.pad, s.rows_shown * s.row};
    const int by = s.list.bottom() + g;
    const int bw = (w - 2 * s.pad - g) / 2;
    s.remove = Rect{x + s.pad, by, bw, T};
    s.close = Rect{s.remove.right() + g, by, x + w - s.pad - (s.remove.right() + g), T};
    return s;
}

std::vector<ReadoutForm> editor_readout_forms(const std::string &pos, const std::string &duration, const std::string &readout)
{
    std::vector<ReadoutForm> f;
    const std::string both = pos + " / " + duration;
    f.push_back({both, readout});
    std::string no_kept = readout;
    const std::string kept = " kept";
    if (no_kept.size() > kept.size() && no_kept.compare(no_kept.size() - kept.size(), kept.size(), kept) == 0) {
        no_kept.resize(no_kept.size() - kept.size());
        f.push_back({both, no_kept});
    }
    std::string count = readout;
    const std::size_t comma = count.find(',');
    if (comma != std::string::npos) count.resize(comma);
    std::string dur = duration;
    const std::size_t dot = dur.rfind('.');
    if (dot != std::string::npos && dot + 3 == dur.size()) dur.resize(dot); /* "03:20.00" -> "03:20" (canvas D) */
    f.push_back({pos + " / " + dur, count});
    f.push_back({pos, count});
    f.push_back({pos, ""});
    return f;
}

PieceCells editor_piece_cells(const Piece &p)
{
    PieceCells c;
    c.num = std::to_string(p.index);
    c.range = mark_time_text(p.start_ms) + " - " + mark_time_text(p.end_ms);
    if (p.length_ms() < 60000) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.1f s", static_cast<double>(p.length_ms()) / 1000.0);
        c.length = buf;
    } else {
        c.length = kept_time_text(p.length_ms());
    }
    return c;
}

int editor_piece_at(const std::vector<Piece> &pieces, std::int64_t pos_ms)
{
    for (std::size_t i = 0; i < pieces.size(); ++i)
        if (pos_ms >= pieces[i].start_ms && pos_ms < pieces[i].end_ms) return static_cast<int>(i);
    return -1;
}

} // namespace vhs

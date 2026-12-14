/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: the Edit page (see editor_page.hpp).
 */
#include "editor_page.hpp"

#include "core/edit/texts.hpp"
#include "core/layout/playback_layout.hpp"
#include "core/live/convert.hpp"
#include "list_text.hpp"
#include "theme.hpp"

#include "cp0_ui_metrics_lvgl.h"
#include "lvgl/src/misc/cache/instance/lv_image_cache.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <utility>

namespace vhs {
namespace ui {
namespace {

constexpr std::uint32_t kDimBg = 0x1F2224; /* canvas: a dimmed button */
enum Id { kBackS = 0, kBackF, kFwdF, kFwdS, kPlay, kStart, kSplit, kEnd, kPieces, kSave, kSheetRemove, kSheetClose };

void plain(lv_obj_t *o)
{
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t *label(lv_obj_t *parent, int px, std::uint32_t rgb)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_font(l, cp0_ui_font_px(px), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(rgb), 0);
    lv_label_set_text(l, "");
    return l;
}

void set_text(lv_obj_t *l, const std::string &t)
{
    if (std::strcmp(lv_label_get_text(l), t.c_str()) != 0) lv_label_set_text(l, t.c_str());
}

void place(lv_obj_t *o, const Rect &r)
{
    lv_obj_set_pos(o, r.x, r.y);
    lv_obj_set_size(o, r.w, r.h);
}

} // namespace

EditorPage::EditorPage(lv_obj_t *root, const EditorLayout &geo, const EditorIn &in, EditorActions act)
    : geo_(geo), in_(in), act_(std::move(act))
{
    const double u = geo_.u;
    auto R = [u](double v) { return std::max(1, static_cast<int>(v * u + 0.5)); };
    root_ = lv_obj_create(root);
    plain(root_);
    lv_obj_set_pos(root_, 0, 0);
    lv_obj_set_size(root_, LV_PCT(100), LV_PCT(100));
    panel_ = lv_obj_create(root_);
    plain(panel_);
    place(panel_, geo_.panel);
    lv_obj_set_style_bg_color(panel_, lv_color_hex(col::kPanel), 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel_, R(10), 0);
    box_ = lv_obj_create(root_);
    plain(box_);
    place(box_, geo_.picture);
    lv_obj_set_style_bg_color(box_, lv_color_hex(col::kPicture), 0);
    lv_obj_set_style_bg_opa(box_, LV_OPA_COVER, 0);
    img_ = lv_image_create(box_);
    lv_obj_remove_flag(img_, LV_OBJ_FLAG_CLICKABLE);
    if (geo_.chip.w > 0) { /* canvas A: the scene's name over the picture (black at 60 %, a round pill) */
        chip_ = label(root_, geo_.chip_px, col::kWhite);
        lv_obj_set_style_bg_color(chip_, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(chip_, 153, 0);
        lv_obj_set_style_radius(chip_, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_pad_hor(chip_, R(8), 0);
        lv_obj_set_style_pad_ver(chip_, std::max(0, (geo_.chip.h - line_of(geo_.chip_px)) / 2), 0);
        lv_label_set_long_mode(chip_, LV_LABEL_LONG_MODE_DOTS); /* one line: a long name ends with dots */
        lv_obj_set_pos(chip_, geo_.chip.x, geo_.chip.y);
        lv_obj_set_height(chip_, std::max(geo_.chip.h, line_of(geo_.chip_px)));
    }

    /* the seek bar (canvas: #2a2a2a, the kept range gold at 85 %, the splits 4 px black, the playhead 6 px white) */
    track_ = lv_obj_create(root_);
    plain(track_);
    place(track_, geo_.bar);
    lv_obj_set_style_radius(track_, std::min(geo_.bar.h / 2, R(5.5)), 0);
    lv_obj_set_style_clip_corner(track_, true, 0);
    lv_obj_set_style_bg_color(track_, lv_color_hex(col::kEditTrack), 0);
    lv_obj_set_style_bg_opa(track_, LV_OPA_COVER, 0);
    range_ = lv_obj_create(track_);
    plain(range_);
    lv_obj_set_style_bg_color(range_, lv_color_hex(col::kEditRange), 0);
    lv_obj_set_style_bg_opa(range_, 217, 0);
    lv_obj_set_size(range_, 0, geo_.bar.h);
    head_ = lv_obj_create(root_);
    plain(head_);
    lv_obj_set_size(head_, geo_.head_w, geo_.bar.h + 2 * geo_.head_over);
    lv_obj_set_style_radius(head_, geo_.head_w / 2, 0);
    lv_obj_set_style_bg_color(head_, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(head_, LV_OPA_COVER, 0);
    hit_ = lv_obj_create(root_);
    plain(hit_);
    lv_obj_add_flag(hit_, LV_OBJ_FLAG_CLICKABLE);
    place(hit_, geo_.bar_hit);
    lv_obj_add_event_cb(hit_, bar_cb, LV_EVENT_CLICKED, this);

    /* the readout and the note */
    time_ = label(root_, geo_.time_px, col::kWhite);
    count_ = label(root_, geo_.readout_px, col::kMuted);
    note_ = label(root_, geo_.note_px, col::kMuted);
    lv_obj_set_pos(note_, geo_.note.x, geo_.note.y);
    lv_obj_set_width(note_, geo_.note.w);
    if (geo_.note.h <= 0) lv_obj_add_flag(note_, LV_OBJ_FLAG_HIDDEN);

    /* the buttons */
    b_back_s_ = button(geo_.back_s, geo_.labels.back_s.c_str(), geo_.step_px, col::kEditTrack, kBackS);
    b_back_f_ = button(geo_.back_f, geo_.labels.back_f.c_str(), geo_.step_px, col::kEditTrack, kBackF);
    b_fwd_f_ = button(geo_.fwd_f, geo_.labels.fwd_f.c_str(), geo_.step_px, col::kEditTrack, kFwdF);
    b_fwd_s_ = button(geo_.fwd_s, geo_.labels.fwd_s.c_str(), geo_.step_px, col::kEditTrack, kFwdS);
    b_play_ = button(geo_.play, kEditPlay, geo_.play_px, col::kEditTrack, kPlay);
    /* the ring of the app's blue on Play (canvas A to D: Space plays) */
    lv_obj_set_style_outline_color(b_play_, lv_color_hex(col::kEditBlue), 0);
    lv_obj_set_style_outline_width(b_play_, geo_.ring, 0);
    lv_obj_set_style_outline_pad(b_play_, std::max(1, geo_.ring * 2 / 3), 0);
    b_start_ = button(geo_.start, kEditStart, geo_.act_px, col::kEditTrack, kStart);
    b_split_ = button(geo_.split, kEditSplit, geo_.act_px, col::kEditTrack, kSplit);
    b_end_ = button(geo_.end, kEditEnd, geo_.act_px, col::kEditTrack, kEnd);
    if (geo_.pieces.w > 0) b_pieces_ = button(geo_.pieces, editor_pieces_label(1).c_str(), geo_.act_px, col::kEditTrack, kPieces);
    b_save_ = button(geo_.save, kEditSave, geo_.act_px, col::kEditBlue, kSave);

    /* the inline list (canvas A: PIECES, a #1b1b1b card, the rows) */
    if (geo_.list_inline) {
        list_head_ = label(root_, geo_.list_head_px, col::kMuted);
        lv_obj_set_style_text_letter_space(list_head_, std::max(1, R(1.4)), 0);
        lv_label_set_text(list_head_, kEditPiecesHead);
        lv_obj_set_pos(list_head_, geo_.list_head.x, geo_.list_head.y);
        list_ = lv_obj_create(root_);
        plain(list_);
        place(list_, geo_.list);
        lv_obj_add_flag(list_, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(list_, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(list_, LV_SCROLLBAR_MODE_AUTO);
        lv_obj_set_style_bg_color(list_, lv_color_hex(col::kEditCard), 0);
        lv_obj_set_style_bg_opa(list_, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(list_, R(7), 0);
    }

    toast_ = std::make_unique<Toast>(root_, geo_.toast, geo_.toast_px, nullptr);

    /* the pieces sheet (canvas E): the page under it dimmed (55 %), a dark box with a 1 px border */
    if (!geo_.list_inline) {
        sdim_ = lv_obj_create(root_);
        plain(sdim_);
        lv_obj_add_flag(sdim_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(sdim_, 0, in_.body_y);
        lv_obj_set_size(sdim_, in_.w, in_.h - in_.body_y);
        lv_obj_set_style_bg_color(sdim_, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(sdim_, 140, 0);
        lv_obj_add_event_cb(
            sdim_,
            [](lv_event_t *e) {
                auto *self = static_cast<EditorPage *>(lv_event_get_user_data(e));
                if (self->act_.sheet_close) self->act_.sheet_close();
            },
            LV_EVENT_CLICKED, this);
        const EditorSheet sg = editor_sheet(geo_, in_, 3);
        sbox_ = lv_obj_create(root_);
        plain(sbox_);
        lv_obj_set_style_bg_color(sbox_, lv_color_hex(col::kEditSheet), 0);
        lv_obj_set_style_bg_opa(sbox_, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(sbox_, 1, 0);
        lv_obj_set_style_border_color(sbox_, lv_color_hex(col::kEditBorder), 0);
        lv_obj_set_style_radius(sbox_, sg.radius, 0);
        lv_obj_add_flag(sbox_, LV_OBJ_FLAG_CLICKABLE); /* a tap on the box's own ground does not reach the dim (that closes) */
        shead_ = label(root_, sg.head_px, col::kMuted);
        lv_obj_set_style_text_letter_space(shead_, std::max(1, R(1.4)), 0);
        lv_label_set_text(shead_, kEditPiecesHead);
        slist_ = lv_obj_create(root_);
        plain(slist_);
        lv_obj_add_flag(slist_, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(slist_, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(slist_, LV_SCROLLBAR_MODE_AUTO);
        sremove_ = button(sg.remove, kEditRemoveMark, sg.btn_px, col::kEditTrack, kSheetRemove);
        sclose_ = button(sg.close, kEditClose, sg.btn_px, col::kEditBlue, kSheetClose);
        for (lv_obj_t *o : {sdim_, sbox_, shead_, slist_, sremove_, sclose_}) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

EditorPage::~EditorPage()
{
    if (img_ && lv_obj_is_valid(img_)) lv_image_set_src(img_, nullptr);
    if (root_ && lv_obj_is_valid(root_)) lv_obj_delete(root_);
}

lv_obj_t *EditorPage::button(const Rect &r, const char *text, int px, std::uint32_t bg, int id)
{
    lv_obj_t *b = lv_button_create(root_);
    lv_obj_remove_style_all(b);
    place(b, r);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, geo_.radius, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(col::kButtonPressed), LV_STATE_PRESSED);
    lv_obj_t *l = label(b, px, col::kWhite);
    lv_obj_set_user_data(b, reinterpret_cast<void *>(static_cast<std::intptr_t>(id)));
    lv_obj_add_event_cb(b, button_cb, LV_EVENT_CLICKED, this);
    (void)l;
    set_button(b, text, px, bg, col::kWhite);
    return b;
}

/* The words fitted to the button (down to CAPTION, then cut with dots), centred; the colours. */
void EditorPage::set_button(lv_obj_t *b, const std::string &text, int px, std::uint32_t bg, std::uint32_t ink)
{
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_t *l = lv_obj_get_child(b, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(ink), 0);
    if (std::strcmp(lv_label_get_text(l), text.c_str()) == 0 && lv_obj_get_width(l) > 0) return;
    const int side = std::max(4, static_cast<int>(4 * geo_.u + 0.5));
    const int room = std::max(8, lv_obj_get_style_width(b, LV_PART_MAIN) - 2 * side);
    const int cap = std::max(kMinCaptionPx, in_.caption);
    const int p = fit_text_px(text, px, std::min(px, cap), room);
    lv_obj_set_style_text_font(l, cp0_ui_font_px(p), 0);
    lv_label_set_text(l, text.c_str());
    const int tw = text_width_px(text, p) + 2;
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(l, std::min(tw, room));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
}

void EditorPage::button_cb(lv_event_t *e)
{
    auto *self = static_cast<EditorPage *>(lv_event_get_user_data(e));
    const int id = static_cast<int>(reinterpret_cast<std::intptr_t>(lv_obj_get_user_data(static_cast<lv_obj_t *>(lv_event_get_current_target(e)))));
    const EditorActions &a = self->act_;
    switch (id) {
    case kBackS: if (a.step_seconds) a.step_seconds(-1); break;
    case kBackF: if (a.step_frame) a.step_frame(-1); break;
    case kFwdF: if (a.step_frame) a.step_frame(1); break;
    case kFwdS: if (a.step_seconds) a.step_seconds(1); break;
    case kPlay: if (a.play) a.play(); break;
    case kStart: if (a.start) a.start(); break;
    case kSplit: if (a.split) a.split(); break;
    case kEnd: if (a.end) a.end(); break;
    case kPieces: if (a.pieces) a.pieces(); break;
    case kSave: if (a.save) a.save(); break;
    case kSheetRemove: if (a.sheet_remove) a.sheet_remove(); break;
    case kSheetClose: if (a.sheet_close) a.sheet_close(); break;
    default: break;
    }
}

/* A tap on the bar seeks there (nothing is dragged: report 065 3.3). */
void EditorPage::bar_cb(lv_event_t *e)
{
    auto *self = static_cast<EditorPage *>(lv_event_get_user_data(e));
    lv_indev_t *in = lv_indev_active();
    lv_point_t p{};
    if (in) lv_indev_get_point(in, &p);
    if (self->act_.seek && self->total_ > 0) self->act_.seek(seek_ms_at(self->geo_.bar, p.x, self->total_));
}

void EditorPage::row_cb(lv_event_t *e)
{
    auto *self = static_cast<EditorPage *>(lv_event_get_user_data(e));
    const int i = static_cast<int>(reinterpret_cast<std::intptr_t>(lv_obj_get_user_data(static_cast<lv_obj_t *>(lv_event_get_current_target(e)))));
    if (i >= 0 && i < static_cast<int>(self->pieces_.size()) && self->act_.seek) self->act_.seek(self->pieces_[static_cast<std::size_t>(i)].start_ms);
}

void EditorPage::show(bool on)
{
    if (on) lv_obj_remove_flag(root_, LV_OBJ_FLAG_HIDDEN);
    else {
        lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
        open_sheet(false);
        clear_picture();
    }
}

/* The rows of a pieces list (canvas A, E): the number muted, the range, the length muted at the right; ROW high; a tap goes to the
 * piece's start. */
void EditorPage::build_rows(lv_obj_t *box, std::vector<Row> &rows, int w, int row_h, int px, const std::vector<Piece> &pieces, bool card)
{
    const double u = geo_.u;
    auto R = [u](double v) { return std::max(1, static_cast<int>(v * u + 0.5)); };
    const int inset = card ? R(2) : 0;
    while (rows.size() < pieces.size()) {
        Row r;
        r.obj = lv_obj_create(box);
        plain(r.obj);
        lv_obj_add_flag(r.obj, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(r.obj, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
        lv_obj_set_style_radius(r.obj, R(6), 0);
        lv_obj_set_style_bg_color(r.obj, lv_color_hex(col::kEditTrack), 0);
        lv_obj_set_style_border_color(r.obj, lv_color_hex(col::kEditBlue), 0);
        lv_obj_add_event_cb(r.obj, row_cb, LV_EVENT_CLICKED, this);
        r.num = label(r.obj, px, col::kMuted);
        r.range = label(r.obj, px, col::kWhite);
        r.len = label(r.obj, px, col::kMuted);
        lv_obj_set_style_text_align(r.len, LV_TEXT_ALIGN_RIGHT, 0);
        rows.push_back(r);
    }
    const int pad = R(8);
    const int num_w = text_width_px("99", px) + R(8);
    int len_w = text_width_px("99.9 s", px) + 2; /* the longest length shown, at least this */
    for (const Piece &pc : pieces) len_w = std::max(len_w, text_width_px(editor_piece_cells(pc).length, px) + 2);
    const int range_w = std::max(8, w - 2 * inset - 2 * pad - num_w - len_w - R(4));
    const int line = line_of(px);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        Row &r = rows[i];
        if (i >= pieces.size()) {
            lv_obj_add_flag(r.obj, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(r.obj, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_user_data(r.obj, reinterpret_cast<void *>(static_cast<std::intptr_t>(i)));
        lv_obj_set_pos(r.obj, inset, inset + static_cast<int>(i) * row_h);
        lv_obj_set_size(r.obj, w - 2 * inset, row_h);
        const PieceCells c = editor_piece_cells(pieces[i]);
        set_text(r.num, c.num);
        set_text(r.range, c.range);
        set_text(r.len, c.length);
        const int y = (row_h - line) / 2;
        lv_obj_set_pos(r.num, pad, y);
        lv_obj_set_pos(r.range, pad + num_w, y);
        lv_obj_set_width(r.range, range_w);
        lv_label_set_long_mode(r.range, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(r.len, w - 2 * inset - pad - len_w, y);
        lv_obj_set_width(r.len, len_w);
    }
}

void EditorPage::paint_rows(std::vector<Row> &rows, int sel)
{
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const bool on = static_cast<int>(i) == sel;
        lv_obj_set_style_bg_opa(rows[i].obj, on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(rows[i].obj, on ? geo_.ring : 0, 0); /* canvas: the blue ring inside the row */
    }
    if (sel >= 0 && sel < static_cast<int>(rows.size())) lv_obj_scroll_to_view(rows[static_cast<std::size_t>(sel)].obj, LV_ANIM_OFF);
}

void EditorPage::place_sheet(int n)
{
    if (!sbox_) return;
    const EditorSheet sg = editor_sheet(geo_, in_, n);
    place(sbox_, sg.box);
    lv_obj_set_pos(shead_, sg.head.x, sg.head.y);
    place(slist_, sg.list);
    place(sremove_, sg.remove);
    place(sclose_, sg.close);
    lv_obj_center(lv_obj_get_child(sremove_, 0));
    lv_obj_center(lv_obj_get_child(sclose_, 0));
    build_rows(slist_, sheet_rows_, sg.list.w, sg.row, sg.row_px, pieces_, false);
}

void EditorPage::open_sheet(bool on)
{
    if (!sbox_ || on == sheet_on_) return;
    sheet_on_ = on;
    if (on) {
        place_sheet(static_cast<int>(pieces_.size()));
        paint_rows(sheet_rows_, sel_);
        set_button(sremove_, kEditRemoveMark, editor_sheet(geo_, in_, 1).btn_px, sheet_mark_ms() >= 0 ? col::kEditTrack : kDimBg,
                   sheet_mark_ms() >= 0 ? col::kWhite : col::kEditDimText);
        for (lv_obj_t *o : {sdim_, sbox_, shead_, slist_, sremove_, sclose_}) {
            lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(o);
        }
    } else {
        for (lv_obj_t *o : {sdim_, sbox_, shead_, slist_, sremove_, sclose_}) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
}

std::int64_t EditorPage::sheet_mark_ms() const
{
    if (sel_ < 0 || sel_ >= static_cast<int>(pieces_.size())) return -1;
    const std::int64_t t = pieces_[static_cast<std::size_t>(sel_)].start_ms;
    for (const EditMark &m : marks_)
        if (m.ms == t && (m.kind == MarkKind::Split || m.kind == MarkKind::Start)) return t;
    return -1;
}

std::int64_t EditorPage::sheet_step(int dir) const
{
    if (pieces_.empty()) return -1;
    const int n = static_cast<int>(pieces_.size());
    const int i = sel_ < 0 ? (dir > 0 ? 0 : n - 1) : std::max(0, std::min(n - 1, sel_ + dir));
    return pieces_[static_cast<std::size_t>(i)].start_ms;
}

void EditorPage::paint_bar(const vhs::EditView &v)
{
    total_ = std::max<std::int64_t>(0, v.duration_ms);
    const Rect &b = geo_.bar;
    if (!v.pieces.empty() && total_ > 0) {
        const int x0 = seek_x_of(b, v.pieces.front().start_ms, total_) - b.x;
        const int x1 = seek_x_of(b, v.pieces.back().end_ms, total_) - b.x;
        lv_obj_set_pos(range_, x0, 0);
        lv_obj_set_size(range_, std::max(0, x1 - x0), b.h);
    } else {
        lv_obj_set_size(range_, 0, b.h);
    }
    std::vector<std::int64_t> splits;
    for (const EditMark &m : v.marks)
        if (m.kind == MarkKind::Split) splits.push_back(m.ms);
    while (ticks_.size() < splits.size()) {
        lv_obj_t *t = lv_obj_create(track_);
        plain(t);
        lv_obj_set_style_bg_color(t, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
        ticks_.push_back(t);
    }
    for (std::size_t i = 0; i < ticks_.size(); ++i) {
        if (i >= splits.size()) {
            lv_obj_add_flag(ticks_[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(ticks_[i], LV_OBJ_FLAG_HIDDEN);
        const int x = seek_x_of(b, splits[i], total_) - b.x;
        lv_obj_set_pos(ticks_[i], x - geo_.tick_w / 2, 0);
        lv_obj_set_size(ticks_[i], geo_.tick_w, b.h);
    }
    const int hx = seek_x_of(b, v.pos_ms, total_);
    lv_obj_set_pos(head_, std::max(b.x, std::min(b.right() - geo_.head_w, hx - geo_.head_w / 2)), b.y - geo_.head_over);
}

void EditorPage::set_readout(const vhs::EditView &v)
{
    const std::vector<ReadoutForm> forms = editor_readout_forms(v.pos_text, v.duration_text, v.readout);
    const Rect &r = geo_.readout;
    const bool stacked = r.h >= line_of(geo_.time_px) + line_of(geo_.readout_px);
    const int gap = std::max(8, static_cast<int>(10 * geo_.u));
    ReadoutForm pick = forms.back();
    for (const ReadoutForm &f : forms) {
        const int lw = text_width_px(f.left, geo_.time_px), rw = text_width_px(f.right, geo_.readout_px);
        if (stacked ? (lw + 2 <= r.w && rw + 2 <= r.w) : (lw + gap + rw + 2 <= r.w)) {
            pick = f;
            break;
        }
    }
    set_text(time_, pick.left);
    set_text(count_, pick.right);
    const int lt = line_of(geo_.time_px), lr = line_of(geo_.readout_px);
    lv_obj_set_pos(time_, r.x, r.y);
    if (stacked) {
        lv_obj_set_width(count_, r.w);
        lv_obj_set_style_text_align(count_, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_pos(count_, r.x, r.y + lt);
    } else {
        const int rw = text_width_px(pick.right, geo_.readout_px) + 2;
        lv_obj_set_width(count_, rw);
        lv_obj_set_pos(count_, r.right() - rw, r.y + (lt - lr) * 3 / 4); /* the canvas: both on one baseline */
    }
}

bool EditorPage::note_fits(const vhs::EditView &v) const
{
    if (!v.keyframe_cuts || geo_.note_lines <= 0 || v.keyframe_note.empty()) return v.keyframe_cuts ? false : true;
    auto width = [](const std::string &s, int p) { return text_width_px(s, p); };
    return static_cast<int>(wrap_at_spaces(width, v.keyframe_note, geo_.note_px, geo_.note.w - 2).size()) <= geo_.note_lines;
}

void EditorPage::set_note(const vhs::EditView &v)
{
    const std::string key = (v.keyframe_cuts ? "k" : "m") + v.keyframe_note;
    if (key == note_key_) return;
    note_key_ = key;
    if (geo_.note_lines <= 0) return;
    std::vector<std::string> cand;
    if (v.keyframe_cuts) {
        if (!v.keyframe_note.empty()) {
            cand.push_back(v.keyframe_note + kEditKeyframeShows); /* canvas B */
            cand.push_back(v.keyframe_note);
        }
    } else {
        cand.push_back(kEditExactNote); /* canvas A */
    }
    auto width = [](const std::string &s, int p) { return text_width_px(s, p); };
    for (const std::string &c : cand) {
        const std::vector<std::string> lines = wrap_at_spaces(width, c, geo_.note_px, geo_.note.w - 2);
        if (static_cast<int>(lines.size()) <= geo_.note_lines) {
            lv_label_set_text(note_, join_lines(lines).c_str());
            lv_obj_remove_flag(note_, LV_OBJ_FLAG_HIDDEN);
            return;
        }
    }
    lv_obj_add_flag(note_, LV_OBJ_FLAG_HIDDEN);
}

void EditorPage::update(const vhs::EditView &v, const Notice &notice)
{
    if (chip_ && v.title != title_) {
        title_ = v.title;
        const std::string t = "Edit: " + v.title; /* canvas A */
        const int pad = std::max(1, static_cast<int>(8 * geo_.u + 0.5));
        lv_label_set_text(chip_, t.c_str());
        lv_obj_set_width(chip_, std::min(geo_.chip.w, text_width_px(t, geo_.chip_px) + 2 * pad + 2));
    }
    paint_bar(v);
    set_readout(v);
    set_note(v);
    if (v.playing != playing_ || pos_ == -1) set_button(b_play_, v.playing ? kEditPause : kEditPlay, geo_.play_px, col::kEditTrack, col::kWhite);
    playing_ = v.playing;
    pos_ = v.pos_ms;
    const bool on_mark = v.mark_here != MarkKind::None;
    if (v.split_label != split_text_ || on_mark != on_mark_) {
        split_text_ = v.split_label;
        on_mark_ = on_mark;
        set_button(b_split_, v.split_label.empty() ? std::string(kEditSplit) : v.split_label, geo_.act_px, on_mark ? col::kEditRemoveBg : col::kEditTrack, col::kWhite);
    }
    if (v.can_save != save_ok_) {
        save_ok_ = v.can_save;
        /* D-81: Save dimmed while there is nothing to save; a tap says why (the Controller's toast) */
        set_button(b_save_, kEditSave, geo_.act_px, save_ok_ ? col::kEditBlue : kDimBg, save_ok_ ? col::kWhite : col::kEditDimText);
    }
    const int n = static_cast<int>(v.pieces.size());
    if (b_pieces_ && n != pieces_n_)
        set_button(b_pieces_, geo_.pieces_short ? std::string(kPiecesShort) : editor_pieces_label(n), geo_.act_px, col::kEditTrack, col::kWhite);
    pieces_n_ = n;
    bool changed = v.pieces.size() != pieces_.size();
    for (std::size_t i = 0; !changed && i < v.pieces.size(); ++i)
        changed = v.pieces[i].start_ms != pieces_[i].start_ms || v.pieces[i].end_ms != pieces_[i].end_ms;
    pieces_ = v.pieces;
    marks_ = v.marks;
    const int sel = editor_piece_at(v.pieces, v.pos_ms);
    if (changed) {
        if (list_) build_rows(list_, list_rows_, geo_.list.w, geo_.list_row, geo_.list_px, pieces_, true);
        if (sheet_on_) place_sheet(n);
        sel_ = -2;
    }
    if (sel != sel_) {
        sel_ = sel;
        if (list_) paint_rows(list_rows_, sel);
        if (sheet_on_) paint_rows(sheet_rows_, sel);
    }
    if (sheet_on_) {
        const bool can = sheet_mark_ms() >= 0;
        set_button(sremove_, kEditRemoveMark, editor_sheet(geo_, in_, 1).btn_px, can ? col::kEditTrack : kDimBg, can ? col::kWhite : col::kEditDimText);
    }
    toast_->set(notice);
}

void EditorPage::show_picture(const Picture &p)
{
    if (p.w <= 0 || p.h <= 0) return;
    const Rect at = place_in_box(p.w, p.h, geo_.picture.w, geo_.picture.h);
    std::memset(&dsc_, 0, sizeof dsc_);
    dsc_.header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc_.header.cf = p.fmt == PixFmt::RGB565 ? LV_COLOR_FORMAT_RGB565 : LV_COLOR_FORMAT_XRGB8888;
    dsc_.header.w = static_cast<std::uint32_t>(p.w);
    dsc_.header.h = static_cast<std::uint32_t>(p.h);
    dsc_.header.stride = static_cast<std::uint32_t>(p.stride);
    dsc_.data = p.px.data();
    dsc_.data_size = static_cast<std::uint32_t>(p.px.size());
    lv_image_cache_drop(&dsc_);
    lv_image_set_src(img_, &dsc_);
    if (lv_obj_get_x(img_) != at.x || lv_obj_get_y(img_) != at.y) lv_obj_set_pos(img_, at.x, at.y);
    have_picture_ = true;
}

void EditorPage::clear_picture()
{
    if (have_picture_) lv_image_set_src(img_, nullptr);
    have_picture_ = false;
}

} // namespace ui
} // namespace vhs

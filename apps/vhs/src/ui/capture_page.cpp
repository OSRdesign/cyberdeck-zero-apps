/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: the Capture page (see capture_page.hpp).
 */
#include "capture_page.hpp"

#include "app.hpp"
#include "core/app/rec_indicator.hpp"
#include "core/record/disk_guard.hpp"
#include "core/timelapse/timelapse.hpp"
#include "list_text.hpp"
#include "net_glyphs.hpp"
#include "theme.hpp"

#include "cp0_ui_metrics_lvgl.h"
#include "lvgl/src/misc/cache/instance/lv_image_cache.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace vhs {
namespace ui {
namespace {

constexpr const char *kTurnedOverlay = "Camera turned. Restarting...";
constexpr const char *kTurnedNote = "The camera switch was moved. The picture comes back in about 3 seconds, upright, at "
                                    "the sizes the camera now offers.";
constexpr const char *kNoCameraTitle = "No camera found";
constexpr const char *kNoCameraText = "Plug the camera into a USB port. VHS shows the picture as soon as it appears.";
/* the canvas's Countdown note, with the timer's own seconds */
std::string countdown_note(int total)
{
    return "Self-timer " + std::to_string(total) +
           " s: the countdown runs over the live picture. A tap, Esc or Stop cancels it and nothing is taken. For a "
           "video the recording starts at zero; for a photo the picture flashes once.";
}

void plain(lv_obj_t *o)
{
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

void place(lv_obj_t *o, const Rect &r)
{
    lv_obj_set_pos(o, r.x, r.y);
    lv_obj_set_size(o, r.w, r.h);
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

void show(lv_obj_t *o, bool on)
{
    if (!o) return;
    if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

void set_text(lv_obj_t *l, const std::string &t)
{
    if (std::strcmp(lv_label_get_text(l), t.c_str()) != 0) lv_label_set_text(l, t.c_str());
}

void dim(lv_obj_t *b, bool on)
{
    lv_obj_set_style_opa(b, on ? LV_OPA_50 : LV_OPA_COVER, 0);
}

/* A label too wide for its button (a dense panel: 480x480 at 11.3 px/mm) takes a font up to 20 % smaller, then wraps
 * at its spaces onto two centred lines, instead of being cut; a label that fits keeps its font and natural size (the
 * canvas sizes are unchanged). */
void fit_label(lv_obj_t *l, int px, int room)
{
    if (room <= 0) return;
    const char *text = lv_label_get_text(l);
    lv_point_t sz;
    int p = px;
    for (; p >= std::max(10, px * 8 / 10); --p) {
        lv_text_get_size(&sz, text, cp0_ui_font_px(p), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (sz.x <= room) break;
    }
    if (p == px) return;
    if (p < std::max(10, px * 8 / 10)) p = std::max(10, px * 8 / 10);
    lv_obj_set_style_text_font(l, cp0_ui_font_px(p), 0);
    if (sz.x > room && std::strchr(text, ' ')) {
        lv_obj_set_width(l, room);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    }
}

/* the canvas's Recording note, with the recorded size ("720p", "1080p", else WxH); the no-microphone variant is
 * provisional (brief 12.4 item 3) */
std::string recording_note(const Snapshot &s)
{
    /* 0.2.0 (the owner's board 3a, variant A): the format word is dropped, the chip beside the timer says it */
    /* 0.4.0 (canvas boards 6a to 6c): "With sound" for every input, "Microphone muted" while it is muted */
    return std::string(s.rec_audio ? (s.rec_muted ? "Microphone muted" : "With sound") : "Without sound") +
           ". Stop with R, Space or the red button; it asks nothing and saves the scene.";
}

bool no_camera_page(CamState s)
{
    return s == CamState::NoCamera || s == CamState::NotBack || s == CamState::Failed;
}

} // namespace

CapturePage::CapturePage(lv_obj_t *root, const CaptureLayout &geo, CaptureActions act)
    : root_(root), geo_(geo), act_(std::move(act))
{
    /* one layer over the page's root holds every object of this page (shown / hidden with the review page) */
    root_ = lv_obj_create(root);
    plain(root_);
    lv_obj_set_pos(root_, 0, 0);
    lv_obj_set_size(root_, LV_PCT(100), LV_PCT(100));
    fns_[0] = act_.shutter;
    fns_[1] = act_.toggle;
    fns_[2] = act_.scenes;
    fns_[3] = act_.settings;
    fns_[4] = act_.scenes;
    fns_[5] = act_.cancel;
    fns_[6] = fns_[7] = nullptr;
    fns_[8] = act_.camera;

    panel_ = lv_obj_create(root_);
    plain(panel_);
    place(panel_, geo_.panel);
    lv_obj_set_style_bg_color(panel_, lv_color_hex(col::kPanel), 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel_, geo_.panel_radius, 0);

    /* the picture box: black (the border of a letterboxed or pillarboxed frame); no rounded corners (an LVGL corner
     * mask over a 30 fps image costs the slow boards too much) */
    box_ = lv_obj_create(root_);
    plain(box_);
    place(box_, geo_.picture);
    lv_obj_set_style_bg_color(box_, lv_color_hex(col::kPicture), 0);
    lv_obj_set_style_bg_opa(box_, LV_OPA_COVER, 0);
    img_ = lv_image_create(box_);
    lv_obj_remove_flag(img_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(img_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(img_, 0, 0);

    chip_ = label(box_, geo_.chip_px, col::kWhite);
    lv_obj_set_style_text_opa(chip_, LV_OPA_80, 0);
    lv_obj_set_style_bg_color(chip_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(chip_, 115, 0); /* rgba(0,0,0,.45) */
    lv_obj_set_style_radius(chip_, geo_.chip_radius, 0);
    lv_obj_set_style_pad_hor(chip_, geo_.chip_pad_h, 0);
    lv_obj_set_style_pad_ver(chip_, geo_.chip_pad_v, 0);
    lv_obj_set_pos(chip_, geo_.chip_x, geo_.chip_y);

    dim_ = lv_obj_create(box_);
    plain(dim_);
    lv_obj_set_pos(dim_, 0, 0);
    lv_obj_set_size(dim_, geo_.picture.w, geo_.picture.h);
    lv_obj_set_style_bg_color(dim_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(dim_, 140, 0); /* rgba(0,0,0,.55) */
    dim_text_ = label(dim_, geo_.overlay_px, col::kWhite);
    lv_obj_set_width(dim_text_, geo_.picture.w * 9 / 10);
    lv_obj_set_style_text_align(dim_text_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(dim_text_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_center(dim_text_);
    show(dim_, false);
    /* 0.9.0 (066 V8, mockup screen 5): a network camera's message in the picture area: the spinner (Connecting), the line, the grey
     * line, Pair again (Refused); centred in the box, over the black picture */
    net_msg_ = lv_obj_create(box_);
    plain(net_msg_);
    lv_obj_set_pos(net_msg_, 0, 0);
    lv_obj_set_size(net_msg_, geo_.picture.w, geo_.picture.h);
    lv_obj_set_flex_flow(net_msg_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(net_msg_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(net_msg_, std::max(4, static_cast<int>(12 * geo_.u)), 0);
    {
        const int sd = std::max(20, std::min(static_cast<int>(44 * geo_.u), geo_.picture.h / 4));
        net_spin_ = lv_spinner_create(net_msg_);
        lv_obj_remove_flag(net_spin_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(net_spin_, sd, sd);
        lv_obj_set_style_arc_width(net_spin_, std::max(3, sd / 9), LV_PART_MAIN);
        lv_obj_set_style_arc_color(net_spin_, lv_color_hex(col::kNetSpinTrack), LV_PART_MAIN);
        lv_obj_set_style_arc_width(net_spin_, std::max(3, sd / 9), LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(net_spin_, lv_color_hex(col::kNetAmber), LV_PART_INDICATOR);
    }
    net_title_ = label(net_msg_, geo_.overlay_px, col::kWhite);
    lv_obj_set_width(net_title_, geo_.picture.w * 9 / 10);
    lv_obj_set_style_text_align(net_title_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(net_title_, LV_LABEL_LONG_MODE_WRAP);
    net_small_ = label(net_msg_, geo_.nc_text_px, col::kMuted);
    lv_obj_set_width(net_small_, geo_.picture.w * 9 / 10);
    lv_obj_set_style_text_align(net_small_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(net_small_, LV_LABEL_LONG_MODE_WRAP);
    {
        /* Pair again: the mockup's primary button (amber, dark text), TARGET high */
        const int bh = geo_.nc_scenes.h; /* the No camera page's Scenes button: TARGET or more */
        const int bpx = geo_.nc_scenes_px;
        const int bw = std::min(geo_.picture.w * 9 / 10, std::max(2 * bh, text_width_px(kNetPairAgain, bpx) + 2 * std::max(10, static_cast<int>(22 * geo_.u))));
        net_pair_ = lv_button_create(net_msg_);
        lv_obj_remove_style_all(net_pair_);
        lv_obj_set_size(net_pair_, bw, bh);
        lv_obj_add_flag(net_pair_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(net_pair_, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(net_pair_, geo_.button_radius, 0);
        lv_obj_set_style_bg_color(net_pair_, lv_color_hex(col::kNetAmber), 0);
        lv_obj_set_style_bg_color(net_pair_, lv_color_hex(col::kGold), LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(net_pair_, LV_OPA_COVER, 0);
        lv_obj_set_style_outline_color(net_pair_, lv_color_hex(col::kText), LV_STATE_FOCUS_KEY);
        lv_obj_set_style_outline_width(net_pair_, 2, LV_STATE_FOCUS_KEY);
        lv_obj_set_style_outline_pad(net_pair_, 2, LV_STATE_FOCUS_KEY);
        lv_obj_t *t = label(net_pair_, bpx, col::kGoldInk);
        lv_label_set_text(t, kNetPairAgain);
        lv_obj_center(t);
        lv_obj_set_user_data(net_pair_, reinterpret_cast<void *>(static_cast<std::intptr_t>(14)));
        lv_obj_add_event_cb(net_pair_, button_cb, LV_EVENT_CLICKED, this);
    }
    show(net_msg_, false);

    /* the countdown: the canvas's 96u ring (6u, red #e0553a) over a 35 % black disc, the number 52u white */
    cd_ring_ = lv_obj_create(box_);
    plain(cd_ring_);
    lv_obj_set_size(cd_ring_, geo_.cd_d, geo_.cd_d);
    lv_obj_set_style_radius(cd_ring_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(cd_ring_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(cd_ring_, 89, 0); /* rgba(0,0,0,.35) */
    lv_obj_set_style_border_color(cd_ring_, lv_color_hex(col::kHot), 0);
    lv_obj_set_style_border_width(cd_ring_, geo_.cd_border, 0);
    lv_obj_center(cd_ring_);
    cd_num_ = label(cd_ring_, geo_.cd_px, col::kWhite);
    lv_obj_center(cd_num_);
    show(cd_ring_, false);
    /* the flash: a white veil over the picture, faded out */
    flash_ = lv_obj_create(box_);
    plain(flash_);
    lv_obj_set_pos(flash_, 0, 0);
    lv_obj_set_size(flash_, geo_.picture.w, geo_.picture.h);
    lv_obj_set_style_bg_color(flash_, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(flash_, LV_OPA_COVER, 0);
    show(flash_, false);
    /* a tap on the picture cancels the countdown (the box takes taps only then) */
    lv_obj_add_event_cb(box_, box_cb, LV_EVENT_CLICKED, this);

    shutter_ = lv_button_create(root_);
    lv_obj_remove_style_all(shutter_);
    place(shutter_, geo_.shutter);
    lv_obj_add_flag(shutter_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(shutter_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(shutter_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(shutter_, lv_color_hex(col::kShutterBg), 0);
    lv_obj_set_style_bg_opa(shutter_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(shutter_, lv_color_hex(col::kShutterRing), 0);
    lv_obj_set_style_border_width(shutter_, geo_.ring, 0);
    lv_obj_set_style_outline_color(shutter_, lv_color_hex(col::kText), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_width(shutter_, 2, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_pad(shutter_, 2, LV_STATE_FOCUS_KEY);
    face_ = lv_obj_create(shutter_);
    plain(face_);
    const int fd = geo_.shutter.w * 66 / 100;
    lv_obj_set_size(face_, fd, fd);
    lv_obj_set_style_radius(face_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(face_, lv_color_hex(col::kWhite), 0);
    lv_obj_set_style_bg_opa(face_, LV_OPA_COVER, 0);
    lv_obj_center(face_);
    /* recording: the canvas's red rounded square (0.34 of the shutter) in a red ring */
    rec_face_ = lv_obj_create(shutter_);
    plain(rec_face_);
    lv_obj_set_size(rec_face_, geo_.rec_face, geo_.rec_face);
    lv_obj_set_style_radius(rec_face_, geo_.rec_face_radius, 0);
    lv_obj_set_style_bg_color(rec_face_, lv_color_hex(col::kHot), 0);
    lv_obj_set_style_bg_opa(rec_face_, LV_OPA_COVER, 0);
    lv_obj_center(rec_face_);
    show(rec_face_, false);
    lv_obj_add_event_cb(shutter_, button_cb, LV_EVENT_CLICKED, this);
    lv_obj_set_user_data(shutter_, reinterpret_cast<void *>(static_cast<std::intptr_t>(0)));

    toggle_ = make_button(root_, geo_.toggle, "Photo | Video", geo_.toggle_px, nullptr);
    toggle_text_ = lv_obj_get_child(toggle_, 0);
    lv_obj_set_user_data(toggle_, reinterpret_cast<void *>(static_cast<std::intptr_t>(1)));
    if (geo_.square) {
        /* Photo and Video as two stacked buttons (the toggle is the "Photo now" button while recording) */
        photo_btn_ = make_button(root_, geo_.photo_btn, "Photo", geo_.mode_px, nullptr);
        video_btn_ = make_button(root_, geo_.video_btn, "Video", geo_.mode_px, nullptr);
        lv_obj_set_user_data(photo_btn_, reinterpret_cast<void *>(static_cast<std::intptr_t>(6)));
        lv_obj_set_user_data(video_btn_, reinterpret_cast<void *>(static_cast<std::intptr_t>(7)));
        tl_btn_ = make_button(root_, geo_.tl_btn, kTlModeName, geo_.mode_px, nullptr); /* 0.6.0: the third mode */
        lv_obj_set_user_data(tl_btn_, reinterpret_cast<void *>(static_cast<std::intptr_t>(12)));
        show(toggle_, false);
    }
    scenes_ = make_button(root_, geo_.scenes, "Scenes", geo_.button_px, nullptr, &scenes_sub_);
    if (geo_.square) {
        /* "Scenes · 7" on one line (canvas Main): the count beside the name, in the button's type */
        lv_obj_set_flex_flow(scenes_, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(scenes_, std::max(4, geo_.button_px / 3), 0);
        lv_obj_set_style_text_font(scenes_sub_, cp0_ui_font_px(geo_.button_px), 0);
        lv_obj_set_style_text_color(scenes_sub_, lv_color_hex(col::kStatus), 0);
    }
    lv_obj_set_user_data(scenes_, reinterpret_cast<void *>(static_cast<std::intptr_t>(2)));
    settings_ = make_button(root_, geo_.settings, "Settings", geo_.button_px, nullptr);
    lv_obj_set_user_data(settings_, reinterpret_cast<void *>(static_cast<std::intptr_t>(3)));
    /* 0.6.0: Set up (Time-lapse mode before a run) */
    setup_ = make_button(root_, geo_.tl_setup, kTlSetUp, geo_.button_px, nullptr);
    lv_obj_set_user_data(setup_, reinterpret_cast<void *>(static_cast<std::intptr_t>(13)));
    show(setup_, false);
    /* the countdown's Cancel: the canvas's primary button in Scenes' place */
    cancel_ = make_button(root_, geo_.scenes, "Cancel", geo_.button_px, nullptr);
    lv_obj_set_user_data(cancel_, reinterpret_cast<void *>(static_cast<std::intptr_t>(5)));
    lv_obj_set_style_bg_color(cancel_, lv_color_hex(col::kPrimary), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(cancel_, 0), lv_color_hex(col::kWhite), 0);
    show(cancel_, false);

    /* the Square class: the status line (the left half in title_, the right half in status_r_), no note */
    title_ = label(root_, geo_.square ? geo_.status_px : geo_.title_px, geo_.square ? col::kStatus : col::kText);
    lv_obj_set_pos(title_, geo_.title.x, geo_.title.y);
    lv_obj_set_width(title_, geo_.title.w);
    lv_label_set_long_mode(title_, LV_LABEL_LONG_MODE_DOTS);
    note_ = label(root_, geo_.note_px, col::kMuted);
    lv_obj_set_pos(note_, geo_.note.x, geo_.note.y);
    lv_obj_set_width(note_, geo_.note.w);
    lv_label_set_long_mode(note_, LV_LABEL_LONG_MODE_WRAP);
    if (geo_.square) {
        status_r_ = label(root_, geo_.status_px, col::kStatus);
        lv_label_set_long_mode(status_r_, LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_style_text_align(status_r_, LV_TEXT_ALIGN_RIGHT, 0);
        show(note_, false);
    }

    nc_title_ = label(root_, geo_.nc_title_px, col::kText);
    lv_obj_set_style_text_align(nc_title_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(nc_title_, LV_LABEL_LONG_MODE_WRAP);
    nc_text_ = label(root_, geo_.nc_text_px, col::kMuted);
    lv_obj_set_style_text_align(nc_text_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(nc_text_, LV_LABEL_LONG_MODE_WRAP);
    nc_hint_ = label(root_, geo_.nc_hint_px, col::kMuted);
    lv_obj_set_style_text_align(nc_hint_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(nc_hint_, LV_LABEL_LONG_MODE_WRAP);
    nc_scenes_ = make_button(root_, geo_.nc_scenes, "Scenes", geo_.nc_scenes_px, nullptr);
    lv_obj_set_user_data(nc_scenes_, reinterpret_cast<void *>(static_cast<std::intptr_t>(4)));
    set_text(nc_title_, kNoCameraTitle);
    set_text(nc_text_, kNoCameraText);
    place_nocamera(false);

    /* the recording's tags (canvas Recording-480x320): REC at the chip's place, Sound on at the bottom left */
    if (geo_.square)
        rec_tag_ = make_tag(geo_.chip_x, geo_.chip_y, geo_.rec_tag_h, geo_.rec_tag_pad_l, geo_.rec_tag_pad_r,
                            geo_.rec_tag_gap, geo_.rec_tag_dot, geo_.rec_tag_px, geo_.rec_tag_h / 2, col::kHot, &rec_text_,
                            &rec_dot_);
    else
        rec_tag_ = make_tag(geo_.chip_x, geo_.chip_y, geo_.tag_h, geo_.tag_pad, geo_.tag_pad, geo_.tag_gap, geo_.tag_dot,
                            geo_.tag_px, geo_.tag_radius, col::kHot, &rec_text_, &rec_dot_);
    lv_obj_t *lamp_text = nullptr;
    lamp_tag_ = make_tag(geo_.chip_x, geo_.lamp_y, geo_.tag_h, geo_.tag_pad, geo_.tag_pad, geo_.tag_gap, geo_.tag_dot,
                         geo_.tag_px, geo_.tag_radius, col::kLamp, &lamp_text);
    if (geo_.lamp_inset >= 0) lv_obj_align(lamp_tag_, LV_ALIGN_TOP_RIGHT, -geo_.lamp_inset, geo_.lamp_y);
    lv_label_set_text(lamp_text, "Sound on");
    {
        /* 0.4.0 (P2d): the meter strip over the picture's bottom, the muted tag, the touch box. The canvas puts the meter under the picture;
         * the app's picture is the P1 layout's (352x198 at 480x320), under it there is room for the note only: decisions.md. One touch box
         * (TARGET high at least) holds the strip, the meter and, where the lamp is at the picture's bottom, both tags: a tap on any of
         * them mutes and unmutes. */
        const int bar_h = std::max(10, static_cast<int>(14 * geo_.u));
        const int label_px = std::max({11, static_cast<int>(11 * geo_.u), cp0_ui_metrics_get()->text_px[CP0_TEXT_CAPTION]}); /* PEAK and TARGET: CAPTION at least (D-53) */
        const int inset = std::max(3, static_cast<int>(4 * geo_.u));
        meter_h_ = MeterView::needed_height(bar_h, label_px, true) + 2 * inset;
        lamp_up_ = meter_h_ + inset;
        const bool low_tags = geo_.lamp_inset < 0; /* the tags sit above the strip (not the Square class's top right) */
        const int hit_h = std::min(geo_.picture.h, std::max(meter_h_ + (low_tags ? geo_.tag_h + 2 * inset : 0), std::max(geo_.toggle.h, geo_.shutter.h / 2)));
        hit_y_ = geo_.picture.h - hit_h;
        mute_hit_ = lv_obj_create(box_);
        plain(mute_hit_);
        lv_obj_add_flag(mute_hit_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(mute_hit_, 0, hit_y_);
        lv_obj_set_size(mute_hit_, geo_.picture.w, hit_h);
        lv_obj_add_event_cb(mute_hit_, mute_cb, LV_EVENT_CLICKED, this);
        meter_bg_ = lv_obj_create(mute_hit_);
        plain(meter_bg_);
        lv_obj_set_pos(meter_bg_, 0, hit_h - meter_h_);
        lv_obj_set_size(meter_bg_, geo_.picture.w, meter_h_);
        lv_obj_set_style_bg_color(meter_bg_, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(meter_bg_, 140, 0);
        meter_ = std::make_unique<MeterView>(mute_hit_);
        meter_->place(Rect{inset * 2, hit_h - meter_h_ + inset, geo_.picture.w - 4 * inset, meter_h_ - 2 * inset}, bar_h, label_px, true);
        meter_->show(false);
        lv_obj_t *mute_text = nullptr;
        mute_tag_ = make_tag(geo_.chip_x, geo_.lamp_y, geo_.tag_h, geo_.tag_pad, geo_.tag_pad, geo_.tag_gap, geo_.tag_dot, geo_.tag_px,
                             geo_.tag_radius, col::kMuted, &mute_text);
        if (geo_.lamp_inset >= 0) lv_obj_align(mute_tag_, LV_ALIGN_TOP_RIGHT, -geo_.lamp_inset, geo_.lamp_y);
        lv_label_set_text(mute_text, "Mic muted");
        if (low_tags)
            for (lv_obj_t *t : {lamp_tag_, mute_tag_}) lv_obj_set_parent(t, mute_hit_);
        show(mute_hit_, false);
    }
    {
        /* 0.2.0: the format chip beside the timer ("H.264 720p", "MJPEG 1080p"; the owner's boards 3a, 3c, 3d): a pill as high as
         * the REC tag, to its right; 18 px at 640x480 (22 px tag), 13 px at 480x320 (15 px tag) */
        const int th = geo_.square ? geo_.rec_tag_h : geo_.tag_h;
        const int tpx = geo_.square ? geo_.rec_tag_px : geo_.tag_px;
        const int pad = geo_.square ? geo_.rec_tag_pad_l : geo_.tag_pad;
        rec_chip_h_ = th;
        /* the canvas's gaps: 6 px at a 28 px pill, 20 px at 40, between in proportion; never under 6 */
        rec_chip_gap_ = std::max(6, 6 + (th - 28) * 14 / 12);
        rec_chip_ = lv_obj_create(box_);
        plain(rec_chip_);
        lv_obj_set_pos(rec_chip_, geo_.chip_x, geo_.chip_y);
        lv_obj_set_size(rec_chip_, LV_SIZE_CONTENT, th);
        lv_obj_set_style_bg_color(rec_chip_, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(rec_chip_, 140, 0); /* as the REC tag */
        lv_obj_set_style_radius(rec_chip_, geo_.square ? th / 2 : geo_.tag_radius, 0);
        lv_obj_set_style_pad_left(rec_chip_, pad, 0);
        lv_obj_set_style_pad_right(rec_chip_, pad, 0);
        lv_obj_set_flex_flow(rec_chip_, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(rec_chip_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        rec_chip_text_ = label(rec_chip_, std::max(12, (tpx * 84 + 50) / 100), col::kWhite);
        show(rec_chip_, false);
    }
    /* 0.6.0: the TIME-LAPSE chip (board A): the format chip's look at the picture's bottom left */
    tl_chip_ = label(box_, geo_.chip_px, col::kWhite);
    lv_obj_set_style_text_opa(tl_chip_, LV_OPA_80, 0);
    lv_obj_set_style_bg_color(tl_chip_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(tl_chip_, 115, 0);
    lv_obj_set_style_radius(tl_chip_, geo_.chip_radius, 0);
    lv_obj_set_style_pad_hor(tl_chip_, geo_.chip_pad_h, 0);
    lv_obj_set_style_pad_ver(tl_chip_, geo_.chip_pad_v, 0);
    lv_label_set_text(tl_chip_, kTlChip);
    lv_obj_align(tl_chip_, LV_ALIGN_BOTTOM_LEFT, geo_.chip_x, -geo_.chip_y);
    show(tl_chip_, false);

    /* 0.1.2: the camera chip, over the picture's top right (the button is as wide as the name; the layout gives its room) */
    cam_ = make_button(root_, geo_.cam_chip, "", geo_.cam_chip_px, nullptr);
    lv_obj_set_user_data(cam_, reinterpret_cast<void *>(static_cast<std::intptr_t>(8)));
    lv_obj_set_style_bg_opa(cam_, 200, 0);
    cam_text_ = lv_obj_get_child(cam_, 0);
    lv_label_set_long_mode(cam_text_, LV_LABEL_LONG_MODE_DOTS);
    /* 0.9.0 (D3): the Wi-Fi bars before a network camera's name (white over the picture); hidden for a USB camera */
    cam_bars_ = make_wifi_bars(cam_, std::max(8, geo_.cam_chip_px * 80 / 100), 0, true);
    lv_obj_move_to_index(cam_bars_, 0);
    show(cam_bars_, false);
    show(cam_, false);

    /* 0.1.2: the Exposure row, over the picture's bottom: [-] label [+] (the label brings Auto back) */
    exp_fn_ = act_.exposure;
    exp_minus_ = make_button(root_, geo_.exp_minus, "-", geo_.exp_px + 3, nullptr);
    exp_label_ = make_button(root_, geo_.exp_label, "Exposure Auto", geo_.exp_px, nullptr);
    exp_plus_ = make_button(root_, geo_.exp_plus, "+", geo_.exp_px + 3, nullptr);
    lv_obj_set_user_data(exp_minus_, reinterpret_cast<void *>(static_cast<std::intptr_t>(9)));
    lv_obj_set_user_data(exp_label_, reinterpret_cast<void *>(static_cast<std::intptr_t>(10)));
    lv_obj_set_user_data(exp_plus_, reinterpret_cast<void *>(static_cast<std::intptr_t>(11)));
    for (lv_obj_t *b : {exp_minus_, exp_label_, exp_plus_}) lv_obj_set_style_bg_opa(b, 200, 0);
    exp_text_ = lv_obj_get_child(exp_label_, 0);
    lv_obj_set_width(exp_text_, std::max(1, geo_.exp_label.w - 2 * std::max(2, static_cast<int>(4 * geo_.u))));
    lv_label_set_long_mode(exp_text_, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(exp_text_, LV_TEXT_ALIGN_CENTER, 0);
    for (lv_obj_t *b : {exp_minus_, exp_label_, exp_plus_}) show(b, false);

    toast_ = std::make_unique<Toast>(root_, geo_.toast, geo_.toast_px, nullptr);

    if (lv_group_t *g = cdk::input_group()) {
        for (lv_obj_t *b : group_objs()) lv_group_add_obj(g, b);
    }
    for (lv_obj_t *o : {nc_title_, nc_text_, nc_hint_, nc_scenes_}) show(o, false);
    show(chip_, false);
}

CapturePage::~CapturePage()
{
    if (img_ && lv_obj_is_valid(img_)) lv_image_set_src(img_, nullptr); /* before the pictures go */
}

lv_obj_t *CapturePage::make_button(lv_obj_t *parent, const Rect &r, const char *name, int px, std::function<void()> fn,
                                   lv_obj_t **sub)
{
    (void)fn;
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_remove_style_all(b);
    place(b, r);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(b, lv_color_hex(col::kButton), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, geo_.button_radius, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(col::kButtonPressed), LV_STATE_PRESSED);
    lv_obj_set_style_outline_color(b, lv_color_hex(col::kText), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_width(b, 2, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_pad(b, 0, LV_STATE_FOCUS_KEY);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *n = label(b, px, col::kText);
    lv_label_set_text(n, name);
    fit_label(n, px, r.w - 2 * std::max(2, static_cast<int>(4 * geo_.u)));
    if (sub) {
        *sub = label(b, geo_.sub_px, col::kMuted);
        show(*sub, false); /* the scene count comes with Scenes (M4) */
    }
    lv_obj_add_event_cb(b, button_cb, LV_EVENT_CLICKED, this);
    return b;
}

std::vector<lv_obj_t *> CapturePage::group_objs() const
{
    std::vector<lv_obj_t *> v{shutter_, toggle_};
    if (photo_btn_) v.push_back(photo_btn_);
    if (video_btn_) v.push_back(video_btn_);
    if (tl_btn_) v.push_back(tl_btn_);
    if (!geo_.square) v.push_back(setup_); /* the column and the rows: under the mode button */
    for (lv_obj_t *b : {scenes_, cancel_}) v.push_back(b);
    if (geo_.square) v.push_back(setup_);  /* the Square class: before Settings, in Settings' row */
    for (lv_obj_t *b : {settings_, nc_scenes_}) v.push_back(b);
    for (lv_obj_t *b : {exp_minus_, exp_label_, exp_plus_}) v.push_back(b);
    v.push_back(cam_);
    if (net_pair_) v.push_back(net_pair_); /* 0.9.0 */
    return v;
}

void CapturePage::set_selected(lv_obj_t *b, bool on)
{
    /* the chosen mode: the pressed grey with an amber ring inside (canvas Main) */
    lv_obj_set_style_bg_color(b, lv_color_hex(on ? col::kButtonPressed : col::kButton), 0);
    lv_obj_set_style_border_color(b, lv_color_hex(col::kAccent), 0);
    lv_obj_set_style_border_width(b, on ? std::max(2, geo_.ring / 2) : 0, 0);
    lv_obj_set_style_text_color(lv_obj_get_child(b, 0), lv_color_hex(on ? col::kWhite : col::kText), 0);
}

/* The Square class's status line: the left and the right half on one line. Each half has candidates, longest first; the
 * first pair (the left one first, then the right one) that fits the line is shown, else the shortest of both, the left
 * one cut with dots. The right half sits at the line's right edge, the left one takes the room that is left. */
void CapturePage::set_status(const std::vector<std::string> &lefts, const std::vector<std::string> &rights)
{
    const lv_font_t *font = cp0_ui_font_px(geo_.status_px);
    auto width = [font](const std::string &t) {
        lv_point_t sz{0, 0};
        if (!t.empty()) lv_text_get_size(&sz, t.c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        return sz.x;
    };
    const int gap = std::max(8, geo_.status_px);
    std::size_t li = lefts.size() - 1, ri = rights.size() - 1;
    bool found = false;
    for (std::size_t l = 0; l < lefts.size() && !found; ++l)
        for (std::size_t r = 0; r < rights.size() && !found; ++r)
            if (width(lefts[l]) + width(rights[r]) + (rights[r].empty() ? 0 : gap) <= geo_.status.w) {
                li = l;
                ri = r;
                found = true;
            }
    const std::string &right = rights[ri];
    if (right != status_r_text_ || lv_label_get_text(status_r_)[0] == 0) {
        status_r_text_ = right;
        lv_label_set_text(status_r_, right.c_str());
    }
    const int line = geo_.status_px * 5 / 4;
    const int y = geo_.status.y + (geo_.status.h - line) / 2;
    const int rw = std::min(geo_.status.w, width(right) + 2);
    lv_obj_set_size(status_r_, rw, line);
    lv_obj_set_pos(status_r_, geo_.status.x + geo_.status.w - rw, y);
    lv_obj_set_size(title_, std::max(1, geo_.status.w - rw - (right.empty() ? 0 : gap)), line);
    lv_obj_set_pos(title_, geo_.status.x, y);
    set_text(title_, lefts[li]);
}

lv_obj_t *CapturePage::make_tag(int x, int y, int h, int pad_l, int pad_r, int gap, int dot_d, int px, int radius,
                                std::uint32_t dot, lv_obj_t **text, lv_obj_t **dot_obj)
{
    lv_obj_t *t = lv_obj_create(box_);
    plain(t);
    lv_obj_set_pos(t, x, y);
    lv_obj_set_size(t, LV_SIZE_CONTENT, h);
    lv_obj_set_style_bg_color(t, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(t, 140, 0); /* rgba(0,0,0,.55) */
    lv_obj_set_style_radius(t, radius, 0);
    lv_obj_set_style_pad_left(t, pad_l, 0);
    lv_obj_set_style_pad_right(t, pad_r, 0);
    lv_obj_set_style_pad_column(t, gap, 0);
    lv_obj_set_flex_flow(t, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(t, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *d = lv_obj_create(t);
    plain(d);
    lv_obj_set_size(d, dot_d, dot_d);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(d, lv_color_hex(dot), 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    if (dot_obj) *dot_obj = d;
    *text = label(t, px, col::kWhite);
    show(t, false);
    return t;
}

void CapturePage::tick(std::int64_t now_ms)
{
    /* the dot keeps its place while dark (the text does not move) */
    if (rec_dot_)
        lv_obj_set_style_opa(rec_dot_, rec_dot_shown(starting_, now_ms, since_ms_) ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
}

void CapturePage::button_cb(lv_event_t *e)
{
    auto *self = static_cast<CapturePage *>(lv_event_get_user_data(e));
    lv_obj_t *b = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
    const int i = static_cast<int>(reinterpret_cast<std::intptr_t>(lv_obj_get_user_data(b)));
    if (i == 6 || i == 7 || i == 12) { /* Square class: Photo / Video / Time-lapse; the one already chosen does nothing */
        const CaptureMode want = i == 6 ? CaptureMode::Photo : i == 7 ? CaptureMode::Video : CaptureMode::Timelapse;
        if (want != self->mode_ && self->act_.mode) self->act_.mode(want);
        return;
    }
    if (i == 14) { /* 0.9.0: Pair again */
        if (self->act_.pair_again) self->act_.pair_again();
        return;
    }
    if (i == 13) { /* 0.6.0: Set up */
        if (self->act_.setup) self->act_.setup();
        return;
    }
    if (i >= 9 && i <= 11) { /* 0.1.2: the Exposure row */
        if (self->exp_fn_) self->exp_fn_(i == 9 ? -1 : (i == 11 ? 1 : 0));
        return;
    }
    if (i >= 0 && i < 9 && i != 6 && i != 7 && self->fns_[i]) self->fns_[i]();
}

void CapturePage::mute_cb(lv_event_t *e)
{
    auto *self = static_cast<CapturePage *>(lv_event_get_user_data(e));
    if (self->act_.mute) self->act_.mute();
}

void CapturePage::box_cb(lv_event_t *e)
{
    auto *self = static_cast<CapturePage *>(lv_event_get_user_data(e));
    if (self->counting_ && self->act_.cancel) self->act_.cancel();
}

void CapturePage::flash_anim_cb(void *obj, int32_t v)
{
    lv_obj_t *o = static_cast<lv_obj_t *>(obj);
    lv_obj_set_style_bg_opa(o, static_cast<lv_opa_t>(v), 0);
    if (v <= 0) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

void CapturePage::place_nocamera(bool hint)
{
    const Rect t = hint ? geo_.nch_title : geo_.nc_title;
    const Rect x = hint ? geo_.nch_text : geo_.nc_text;
    const Rect b = hint ? geo_.nch_scenes : geo_.nc_scenes;
    lv_obj_set_pos(nc_title_, t.x, t.y);
    lv_obj_set_width(nc_title_, t.w);
    lv_obj_set_pos(nc_text_, x.x, x.y);
    lv_obj_set_width(nc_text_, x.w);
    lv_obj_set_pos(nc_hint_, geo_.nc_hint.x, geo_.nc_hint.y);
    lv_obj_set_width(nc_hint_, geo_.nc_hint.w);
    place(nc_scenes_, b);
}

/* 0.6.0: the buttons in their Time-lapse places (with Set up) or in the usual ones; the shutter's faces follow its size */
void CapturePage::place_buttons(bool tl)
{
    if (tl == tl_places_) return;
    tl_places_ = tl;
    const Rect sh = tl ? geo_.tl_shutter : geo_.shutter;
    place(shutter_, sh);
    const int fd = sh.w * 66 / 100;
    lv_obj_set_size(face_, fd, fd);
    const int rf = tl ? std::max(4, sh.w * (geo_.square ? 47 : 34) / 100) : geo_.rec_face;
    lv_obj_set_size(rec_face_, rf, rf);
    lv_obj_center(face_);
    lv_obj_center(rec_face_);
    place(toggle_, tl ? geo_.tl_toggle : geo_.toggle);
    place(scenes_, tl ? geo_.tl_scenes : geo_.scenes);
    place(cancel_, tl ? geo_.tl_scenes : geo_.scenes);
    place(settings_, tl ? geo_.tl_settings : geo_.settings);
    lv_obj_t *n = lv_obj_get_child(settings_, 0);
    lv_obj_set_style_text_font(n, cp0_ui_font_px(geo_.button_px), 0);
    lv_obj_set_width(n, LV_SIZE_CONTENT);
    lv_label_set_long_mode(n, LV_LABEL_LONG_MODE_CLIP);
    fit_label(n, geo_.button_px, (tl ? geo_.tl_settings : geo_.settings).w - 2 * std::max(2, static_cast<int>(4 * geo_.u)));
}

void CapturePage::show_page(bool on)
{
    show(root_, on);
    lv_group_t *g = cdk::input_group();
    if (g) {
        for (lv_obj_t *b : group_objs()) {
            if (on) lv_group_add_obj(g, b);
            else lv_group_remove_obj(b);
        }
    }
    last_key_.clear(); /* everything set again at the next update */
}

void CapturePage::focus_first()
{
    lv_group_t *g = cdk::input_group();
    if (!g) return;
    lv_obj_t *f = lv_group_get_focused(g);
    if (f && !lv_obj_has_flag(f, LV_OBJ_FLAG_HIDDEN)) return;
    lv_group_focus_obj(lv_obj_has_flag(shutter_, LV_OBJ_FLAG_HIDDEN) ? nc_scenes_ : shutter_);
}

void CapturePage::show_picture(const Picture &p)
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
    lv_image_set_src(img_, &dsc_); /* the same descriptor every frame: reads its header again and invalidates */
    if (lv_obj_get_x(img_) != at.x || lv_obj_get_y(img_) != at.y) lv_obj_set_pos(img_, at.x, at.y);
    have_picture_ = true;
}

void CapturePage::update(const Snapshot &s)
{
    /* 0.9.0 (066 V8): a network camera's state is the picture area's message, the rail kept */
    const NetCapState ns = s.net ? s.net_state : NetCapState::None;
    const bool netmsg = ns == NetCapState::Connecting || ns == NetCapState::NotReachable || ns == NetCapState::Refused || ns == NetCapState::Busy;
    const bool reconnect = ns == NetCapState::Reconnecting;
    const bool nocam = no_camera_page(s.state) && !netmsg;
    const bool turned = s.state == CamState::Turned;
    const bool lost = s.state == CamState::Lost;
    const bool live = s.state == CamState::Streaming;
    const bool keep_picture = live || turned || lost;

    const bool rec = s.recording && keep_picture;
    /* 0.6.0 (P3b): Time-lapse mode; a run looks like a recording (the red shutter, the tag, Scenes and Settings dimmed) */
    const bool tl = s.capture_mode == CaptureMode::Timelapse;
    const bool tl_run = s.tl_running && keep_picture;
    const bool tl_asleep = tl_run && s.tl_asleep;
    const bool red = rec || tl_run;
    /* the chip; while recording the REC tag takes its place */
    if (live && s.mode.valid())
        set_text(chip_, std::to_string(s.mode.w) + "x" + std::to_string(s.mode.h) + "  " + std::to_string(s.mode.fps) + " fps" +
                            (s.exposure_stop != 0 ? "  EV " + stop_text(s.exposure_stop) : std::string()));
    show(chip_, live && !red && s.mode.valid() && have_picture_);
    show(tl_chip_, live && tl && !red && have_picture_ && !(geo_.square && !s.notice.text.empty()));
    /* 0.1.2: the camera chip (two or more cameras, live, not recording, not counting down); 0.9.0 (owner ruling 2026-12-17): a
     * lone network camera has it too (a tap opens the Camera pick list); a lone USB camera has none */
    {
        const bool counting_now = s.countdown > 0 && live;
        const bool cam_on = live && !red && !counting_now && snapshot_camera_chip(s) != CamChip::Hidden && !s.camera_label.empty();
        const bool net_chip = snapshot_net_in_use(s);
        /* 0.9.1: a network camera on its own network (the camera network) has no station signal: its chip is its name only */
        const bool net_bars = net_chip && !s.net_ap;
        const int lit = net_bars ? std::max(0, s.net_bars) : -1;
        /* V8 design QA: a network camera's chip never runs into the stats chip at the picture's top left (640x480: "Garden cam" with
         * the bars); its room ends a chip inset after that chip. A USB camera's chip is as before (non-network screens unchanged). */
        int room = geo_.cam_chip.w;
        if (cam_on && net_chip && !lv_obj_has_flag(chip_, LV_OBJ_FLAG_HIDDEN)) {
            lv_point_t cs{0, 0};
            lv_text_get_size(&cs, lv_label_get_text(chip_), lv_obj_get_style_text_font(chip_, LV_PART_MAIN), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            const int stats_end = geo_.picture.x + geo_.chip_x + cs.x + 2 * geo_.chip_pad_h;
            room = std::max(1, std::min(room, geo_.cam_chip.x + geo_.cam_chip.w - stats_end - geo_.chip_x));
        }
        if (cam_on && (s.camera_label != cam_label_ || net_chip != cam_net_ || lit != cam_lit_ || room != cam_room_)) {
            cam_label_ = s.camera_label;
            cam_net_ = net_chip;
            cam_lit_ = lit;
            cam_room_ = room;
            const int pad = std::max(4, geo_.cam_chip_px * 7 / 10);
            /* 0.9.0: the bars glyph and a gap before the name */
            const int bars_h = std::max(8, geo_.cam_chip_px * 80 / 100);
            const int gap = std::max(4, geo_.cam_chip_px * 4 / 10);
            const int glyph = net_bars ? wifi_bars_w(bars_h) + gap : 0;
            /* a network camera's name too wide for the room takes a font up to 20 % smaller (fit_label's rule), then ends with dots on
             * its one line */
            const int px_floor = net_chip ? std::max(10, geo_.cam_chip_px * 8 / 10) : geo_.cam_chip_px;
            int px = geo_.cam_chip_px;
            lv_point_t sz{0, 0};
            for (;; --px) {
                lv_text_get_size(&sz, cam_label_.c_str(), cp0_ui_font_px(px), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
                if (px <= px_floor || sz.x + glyph + 2 * pad + 2 <= room) break;
            }
            const lv_font_t *font = cp0_ui_font_px(px);
            const int w = std::max(std::min(room, 2 * pad + 8 + glyph), std::min(room, sz.x + glyph + 2 * pad + 2));
            cam_w_ = w;
            lv_obj_set_size(cam_, w, geo_.cam_chip.h);
            lv_obj_set_pos(cam_, geo_.cam_chip.x + geo_.cam_chip.w - w, geo_.cam_chip.y);
            lv_obj_set_style_text_font(cam_text_, font, 0);
            lv_obj_set_size(cam_text_, std::max(8, w - 2 * pad - glyph), net_chip ? lv_font_get_line_height(font) : LV_SIZE_CONTENT);
            lv_label_set_text(cam_text_, cam_label_.c_str());
            if (net_bars) { /* the glyph and the name in a row, centred as the name alone is */
                lv_obj_set_flex_flow(cam_, LV_FLEX_FLOW_ROW);
                lv_obj_set_style_pad_column(cam_, gap, 0);
                set_wifi_bars(cam_bars_, lit, true);
            } else {
                lv_obj_set_flex_flow(cam_, LV_FLEX_FLOW_COLUMN);
                lv_obj_set_style_pad_column(cam_, 0, 0);
            }
            show(cam_bars_, net_bars);
        }
        show(cam_, cam_on);
    }
    /* 0.1.2: the Exposure row (Photo mode, a camera that can do it, live, not recording, not counting down) */
    {
        const bool on = live && !rec && s.countdown <= 0 && s.exposure_ok && s.capture_mode == CaptureMode::Photo;
        if (on) set_text(exp_text_, "Exposure " + stop_text(s.exposure_stop));
        for (lv_obj_t *b : {exp_minus_, exp_label_, exp_plus_}) show(b, on);
        dim(exp_minus_, s.exposure_stop <= kStopMin);
        dim(exp_plus_, s.exposure_stop >= kStopMax);
    }
    starting_ = rec && s.rec_starting;
    since_ms_ = s.rec_since_ms;
    /* 0.9.0 (D5): the camera is away while the scene records: the tag turns amber and says so */
    const bool away = rec && s.rec_net && s.rec_net_away;
    if (away != rec_away_) {
        rec_away_ = away;
        lv_obj_set_style_bg_color(rec_tag_, away ? lv_color_hex(col::kNetAwayBg) : lv_color_black(), 0);
        lv_obj_set_style_bg_opa(rec_tag_, away ? LV_OPA_COVER : 140, 0);
        lv_obj_set_style_text_color(rec_text_, lv_color_hex(away ? col::kNetAmber : col::kWhite), 0);
        if (rec_dot_) lv_obj_set_style_bg_color(rec_dot_, lv_color_hex(away ? col::kNetAmber : col::kHot), 0);
        if (!away) { /* the timer's own size again */
            lv_label_set_long_mode(rec_text_, LV_LABEL_LONG_MODE_WRAP);
            lv_obj_set_size(rec_text_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        }
    }
    if (away) {
        /* the longer tag keeps inside the picture: cut with dots where the name does not fit */
        const std::string t = net_away_tag(clock_text(s.rec_ms), s.rec_net_name);
        const int px = geo_.square ? geo_.rec_tag_px : geo_.tag_px;
        const int chrome = geo_.square ? geo_.rec_tag_pad_l + geo_.rec_tag_pad_r + geo_.rec_tag_gap + geo_.rec_tag_dot
                                       : 2 * geo_.tag_pad + geo_.tag_gap + geo_.tag_dot;
        int room = std::max(16, geo_.picture.w - 2 * geo_.chip_x - chrome);
        if (geo_.lamp_inset >= 0 && lamp_tag_ && !lv_obj_has_flag(lamp_tag_, LV_OBJ_FLAG_HIDDEN)) { /* the Square class's Sound-on lamp at the right */
            lv_obj_update_layout(lamp_tag_);
            room = std::max(16, std::min(room, static_cast<int>(lv_obj_get_x(lamp_tag_)) - geo_.chip_x - rec_chip_gap_ - chrome));
        }
        lv_label_set_long_mode(rec_text_, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(rec_text_, std::min(text_width_px(t, px) + 2, room), lv_font_get_line_height(cp0_ui_font_px(px))); /* one line */
        set_text(rec_text_, t);
    } else if (rec) set_text(rec_text_, "REC " + clock_text(starting_ ? 0 : s.rec_ms));
    else if (tl_run) set_text(rec_text_, std::string(kTlChip) + " " + clock_text(s.tl_run_ms)); /* board D */
    show(rec_tag_, red);
    if (rec_chip_) {
        if (red) {
            set_text(rec_chip_text_, rec ? s.rec_format : tl_frames_text(s.tl_frames));
            lv_obj_update_layout(rec_tag_);
            int cx = geo_.chip_x + lv_obj_get_width(rec_tag_) + rec_chip_gap_, cy = geo_.chip_y;
            bool under = false;
            if (geo_.lamp_inset >= 0 && lamp_tag_) {
                /* the Square class keeps the Sound-on lamp at the picture's top right: where the chip would run into it (480x480,
                 * 720x720), it goes under the timer instead */
                lv_obj_update_layout(lamp_tag_);
                lv_obj_update_layout(rec_chip_);
                under = cx + lv_obj_get_width(rec_chip_) + rec_chip_gap_ > lv_obj_get_x(lamp_tag_);
            } else if (tl_run) {
                /* the longer TIME-LAPSE timer: where the frames chip would pass the picture's right edge (640x480), it goes under
                 * the timer too (a run has no Sound-on lamp or Mic muted tag in that place) */
                lv_obj_update_layout(rec_chip_);
                under = cx + lv_obj_get_width(rec_chip_) > geo_.picture.w - geo_.chip_x;
            }
            if (under) {
                cx = geo_.chip_x;
                cy = geo_.chip_y + rec_chip_h_ + std::max(4, rec_chip_gap_ / 2);
            }
            lv_obj_set_pos(rec_chip_, cx, cy);
        }
        show(rec_chip_, (rec && !away && !s.rec_format.empty()) || tl_run);
    }
    {
        const bool snd = rec && !starting_ && s.rec_audio;
        /* the Square class's toast lies over the picture's bottom (as the Exposure row does): the meter makes room for it */
        const bool meter_on = snd && s.rec_meter && !(geo_.square && !s.notice.text.empty());
        if (geo_.lamp_inset < 0) { /* the tags sit above the meter's strip, in the touch box */
            lv_obj_set_y(lamp_tag_, geo_.lamp_y - (meter_on ? lamp_up_ : 0) - hit_y_);
            lv_obj_set_y(mute_tag_, geo_.lamp_y - (meter_on ? lamp_up_ : 0) - hit_y_);
        }
        show(lamp_tag_, snd && s.lamp && !s.rec_muted);
        show(mute_tag_, snd && s.rec_muted); /* from the first second of a scene that starts muted */
        show(meter_bg_, meter_on);
        show(mute_hit_, snd);
        if (meter_on) {
            meter_->set(s.meter, s.rec_muted);
            meter_->show(true);
        } else {
            meter_->show(false);
        }
    }
    /* the Scenes button's number (canvas "Scenes 14"; none while the folder is empty) */
    if (scenes_sub_) {
        if (s.scene_count > 0) set_text(scenes_sub_, std::to_string(s.scene_count));
        show(scenes_sub_, s.scene_count > 0);
    }

    /* the flash: once per photo taken */
    if (s.flash != flash_seen_) {
        const bool first = flash_seen_ == 0 && s.flash > 1; /* a page made after photos: no flash for old ones */
        flash_seen_ = s.flash;
        if (!first && live) {
            lv_anim_t a;
            lv_anim_init(&a);
            lv_anim_set_var(&a, flash_);
            lv_anim_set_values(&a, 230, 0);
            lv_anim_set_duration(&a, 250);
            lv_anim_set_exec_cb(&a, flash_anim_cb);
            lv_obj_set_style_bg_opa(flash_, 230, 0);
            show(flash_, true);
            lv_obj_move_foreground(flash_);
            lv_anim_start(&a);
        }
    }
    /* the countdown */
    const bool counting = s.countdown > 0 && live;
    if (counting) set_text(cd_num_, std::to_string(s.countdown));

    /* the mode word and the note */
    const bool photo = s.capture_mode == CaptureMode::Photo;
    std::string note;
    if (turned) {
        note = kTurnedNote;
    } else if (counting) {
        note = countdown_note(s.timer_total);
    } else if (away) {
        note = kNetAwayNote; /* 0.9.0 (D5) */
    } else if (rec) {
        note = recording_note(s);
    } else if (tl_run) { /* boards D and E: the room left above the disk floor */
        const std::uint64_t left = s.tl_free == UINT64_MAX ? UINT64_MAX : (s.tl_free > s.tl_floor ? s.tl_free - s.tl_floor : 0);
        /* 0.7.0: Screen off during the run: while it is armed the last sentence says when the screen goes off and how it comes back */
        note = tl_running_note(s.tl_interval_s, tl_stop_of(s.tl_stop), s.tl_bytes, left, tl_asleep,
                               s.screen_armed && !s.screen_cover ? screen_off_note(s.screen_off_in_ms) : std::string());
    } else if (tl && s.tl_saving) {
        note = kTlSavingNote;
    } else if (tl && !s.camera.empty()) { /* board A */
        note = s.yuyv ? kTlNoMjpegNote : tl_ready_note(s.tl_interval_s, tl_stop_of(s.tl_stop), s.tl_free, s.tl_floor, s.tl_frame_bytes);
    } else if (!s.camera.empty()) {
        note = s.camera + (s.yuyv ? ", YUYV. " : ", MJPEG. ");
        /* the Video line is provisional (the canvas draws the Photo mode only) */
        note += photo ? "Space takes a photo, Tab switches to Video, R records." : "Space or R records, Tab switches to Time-lapse.";
        if (s.cameras >= 2) note += " C changes the camera.";
        if (photo && s.exposure_ok) note += " - and + change the exposure.";
    }
    std::string title = photo ? "Photo" : tl ? kTlModeName : "Video";
    if (counting) title = std::string(s.countdown_video ? "Video in " : "Photo in ") + std::to_string(s.countdown) + " s";
    else if (rec) title = bytes_text(s.rec_bytes) + (s.rec_left_s >= 0 ? ", " + time_left_text(s.rec_left_s) : std::string());
    else if (tl_run) title = kTlNextShot + tl_wait_text(s.tl_next_ms);
    else if (tl && s.tl_saving) title = kTlSaving;
    mode_ = s.capture_mode;
    if (geo_.square) {
        /* the status line (canvas Main, Recording): the camera and its format left, the key hints right; the texts of
         * the other states are provisional (the canvas draws only these two) */
        std::vector<std::string> left, right;
        if (turned) {
            left = {"The camera switch was moved"};
            right = {"Back in about 3 s"};
        } else if (counting) {
            left = {title};
            right = {"A tap, Esc or Stop cancels", "Tap or Esc cancels"};
        } else if (away) { /* 0.9.0 (D5): the note of the main class, shorter where it does not fit */
            left = {kNetAwayNote, "The scene keeps going; the gap is silent.", "The gap is silent."};
            right = {std::string()};
        } else if (rec) {
            left = {std::string(s.rec_audio ? "" : "No sound - ") + bytes_text(s.rec_bytes) + " written",
                    bytes_text(s.rec_bytes) + " written"}; /* 0.2.0: the chip beside the timer names the format */
            right = {s.rec_left_s >= 0 ? time_left_text(s.rec_left_s) + " on disk" : std::string(),
                     s.rec_left_s >= 0 ? time_left_text(s.rec_left_s) : std::string()};
        } else if (tl_run) { /* 0.6.0 (provisional: boards D and E draw the column) */
            left = {title + " - " + bytes_text(s.tl_bytes) + " so far", title};
            right = {"R or Space stops", std::string()};
            if (s.screen_armed && !s.screen_cover) right = {screen_off_short(s.screen_off_in_ms), std::string()}; /* 0.7.0 */
        } else if (tl && s.tl_saving) {
            left = {title};
            right = {std::string()};
        } else if (tl && !s.camera.empty()) {
            left = {std::string(kTlModeName) + " every " + tl_interval_text(s.tl_interval_s) + " - " + tl_stop_text(tl_stop_of(s.tl_stop)),
                    std::string(kTlModeName) + " every " + tl_interval_text(s.tl_interval_s), kTlModeName};
            right = s.yuyv ? std::vector<std::string>{"Needs MJPEG", std::string()}
                           : std::vector<std::string>{"Space start - Tab mode - S set up", "Space - Tab - S"};
        } else if (!s.camera.empty()) {
            left = {s.camera + (s.yuyv ? " - YUYV" : " - MJPEG"), s.camera};
            right = photo ? std::vector<std::string>{"Space photo - Tab mode - R record", "Space - Tab - R"}
                          : std::vector<std::string>{"Space or R record - Tab mode", "Space - Tab - R"};
            if (s.cameras >= 2) { /* 0.1.2: C changes the camera */
                right.insert(right.begin(), photo ? "Space photo - Tab mode - R record - C camera" : "Space or R record - Tab mode - C camera");
                right.insert(right.end() - 1, "Space - Tab - R - C");
            }
        } else {
            left = {std::string()};
            right = {std::string()};
        }
        set_status(left, right);
        set_selected(photo_btn_, photo);
        set_selected(video_btn_, s.capture_mode == CaptureMode::Video);
        set_selected(tl_btn_, tl);
    } else {
        set_text(title_, title);
        set_text(note_, note);
        lv_obj_set_pos(note_, geo_.note.x, turned ? geo_.title.y : geo_.note.y);
    }

    /* the toast replaces the mode word and the note */
    const bool toast = toast_->set(s.notice);

    const std::string key = std::string(state_name(s.state)) + "|" + (s.replug_hint ? "hint" : "") + "|" + s.detail +
                            "|" + (toast ? "toast" : "") + "|" + (note.empty() ? "" : "note") + "|" +
                            (counting ? "count" : "") + "|" + (rec ? "rec" : "") + (starting_ ? "start" : "") +
                            (rec && !s.rec_photo_ok ? "nophoto" : "") + "|" + std::to_string(static_cast<int>(s.capture_mode)) +
                            (tl_run ? "tlrun" : "") + (tl_asleep ? "asleep" : "") + (s.tl_saving ? "tlsave" : "") +
                            (s.net ? std::string("|net:") + net_cap_state_name(ns) + "|" + s.net_name + (away ? "|away" : "") : std::string());
    if (key == last_key_) return;
    last_key_ = key;
    counting_ = counting;
    show(cd_ring_, counting);
    if (counting) lv_obj_move_foreground(cd_ring_);
    if (counting) lv_obj_add_flag(box_, LV_OBJ_FLAG_CLICKABLE);
    else lv_obj_remove_flag(box_, LV_OBJ_FLAG_CLICKABLE);

    for (lv_obj_t *o : {box_, shutter_}) show(o, !nocam);
    /* 0.9.0 (the network camera's board test): Settings stays on the No camera page too, in its usual place: by touch alone it is
     * the way to Add network camera (and to the Camera row) when no camera is found */
    show(settings_, true);
    /* 0.6.0: Set up and its places: Time-lapse mode before a run (and while its movie is made: board F) */
    const bool tl_ready = tl && !red && !nocam && !turned;
    place_buttons(tl_ready);
    show(setup_, tl_ready);
    dim(setup_, counting);
    if (geo_.square) {
        show(toggle_, !nocam && red);
        for (lv_obj_t *b : {photo_btn_, video_btn_, tl_btn_}) {
            show(b, !nocam && !turned && !red);
            dim(b, counting || starting_ || s.tl_saving);
        }
    } else {
        show(toggle_, !nocam && !turned);
    }
    show(scenes_, !nocam && !counting);
    show(cancel_, !nocam && counting);
    /* Photo now waits for the first written frame; a YUYV scene has no JPEG; the mode waits for the time-lapse's movie */
    dim(toggle_, counting || starting_ || (rec && !s.rec_photo_ok) || (!red && s.tl_saving));
    /* recording (and a time-lapse run): the red shutter, "Photo now" / "Shot now" in the toggle's place, Scenes and Settings dimmed (canvas) */
    show(face_, !red);
    show(rec_face_, red);
    lv_obj_set_style_border_color(shutter_, lv_color_hex(red ? col::kHot : col::kShutterRing), 0);
    lv_label_set_text(toggle_text_, rec ? "Photo now" : tl_run ? kTlShotNow : tl ? kTlModeName : "Photo | Video");
    lv_obj_set_style_text_font(toggle_text_, cp0_ui_font_px(red ? geo_.photo_now_px : geo_.toggle_px), 0);
    lv_obj_set_width(toggle_text_, LV_SIZE_CONTENT);
    lv_label_set_long_mode(toggle_text_, LV_LABEL_LONG_MODE_CLIP);
    fit_label(toggle_text_, red ? geo_.photo_now_px : geo_.toggle_px, geo_.toggle.w - 2 * std::max(2, static_cast<int>(4 * geo_.u)));
    if (geo_.square) {
        show(title_, !nocam);
        show(status_r_, !nocam);
    } else {
        show(title_, !nocam && !turned && !toast);
        show(note_, !nocam && !toast && !note.empty());
    }
    dim(scenes_, turned || red);
    dim(settings_, turned || counting || red);
    if (!keep_picture && have_picture_) {
        lv_image_set_src(img_, nullptr);
        have_picture_ = false;
    }
    show(dim_, turned || lost || tl_asleep || reconnect || away);
    if (turned || lost || tl_asleep || reconnect || away) { /* 0.6.0 (board E): the camera sleeps between shots */
        /* 0.9.0: a network camera reconnects ("Reconnecting...", mockup 5b); away while recording: the tag says it, the picture is dimmed only */
        set_text(dim_text_, turned ? kTurnedOverlay : away ? "" : reconnect ? kNetReconnecting : lost ? kLostOverlay : kTlAsleep);
        show(dim_text_, !away);
        lv_obj_center(dim_text_);
    }
    show(net_msg_, netmsg);
    if (netmsg) {
        const NetCapText nt = net_capture_text(ns, s.net_name);
        set_text(net_title_, nt.title);
        set_text(net_small_, nt.small);
        show(net_spin_, nt.spinner);
        show(net_small_, !nt.small.empty());
        show(net_pair_, nt.pair);
        lv_obj_move_foreground(net_msg_);
    }
    /* the NoCamera page */
    std::string hint;
    if (s.state == CamState::NotBack && s.replug_hint) hint = kReplugHint;
    else if (s.state == CamState::Failed) hint = s.detail;
    for (lv_obj_t *o : {nc_title_, nc_text_, nc_scenes_}) show(o, nocam);
    show(nc_hint_, nocam && !hint.empty());
    if (nocam) {
        set_text(nc_hint_, hint);
        place_nocamera(!hint.empty());
    }
    focus_first();
}

} // namespace ui
} // namespace vhs

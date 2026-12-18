/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: the app (see vhs_app.hpp).
 */
#include "vhs_app.hpp"

#include "app.hpp"
#include "core/edit/texts.hpp"
#include "core/live/bench.hpp"
#include "core/live/clock.hpp"
#include "list_text.hpp"

#include "cp0_app_lifecycle_lvgl.h"
#include "cp0_ui_metrics_lvgl.h"
#include "keyboard_input.h"

#include <linux/input-event-codes.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>

namespace vhs {
namespace ui {
namespace {

/* the canvas's notices, in its order (Notices-480x320): VHS_DEMO_NOTICES=1 and N walk them (the scenes) */
const Notice kDemoNotices[] = {
    {kNoticeUnplugged, false}, {kNoticeBusy, false},     {kNoticeNoAccess, false}, {kNoticePower, false},
    {kNoticeDiskFull, true},   {kNoticeNoSound, false},  {kNoticeDrops, false},
};

/* not on the canvas: provisional wording (brief 12.4 item 3) */
constexpr const char *kDeletePhoto = "Delete this photo?";
constexpr const char *kDeleteScene = "Delete this scene?";
constexpr const char *kDeleteKeys = "Y = Delete, Enter or Esc = Cancel";
constexpr const char *kRenameTitle = "Rename";
constexpr const char *kRenameLabel = "Name";

std::int64_t now_ms()
{
    return mono_us() / 1000;
}

} // namespace

VhsApp::VhsApp(lv_obj_t *screen) : screen_(screen)
{
    /* the headless harness sends stderr to a file (fully buffered) and ends the run without flushing it: whole lines
     * there, so a scene's log keeps its last lines (the fake camera only) */
    if (std::getenv("VHS_FAKE")) std::setvbuf(stderr, nullptr, _IOLBF, 0);
    display_ = lv_obj_get_display(screen);
    std::string warnings;
    Options opt = options_from_env(&warnings);
    if (!warnings.empty()) std::fprintf(stderr, "[vhs] %s\n", warnings.c_str());
    if (!opt.fmt_set) {
        /* the display's own format: RGB565 on the 16-bit panels, XRGB8888 where the display is 32-bit */
        const lv_color_format_t cf = lv_display_get_color_format(display_);
        opt.fmt = (cf == LV_COLOR_FORMAT_XRGB8888 || cf == LV_COLOR_FORMAT_ARGB8888) ? PixFmt::XRGB8888 : PixFmt::RGB565;
    }
    demo_notices_ = std::getenv("VHS_DEMO_NOTICES") && std::string(std::getenv("VHS_DEMO_NOTICES")) == "1";

    const cp0_ui_metrics_t *m = cp0_ui_metrics_get();
    cp0_ui_roller_page(m, cp0::ui::status_strip_left(), &layout_);
    page_ = std::make_unique<cp0::ui::Page>(screen_, layout_, cp0::ui::add_title, [this] { on_back(); });
    cp0::ui::StatusStrip::add(page_->header());
    page_->set_title({"VHS"});
    CaptureLayoutIn in;
    in.w = layout_.w;
    in.h = layout_.h;
    in.body_y = layout_.body_y;
    in.target = m->tok[CP0_TOK_TARGET];
    in.square = m->cls == CP0_UI_SQUARE;
    in.caption = std::max(kMinCaptionPx, m->text_px[CP0_TEXT_CAPTION]); /* CAPTION: the smallest type of every layout (D-53) */
    geo_ = capture_layout(in);
    rgeo_ = review_layout(in);
    ScenesLayoutIn sin;
    sin.base = in;
    sin.row = m->tok[CP0_TOK_ROW_H];
    sin.list_row = m->tok[CP0_TOK_LIST_ROW_H];
    sgeo_ = scenes_layout(sin);
    /* one geometry and one text for every list page (Format, Camera controls, Power line, Sound input, Microphone) and the Edit page: the
     * toolkit's comfortable list sizes, CAPTION at least for the badge and the Default mark (owner, 2026-12-04, "Comfortable everywhere") */
    ltxt_ = list_text_now();
    fgeo_ = format_layout(sin, ltxt_);
    std::fprintf(stderr, "[vhs] list text: label %d, value %d, section %d, badge %d, small %d px; row %d (two lines %d)\n", ltxt_.text_px,
                 ltxt_.value_px, ltxt_.section_px, ltxt_.badge_px(), ltxt_.small_px, fgeo_.row_min, fgeo_.row_h);
    pgeo_ = playback_layout(in, m->tok[CP0_TOK_ROW_H]);
    {
        FullscreenIn fin;
        fin.w = layout_.w;
        fin.h = layout_.h;
        fin.target = in.target;
        fin.row = m->tok[CP0_TOK_ROW_H];
        fin.header_h = layout_.header_h;
        fin.status_top = m->shell.status_top;
        fin.key_w = layout_.esc_w;
        fin.u = geo_.u;
        fin.caption = in.caption;
        fsgeo_ = fullscreen_layout(fin);
        dtap_.set_slop(in.target);
    }

    closes_with_esc_ = !cp0_app_lifecycle_lvgl_active(); /* no multitasking: Esc ends VHS, and the conversions with it */
    ControllerConfig cc = controller_config(opt);
    cc.box_w = geo_.picture.w;
    cc.box_h = geo_.picture.h;
    cc.ui_tid = current_tid();
    ctl_ = std::make_unique<Controller>(cc);

    CaptureActions act;
    act.toggle = [this] { /* "Photo now" in its place while recording, "Shot now" while a time-lapse runs (0.6.0) */
        if (ctl_->recording()) ctl_->photo_now(now_ms());
        else if (ctl_->timelapse_running()) ctl_->timelapse_shot_now(now_ms());
        else ctl_->toggle_capture_mode();
        on_status_timer();
    };
    act.shutter = [this] {
        ctl_->shutter(now_ms());
        on_status_timer();
    };
    act.scenes = [this] {
        if (!ctl_->recording() && !ctl_->timelapse_running()) open_scenes(); /* dimmed while recording (and during a time-lapse) */
    };
    act.settings = [this] {
        if (!ctl_->recording() && !ctl_->timelapse_running()) open_settings(); /* dimmed while recording */
    };
    act.setup = [this] { open_tl_setup(false); }; /* 0.6.0: Set up (Time-lapse mode) */
    act.mode = [this](CaptureMode m) { tl_set_mode(m); }; /* 0.6.0: the Square class's three mode buttons */
    act.cancel = [this] {
        ctl_->cancel_countdown();
        on_status_timer();
    };
    act.camera = [this] { /* 0.1.2: the camera chip: the next camera (refused while recording: a toast says why) */
        if (cap_chip_ == CamChip::PickList) { /* 0.9.0 (owner ruling 2026-12-17): a lone network camera's chip: the Camera pick list */
            capture_cam_pick();
            return;
        }
        ctl_->next_camera();
        on_status_timer();
    };
    act.exposure = [this](int d) { /* 0.1.2: the Exposure row: a stop darker / brighter, 0 = Auto */
        if (d == 0) ctl_->exposure_set(0);
        else ctl_->exposure_step(d);
        on_status_timer();
    };
    act.mute = [this] { /* 0.4.0: the tag or the meter while recording: Mic muted, and back */
        ctl_->rec_mute_toggle();
        on_status_timer();
    };
    act.pair_again = [this] { capture_pair_again(); }; /* 0.9.0 (066 V8): a network camera refused VHS */
    capture_ = std::make_unique<CapturePage>(page_->root(), geo_, act);
    ScenesActions sa;
    sa.open = [this](int i) { scene_open(i); };
    sa.hold = [this](int i) { open_sheet(i); };
    sa.filter = [this](SceneFilter f) {
        ctl_->scenes_set_filter(f);
        on_status_timer();
    };
    scenes_ = std::make_unique<ScenesPage>(page_->root(), sgeo_, sa);
    sheet_ = std::make_unique<SceneSheet>(page_->root(), sgeo_, [this](SheetAction a) { sheet_act(a); },
                                          [this] { sheet_->close(); });
    {
        /* 0.8.0 (E10): merge mode, in the Scenes panel (under the dialogs, built later) */
        MergeIn mi;
        mi.base = in;
        mi.row = m->tok[CP0_TOK_ROW_H];
        const MergeLayout ml = merge_layout(mi, [](const std::string &t, int px) { return text_width_px(t, px); });
        MergeActions ma;
        ma.toggle = [this](const std::string &name) {
            ctl_->merge_toggle(name);
            on_status_timer();
        };
        ma.cancel = [this] {
            ctl_->merge_close();
            on_status_timer();
        };
        ma.merge = [this] {
            ctl_->merge_request();
            on_status_timer();
        };
        merge_ = std::make_unique<MergePage>(page_->root(), ml, ma);
        std::fprintf(stderr, "[vhs] merge mode: rows %d px, badge %d, name %d / line %d px x %d, strip %s, buttons %dx%d / %dx%d at %d px\n", ml.row_h,
                     ml.badge.w, ml.name_px, ml.meta_px, ml.meta_lines, ml.strip_stacked ? "two rows" : "one row", ml.cancel.w, ml.cancel.h,
                     ml.merge.w, ml.merge.h, ml.btn_px);
    }
    copy_ = std::make_unique<CopyDialog>(page_->root(), sgeo_, in.target, [this] { ctl_->copy_cancel(); },
                                         [this](int i) { ctl_->copy_choose(i); }, [this] { ctl_->copy_dismiss(); });
    ReviewActions ra;
    ra.prev = [this] { ctl_->review_move(-1); };
    ra.next = [this] { ctl_->review_move(1); };
    ra.del = [this] { ask_delete(); };
    review_ = std::make_unique<ReviewPage>(page_->root(), rgeo_, ra);
    PlaybackActions pa;
    pa.toggle = [this] {
        ctl_->playback_toggle();
        on_status_timer();
    };
    pa.minus = [this] {
        ctl_->playback_volume(-1);
        on_status_timer();
    };
    pa.plus = [this] {
        ctl_->playback_volume(1);
        on_status_timer();
    };
    pa.seek = [this](std::int64_t ms) {
        ctl_->playback_seek_to(ms);
        on_status_timer();
    };
    pa.full = [this] { enter_fullscreen(); };
    pa.picture_tap = [this](int x, int y) {
        if (dtap_.tap(now_ms(), x, y)) enter_fullscreen(); /* the double tap on the picture */
    };
    playback_ = std::make_unique<PlaybackPage>(page_->root(), pgeo_, pa);
    FullscreenActions fa;
    fa.toggle = [this] {
        ctl_->playback_toggle();
        on_status_timer();
    };
    fa.back = [this] {
        ctl_->playback_seek_by(-5000);
        on_status_timer();
    };
    fa.fwd = [this] {
        ctl_->playback_seek_by(5000);
        on_status_timer();
    };
    fa.minus = [this] {
        ctl_->playback_volume(-1);
        on_status_timer();
    };
    fa.plus = [this] {
        ctl_->playback_volume(1);
        on_status_timer();
    };
    fa.seek = [this](std::int64_t ms) {
        ctl_->playback_seek_to(ms);
        on_status_timer();
    };
    fa.close = [this] { leave_fullscreen(); };
    fa.input = [this] {
        overlay_.input(now_ms());
        apply_overlay();
    };
    full_ = std::make_unique<FullscreenPage>(screen_, fsgeo_, fa); /* over the toolkit's page: last child of the screen */
    settings_ = std::make_unique<SettingsPage>(page_->root(), geo_, sgeo_.toast, sgeo_.toast_px,
                                               [this](const std::string &id) { settings_activate(id); }, [this] { close_settings(); });
    format_ = std::make_unique<FormatPage>(page_->root(), fgeo_, [this](int i) { format_choose(i); });
    controls_ = std::make_unique<RowsPage>(page_->root(), fgeo_, [this](const std::string &id) { controls_activate(id); });
    power_ = std::make_unique<RowsPage>(page_->root(), fgeo_, [this](const std::string &id) { power_choose(id); });
    sound_ = std::make_unique<RowsPage>(page_->root(), fgeo_, [this](const std::string &id) { sound_choose(id); });
    mic_ = std::make_unique<RowsPage>(page_->root(), fgeo_, [this](const std::string &id) { mic_activate(id); });
    tl_setup_ = std::make_unique<RowsPage>(page_->root(), fgeo_, [this](const std::string &id) { tl_setup_activate(id); }); /* 0.6.0 */
    tl_pick_ = std::make_unique<RowsPage>(page_->root(), fgeo_, [this](const std::string &id) { tl_pick_choose(id); });
    /* 0.9.0 (066 V8): the Camera pick list and the network camera's pages */
    cam_pick_ = std::make_unique<RowsPage>(page_->root(), fgeo_, [this](const std::string &id) { cam_pick_act(id); });
    net_add_ = std::make_unique<RowsPage>(page_->root(), fgeo_, [this](const std::string &id) { net_add_act(id); });
    net_cam_ = std::make_unique<RowsPage>(page_->root(), fgeo_, [this](const std::string &id) { net_cam_act(id); });
    net_cam_pick_ = std::make_unique<RowsPage>(page_->root(), fgeo_, [this](const std::string &id) { net_cam_pick_act(id); });
    net_pair_ = std::make_unique<NetPairPage>(
        page_->root(), fgeo_, in.target, [this] { later([this] { close_net_pair(false); }); },
        [this] {
            if (ctl_->net_pair_retry()) net_pair_update();
        });
    cam_pick_->set_scrollbar_at_rest(true);
    net_add_->set_scrollbar_at_rest(true);
    net_cam_->set_scrollbar_at_rest(true);
    /* fix round 1 (2026-12-13): the long lists show their scrollbar at rest (24 rows of Camera controls; the set-up page and the
     * Interval list run past the panel on the smaller sizes) */
    controls_->set_scrollbar_at_rest(true);
    controls_->set_cut_names(true); /* a driver's name gets the dots, the value stays whole on its line */
    tl_setup_->set_scrollbar_at_rest(true);
    tl_pick_->set_scrollbar_at_rest(true);
    pick_ = std::make_unique<ConvertPage>(page_->root(), fgeo_, [this](const ConvertAct &a) { convert_act(a); });   /* 0.5.0 */
    queue_ = std::make_unique<ConvertPage>(page_->root(), fgeo_, [this](const ConvertAct &a) { queue_act(a); });
    mic_meter_ = std::make_unique<MeterView>(page_->root());
    {
        EditActions ea;
        ea.step = [this](int i) { edit_step_button(i); };
        ea.toggle_auto = [this] {
            if (edit_cid_) /* 0.6.0: one of the other controls */
                ctl_->controls_extra_auto(edit_cid_, !(ctl_->control_model() && ctl_->control_model()->extra_auto_on(edit_cid_)));
            else
                ctl_->controls_set_auto(!(ctl_->control_model() && ctl_->control_model()->auto_on(edit_id_)));
            on_status_timer();
        };
        ea.reset = [this] {
            if (edit_cid_) ctl_->controls_extra_reset(edit_cid_);
            else ctl_->controls_reset(edit_id_);
            on_status_timer();
        };
        edit_ = std::make_unique<EditPage>(page_->root(), fgeo_.panel, in.target, m->tok[CP0_TOK_ROW_H], geo_.u, ltxt_, ea);
    }
    /* the "falling behind" question: last, so it lies over every page of the app */
    behind_ = std::make_unique<BehindDialog>(page_->root(), layout_.w, layout_.h, sgeo_.u, in.target, cdk::input_group(),
                                             [this] { behind_answer(false); }, [this] { behind_answer(true); });
    leave_ = std::make_unique<BehindDialog>(page_->root(), layout_.w, layout_.h, sgeo_.u, in.target, cdk::input_group(),
                                            [this] { leave_answer(false); }, [this] { leave_answer(true); },
                                            DialogTexts{kLeaveRunTitle, kLeaveRunText, kLeaveRunKeep, kLeaveRunStop});
    /* 0.6.0 (board F): "Time-lapse saved", OK / Play */
    tl_saved_ = std::make_unique<BehindDialog>(page_->root(), layout_.w, layout_.h, sgeo_.u, in.target, cdk::input_group(),
                                               [this] { tl_saved_answer(false); }, [this] { tl_saved_answer(true); },
                                               DialogTexts{kTlSavedTitle, "", kTlOk, kTlPlay});
    /* fix round 1 (owner decision of 2026-12-13): Esc during a run asks first; Keep going is the Cancel role (focused, Esc) */
    tl_leave_ = std::make_unique<BehindDialog>(page_->root(), layout_.w, layout_.h, sgeo_.u, in.target, cdk::input_group(),
                                               [this] { tl_leave_answer(false); }, [this] { tl_leave_answer(true); },
                                               DialogTexts{kTlLeaveTitle, "", kTlLeaveKeep, kTlLeaveStop});
    /* 0.8.0 (E8 / E9): the Edit page is built when it opens (its step words follow the scene's codec); its dialogs now */
    editor_in_.w = layout_.w;
    editor_in_.h = layout_.h;
    editor_in_.body_y = layout_.body_y;
    editor_in_.target = in.target;
    editor_in_.row = m->tok[CP0_TOK_ROW_H];
    editor_in_.square = in.square;
    editor_in_.caption = in.caption;
    save_box_ = std::make_unique<SaveBox>(
        page_->root(), layout_.w, layout_.h, sgeo_.u, in.target, m->tok[CP0_TOK_ROW_H], in.caption, cdk::input_group(),
        [this](bool second) {
            if (ctl_->save_view().kind == SaveView::Kind::Merge) ctl_->save_set_delete(second); /* E10: Keep / Delete originals */
            else ctl_->save_set_replace(second);
            on_status_timer();
        },
        [this] {
            ctl_->save_back();
            on_status_timer();
        },
        [this] {
            ctl_->save_go();
            on_status_timer();
        });
    save_prog_ = std::make_unique<SaveProgress>(page_->root(), layout_.w, layout_.h, sgeo_.u, in.target, in.caption, cdk::input_group(), [this] {
        ctl_->save_cancel();
        on_status_timer();
    });
    replace_q_ = std::make_unique<BehindDialog>(
        page_->root(), layout_.w, layout_.h, sgeo_.u, in.target, cdk::input_group(),
        [this] {
            ctl_->save_back(); /* Cancel: back to the box */
            on_status_timer();
        },
        [this] {
            ctl_->save_go(); /* Replace original */
            on_status_timer();
        },
        DialogTexts{kEditReplaceTitle, "", kSaveCancel, kSaveReplace}, DialogLook::Edit);
    edit_leave_q_ = std::make_unique<BehindDialog>(
        page_->root(), layout_.w, layout_.h, sgeo_.u, in.target, cdk::input_group(),
        [this] {
            ctl_->edit_leave(false); /* Keep editing */
            on_status_timer();
        },
        [this] {
            ctl_->edit_leave(true);
            on_status_timer();
        },
        DialogTexts{kEditLeaveTitle, kEditLeaveText, kEditKeepEditing, kEditLeave}, DialogLook::Edit);

    std::fprintf(stderr,
                 "[vhs] page %dx%d (%s), target %d, picture box %dx%d, %s, %s, refresh %d ms, camera %s, TurboJPEG %s\n",
                 layout_.w, layout_.h, geo_.column ? "column" : (geo_.square ? "square row" : "portrait rows"), in.target,
                 geo_.picture.w, geo_.picture.h, pix_name(opt.fmt), opt.fastdct ? "fastdct" : "accurate DCT",
                 static_cast<int>(LV_DEF_REFR_PERIOD), opt.fake ? "fake" : (opt.device.empty() ? "discovery" : opt.device.c_str()),
                 TurboJpeg::get().available() ? TurboJpeg::get().path().c_str() : TurboJpeg::get().error().c_str());
    ctl_->start();
    const char *demo = std::getenv("VHS_DEMO_NOTICE");
    if (demo && demo[0]) {
        const char *red = std::getenv("VHS_DEMO_NOTICE_RED");
        ctl_->push_notice(Notice{demo, red && red[0] == '1'});
    }

    if (LV_EVENT_KEYBOARD != 0)
        lv_obj_add_event_cb(screen_, keyboard_cb, static_cast<lv_event_code_t>(LV_EVENT_KEYBOARD), this);
    lv_display_add_event_cb(display_, display_cb, LV_EVENT_ALL, this);
    frame_timer_ = lv_timer_create(frame_timer_cb, LV_DEF_REFR_PERIOD, this);
    status_timer_ = lv_timer_create(status_timer_cb, 250, this);
    screen_view_init(); /* 0.7.0: Screen off during the run (the cover, the touches, the key filter) */
    on_status_timer();
}

VhsApp::~VhsApp()
{
    screen_view_teardown(); /* 0.7.0: the cover, the touch callbacks and the key filter go first */
    if (frame_timer_) lv_timer_delete(frame_timer_);
    if (status_timer_) lv_timer_delete(status_timer_);
    if (display_) lv_display_remove_event_cb_with_user_data(display_, display_cb, this);
    if (screen_ && lv_obj_is_valid(screen_) && LV_EVENT_KEYBOARD != 0)
        lv_obj_remove_event_cb_with_user_data(screen_, keyboard_cb, this);
    field_.reset();
    text_dlg_.reset();
    net_f1_.reset(); /* 0.9.0 */
    net_f2_.reset();
    net_dlg_.reset();
    dlg_.reset();
    capture_.reset(); /* the images let go of the pictures first */
    scenes_.reset();
    sheet_.reset();
    copy_.reset();
    review_.reset();
    full_.reset();
    playback_.reset();
    tl_saved_.reset();
    tl_leave_.reset();
    edit_leave_q_.reset();
    replace_q_.reset();
    merge_.reset();
    save_prog_.reset();
    save_box_.reset();
    editor_.reset();
    leave_.reset();
    behind_.reset();
    edit_.reset();
    mic_meter_.reset();
    pick_.reset();
    queue_.reset();
    tl_pick_.reset();
    tl_setup_.reset();
    net_pair_.reset(); /* 0.9.0 */
    net_cam_pick_.reset();
    net_cam_.reset();
    net_add_.reset();
    cam_pick_.reset();
    mic_.reset();
    sound_.reset();
    power_.reset();
    controls_.reset();
    format_.reset();
    settings_.reset();
    page_.reset();
    if (ctl_) ctl_->stop();
    ctl_.reset();
}

void VhsApp::frame_timer_cb(lv_timer_t *t)
{
    static_cast<VhsApp *>(lv_timer_get_user_data(t))->on_frame_timer();
}

void VhsApp::status_timer_cb(lv_timer_t *t)
{
    static_cast<VhsApp *>(lv_timer_get_user_data(t))->on_status_timer();
}

void VhsApp::keyboard_cb(lv_event_t *e)
{
    auto *self = static_cast<VhsApp *>(lv_event_get_user_data(e));
    const auto *item = static_cast<const key_item *>(lv_event_get_param(e));
    if (item) self->on_key(*item);
}

void VhsApp::display_cb(lv_event_t *e)
{
    static_cast<VhsApp *>(lv_event_get_user_data(e))->on_display_event(e);
}

void VhsApp::on_display_event(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_REFR_START) {
        refr_start_us_ = mono_us();
    } else if (code == LV_EVENT_REFR_READY && handoff_pending_ && refr_start_us_ >= handoff_us_) {
        /* the first redraw that started after the handoff carried the picture */
        const std::int64_t now = mono_us();
        handoff_pending_ = false;
        ctl_->pipeline().note_refresh(static_cast<double>(now - handoff_us_) / 1000.0,
                                      static_cast<double>(now - refr_start_us_) / 1000.0,
                                      static_cast<double>(now - handoff_ts_us_) / 1000.0);
    }
}

void VhsApp::on_frame_timer()
{
    if (cdk::hidden()) return;
    if (ctl_->screen_covered()) { /* 0.7.0: the screen is off: nothing is drawn under the black cover */
        if (ctl_->screen_poll()) screen_sync(); /* the light confirmed back on: the cover goes now, not at the next status tick */
        return;
    }
    if (view_ == View::Scenes) {
        scenes_->tick(now_ms()); /* a held row */
        return;
    }
    if (view_ == View::Playback) {
        if (auto pic = ctl_->playback_picture()) { /* the presenter's picture due now */
            if (form_.full()) full_->show_picture(*pic);
            else playback_->show_picture(*pic);
        }
        if (form_.full()) apply_overlay(); /* the 3 s are up: the overlay goes */
        return;
    }
    if (view_ == View::Edit) { /* 0.8.0: the Edit page's picture (the windowed player's) and its playhead */
        editor_frame();
        return;
    }
    if (view_ == View::Mic) { /* 0.4.0 (P2d): the meter, at the display's pace */
        const MicView mv = ctl_->mic_view();
        mic_meter_->set(mv.meter, mv.mute);
        return;
    }
    if (view_ == View::ControlEdit) { /* 0.4.0: the small live picture of the edit page (where it has room) */
        Pipeline &pe = ctl_->pipeline();
        if (ctl_->running() && edit_->picture_rect().w > 0 && pe.pictures().take()) {
            edit_->show_picture(pe.pictures().front());
            pe.note_shown(pe.pictures().front());
        }
        return;
    }
    if (view_ != View::Capture || !ctl_->running()) return;
    capture_->tick(now_ms()); /* the REC dot while a scene starts */
    {
        MeterSnapshot ms;
        bool muted = false;
        if (ctl_->rec_meter(ms, muted)) capture_->set_meter(ms, muted); /* 0.4.0: the level meter at the display's pace */
    }
    Pipeline &pipe = ctl_->pipeline();
    if (!pipe.pictures().take()) return;
    const Picture &p = pipe.pictures().front();
    capture_->show_picture(p);
    pipe.note_shown(p);
    handoff_us_ = mono_us();
    handoff_ts_us_ = p.ts_us;
    handoff_pending_ = true;
}

void VhsApp::on_status_timer()
{
    /* hidden by the launcher: the camera is released (a recording finished first); shown: it reopens (brief 13) */
    if (cdk::hidden()) {
        /* brief 13 step 4; the view's "playing" is refreshed by step(), which does not run while hidden: ask the
         * controller (a toggle here paused at the first tick and played again at the next) */
        if (view_ == View::Playback && ctl_->playback_pause()) std::fprintf(stderr, "[vhs] hidden: playback paused\n");
        if (view_ == View::Edit && ctl_->playback_pause()) std::fprintf(stderr, "[vhs] hidden: the Edit page's movie paused\n");
        ctl_->convert_hidden_tick(); /* 0.5.0: the queue goes on while hidden (X-Background=run); its toasts go to the launcher's own */
        if (ctl_->running()) {
            std::fprintf(stderr, "[vhs] hidden: camera released\n");
            ctl_->stop();
        }
        if (view_ == View::Mic && ctl_->mic_is_open()) { /* X-Background=run: a hidden app holds no microphone (design QA D-68) */
            std::fprintf(stderr, "[vhs] hidden: microphone released\n");
            ctl_->mic_close();
        }
        ctl_->screen_poll(); /* 0.7.0: the answer to the run's last `on` (step() does not run while hidden) */
        screen_sync();       /* the run ended with stop() (the light back): the cover goes, thawed without a repaint */
        return;
    }
    if (view_ == View::Mic && !ctl_->mic_is_open()) { /* shown again with the Microphone page open */
        std::fprintf(stderr, "[vhs] shown: microphone reopened\n");
        ctl_->mic_open();
    }
    if (view_ == View::Capture && !ctl_->running()) {
        std::fprintf(stderr, "[vhs] camera opened\n");
        ctl_->start();
    }
    ctl_->screen_front(screen_in_front()); /* 0.7.0: the screen goes off only over the Capture page with no dialog */
    const Snapshot s = ctl_->step(now_ms());
    screen_sync();
    if (view_ == View::Review) review_->update(ctl_->review(), ctl_->review_picture());
    else if (view_ == View::Scenes) {
        scenes_->update(ctl_->scenes(), s.notice);
        scenes_follow_select(); /* 0.8.0: an edit's or a merge's result */
        update_copy();
    }
    else if (view_ == View::Merge) merge_update(s); /* 0.8.0 (E10) */
    else if (view_ == View::Playback) {
        const PlaybackView &pv = ctl_->playback();
        if (form_.full()) {
            const std::int64_t now = now_ms();
            if (pv.sys_volume_seq != sysvol_seen_) { /* the launcher acted on a volume key: the overlay shows its level */
                sysvol_seen_ = pv.sys_volume_seq;
                overlay_.volume_event(now);
            }
            overlay_.set_hold(!pv.playing || !s.notice.text.empty(), now); /* paused, ended or a notice: always shown */
            apply_overlay();
            full_->update(pv, s.notice, overlay_.volume_flash(now));
        } else {
            playback_->update(pv, s.notice);
        }
    }
    else if (view_ == View::Edit) editor_update(s); /* 0.8.0 */
    else if (view_ == View::Settings) settings_->set_notice(s.notice);
    else if (view_ == View::Convert) {
        convert_refresh();
        pick_->set_notice(s.notice);
    } else if (view_ == View::Queue) {
        queue_refresh();
        queue_->set_notice(s.notice);
    } else if (view_ == View::Mic) {
        mic_->update_rows(mic_rows());
        mic_->set_notice(s.notice);
    } else if (view_ == View::SoundPick) sound_->set_notice(s.notice);
    else if (view_ == View::TlSetup) tl_setup_->set_notice(s.notice);
    else if (view_ == View::TlPick) tl_pick_->set_notice(s.notice);
    else if (camera_view()) controls_update(s);
    else if (net_view()) net_status(s); /* 0.9.0 (066 V8) */
    else if (view_ == View::Capture) {
        cap_net_key_ = s.net ? s.net_key : std::string();
        cap_chip_ = snapshot_camera_chip(s);
        capture_->update(s);
    }
    update_behind(s);
    update_tl_saved(s); /* 0.6.0 */
}

/* ------------------------------------------------------------------------------------------------ falling behind */

void VhsApp::update_behind(const Snapshot &s)
{
    const bool want = s.rec_behind && s.recording && view_ == View::Capture;
    if (want && !behind_->shown()) behind_->show(true);
    else if (!want && behind_->shown()) behind_->hide_later();
}

/* Esc at the top page while a conversion runs or waits (owner ruling of 2026-12-05, "Ask first"). With multitasking: "A conversion is
 * running. Keep it going in the background?" Keep going (focused; Enter, Esc) hides VHS exactly as Super does (the launcher's home: the
 * lifecycle hides it, X-Background=run keeps the queue going), Stop ends VHS and saves the queue as it always did. Without: "Leaving VHS
 * pauses the conversion." Stay (focused; Esc) / Leave. */
void VhsApp::ask_leave(LeaveAsk kind)
{
    leave_kind_ = kind;
    if (kind == LeaveAsk::Background) leave_->set_texts(DialogTexts{kLeaveRunTitle, kLeaveRunText, kLeaveRunKeep, kLeaveRunStop});
    else leave_->set_texts(DialogTexts{kLeavePauseTitle, kLeavePauseText, kLeavePauseStay, kLeavePauseLeave});
    std::fprintf(stderr, "[vhs] Esc with the queue active: asking (%s)\n", kind == LeaveAsk::Background ? "keep going in the background?" : "leaving pauses it");
    leave_->show(true);
}

void VhsApp::leave_answer(bool second)
{
    leave_->hide_later();
    if (second) { /* Stop or Leave: VHS ends, the queue is saved by the service's shutdown (a running job restarts from zero) */
        std::fprintf(stderr, "[vhs] Esc with the queue active: %s, VHS quits\n", leave_kind_ == LeaveAsk::Background ? "Stop" : "Leave");
        cdk::request_quit(0);
        return;
    }
    if (leave_kind_ == LeaveAsk::Background) {
        const bool sent = cdk::leave_to_home(); /* the same as Super: the launcher hides VHS (it keeps converting) and shows its home grid */
        std::fprintf(stderr, "[vhs] Esc with the queue active: Keep going, %s\n", sent ? "VHS leaves to the home grid" : "no launcher link: VHS stays open");
    }
}

void VhsApp::behind_answer(bool do_switch)
{
    behind_->hide_later();
    if (do_switch) ctl_->behind_switch(now_ms());
    else ctl_->behind_cancel(now_ms());
    on_status_timer();
}

/* ------------------------------------------------------------------------------------------------ the scenes */

void VhsApp::open_scenes()
{
    if (view_ == View::Scenes) return;
    ctl_->stop(); /* the camera is open only while the Capture page shows */
    view_ = View::Scenes;
    capture_->show_page(false);
    scenes_->show(true);
    page_->set_title({"Scenes"});
    ctl_->scenes_open(sgeo_.thumb.w, sgeo_.thumb.h, sgeo_.portrait);
    on_status_timer();
    std::fprintf(stderr, "[vhs] scenes: opened (the camera released)\n");
}

void VhsApp::close_scenes()
{
    if (view_ != View::Scenes) return;
    sheet_->close();
    ctl_->scenes_close();
    scenes_->show(false);
    view_ = View::Capture;
    capture_->show_page(true);
    page_->set_title({"VHS"});
    ctl_->recount();
    on_status_timer(); /* the camera opens again */
    capture_->focus_first();
}

const SceneRow *VhsApp::scene_at(int index) const
{
    const ScenesView &v = ctl_->scenes();
    if (index < 0 || index >= static_cast<int>(v.rows.size())) return nullptr;
    return &v.rows[static_cast<std::size_t>(index)];
}

void VhsApp::scene_open(int index)
{
    const SceneRow *r = scene_at(index);
    if (!r) return;
    sheet_->close();
    if (r->queue) { /* the pinned row: the Queue page, on the next cycle (the Enter that opened it must not act on it) */
        later([this] { open_queue(); });
        return;
    }
    if (r->e.kind == SceneKind::Photo) {
        /* on the next LVGL cycle: the Enter that opened it must not also press the review's focused button */
        pending_review_ = r->e.name;
        lv_async_call(
            [](void *p) {
                auto *self = static_cast<VhsApp *>(p);
                if (self->view_ == View::Scenes && !self->pending_review_.empty()) self->open_review(self->pending_review_);
                self->pending_review_.clear();
            },
            this);
    } else {
        /* on the next LVGL cycle (the Enter that opened it must not press the page's focused button) */
        pending_play_ = r->e.name;
        lv_async_call(
            [](void *p) {
                auto *self = static_cast<VhsApp *>(p);
                if (self->view_ == View::Scenes && !self->pending_play_.empty()) self->open_playback(self->pending_play_);
                self->pending_play_.clear();
            },
            this);
    }
}

void VhsApp::open_sheet(int index)
{
    const SceneRow *r = scene_at(index);
    if (!r || r->queue) return; /* the pinned queue row has no options */
    sheet_name_ = r->e.name;
    sheet_photo_ = r->e.kind == SceneKind::Photo;
    scenes_->select(index);
    const std::size_t dot = r->e.name.find_last_of('.');
    /* the Square class's header detail: the row's meta without its last part ("12:34 - 1.4 GB", not "... - MJPEG 720p") */
    std::string detail = r->meta;
    const std::size_t first = detail.find(" - ");
    if (first != std::string::npos) {
        const std::size_t second = detail.find(" - ", first + 3);
        if (second != std::string::npos) detail.resize(second);
    }
    sheet_->open(dot == std::string::npos ? r->e.name : r->e.name.substr(0, dot), sheet_photo_, r->e.locked, detail,
                 !sheet_photo_ && ctl_->convert_available(r->e.name)); /* canvas: the stem */
}

void VhsApp::sheet_act(SheetAction a)
{
    if (view_ == View::Queue) { /* the job's sheet */
        job_sheet_act(a);
        return;
    }
    const int index = scenes_->selected();
    switch (a) {
    case SheetAction::Play: scene_open(index); break;
    case SheetAction::Rename: ask_rename(); break;
    case SheetAction::Lock:
        sheet_->close();
        if (const SceneRow *r = scene_at(index)) ctl_->scene_toggle_lock(r->e.name);
        break;
    case SheetAction::Copy:
        sheet_->close();
        if (const SceneRow *r = scene_at(index)) ctl_->copy_request(r->e.name);
        on_status_timer();
        break;
    case SheetAction::Notes: break; /* hidden until it is built (owner, G6: a P2 candidate) */
    case SheetAction::Convert: /* 0.5.0: Convert (key C) always opens the picker, the default chosen (ruling 2) */
        if (const SceneRow *r = scene_at(index)) {
            const std::string name = r->e.name;
            sheet_->close();
            later([this, name] { open_convert(name); });
        }
        break;
    case SheetAction::JobToggle:
    case SheetAction::JobCancel: break;
    case SheetAction::Delete: ask_delete(); break;
    case SheetAction::Edit: /* 0.8.0: the Edit page, on a later cycle (the Enter that chose the row must not split there) */
        if (const SceneRow *r = scene_at(index)) {
            const std::string name = r->e.name;
            sheet_->close();
            later([this, name] { open_editor(name); });
        }
        break;
    case SheetAction::Merge: /* 0.8.0 (E10): merge mode from this scene, on a later cycle (the Enter must not pick a row) */
        if (const SceneRow *r = scene_at(index)) {
            const std::string name = r->e.name;
            sheet_->close();
            later([this, name] { open_merge(name); });
        }
        break;
    }
}

void VhsApp::scenes_key(std::uint32_t code, char ch, bool ctrl)
{
    auto is = [code, ch](std::uint32_t k, char c) { return code == k || (code == 0 && ch == c); };
    if (copy_->shown()) { /* the copy dialog is modal: the drive list's keys, or its Cancel (Enter, as the Dialog) */
        if (copy_->picking()) {
            if (code == KEY_UP) copy_->move(-1);
            else if (code == KEY_DOWN) copy_->move(1);
            else if (code == KEY_ENTER || code == KEY_KPENTER) copy_->choose();
        } else if (code == KEY_ENTER || code == KEY_KPENTER) {
            ctl_->copy_cancel();
        }
        on_status_timer();
        return;
    }
    if (sheet_->shown()) {
        if (code == KEY_UP) sheet_->move(-1);
        else if (code == KEY_DOWN) sheet_->move(1);
        else if (code == KEY_ENTER || code == KEY_KPENTER) sheet_->choose();
        else if (is(KEY_N, 'n')) sheet_act(SheetAction::Rename);
        else if (is(KEY_L, 'l')) sheet_act(SheetAction::Lock);
        else if (is(KEY_U, 'u')) sheet_act(SheetAction::Copy);
        else if (is(KEY_C, 'c')) sheet_act(SheetAction::Convert);
        else if (is(KEY_T, 't') && sheet_->enabled(SheetAction::Edit)) sheet_act(SheetAction::Edit); /* 0.8.0 */
        else if (is(KEY_M, 'm') && sheet_->enabled(SheetAction::Merge)) sheet_act(SheetAction::Merge); /* 0.8.0 (E10) */
        else if (code == KEY_DELETE) sheet_act(SheetAction::Delete);
        return;
    }
    const SceneRow *r = scene_at(scenes_->selected());
    if (ctrl && is(KEY_O, 'o')) {
        open_sheet(scenes_->selected());
    } else if (code == KEY_UP) {
        scenes_->move(-1);
    } else if (code == KEY_DOWN) {
        scenes_->move(1);
    } else if (code == KEY_ENTER || code == KEY_KPENTER) {
        scene_open(scenes_->selected());
    } else if (is(KEY_TAB, '\t')) {
        const ScenesView &v = ctl_->scenes();
        ctl_->scenes_set_filter(static_cast<SceneFilter>((static_cast<int>(v.filter) + 1) % 3));
    } else if (r && !r->queue && r->e.kind == SceneKind::Movie && is(KEY_T, 't')) {
        const std::string name = r->e.name; /* 0.8.0: T edits the movie (report 065 3.2) */
        later([this, name] { open_editor(name); });
    } else if (r && !r->queue && r->e.kind == SceneKind::Movie && is(KEY_M, 'm')) {
        const std::string name = r->e.name; /* 0.8.0 (E10): M merges from this movie (report 065 3.2) */
        later([this, name] { open_merge(name); });
    } else if (r && !r->queue && r->e.kind == SceneKind::Movie && is(KEY_C, 'c')) {
        sheet_name_ = r->e.name;
        sheet_act(SheetAction::Convert); /* 0.5.0: the key that opens the picker */
    } else if (r && r->queue && is(KEY_N, 'n')) {
        /* the pinned row has no rename */
    } else if (r && !r->queue && is(KEY_N, 'n')) {
        sheet_name_ = r->e.name;
        sheet_photo_ = r->e.kind == SceneKind::Photo;
        ask_rename();
    } else if (r && !r->queue && is(KEY_L, 'l')) {
        ctl_->scene_toggle_lock(r->e.name);
    } else if (r && !r->queue && is(KEY_U, 'u')) {
        ctl_->copy_request(r->e.name);
    } else if (r && !r->queue && code == KEY_DELETE) {
        sheet_name_ = r->e.name;
        sheet_photo_ = r->e.kind == SceneKind::Photo;
        ask_delete();
    }
    on_status_timer();
}

/* The copy dialog follows the core's steps (app/copy_flow.hpp): the drive list, the progress, nothing. */
void VhsApp::update_copy()
{
    const CopyView &v = ctl_->copy_view();
    if (v.stage == CopyView::Stage::Choosing) {
        if (!copy_->picking()) {
            std::vector<std::pair<std::string, std::string>> rows;
            for (const CopyDriveRow &r : v.drives) rows.emplace_back(r.label, r.value);
            copy_->show_drives(rows);
        }
    } else if (v.stage == CopyView::Stage::Copying) {
        copy_->show_progress(v.title, v.text, v.fraction, v.progress);
    } else if (copy_->shown()) {
        copy_->hide();
    }
}

/* ------------------------------------------------------------------------------------------------ settings */

namespace {

std::string split_text(const Settings &s)
{
    if (!s.split) return "Off";
    return s.split_mib % 1024 == 0 ? "at " + std::to_string(s.split_mib / 1024) + " GiB" : "at " + std::to_string(s.split_mib) + " MiB";
}

std::string timer_text(int s)
{
    return s > 0 ? std::to_string(s) + " s" : std::string("Off");
}

} // namespace

void VhsApp::open_settings()
{
    if (view_ != View::Capture || ctl_->recording() || ctl_->timelapse_running()) return; /* brief 11: nothing changes while recording */
    ctl_->stop();                                            /* the camera is open only while the Capture page shows */
    view_ = View::Settings;
    capture_->show_page(false);
    ctl_->settings_open();
    ctl_->refresh_cameras(); /* 0.1.2: the Camera row's list */
    ctl_->controls_probe();  /* 0.4.0: do the cameras have controls, and were they changed */
    if (ctl_->settings().sound_input.compare(0, 3, "bt:") == 0) ctl_->bt_refresh(); /* the headset's name for the Sound input row */
    settings_->set_rows(settings_rows());
    settings_->show(true);
    page_->set_title({"Settings"});
    std::fprintf(stderr, "[vhs] settings: opened (the camera released)\n");
}

void VhsApp::close_settings()
{
    if (view_ != View::Settings) return;
    close_text();
    settings_->close_picker();
    settings_->show(false);
    ctl_->settings_close();
    view_ = View::Capture;
    capture_->show_page(true);
    page_->set_title({"VHS"});
    on_status_timer(); /* the camera opens again, with the new settings */
    capture_->focus_first();
}

std::vector<SettingsItem> VhsApp::settings_rows()
{
    const Settings &s = ctl_->settings();
    const Selection sel = ctl_->selection();
    const PhotoMode pm = s.have_photo_mode ? s.photo_mode : (sel.ok ? sel.mode : default_photo_mode(ctl_->soc()));
    const Size ps = s.photo_size.valid() ? s.photo_size : (sel.ok ? Size{sel.photo.w, sel.photo.h} : Size());
    std::string out = "Automatic";
    for (const AudioOutputRow &r : ctl_->output_rows())
        if (r.chosen) out = r.label;
    /* 0.1.2: the camera in use (else the remembered one) and the sound input */
    std::string cam = "No camera";
    {
        /* the remembered camera (the one just chosen, while the camera is released), else the one in use */
        std::string l = ctl_->camera_label_of(s.camera_id);
        if (l.empty()) l = ctl_->camera_label_of(ctl_->current_camera_key());
        if (!l.empty()) cam = l;
        else if (!ctl_->cameras().empty()) cam = ctl_->cameras().front().label;
        else if (!s.camera_name.empty()) cam = s.camera_name + " (not plugged in)";
    }
    const std::string snd = ctl_->sound_value(); /* 0.4.0: "Camera microphone" (the Default), a card, a headset, No sound */
    std::vector<SettingsItem> rows;
    /* 0.2.0: a user of 0.1.3 sees this row once (their MJPEG copy is kept): it goes when the Format page has been opened or a
     * format picked, no separate dismiss */
    if (ctl_->format_hint_shown()) rows.push_back({"hint", "Smaller files available", "H.264", false, false, true, true});
    rows.push_back({"camera", "Camera", cam});
    /* 0.4.0 (P2c): the controls of this camera, right under Camera; absent when it has none of the four */
    if (ctl_->controls_available()) rows.push_back({"controls", "Camera controls", ctl_->controls_changed() ? "Changed" : "Default"});
    rows.push_back({"folder", "Folder", s.folder});
    rows.push_back({"prefix", "Name prefix", s.prefix});
    rows.push_back({"photo", "Photo", pm == PhotoMode::Light ? "Light" : "Instant"});
    rows.push_back({"psize", "Photo size", ps.valid() ? photo_size_text(ps) : std::string("Largest")});
    rows.push_back({"format", "Format", ctl_->format_in_force().label()}); /* 0.2.0: the codec and the size in one row */
    rows.push_back({"timer", "Self-timer", timer_text(s.self_timer_s)});
    rows.push_back({"split", "Split long scenes", split_text(s)});
    rows.push_back({"sound", "Sound input", snd});
    rows.push_back({"mic", "Microphone", ctl_->mic_changed() ? "Changed" : "Default"}); /* 0.4.0 (P2d): right under Sound input */
    rows.push_back({"output", "Playback output", out, false, false, false});
    /* 0.5.0 (P3a): the two queue rows (canvas board 5a); "Only while charging" only on a board with a battery */
    rows.push_back({"convert", "Convert to", ctl_->convert_value_text()});
    if (ctl_->convert_battery_board()) rows.push_back({"charging", "Only while charging", s.convert_only_charging ? "On" : "Off"});
    /* 0.6.0 (P3b): the time-lapse's set-up page (last, as each version's rows came: the rows above keep their places) */
    rows.push_back({"timelapse", kTlModeName, "Every " + tl_interval_text(tl_interval_nearest(s.timelapse_interval_s))});
    return rows;
}

void VhsApp::settings_activate(const std::string &id)
{
    const Settings cur = ctl_->settings();
    const Selection sel = ctl_->selection();
    const std::size_t colon = id.find(':');
    if (colon == std::string::npos) { /* a main row: its pick list or the text box */
        std::vector<SettingsItem> c;
        std::string head;
        if (id == "folder") {
            head = "FOLDER";
            c.push_back({"folder:" + cur.folder, cur.folder, "", true});
            if (cur.folder != "~/VHS") c.push_back({"folder:~/VHS", "~/VHS", "", false}); /* Cassette's rule */
        } else if (id == "prefix") {
            ask_text("Name prefix", "Prefix", cur.prefix, [this](const std::string &t) {
                Settings s = ctl_->settings();
                /* the rename's reasons (Cassette's prefix rule), after "Not saved: " (provisional) */
                const char *why = t.empty() ? "the name is empty"
                                  : t.size() > 24 ? "up to 24 characters"
                                  : !valid_prefix(t) ? "use letters, digits, space, - and _" : nullptr;
                if (why) {
                    ctl_->push_notice(Notice{std::string("Not saved: ") + why + ".", false});
                    return;
                }
                s.prefix = t;
                ctl_->settings_apply(s);
                settings_->set_rows(settings_rows());
            });
            return;
        } else if (id == "photo") {
            head = "PHOTO";
            const bool light = (cur.have_photo_mode ? cur.photo_mode : sel.mode) == PhotoMode::Light;
            c.push_back({"photo:instant", "Instant", "", !light});
            c.push_back({"photo:light", "Light", "", light});
        } else if (id == "controls") {
            open_controls();
            return;
        } else if (id == "hint" || id == "format") {
            open_format(); /* the Format page: its own page, title "Format" (the hint row leads there too) */
            return;
        } else if (id == "psize") {
            head = "PHOTO SIZE";
            const Size now = cur.photo_size.valid() ? cur.photo_size : Size{sel.photo.w, sel.photo.h};
            /* 0.1.2: the Photo size lists every MJPEG size the camera offers (3264x2448 (8 MP) at 15 fps too) */
            for (const Size &z : sel.photo_sizes) c.push_back({id + ":" + size_text(z), photo_size_text(z), "", z == now});
            if (c.empty() && now.valid()) c.push_back({id + ":" + size_text(now), photo_size_text(now), "", true});
        } else if (id == "timer") {
            head = "SELF-TIMER";
            for (int t : {0, 3, 5, 10}) c.push_back({"timer:" + std::to_string(t), timer_text(t), "", t == cur.self_timer_s});
        } else if (id == "split") {
            head = "SPLIT LONG SCENES";
            Settings on = cur;
            on.split = true;
            c.push_back({"split:on", split_text(on), "", cur.split});
            c.push_back({"split:off", "Off", "", !cur.split});
        } else if (id == "camera") {
            open_cam_pick(); /* 0.9.0 (066 V8, D2): its own page (the USB cameras, the network ones, Add network camera) */
            return;
        } else if (id == "sound") {
            open_sound(); /* 0.4.0: the chooser is its own page, in the Format page's look */
            return;
        } else if (id == "mic") {
            open_mic();
            return;
        } else if (id == "timelapse") {
            open_tl_setup(true); /* 0.6.0 */
            return;
        } else if (id == "convert") {
            head = "CONVERT TO";
            for (const SettingsTargetRow &r : ctl_->convert_settings_rows()) c.push_back({"convert:" + r.target.id, r.target.label(), r.detail, r.chosen});
        } else if (id == "charging") {
            head = "ONLY WHILE CHARGING";
            c.push_back({"charging:off", "Off", "", !cur.convert_only_charging});
            c.push_back({"charging:on", "On", "", cur.convert_only_charging});
        } else if (id == "output") {
            head = "PLAYBACK OUTPUT";
            for (const AudioOutputRow &r : ctl_->output_rows()) c.push_back({"out:" + r.key, r.label, r.value, r.chosen, r.dimmed});
            if (c.empty()) c.push_back({"out:auto", "Automatic", "", true});
        }
        if (!c.empty()) settings_->open_picker(head, c);
        return;
    }
    /* a choice: applied, and the list closes (Vinyl's pick list) */
    const std::string key = id.substr(0, colon), v = id.substr(colon + 1);
    if (key == "camera") { /* 0.1.2: remembered at once; the camera opens again when Settings closes */
        ctl_->select_camera(v);
        settings_->close_picker();
        settings_->set_rows(settings_rows());
        return;
    }
    Settings s = cur;
    if (key == "sound") s.sound_input = v == "auto" ? std::string() : v;
    if (key == "folder") s.folder = v;
    else if (key == "photo") {
        s.have_photo_mode = true;
        s.photo_mode = v == "light" ? PhotoMode::Light : PhotoMode::Instant;
    } else if (key == "psize") parse_size(v, s.photo_size);
    else if (key == "timer") s.self_timer_s = std::atoi(v.c_str());
    else if (key == "split") s.split = v == "on";
    if (key == "convert") ctl_->set_convert_target(v);
    else if (key == "charging") ctl_->set_convert_only_charging(v == "on");
    else if (key == "out") ctl_->set_output(v);
    else ctl_->settings_apply(s);
    settings_->close_picker();
    settings_->set_rows(settings_rows());
}

/* ------------------------------------------------------------------------------------------------ the Format page */

void VhsApp::open_format()
{
    if (view_ != View::Settings) return;
    ctl_->format_hint_seen(); /* opening the page takes the hint row away for good */
    settings_->show(false);
    view_ = View::Format;
    {
        /* 0.9.0 (066 V8, mockup screen 9): a network camera's sizes say the rate to expect over Wi-Fi; the head names the camera */
        std::vector<FormatRow> rows = ctl_->format_rows();
        std::string cam;
        net::NetInfo info;
        if (ctl_->net_format_info(cam, info)) {
            for (FormatRow &r : rows) {
                const std::string n = net_rate_note(info, r.fmt.size.w, r.fmt.size.h);
                if (!n.empty()) r.detail = r.detail.empty() ? n : r.detail + kNetSep + n;
            }
            format_->set_head("Format (" + cam + ")", {net_format_footer(info)}); /* 0.9.1: the camera network's own note */
        } else {
            format_->set_head("", {});
        }
        format_->set_rows(rows);
    }
    format_->show(true);
    page_->set_title({"Format"});
    format_opening_ = true; /* the Enter that opened the page must not also choose its first row */
    lv_timer_create(
        [](lv_timer_t *t) {
            static_cast<VhsApp *>(lv_timer_get_user_data(t))->format_opening_ = false;
            lv_timer_delete(t);
        },
        120, this);
    std::fprintf(stderr, "[vhs] format: page opened (%zu rows)\n", format_->rows().size());
}

void VhsApp::close_format()
{
    if (view_ != View::Format) return;
    format_->show(false);
    view_ = View::Settings;
    settings_->set_rows(settings_rows());
    settings_->show(true);
    page_->set_title({"Settings"});
}

/* On the next LVGL cycle: the Enter or Esc that closes the page is still being delivered, and Settings, shown at once, would
 * take it as its own (a row pressed, or Settings closed): the same rule as the photo review's and the playback's opening. */
void VhsApp::close_format_async()
{
    if (format_closing_ || view_ != View::Format) return;
    format_closing_ = true;
    lv_timer_create(
        [](lv_timer_t *t) {
            auto *self = static_cast<VhsApp *>(lv_timer_get_user_data(t));
            lv_timer_delete(t);
            self->format_closing_ = false;
            self->close_format();
        },
        120, this);
}

void VhsApp::format_choose(int index)
{
    if (format_closing_ || index < 0 || index >= static_cast<int>(format_->rows().size())) return;
    const FormatRow &r = format_->rows()[static_cast<std::size_t>(index)];
    if (!r.selectable) return;
    ctl_->set_format(r.fmt.id()); /* the camera opens in its mode when Settings closes */
    close_format_async();         /* a tap sets the format and goes back */
}

void VhsApp::format_key(std::uint32_t code)
{
    if (format_closing_ || format_opening_) return;
    if (code == KEY_UP) format_->move(-1);
    else if (code == KEY_DOWN) format_->move(1);
    else if (code == KEY_ENTER || code == KEY_KPENTER || code == KEY_RIGHT) format_->choose_selected();
    else if (code == KEY_LEFT) close_format_async();
}

/* ------------------------------------------------------------------------------------------------ playback */

void VhsApp::open_playback(const std::string &name)
{
    if (view_ != View::Scenes) return;
    sheet_->close();
    scenes_->show(false);
    view_ = View::Playback;
    form_.reset(); /* it always opens in the windowed page */
    dtap_.reset();
    playback_->show(true);
    page_->set_title({"Scene"});
    ctl_->playback_open(name, pgeo_.picture.w, pgeo_.picture.h);
    playback_->focus_first();
    on_status_timer();
    std::fprintf(stderr, "[vhs] playback: opened %s\n", name.c_str());
}

void VhsApp::close_playback()
{
    if (view_ != View::Playback) return;
    if (form_.full()) leave_fullscreen(); /* the toolkit's page is back before the movie closes */
    ctl_->playback_close();
    playback_->show(false);
    view_ = View::Scenes;
    scenes_->show(true);
    page_->set_title({"Scenes"});
    on_status_timer();
}

/* Full screen (0.3.0, ruling R-7): the toolkit's page (header band, strip, windowed page) is hidden and the layer of FullscreenPage
 * shows. The movie, its clock and the sound are not touched; the movie thread fits its next pictures to the panel. */
void VhsApp::enter_fullscreen()
{
    if (view_ != View::Playback || form_.full()) return;
    const PlaybackView &v = ctl_->playback();
    if (!form_.enter(v.open && v.error.empty())) return;
    const std::int64_t now = now_ms();
    playback_->show(false); /* out of the keyboard group too: Enter must not press a hidden button */
    lv_obj_add_flag(page_->root(), LV_OBJ_FLAG_HIDDEN);
    full_->show(true);
    ctl_->playback_set_box(fsgeo_.picture.w, fsgeo_.picture.h);
    sysvol_seen_ = v.sys_volume_seq;
    overlay_.reset(now);
    dtap_.reset();
    full_->update(v, Notice(), false);
    apply_overlay();
    /* the picture on the screen stays until the first one of the panel's size comes (a few frames at most) */
    if (auto last = ctl_->playback_last_picture()) full_->show_picture(*last);
    std::fprintf(stderr, "[vhs] playback: full screen %dx%d, seek bar at y %d (touch box %d high), %s\n", fsgeo_.picture.w,
                 fsgeo_.picture.h, fsgeo_.bar_hit.y + fsgeo_.bar_hit.h / 2, fsgeo_.bar_hit.h,
                 fsgeo_.two_rows ? "two rows of controls" : "one row of controls");
    on_status_timer();
}

void VhsApp::leave_fullscreen()
{
    if (!form_.leave()) return;
    full_->show(false);
    lv_obj_remove_flag(page_->root(), LV_OBJ_FLAG_HIDDEN);
    playback_->show(true);
    ctl_->playback_set_box(pgeo_.picture.w, pgeo_.picture.h);
    playback_->focus_first();
    dtap_.reset();
    if (auto last = ctl_->playback_last_picture())
        if (last->w <= pgeo_.picture.w && last->h <= pgeo_.picture.h) playback_->show_picture(*last); /* a larger one would be cut: black until the new one */
    std::fprintf(stderr, "[vhs] playback: windowed again\n");
    on_status_timer();
}

void VhsApp::apply_overlay()
{
    if (form_.full()) full_->set_overlay(overlay_.visible(now_ms()));
}

/* ------------------------------------------------------------------------------------------------ the review */

void VhsApp::open_review(const std::string &start)
{
    if (view_ == View::Review) return;
    ctl_->stop();
    review_from_scenes_ = view_ == View::Scenes;
    if (review_from_scenes_) scenes_->show(false);
    else capture_->show_page(false);
    view_ = View::Review;
    review_->show(true);
    page_->set_title({"Photo"});
    ctl_->review_open(rgeo_.picture.w, rgeo_.picture.h, start);
    review_->focus_first();
    std::fprintf(stderr, "[vhs] review: opened (the camera released)\n");
}

void VhsApp::close_review()
{
    if (view_ != View::Review) return;
    close_dialog();
    ctl_->review_close();
    review_->show(false);
    if (review_from_scenes_) {
        view_ = View::Scenes;
        scenes_->show(true);
        page_->set_title({"Scenes"});
        ctl_->scenes_open(sgeo_.thumb.w, sgeo_.thumb.h, sgeo_.portrait); /* a photo may have gone */
        on_status_timer();
        return;
    }
    view_ = View::Capture;
    capture_->show_page(true);
    page_->set_title({"VHS"});
    on_status_timer(); /* the camera opens again */
    capture_->focus_first();
}

/* ------------------------------------------------------------------------------------------------ dialogs */

void VhsApp::dialog_cancel_cb(void *p)
{
    static_cast<VhsApp *>(p)->dialog_choose(false);
}

void VhsApp::dialog_yes_cb(void *p)
{
    static_cast<VhsApp *>(p)->dialog_choose(true);
}

void VhsApp::ask_delete()
{
    if (dlg_ || text_dlg_) return;
    std::string name;
    bool photo = true;
    if (view_ == View::Review) {
        if (ctl_->review().count == 0) return;
        name = ctl_->review().name;
    } else if (view_ == View::Scenes) {
        name = sheet_name_;
        photo = sheet_photo_;
    } else {
        return;
    }
    sheet_->close();
    on_dialog_ = [this, name](bool yes) {
        if (!yes) return;
        if (view_ == View::Review) ctl_->review_delete();
        else ctl_->scene_delete(name);
    };
    /* the toolkit's dialog, as Vinyl's "Clear the queue?": Enter and Esc cancel, Y or the Delete button deletes */
    cp0::ui::DialogSpec spec;
    spec.title = photo ? kDeletePhoto : kDeleteScene;
    spec.buttons.push_back({"Cancel", cp0::ui::ButtonRole::Primary, [this] { lv_async_call(dialog_cancel_cb, this); }});
    spec.buttons.push_back({"Delete", cp0::ui::ButtonRole::Destructive, [this] { lv_async_call(dialog_yes_cb, this); }});
    spec.page = page_.get();
    dlg_ = std::make_unique<cp0::ui::Dialog>(page_->root(), layout_, std::move(spec));
    dlg_->add_text(kDeleteKeys);
    dlg_->relayout();
    if (lv_group_t *g = cdk::input_group()) {
        lv_group_add_obj(g, dlg_->focus_object());
        lv_group_focus_obj(dlg_->focus_object());
    }
}

void VhsApp::close_dialog()
{
    if (!dlg_) return;
    dlg_.reset();
    if (view_ == View::Review) review_->focus_first();
}

void VhsApp::dialog_choose(bool yes)
{
    if (!dlg_) return;
    auto cb = std::move(on_dialog_);
    on_dialog_ = nullptr;
    close_dialog();
    if (cb) cb(yes);
}

void VhsApp::ask_rename()
{
    if (dlg_ || text_dlg_ || sheet_name_.empty()) return;
    sheet_->close();
    SceneName n;
    const std::string name = sheet_name_;
    const std::string prefix = parse_scene_name(name, n) ? n.prefix : std::string();
    ask_text(kRenameTitle, kRenameLabel, prefix, [this, name](const std::string &text) { ctl_->scene_rename(name, text); });
    std::fprintf(stderr, "[vhs] scenes: rename %s\n", name.c_str());
}

void VhsApp::ask_text(const std::string &title, const std::string &label, const std::string &text,
                      std::function<void(const std::string &)> done, std::size_t max_bytes)
{
    if (dlg_ || text_dlg_ || net_dlg_) return;
    on_text_ = std::move(done);
    /* Cassette's text box: the toolkit's Dialog with a TextField (the keyboard policy applies: osk_policy) */
    cp0::ui::DialogSpec spec;
    spec.title = title;
    spec.page = page_.get();
    spec.buttons.push_back({"Cancel", cp0::ui::ButtonRole::Cancel, [this] { close_text(); }});
    spec.buttons.push_back({"Save", cp0::ui::ButtonRole::Primary, [this] {
                                const std::string t = field_ ? field_->text() : std::string();
                                auto cb = on_text_;
                                close_text();
                                if (cb) cb(t);
                            }});
    text_dlg_ = std::make_unique<cp0::ui::Dialog>(page_->root(), page_->layout(), spec);
    cp0::ui::TextFieldSpec fs;
    fs.label = label;
    fs.text = text;
    fs.max_bytes = max_bytes;
    cp0::ui::TextFieldEvents fe;
    fe.submit = [this](const std::string &t) {
        auto cb = on_text_;
        close_text();
        if (cb) cb(t);
    };
    fe.escape = [this] { close_text(); };
    fe.back = [this] { close_text(); };
    field_ = std::make_unique<cp0::ui::TextField>(text_dlg_->body(), text_dlg_->field_layout(), fs, fe);
    text_dlg_->relayout();
    if (lv_group_t *g = cdk::input_group()) {
        lv_group_add_obj(g, field_->focus_object());
        lv_group_focus_obj(field_->focus_object());
    }
    field_->begin_edit();
    /* the page goes while the box is up: nothing of it may lie under the toolkit's keyboard (Cassette) */
    if (view_ == View::Scenes) scenes_->show(false);
    if (view_ == View::Settings) settings_->show(false);
    if (view_ == View::NetCam) net_cam_->show(false); /* 0.9.0: the camera's name */
}

void VhsApp::close_text()
{
    if (!text_dlg_) return;
    /* never delete the box inside its own event: hand the objects to the next LVGL cycle (Cassette) */
    auto *pending = new std::pair<std::unique_ptr<cp0::ui::TextField>, std::unique_ptr<cp0::ui::Dialog>>(std::move(field_),
                                                                                                       std::move(text_dlg_));
    if (pending->second) lv_obj_add_flag(pending->second->root(), LV_OBJ_FLAG_HIDDEN);
    if (pending->first && pending->first->editing()) pending->first->end_edit();
    lv_async_call(
        [](void *p) { delete static_cast<std::pair<std::unique_ptr<cp0::ui::TextField>, std::unique_ptr<cp0::ui::Dialog>> *>(p); },
        pending);
    on_text_ = nullptr;
    if (view_ == View::Scenes) scenes_->show(true);
    if (view_ == View::Settings) settings_->show(true);
    if (view_ == View::NetCam) net_cam_->show(true);
}

/* ------------------------------------------------------------------------------------------------ keys */

void VhsApp::on_back()
{
    if (behind_ && behind_->shown()) { /* Esc is the question's Cancel */
        behind_answer(false);
        return;
    }
    if (leave_ && leave_->shown()) { /* Esc is Keep going / Stay */
        leave_answer(false);
        return;
    }
    if (tl_saved_ && tl_saved_->shown()) { /* Esc is OK */
        tl_saved_answer(false);
        return;
    }
    if (tl_leave_ && tl_leave_->shown()) { /* Esc is Keep going */
        tl_leave_answer(false);
        return;
    }
    if (text_dlg_) {
        close_text();
    } else if (net_dlg_) {
        if (net_dlg_name_) later([this] { net_name_save(); }); /* Paired: its one button, Save (the name as it is) */
        else close_net_dlg();
    } else if (dlg_) {
        dialog_choose(false);
    } else if (net_view()) {
        net_back(); /* 0.9.0 */
    } else if (view_ == View::Review) {
        close_review();
    } else if (view_ == View::Format) {
        close_format_async();
    } else if (view_ == View::Convert) {
        later([this] { close_convert(); });
    } else if (view_ == View::Queue) {
        if (sheet_->shown()) sheet_->close();
        else later([this] { close_queue(); });
    } else if (view_ == View::Mic) {
        later([this] { close_mic(); });
    } else if (view_ == View::SoundPick) {
        later([this] { close_sound(); });
    } else if (view_ == View::TlPick) {
        later([this] { close_tl_pick(); });
    } else if (view_ == View::TlSetup) {
        later([this] { close_tl_setup(); });
    } else if (view_ == View::ControlEdit) {
        later([this] { close_control_edit(); });
    } else if (view_ == View::PowerPick) {
        later([this] { close_power_pick(); });
    } else if (view_ == View::Controls) {
        later([this] { close_controls(); });
    } else if (view_ == View::Settings) {
        if (settings_->in_picker()) settings_->close_picker(); /* Esc closes a pick list unchanged */
        else close_settings();
    } else if (view_ == View::Edit) {
        editor_key(KEY_ESC, 0, false); /* 0.8.0: a dialog goes back a step, the sheet closes, the marks ask first */
    } else if (view_ == View::Merge) {
        merge_key(KEY_ESC, 0, false); /* 0.8.0 (E10): a dialog goes back a step, else merge mode ends (Cancel) */
    } else if (view_ == View::Playback) {
        /* R-7: in full screen Esc returns to the windowed page; the next Esc is brief 10's: back to Scenes, playback stops */
        if (form_.esc() == EscAction::LeaveFull) leave_fullscreen();
        else close_playback();
    } else if (view_ == View::Scenes) {
        if (copy_->shown() && copy_->picking()) ctl_->copy_dismiss(); /* the drive list closes, no copy */
        else if (copy_->shown()) ctl_->copy_cancel();                 /* Esc presses Cancel (the toolkit's Dialog) */
        else if (sheet_->shown()) sheet_->close();
        else close_scenes();
        if (view_ == View::Scenes) on_status_timer();
    } else if (ctl_->cancel_countdown()) {
        on_status_timer(); /* Esc during the countdown cancels it (D30, brief 12.4 item 1) */
    } else if (ctl_->recording()) {
        /* brief 12.4 item 1 (provisional): finish the scene, then quit (Cassette) */
        std::fprintf(stderr, "[vhs] Esc while recording: the scene is finished, then VHS quits\n");
        ctl_->finish_recording(RecStop::User);
        cdk::request_quit(0);
    } else if (ctl_->timelapse_running()) {
        ask_tl_leave(); /* fix round 1 (owner decision of 2026-12-13): "Stop the time-lapse and save it?" Keep going / Stop and save */
    } else if (const LeaveAsk ask = leave_question(ctl_->convert_view().any_active, cp0_app_lifecycle_lvgl_active() != 0); ask != LeaveAsk::None) {
        ask_leave(ask); /* a conversion runs or waits: ask before VHS ends */
    } else {
        cdk::request_quit(0);
    }
}

void VhsApp::demo_next_notice()
{
    demo_index_ = (demo_index_ + 1) % static_cast<int>(sizeof kDemoNotices / sizeof kDemoNotices[0]);
    ctl_->dismiss_notice(now_ms());
    ctl_->push_notice(kDemoNotices[demo_index_]);
    on_status_timer();
}

/* Playback's keys, windowed or full screen (0.3.0): every overlay control has one (R-7). Space (and Enter in full screen, where no
 * button has the focus) plays / pauses, Left / Right seek 5 s (Shift 30 s), Up / Down and + / - step the volume (the same step as
 * the "-" and "+" buttons), F goes full screen and back. Any key shows the overlay; the launcher's volume keys are not named here
 * (they are the launcher's, D-70): they show it like any other key. */
void VhsApp::playback_key(std::uint32_t code, char ch, bool shift)
{
    auto is = [code, ch](std::uint32_t k, char c) { return code == k || (code == 0 && ch == c); };
    const bool full = form_.full();
    if (full) {
        overlay_.input(now_ms());
        apply_overlay();
    }
    if (code == KEY_LEFT || code == KEY_RIGHT) {
        const std::int64_t step = shift ? 30000 : 5000;
        ctl_->playback_seek_by(code == KEY_RIGHT ? step : -step);
    } else if (is(KEY_SPACE, ' ') || code == KEY_PLAYPAUSE || (full && (code == KEY_ENTER || code == KEY_KPENTER))) {
        ctl_->playback_toggle();
    } else if (is(KEY_F, 'f')) {
        if (full) leave_fullscreen();
        else enter_fullscreen();
    } else if (is(KEY_T, 't')) {
        later([this] { open_editor_from_playback(); }); /* 0.8.0: Edit at the frame shown (report 065 3.2) */
    } else if (code == KEY_UP || code == KEY_KPPLUS || code == KEY_EQUAL || (code == 0 && (ch == '+' || ch == '='))) {
        ctl_->playback_volume(1);
    } else if (code == KEY_DOWN || code == KEY_KPMINUS || code == KEY_MINUS || (code == 0 && ch == '-')) {
        ctl_->playback_volume(-1);
    }
    on_status_timer();
}

void VhsApp::on_key(const key_item &item)
{
    if (item.key_state != KBD_KEY_PRESSED) return;
    if (text_dlg_ || net_dlg_) return; /* the text field takes its keys itself */
    const bool ctrl = (item.mods & KBD_MOD_CTRL) != 0;
    if (item.mods & (KBD_MOD_ALT | KBD_MOD_LOGO)) return;
    const std::uint32_t code = item.key_code;
    char ch = 0;
    if (code == 0 && item.utf8[0] && !item.utf8[1]) {
        ch = item.utf8[0];
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    auto is = [code, ch](std::uint32_t k, char c) { return code == k || (code == 0 && ch == c); };
    if (behind_ && behind_->shown()) { /* the question is modal: the ring moves, Enter presses it, Esc cancels */
        if (code == KEY_LEFT || code == KEY_RIGHT || code == KEY_TAB) behind_->move(1);
        else if (code == KEY_ENTER || code == KEY_KPENTER) behind_->press();
        else if (code == KEY_ESC) behind_answer(false);
        return;
    }
    if (leave_ && leave_->shown()) { /* the same, for the Esc question */
        if (code == KEY_LEFT || code == KEY_RIGHT || code == KEY_TAB) leave_->move(1);
        else if (code == KEY_ENTER || code == KEY_KPENTER) leave_->press();
        else if (code == KEY_ESC) leave_answer(false);
        return;
    }
    if (tl_saved_ && tl_saved_->shown()) { /* 0.6.0: the saved dialog, the same way (Esc is OK) */
        if (code == KEY_LEFT || code == KEY_RIGHT || code == KEY_TAB) tl_saved_->move(1);
        else if (code == KEY_ENTER || code == KEY_KPENTER) tl_saved_->press();
        else if (code == KEY_ESC) tl_saved_answer(false);
        return;
    }
    if (tl_leave_ && tl_leave_->shown()) { /* the Esc question of a run, the same way (Esc is Keep going) */
        if (code == KEY_LEFT || code == KEY_RIGHT || code == KEY_TAB) tl_leave_->move(1);
        else if (code == KEY_ENTER || code == KEY_KPENTER) tl_leave_->press();
        else if (code == KEY_ESC) tl_leave_answer(false);
        return;
    }
    if (dlg_) { /* the dialog takes Enter and Esc itself (its focus object); Y deletes */
        if (is(KEY_Y, 'y')) dialog_choose(true);
        else if (code == KEY_ESC) dialog_choose(false);
        return;
    }
    /* Settings: the toolkit's list takes every key itself (its focus object: Esc closes a pick list, then the page) */
    if (view_ == View::Settings) return;
    if (view_ == View::Edit) { /* 0.8.0: every key of the Edit page, its sheet and its dialogs (Esc included) */
        if (!ctrl) editor_key(code, ch, (item.mods & KBD_MOD_SHIFT) != 0);
        return;
    }
    if (view_ == View::Merge) { /* 0.8.0 (E10): merge mode and its dialogs (Esc included) */
        if (!ctrl) merge_key(code, ch, (item.mods & KBD_MOD_SHIFT) != 0);
        return;
    }
    if (code == KEY_ESC) {
        on_back();
        return;
    }
    if (view_ == View::Format) {
        format_key(code);
        return;
    }
    if (net_view()) { /* 0.9.0 (066 V8) */
        net_key(code);
        return;
    }
    if (view_ == View::Convert) {
        convert_key(code);
        return;
    }
    if (view_ == View::Queue) {
        queue_key(code, ch);
        return;
    }
    if (view_ == View::Controls) {
        rows_key(*controls_, code, [this] { later([this] { close_controls(); }); });
        return;
    }
    if (view_ == View::SoundPick) {
        rows_key(*sound_, code, [this] { later([this] { close_sound(); }); });
        return;
    }
    if (view_ == View::TlSetup) {
        rows_key(*tl_setup_, code, [this] { later([this] { close_tl_setup(); }); });
        return;
    }
    if (view_ == View::TlPick) {
        rows_key(*tl_pick_, code, [this] { later([this] { close_tl_pick(); }); });
        return;
    }
    if (view_ == View::Mic) {
        mic_key(code);
        return;
    }
    if (view_ == View::PowerPick) {
        rows_key(*power_, code, [this] { later([this] { close_power_pick(); }); });
        return;
    }
    if (view_ == View::ControlEdit) {
        edit_key(code, ch, (item.mods & KBD_MOD_SHIFT) != 0);
        return;
    }
    if (view_ == View::Scenes) {
        scenes_key(code, ch, ctrl);
        return;
    }
    if (view_ == View::Settings) return; /* the list takes its keys itself (its focus object) */
    if (view_ == View::Playback) {
        playback_key(code, ch, (item.mods & KBD_MOD_SHIFT) != 0);
        return;
    }
    if (ctrl) return;
    lv_group_t *g = cdk::input_group();
    if (view_ == View::Review) {
        if (code == KEY_LEFT) ctl_->review_move(-1);
        else if (code == KEY_RIGHT) ctl_->review_move(1);
        else if (code == KEY_DELETE) ask_delete();
        else if (g && code == KEY_UP) lv_group_focus_prev(g);
        else if (g && code == KEY_DOWN) lv_group_focus_next(g);
        on_status_timer();
        return;
    }
    if (code == KEY_STOPCD || code == KEY_STOP) {
        if (ctl_->cancel_countdown()) on_status_timer();
    } else if (is(KEY_TAB, '\t')) {
        ctl_->toggle_capture_mode();
        on_status_timer();
    } else if (demo_notices_ && is(KEY_N, 'n')) {
        demo_next_notice();
    } else if (is(KEY_SPACE, ' ')) {
        ctl_->shutter(now_ms()); /* nothing during the countdown: a tap, Cancel, Esc or Stop cancels it (D30) */
        on_status_timer();
    } else if (is(KEY_R, 'r')) {
        ctl_->record(now_ms()); /* start (after the self-timer when set) or stop, in either mode (brief 12.3) */
        on_status_timer();
    } else if (ctl_->capture_mode() == CaptureMode::Photo && (code == KEY_MINUS || code == KEY_KPMINUS || (code == 0 && ch == '-'))) {
        ctl_->exposure_step(-1); /* 0.1.2: a stop darker (a camera that can do manual exposure) */
        on_status_timer();
    } else if (ctl_->capture_mode() == CaptureMode::Photo &&
               (code == KEY_EQUAL || code == KEY_KPPLUS || (code == 0 && (ch == '+' || ch == '=')))) {
        ctl_->exposure_step(1);
        on_status_timer();
    } else if (ctl_->capture_mode() == CaptureMode::Photo && (code == KEY_0 || code == KEY_KP0 || (code == 0 && ch == '0'))) {
        ctl_->exposure_set(0);
        on_status_timer();
    } else if (is(KEY_M, 'm')) {
        if (ctl_->recording()) { /* 0.4.0: mute while recording (the tag does the same by touch) */
            ctl_->rec_mute_toggle();
            on_status_timer();
        }
    } else if (is(KEY_C, 'c')) {
        ctl_->next_camera(); /* 0.1.2: the next camera (with one camera it does nothing; recording: a toast says why) */
        on_status_timer();
    } else if (is(KEY_S, 's')) {
        /* brief 12.3; 0.6.0 (board A): in Time-lapse mode S sets the time-lapse up */
        if (ctl_->capture_mode() == CaptureMode::Timelapse) open_tl_setup(false);
        else open_settings();
    } else if (g && (code == KEY_UP || code == KEY_LEFT)) {
        lv_group_focus_prev(g);
    } else if (g && (code == KEY_DOWN || code == KEY_RIGHT)) {
        lv_group_focus_next(g);
    }
}

} // namespace ui
} // namespace vhs

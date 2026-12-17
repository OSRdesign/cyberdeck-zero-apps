/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: the app. One cp0::ui::Page (title "VHS", "Scenes" on the scenes list, "Photo" on the review; the on-screen
 * Esc, the status strip; REC never goes in the band, D-03), the Capture page, the Scenes page with its options sheet,
 * the photo review, and the Controller (core/app/controller.hpp) that owns the threads.
 *
 * How the picture gets here: the pipeline runs on its own threads and leaves the newest picture in a mailbox; an LVGL
 * timer at the display refresh (LV_DEF_REFR_PERIOD, Cassette's polling pattern) takes it, points the lv_image at it (no
 * copy) and invalidates the image only; the same timer blinks the REC dot while a scene starts and follows a held row.
 * A second timer (250 ms) takes the controller's snapshot (state, chip, note, toast, countdown, flash, the scenes, the
 * review). The camera is open only while the Capture page shows: the Scenes page, the review and a launcher's hide
 * release it (brief 3.3 rule 5; a hide during a recording finishes the scene first, section 13).
 *
 * Keys (brief 12.3, by key code). Capture: Space the photo (Photo mode), or starts / stops a scene (Video mode, and
 * always while recording); R starts / stops a scene in either mode; Tab Photo / Video; Esc cancels the countdown, else
 * finishes a recording and quits (12.4 item 1), else quits; Stop cancels the countdown. Scenes: Up / Down move, Enter
 * opens (a photo: the review; a movie: playback, milestone 5), Ctrl+O the options sheet, N rename, L lock, U copy (M6), Del
 * delete (asks first), Tab the next filter (provisional), Esc back to Capture. The sheet: Up / Down, Enter, its keys, Esc.
 * Photo mode, a camera with manual exposure: - and + move the exposure one stop, 0 brings Auto back (0.1.2).
 * Review: Left / Right, Del asks, Esc back to where it came from. S does nothing yet (settings M6).
 * Playback (windowed or full screen, 0.3.0): Space and Enter (full screen) play / pause, Left / Right seek 5 s (Shift 30 s), Up /
 * Down and + / - the volume, F goes full screen and back, Esc leaves full screen (the windowed page), then closes the movie (the
 * scenes list). A double tap on the windowed picture, the "Full screen" button and F enter; Close, "Window", F and Esc leave. In
 * full screen the picture fills the panel and nothing else is drawn until a tap or a key shows the overlay (FullscreenPage), which
 * hides again 3 s after the last input while playing and stays while paused (core/play/overlay/overlay.hpp). LVGL thread only.
 */
#pragma once

#include "capture_page.hpp"
#include "core/layout/playback_layout.hpp"
#include "playback_page.hpp"
#include "fullscreen_page.hpp"
#include "core/play/overlay/overlay.hpp"
#include "core/layout/fullscreen_layout.hpp"
#include "core/app/controller.hpp"
#include "core/layout/capture_layout.hpp"
#include "core/layout/format_layout.hpp"
#include "core/layout/list_text.hpp"
#include "core/layout/scenes_layout.hpp"
#include "review_page.hpp"
#include "scene_sheet.hpp"
#include "scenes_page.hpp"
#include "behind_dialog.hpp"
#include "convert_page.hpp"
#include "copy_dialog.hpp"
#include "format_page.hpp"
#include "settings_page.hpp"
#include "edit_page.hpp"
#include "editor_dialogs.hpp"
#include "editor_page.hpp"
#include "core/layout/editor_layout.hpp"
#include "core/layout/merge_layout.hpp"
#include "merge_page.hpp"
#include "meter_view.hpp"
#include "rows_page.hpp"
#include "net_pair_page.hpp"

#include "cp0_ui_roller.h"
#include "cp0_ui_widgets.hpp"
#include "lvgl/lvgl.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

struct key_item;

namespace vhs {
namespace ui {

class VhsApp {
public:
    explicit VhsApp(lv_obj_t *screen);
    ~VhsApp();
    VhsApp(const VhsApp &) = delete;
    VhsApp &operator=(const VhsApp &) = delete;

private:
    enum class View { Capture, Scenes, Review, Playback, Settings, Format, Controls, ControlEdit, PowerPick, SoundPick, Mic, Convert, Queue,
                      TlSetup, TlPick, Edit, Merge, CamPick, NetAdd, NetPair, NetCam, NetCamPick };
    /* 0.9.0 (report 066, task V8): the Camera pick list and the network camera's pages, the owner's mockups (vhs_app_net.cpp):
     * Settings > Camera (CamPick) > Add network camera (NetAdd) > the pairing page (NetPair) with its dialogs (Enter an address,
     * Paired: the name); a camera's chevron > its page (NetCam) > Picture quality / Frame rate (NetCamPick), Forget's question */
    bool net_view() const;
    void open_cam_pick();
    void close_cam_pick();
    void capture_cam_pick(); /* a lone network camera's chip: the Camera pick list, back to the Capture page (owner 2026-12-17) */
    std::vector<PageRow> cam_pick_rows() const;
    void cam_pick_act(const std::string &id);
    void open_net_add();
    void close_net_add();
    void net_add_refresh(bool fresh);
    void net_add_act(const std::string &id);
    void ask_net_address(const std::string &address);
    lv_obj_t *build_net_address(const std::string &address, int label_w); /* the dialog and its fields; returns the note */
    void net_address_connect();
    void net_address_edited(); /* 0.9.0: a field of Enter an address changed: its message goes */
    void ask_net_name();
    void net_name_save();
    void close_net_dlg();
    void open_net_pair(View back);
    void close_net_pair(bool paired);
    void net_pair_update();
    void open_net_cam(const std::string &key);
    void close_net_cam();
    std::vector<PageRow> net_cam_rows() const;
    void net_cam_act(const std::string &id);
    void open_net_cam_pick(bool quality);
    void close_net_cam_pick();
    void net_cam_pick_act(const std::string &id);
    void ask_net_forget();
    void net_status(const Snapshot &s);
    void net_key(std::uint32_t code);
    void net_back();
    void capture_pair_again();
    /* 0.8.0 (E10): merge mode on the Scenes list and its dialogs (vhs_app_merge.cpp) */
    void open_merge(const std::string &name);   /* from Scenes: M, the sheet's Merge */
    void merge_update(const Snapshot &s);
    void merge_key(std::uint32_t code, char ch, bool shift);
    void merge_closed();
    void merge_dialogs();
    void scenes_follow_select();                /* the Controller's new row to select (an edit's or a merge's result) */
    /* 0.8.0 (E8 / E9): the Edit page, its sheet and its dialogs (vhs_app_editor.cpp) */
    void open_editor(const std::string &name);  /* from Scenes: T, the sheet's Edit */
    void open_editor_from_playback();           /* T on the Playback page */
    void editor_enter();
    void editor_build(bool keyframes);
    void editor_update(const Snapshot &s);
    void editor_frame();
    void editor_key(std::uint32_t code, char ch, bool shift);
    void editor_closed();
    void editor_dialogs(const vhs::EditView &v);
    EditorIn editor_in(bool keyframes) const;
    /* 0.6.0 (P3b): the time-lapse's set-up page, its pick lists and the saved dialog (vhs_app_timelapse.cpp) */
    enum class TlPickKind { Interval, Stop }; /* Lock and Keep are switches of the set-up list (fix round 1, 2026-12-13) */
    void open_tl_setup(bool from_settings);
    void close_tl_setup();
    std::vector<PageRow> tl_setup_rows() const;
    void tl_setup_activate(const std::string &id);
    void open_tl_pick(TlPickKind kind);
    void close_tl_pick();
    void tl_pick_choose(const std::string &id);
    void update_tl_saved(const Snapshot &s);
    void tl_saved_answer(bool play);
    void tl_set_mode(CaptureMode want);
    void ask_tl_leave();
    void tl_leave_answer(bool stop);
    void tl_debug(); /* the scenes' line of the set-up page's Screen off switch (VHS_FAKE and VHS_FAKE_SCREEN) */
    /* 0.7.0: Screen off during the run (vhs_app_screen.cpp): the black cover on the top layer, every touch and key passed to the controller
     * (a key that only wakes the screen goes no further: the toolkit's key filter), the cover shown, frozen, hidden as the controller says */
    void screen_view_init();
    void screen_view_teardown();
    void screen_sync(bool from_input = false);
    bool screen_in_front() const;
    static void screen_touch_cb(lv_event_t *e);
    static int screen_key_filter(const key_item *item);
    /* 0.5.0 (P3a): the convert queue (vhs_app_convert.cpp) */
    void open_convert(const std::string &scene_name);
    void close_convert();
    void convert_refresh();
    void convert_act(const ConvertAct &a);
    void convert_go();
    void ask_replace();
    void convert_key(std::uint32_t code);
    void open_queue();
    void close_queue();
    void queue_refresh();
    void queue_act(const ConvertAct &a);
    void queue_key(std::uint32_t code, char ch);
    void open_job_sheet(std::uint32_t id);
    void job_sheet_act(SheetAction a);
    void ask_cancel_job(std::uint32_t id, const std::string &name);
    /* 0.4.0 (P2c): the Camera controls pages (vhs_app_controls.cpp) */
    void open_controls();
    void close_controls();
    void open_control_edit(CtlId id, std::uint32_t cid = 0); /* 0.6.0: cid != 0 is one of the other controls (its stepper page) */
    void close_control_edit();
    void open_power_pick(std::uint32_t cid = 0);              /* 0.6.0: cid != 0 is a menu control's pick list */
    void close_power_pick();
    void controls_debug();                                    /* the scenes' line of the list's switches (VHS_DEBUG_EDIT) */
    std::vector<PageRow> controls_rows() const;
    EditView edit_view() const;
    void controls_activate(const std::string &id);
    void power_choose(const std::string &id);
    void edit_step_button(int index);
    void edit_key(std::uint32_t code, char ch, bool shift = false);
    void rows_key(RowsPage &page, std::uint32_t code, std::function<void()> back);
    void controls_update(const Snapshot &s);
    /* 0.4.0 (P2d): the Sound input chooser and the Microphone page (vhs_app_mic.cpp) */
    void open_sound();
    void close_sound();
    void sound_choose(const std::string &id);
    void open_mic();
    void close_mic();
    std::vector<PageRow> mic_rows() const;
    void mic_activate(const std::string &id);
    void mic_key(std::uint32_t code);
    bool camera_view() const;
    void later(std::function<void()> fn);  /* on a later LVGL cycle (120 ms): the key that opened or closed a page is still being delivered */
    void open_format();
    void close_format();
    void close_format_async();
    void format_choose(int index);
    void format_key(std::uint32_t code);
    void update_behind(const Snapshot &s);
    void behind_answer(bool do_switch);
    /* 0.5.0: Esc at the top page with a conversion running or waiting asks before VHS ends (owner, "Ask first") */
    void ask_leave(LeaveAsk kind);
    void leave_answer(bool second);
    void open_settings();
    void update_copy();
    void close_settings();
    std::vector<SettingsItem> settings_rows();
    void settings_activate(const std::string &id);
    void ask_text(const std::string &title, const std::string &label, const std::string &text,
                  std::function<void(const std::string &)> done, std::size_t max_bytes = 24);
    void open_playback(const std::string &name);
    void close_playback();
    void enter_fullscreen();
    void leave_fullscreen();
    void apply_overlay();
    void playback_key(std::uint32_t code, char ch, bool shift);
    void on_frame_timer();
    void on_status_timer();
    void on_key(const key_item &item);
    void on_back();
    void on_display_event(lv_event_t *e);
    void demo_next_notice();
    void open_scenes();
    void close_scenes();
    void open_review(const std::string &start);
    void close_review();
    void scene_open(int index);
    void open_sheet(int index);
    void sheet_act(SheetAction a);
    void ask_delete();
    void ask_rename();
    void close_dialog();
    void dialog_choose(bool yes);
    void close_text();
    const SceneRow *scene_at(int index) const;
    void scenes_key(std::uint32_t code, char ch, bool ctrl);

    static void frame_timer_cb(lv_timer_t *t);
    static void status_timer_cb(lv_timer_t *t);
    static void keyboard_cb(lv_event_t *e);
    static void display_cb(lv_event_t *e);
    static void dialog_cancel_cb(void *p);
    static void dialog_yes_cb(void *p);

    lv_obj_t *screen_ = nullptr;
    lv_display_t *display_ = nullptr;
    cp0_ui_roller_page_t layout_{};
    CaptureLayout geo_;
    ReviewLayout rgeo_;
    ScenesLayout sgeo_;
    PlaybackLayout pgeo_;
    std::unique_ptr<PlaybackPage> playback_;
    FullscreenLayout fsgeo_;
    std::unique_ptr<FullscreenPage> full_;
    FormState form_;           /* windowed or full screen (while the Playback view shows) */
    OverlayTimer overlay_;
    DoubleTap dtap_;
    std::uint64_t sysvol_seen_ = 0; /* the launcher's volume changes already shown (PlaybackView::sys_volume_seq) */
    std::unique_ptr<SettingsPage> settings_;
    bool format_opening_ = false; /* the key that opened the page is still being delivered: it chooses nothing */
    bool format_closing_ = false; /* the page closes on the next LVGL cycle: the key that chose a row must not also press the Settings row under it */
    FormatLayout fgeo_;
    ListText ltxt_;     /* the text of every list row (core/layout/list_text.hpp) */
    std::unique_ptr<FormatPage> format_;
    std::unique_ptr<RowsPage> controls_, power_, sound_, mic_;
    std::unique_ptr<RowsPage> tl_setup_, tl_pick_;  /* 0.6.0 */
    /* 0.9.0 (066 V8) */
    std::unique_ptr<RowsPage> cam_pick_, net_add_, net_cam_, net_cam_pick_;
    std::unique_ptr<NetPairPage> net_pair_;
    std::unique_ptr<cp0::ui::Dialog> net_dlg_;              /* Enter an address, or Paired (the name) */
    std::unique_ptr<cp0::ui::TextField> net_f1_, net_f2_;   /* Address and Token, or Name */
    bool net_dlg_name_ = false;                             /* the dialog is the Paired one */
    bool net_dlg_msg_ = false;                              /* 0.9.0: Enter an address shows a message (an edit clears it) */
    std::string net_cam_key_;                               /* the camera page's camera */
    bool net_pick_quality_ = true;                          /* NetCamPick: Picture quality (else Frame rate) */
    View net_pair_back_ = View::NetAdd;                     /* where the pairing page goes back to */
    std::string net_paired_key_;                            /* the camera the Paired dialog names */
    bool net_paired_asked_ = false;
    std::string net_add_footer_;
    std::string cap_net_key_;                               /* the capture page's network camera (Pair again) */
    CamChip cap_chip_ = CamChip::Hidden;                    /* the capture page's camera chip: what a tap does (0.9.0) */
    bool cam_pick_from_chip_ = false;                       /* the Camera pick list goes back to the Capture page (a lone network camera's chip) */
    TlPickKind tl_pick_kind_ = TlPickKind::Interval;
    bool tl_from_settings_ = false;               /* the set-up page goes back to Settings (else to the Capture page) */
    std::unique_ptr<BehindDialog> tl_saved_;      /* "Time-lapse saved": OK / Play (board F) */
    std::unique_ptr<BehindDialog> tl_leave_;      /* Esc during a run: "Stop the time-lapse and save it?" Keep going / Stop and save */
    std::uint64_t tl_saved_seen_ = 0;
    std::string tl_saved_text_, tl_saved_file_;
    bool tl_screen_row_ = false;                  /* 0.7.0: the board offers `screen`: the set-up page has the Screen off row */
    lv_obj_t *tl_dbg_ = nullptr;                  /* the scenes only: "screen switch off, live" */
    std::string tl_dbg_text_;
    lv_obj_t *screen_cover_ = nullptr;            /* 0.7.0: the black cover (lv_layer_top), hidden while the screen is on */
    BlankCover screen_blank_;
    std::vector<lv_indev_t *> screen_indevs_;     /* the pointers whose presses and releases go to the controller */
    std::unique_ptr<ConvertPage> pick_, queue_;  /* 0.5.0: the Convert page and the Queue page */
    std::string pick_scene_;
    int pick_target_ = -1;
    Speed pick_speed_ = Speed::Background;
    bool pick_replace_ = false;
    bool pick_note_ = false;                      /* the once line shows in this Convert page */
    std::uint32_t job_id_ = 0;                    /* the job the sheet or a dialog is about */
    bool closes_with_esc_ = false;                /* no multitasking: Esc closes VHS, so conversions run only while it is open */
    std::unique_ptr<MeterView> mic_meter_;
    std::unique_ptr<EditPage> edit_;
    CtlId edit_id_ = CtlId::WhiteBalance;
    std::uint32_t edit_cid_ = 0;   /* 0.6.0: the stepper page shows one of the other controls (0: edit_id_) */
    std::uint32_t pick_cid_ = 0;   /* 0.6.0: the pick list is a menu control's (0: Power line) */
    lv_obj_t *ctl_dbg_ = nullptr;  /* the scenes only (VHS_FAKE and VHS_DEBUG_EDIT): "switches Mirror off" */
    std::string ctl_dbg_text_;
    bool guard_ = false;           /* a page just opened or closed: the key still being delivered does nothing on it */
    std::unique_ptr<BehindDialog> behind_;
    std::unique_ptr<BehindDialog> leave_;         /* the same two-button question, worded "A conversion is running." */
    /* 0.8.0 (E8 / E9) */
    std::unique_ptr<EditorPage> editor_;
    bool editor_keyframes_ = false;               /* the page built for an H.264 scene (its step words) */
    View editor_from_ = View::Scenes;             /* where Edit goes back to */
    EditorIn editor_in_;                          /* the tokens (keyframes set per scene) */
    Notice editor_notice_;
    std::unique_ptr<SaveBox> save_box_;
    std::unique_ptr<SaveProgress> save_prog_;
    std::unique_ptr<BehindDialog> replace_q_, edit_leave_q_;
    std::string replace_title_, replace_text_, leave_title_, leave_text_;
    std::string replace_second_;                  /* the confirmation's second button: Replace original / Merge and delete */
    LeaveAsk leave_kind_ = LeaveAsk::None;
    /* 0.8.0 (E10) */
    std::unique_ptr<MergePage> merge_;
    SceneFilter merge_prev_filter_ = SceneFilter::All; /* the list's filter before merge mode (Movies while it is open) */
    std::string merge_from_;                      /* the scene merge mode opened from (selected again on Cancel) */
    std::uint64_t select_seen_ = 0;               /* ScenesView::select_seq already followed */
    std::string select_wish_;                     /* a row to select once the list has it */
    std::int64_t select_wish_until_ = 0;
    std::unique_ptr<CopyDialog> copy_;
    std::string pending_play_;
    std::unique_ptr<cp0::ui::Page> page_;
    std::unique_ptr<CapturePage> capture_;
    std::unique_ptr<ScenesPage> scenes_;
    std::unique_ptr<SceneSheet> sheet_;
    std::unique_ptr<ReviewPage> review_;
    std::unique_ptr<cp0::ui::Dialog> dlg_;
    std::unique_ptr<cp0::ui::Dialog> text_dlg_;
    std::unique_ptr<cp0::ui::TextField> field_;
    std::function<void(bool)> on_dialog_;
    std::function<void(const std::string &)> on_text_;
    std::unique_ptr<Controller> ctl_;
    lv_timer_t *frame_timer_ = nullptr, *status_timer_ = nullptr;
    bool demo_notices_ = false;
    int demo_index_ = -1;
    View view_ = View::Capture;
    bool review_from_scenes_ = false;
    std::string sheet_name_;   /* the file the sheet (and its dialogs) act on */
    bool sheet_photo_ = false;
    std::string pending_review_; /* Play on a photo: the review opens on the next LVGL cycle */

    /* the redraw timing of the last picture handed over */
    std::int64_t handoff_us_ = 0, handoff_ts_us_ = 0, refr_start_us_ = 0;
    bool handoff_pending_ = false;
};

} // namespace ui
} // namespace vhs

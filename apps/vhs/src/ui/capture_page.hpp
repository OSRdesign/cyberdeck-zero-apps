/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: the Capture page (canvas boards Capture-480x320, Capture-320x480, CameraTurned-480x320, NoCamera-480x320 and
 * the toast of Notices-480x320; brief 12.1). Geometry from core/layout/capture_layout.hpp. In the dark panel under the
 * toolkit's header: the picture box (the whole frame centred, a black border; the "WxH  30 fps" chip at its top left),
 * the shutter, Photo | Video, Scenes and Settings, the mode word and the note. States (core/camera/capture.hpp):
 *   Streaming          the live picture
 *   Lost               the last picture dimmed, with an overlay line (provisional text, brief 12.4 item 3)
 *   Turned             the last picture dimmed, "Camera turned. Restarting...", Photo | Video hidden, Scenes and Settings
 *                      dimmed, the canvas's note in the mode word's place
 *   NoCamera, NotBack, Failed   the NoCamera page: "No camera found", its line, [the replug hint or the reason], Scenes
 *   Busy, NoAccess     the page with an empty picture box; the toast says why while it lasts
 *   Countdown          (canvas Countdown-480x320) the self-timer's red ring and number over the live picture, Cancel in
 *                      Scenes' place, Photo | Video and Settings dimmed, "Photo in 3 s" and the timer's note; a tap on
 *                      the picture cancels too ("Video in 3 s" when the countdown starts a video)
 *   Recording          (canvas Recording-480x320) the REC tag with the timer in the chip's place, the Sound-on tag at
 *                      the picture's bottom left while the camera microphone hears something (not drawn without a
 *                      microphone; hidden while the lamp is off: provisional), the red shutter, "Photo now" in
 *                      Photo | Video's place, Scenes and Settings dimmed, "size, time left" and the canvas's note;
 *                      until the first frame is written the dot blinks (500 ms on / off), the tag reads
 *                      "REC 00:00:00", Sound on is hidden and Photo now dimmed (M4, the start indicator)
 * 0.1.2: with two or more cameras a chip with the camera's name sits at the picture's top right while the live view runs
 * (not while recording or counting down); a tap takes the next camera.
 * 0.1.2: in Photo mode, with a camera that can do manual exposure, an Exposure row ([-] "Exposure Auto" [+]) sits over the
 * picture's bottom while the live view runs (not while recording or counting down); the buttons move one stop, the label
 * brings Auto back; the format chip says "EV +1" while a stop is on, in either mode.
 * 0.6.0 (P3b, boards A, D, E, F): Time-lapse mode. Before a run the mode button reads "Time-lapse", a "Set up" button joins the others
 * (capture_layout.hpp's tl_* places), the "TIME-LAPSE" chip sits at the picture's bottom left, the mode word is "Time-lapse" and the
 * note the ready line. A run looks like a recording: the red shutter, "TIME-LAPSE 00:12:30" in the REC tag's place with "150 frames"
 * beside it, "Shot now" in the mode button's place, Scenes and Settings dimmed, "Next shot in 3 s" and the running note; while the
 * camera sleeps the last picture is dimmed under "Camera asleep / Wakes 1.5 s before the shot". "Saving" while the movie is made.
 * A photo taken flashes the picture once (D30; brief 12.4 item 2: provisional, a white veil fading out in 0.25 s).
 * 0.9.0 (report 066, task V8; the owner's mockup screens 5 to 7): a network camera's states are messages in the picture area while the
 * rail stays (Settings reachable): Connecting (the spinner), not reachable, refused (with Pair again), in use by another device; the
 * picture dimmed under "Reconnecting..." while its stream is held or lost. The camera chip carries the Wi-Fi bars glyph before its name.
 * The owner's ruling of 2026-12-17: a lone network camera has the chip too (a tap opens the Camera pick list; net_view.hpp camera_chip()).
 * While a scene records and the camera is away (D5) the picture is dimmed, the REC tag turns amber and reads "REC 02:14 - Waiting for
 * Garden cam", and the note says the scene goes on.
 * Settings does nothing yet (M6). LVGL thread only.
 */
#pragma once

#include "core/app/controller.hpp"
#include "core/layout/capture_layout.hpp"
#include "core/live/pipeline.hpp"
#include "meter_view.hpp"
#include "notices.hpp"

#include "lvgl/lvgl.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace vhs {
namespace ui {

/* The texts the canvas does not give (brief 12.4 item 3; the Controller's wording at the gates). */
constexpr const char *kLostOverlay = "Waiting for the camera...";
constexpr const char *kReplugHint = "If you moved the camera's switch, unplug and replug it, or restart the board.";

struct CaptureActions {
    std::function<void()> shutter, toggle, scenes, settings;
    std::function<void()> camera; /* 0.1.2: the camera chip: the next camera (0.9.0: a lone network camera's: the Camera pick list) */
    std::function<void()> cancel; /* the countdown's Cancel and a tap on the picture during it */
    std::function<void(int)> exposure; /* 0.1.2: the Exposure row: -1 darker, +1 brighter, 0 Auto (the label) */
    std::function<void()> mute;        /* 0.4.0: a tap on the lamp tag or the meter while recording: Mic muted, and back */
    std::function<void()> setup;       /* 0.6.0: Set up (Time-lapse mode): the set-up page */
    std::function<void(CaptureMode)> mode; /* 0.6.0: the Square class's mode buttons: that mode */
    std::function<void()> pair_again;      /* 0.9.0 (066 V8): a network camera refused VHS: its pairing */
};

class CapturePage {
public:
    CapturePage(lv_obj_t *root, const CaptureLayout &geo, CaptureActions act);
    ~CapturePage();
    CapturePage(const CapturePage &) = delete;
    CapturePage &operator=(const CapturePage &) = delete;

    /* The state, the chip, the note, the toast. */
    void update(const Snapshot &s);
    /* A new picture (the frame timer): points the image at it (no copy), centred in the box. */
    void show_picture(const Picture &p);
    void focus_first();
    /* The page shown or hidden (the photo review over it): its buttons leave the keypad group while hidden. */
    void show_page(bool on);
    /* The frame timer: the REC dot's blink while the scene starts (app/rec_indicator.hpp). */
    void tick(std::int64_t now_ms);
    /* 0.4.0: the meter's levels at the display's pace (the snapshot comes every 250 ms) */
    void set_meter(const MeterSnapshot &m, bool muted) { if (meter_ && meter_->shown()) meter_->set(m, muted); }

private:
    lv_obj_t *make_button(lv_obj_t *parent, const Rect &r, const char *name, int px, std::function<void()> fn,
                          lv_obj_t **sub = nullptr);
    void place_nocamera(bool hint);
    static void button_cb(lv_event_t *e);

    lv_obj_t *root_ = nullptr;
    CaptureLayout geo_;
    CaptureActions act_;
    lv_obj_t *panel_ = nullptr, *box_ = nullptr, *img_ = nullptr, *chip_ = nullptr;
    lv_obj_t *dim_ = nullptr, *dim_text_ = nullptr;
    lv_obj_t *shutter_ = nullptr, *toggle_ = nullptr, *scenes_ = nullptr, *settings_ = nullptr, *scenes_sub_ = nullptr;
    lv_obj_t *title_ = nullptr, *note_ = nullptr;
    lv_obj_t *photo_btn_ = nullptr, *video_btn_ = nullptr, *status_r_ = nullptr; /* Square class */
    CaptureMode mode_ = CaptureMode::Photo;
    /* 0.6.0 (P3b): Set up, the Square class's Time-lapse mode button, the TIME-LAPSE chip; the buttons in their Time-lapse places */
    lv_obj_t *setup_ = nullptr, *tl_btn_ = nullptr, *tl_chip_ = nullptr;
    bool tl_places_ = false;
    void place_buttons(bool tl);
    std::string status_r_text_;
    lv_obj_t *nc_title_ = nullptr, *nc_text_ = nullptr, *nc_hint_ = nullptr, *nc_scenes_ = nullptr;
    lv_obj_t *cd_ring_ = nullptr, *cd_num_ = nullptr, *cancel_ = nullptr, *flash_ = nullptr;
    lv_obj_t *face_ = nullptr, *rec_face_ = nullptr, *toggle_text_ = nullptr;
    lv_obj_t *cam_ = nullptr, *cam_text_ = nullptr; /* 0.1.2: the camera chip */
    lv_obj_t *exp_minus_ = nullptr, *exp_label_ = nullptr, *exp_plus_ = nullptr; /* 0.1.2: the Exposure row */
    lv_obj_t *exp_text_ = nullptr;
    std::string cam_label_;
    int cam_w_ = 0;
    int cam_room_ = 0; /* V8 design QA: the chip's room, short of the stats chip */
    /* 0.9.0 (066 V8): the camera chip's Wi-Fi bars; the network camera's message in the picture area; the waiting REC tag */
    lv_obj_t *cam_bars_ = nullptr;
    bool cam_net_ = false;
    int cam_lit_ = -1;
    lv_obj_t *net_msg_ = nullptr, *net_spin_ = nullptr, *net_title_ = nullptr, *net_small_ = nullptr, *net_pair_ = nullptr;
    bool rec_away_ = false;
    lv_obj_t *rec_tag_ = nullptr, *rec_text_ = nullptr, *lamp_tag_ = nullptr;
    /* 0.4.0 (P2d): the level meter on a dark strip at the picture's bottom while a scene records with sound, the "Mic muted" tag in the
     * lamp's place, and the touch box over both (a tap mutes and unmutes) */
    std::unique_ptr<MeterView> meter_;
    lv_obj_t *meter_bg_ = nullptr, *mute_tag_ = nullptr, *mute_hit_ = nullptr;
    int meter_h_ = 0, lamp_up_ = 0, hit_y_ = 0;
    static void mute_cb(lv_event_t *e);
    lv_obj_t *rec_chip_ = nullptr, *rec_chip_text_ = nullptr; /* 0.2.0: the format chip beside the timer */
    int rec_chip_h_ = 0, rec_chip_gap_ = 0;
    lv_obj_t *make_tag(int x, int y, int h, int pad_l, int pad_r, int gap, int dot_d, int px, int radius,
                       std::uint32_t dot, lv_obj_t **text, lv_obj_t **dot_obj = nullptr);
    void set_status(const std::vector<std::string> &lefts, const std::vector<std::string> &rights);
    std::vector<lv_obj_t *> group_objs() const;
    void set_selected(lv_obj_t *b, bool on);
    lv_obj_t *rec_dot_ = nullptr;
    bool starting_ = false;
    std::int64_t since_ms_ = 0;
    std::uint64_t flash_seen_ = 0;
    bool counting_ = false;
    static void box_cb(lv_event_t *e);
    static void flash_anim_cb(void *obj, int32_t v);
    std::unique_ptr<Toast> toast_;
    lv_image_dsc_t dsc_{};
    bool have_picture_ = false;
    std::string last_key_;
    std::function<void()> fns_[9];
    std::function<void(int)> exp_fn_;
};

} // namespace ui
} // namespace vhs

/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the fake camera (from the spike), a V4l2Api that behaves like a UVC camera: QUERYCAP, the ENUM_FMT /
 * ENUM_FRAMESIZES / ENUM_FRAMEINTERVALS lists, S_FMT / S_PARM, QUERYCTRL / G_CTRL / S_CTRL (exposure_auto_priority),
 * REQBUFS / QUERYBUF / mmap, QBUF / DQBUF on a non-blocking descriptor, STREAMON / OFF, poll. It is the --fake camera of
 * the app and the bench (no camera needed), the scenes' camera (VHS_FAKE), and the unit tests' fake ioctl backend.
 *
 * Profiles:
 *   FineCam    the UGREEN FineCam CM969, switch position B: MJPG 1920x1080 ... 640x480 at 60 and 30 fps, YUYV 640x480
 *              and 640x360 at 30; position A (`portrait`): the portrait MJPEG sizes at 30 fps only. No exposure control
 *              unless asked (its state on the real camera is board test B29's question)
 *   C270       the Logitech C270: MJPG up to 1280x960 (no 1080p), exposure_auto_priority present and 1; while it is 1
 *              the camera delivers 15 fps (it slows itself down indoors, C14)
 *   YuyvOnly   a camera without MJPEG (YUYV 640x480 / 320x240 at 30)
 *   UsbFhd     the Panasonic FZ-M1's "USB FHD Webcam" (13d3:5224, no serial, USB port 9.3, no audio function): MJPG and YUYV
 *              from 160x120 up to 1920x1080
 *   Usb2       the FZ-M1's "USB2.0 Camera" (5986:0656, no serial, port 9.4, no audio): MJPG 640x480 and smaller at 30,
 *              YUYV up to 1280x720
 *   Back8mp    0.1.2: the FZ-M1's back camera as the owner's tablet shows it: "USB2.0 Camera" (5986:0656, port 9.4) with MJPG
 *              3264x2448 / 2592x1944 / 2048x1536 at 15 fps, 1600x1200 / 1920x1080 / 1280x720 / 640x480 at 30, YUYV 640x480
 *              at 10, and the exposure controls (auto_exposure with Manual Mode and Aperture Priority,
 *              exposure_time_absolute 50..10000 default 166; `exposure` in the options turns them on for any profile). The
 *              picture's brightness follows the exposure (manual: value / `exp_nominal`, one stop = twice as bright; auto:
 *              as at `exp_nominal`), in quarter stops. `autofocus`: focus_automatic_continuous exists, and for
 *              `focus_hunt_frames` frames after every STREAMON the frame sizes jump about (the focus hunting); `refuse_area`:
 *              STREAMON fails with ENOSPC for a frame area above it (the USB bandwidth shared with another camera).
 *   NetCam     0.9.0 (the scenes' network camera, VHS_FAKE=netcam): the MJPEG list a network camera's /info gives (net/cam_api.hpp
 *              info_modes() of net/scene_net.hpp scene_cam_info(): the OV3660 at the cap of 20 fps), QXGA 2048x1536 down to QVGA,
 *              each at its own top rate (HD 17, XGA 20, UXGA 13) and the lower ones; no YUYV
 * Draft 3: exposure cameras also have the gain control (0..128, default 64; multiplier 1 at 64 and `gain_mult` at 128, linear
 * between, G / 64 below), and a manual shutter longer than a frame period slows the frame rate (10000 / value fps), as UVC
 * cameras do; automatic exposure keeps the rate.
 * (0.1.2) Several cameras: FakeCameraBus (below) routes the V4l2Api calls to one FakeCamera per path; `path` and `index`
 * tell them apart. `probe_ok`: a second open of a camera that is open elsewhere answers QUERYCAP / ENUM_FMT / G_CTRL only,
 * as uvcvideo does (the chooser's scan while one streams).
 *
 * Frames: a moving test card (colour bars, a grey ramp, a white box crossing the picture, some noise so JPEG has work to
 * do). YUYV frames are made directly; MJPEG frames are encoded once per mode with TurboJPEG (Huffman tables included, as
 * the FineCam sends them), or taken from a canned .mjpg file looped (`canned_file`); then its frame size is the only MJPEG
 * mode. Without TurboJPEG and without a canned file the MJPEG frames are empty JPEGs (SOI + EOI).
 *
 * Timing: `realtime` delivers a frame every 1/fps s (a frame finding no queued buffer is lost and its sequence number
 * skipped, as the driver does); otherwise a frame is ready whenever a buffer is queued (tests).
 * The mode lists, the format and the mmap buffers are the shared emulation core of uvc_emu.hpp (0.9.0, report 066 V3: the
 * network camera answers the same way).
 * Fault injection: unplug / replug (ENODEV, then ENOENT at open; the finder reports nothing meanwhile), a turn
 * (set_portrait while unplugged), busy (EBUSY at S_FMT), no access (EACCES at open), a sequence gap every n frames, an
 * error-flagged buffer every n frames, EIO at DQBUF, a slow first frame after a replug (restart_delay_ms).
 */
#pragma once

#include "camera.hpp"
#include "jpeg/turbojpeg.hpp"
#include "uvc_emu.hpp"
#include "v4l2_api.hpp"

#include <atomic>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace vhs {

enum class FakeProfile { FineCam, C270, YuyvOnly, UsbFhd, Usb2, Back8mp, NetCam };

/* The exposure_auto_priority control as the fake camera offers it. */
enum class FakeCtrl { Absent, Present, Inactive, ReadOnly };

struct FakeOptions {
    FakeProfile profile = FakeProfile::FineCam;
    bool portrait = false;   /* FineCam switch position A: the portrait MJPEG sizes only, no YUYV */
    std::string canned_file; /* loop these MJPEG frames (its frame size becomes the MJPEG mode) */
    bool realtime = true;    /* frames at the mode's rate; false: a frame per DQBUF while a buffer is queued */
    int frames = 6;          /* synthetic frames per mode (looped) */
    int jpeg_quality = 85;
    int ctrl = -1;           /* FakeCtrl as int; -1: the profile's (FineCam absent, C270 present = 1) */
    int restart_delay_ms = 0;/* the first frame after a replug comes this much later (a camera re-enumerating) */
    int start_delay_ms = 0;  /* the first frame after every STREAMON comes this much later (a board camera's start) */
    std::string hc_driver = "xhci_hcd"; /* the identity's bus */
    std::string path;        /* the node ("" = kPath) */
    int index = 0;           /* 0.1.2: its descriptor number is kFd + index (several cameras) */
    bool probe_ok = false;   /* 0.1.2: see above */
    int orientation = -1;    /* 0.1.2: V4L2_CID_CAMERA_ORIENTATION: 0 front, 1 back, 2 external; -1 not exposed */
    std::string card_name;   /* 0.1.2: QUERYCAP's card ("" = the product) */
    bool exposure = false;   /* 0.1.2: auto_exposure / exposure_time_absolute present (Back8mp: always) */
    int exp_nominal = 1000;  /* 0.1.2: the exposure (100 us) at which the test card is as drawn; what automatic picks */
    bool autofocus = false;  /* 0.1.2: focus_automatic_continuous present */
    int focus_hunt_frames = 0; /* 0.1.2: frames after every STREAMON with jumping sizes (autofocus) */
    int refuse_area = 0;     /* 0.1.2: STREAMON ENOSPC above this frame area (0: never) */
    int refuse_errno = 0;    /* 0.1.2: the errno of that refusal (0: ENOSPC) */
    bool no_gain = false;    /* 0.1.2 draft 3: an exposure camera without the gain control */
    double gain_mult = 2.0;  /* 0.1.2 draft 3: the brightness multiplier of the largest gain (128; linear from 64 = 1x) */
    /* 0.4.0 (P2c): the basic controls. wb: white_balance_automatic + white_balance_temperature (2300..6500 step 100, default 4600,
     * inactive while automatic); zoom: zoom_absolute 100..400 (default 100); power: power_line_frequency, a menu of Disabled,
     * 50 Hz, 60 Hz (default 50 Hz); power_auto adds the menu's Auto. A camera forgets them when it is unplugged and plugged in
     * again (UVC re-enumerates). `ctls` ("exposure,wb,zoom,power") is the scenes' shorthand (VHS_FAKE_CTLS). */
    bool wb = false, zoom = false, power = false, power_auto = false;
    bool wb_no_auto = false; /* a camera with the temperature but no automatic switch */
    int wb_min = 2300, wb_max = 6500; /* the temperature's range the camera reports (a C270 says 0..10000) */
    int wb_auto0 = 1, wb_temp0 = 4600; /* what the camera holds when it is opened the first time (a camera left manual at 9000 K by another program) */
    /* 0.6.0 (P3c): the other controls, listed by QUERYCTRL's enumeration (V4L2_CTRL_FLAG_NEXT_CTRL, which the fake answers for every
     * control it has). Tokens of VHS_FAKE_CTLS (C270-like values):
     *   focus       focus_automatic_continuous (default on; the `autofocus` option) + focus_absolute 0..250 step 5 (default 0,
     *               inactive and refused while the automatic focus is on)
     *   brightness  0..255 (128)      contrast 0..255 (32)      saturation 0..255 (32)      sharpness 0..255 (24)
     *   gain        a listed gain: the exposure option's own (0..128, 64, inactive in automatic exposure), else gain 0..255 (0)
     *   autogain    gain_automatic (default on; the gain above is inactive and refused while it is on; without `exposure`)
     *   backlight   backlight_compensation 0..1 (0)      hue  -180..180 (0)      mirror  horizontal_flip, a switch (off)
     *   effects     color_effects, a menu: None, Black & White, Sepia, Negative (None)
     *   unknown     a driver's own integer 0x00981901 named "  LED1   Frequency " (0..255, 0): the page shows "LED1 Frequency"
     *   junk        what the page must not show: a button (pan_reset), read-only, disabled, write-only (zoom_relative), a string,
     *               an integer without a range, a menu of one entry
     *   many        30 driver integers "Extra 1" .. "Extra 30" (the cap of kMaxControlRows)
     *   cjk         a driver's own menu 0x00981907 named in Japanese, "画像モード", entries 標準, 鮮やか, 夜景モード (鮮やか)
     *   longnames   the long known names: white_balance_preset, a menu Auto, Daylight, Incandescent, Fluorescent (Daylight), and
     *               wide_dynamic_range, a switch (off), and a driver's own menu 0x00981908 with a long name, "Low Light Compensation
     *               Mode", entries Off, Automatic, Always on (Automatic): the name is cut with dots where it does not fit
     *   extras      board I's set: focus,brightness,contrast,saturation,sharpness,gain,backlight
     * Without `gain` the exposure option's gain is not listed (the 0.4.0 scenes keep their four rows); it still answers when asked by
     * id, as before. A re-enumeration (replug, forget_controls) puts them back to their defaults. */
    bool focus = false, brightness = false, contrast = false, saturation = false, sharpness = false, gain_listed = false, autogain = false,
         backlight = false, hue = false, mirror = false, effects = false, unknown = false, junk = false, cjk = false, longnames = false;
    int many = 0;
};

/* "exposure,wb,zoom,power,power_auto,wb_no_auto,none" and (0.6.0) the tokens above: sets the control options; false on an unknown word. */
bool parse_fake_ctls(const std::string &list, FakeOptions &o);

class FakeCamera final : public V4l2Api {
public:
    static constexpr const char *kPath = "fake:camera";
    static constexpr int kFd = 4242;       /* the descriptor of index 0 */
    static constexpr int kProbeFd = 1000;  /* added for a probe open */

    explicit FakeCamera(FakeOptions options = FakeOptions());
    ~FakeCamera() override;

    int open(const char *path) override;
    int close(int fd) override;
    int ioctl(int fd, unsigned long req, void *arg) override;
    void *map(std::size_t len, int fd, off_t offset) override;
    int unmap(void *addr, std::size_t len) override;
    int poll_in(int fd, int timeout_ms) override;

    /* fault injection (any thread) */
    void unplug();
    void replug();
    void set_portrait(bool on);        /* the switch: takes effect at the next open (call it while unplugged) */
    void set_busy(bool on);
    void set_no_access(bool on);
    void set_stalled(bool on);         /* 0.9.0 (066 V8): no frame while on, and no error (a network camera's held link) */
    void skip_sequence_every(int n);   /* 0: never */
    void error_flag_every(int n);      /* 0: never */
    void eio_every_dqbuf(bool on);     /* every DQBUF fails with EIO */
    void set_identity(const CamIdentity &id);
    void set_ctrl_value(int v);        /* what the camera holds now (a test sets it back to 1, as another app would) */

    /* facts (any thread) */
    std::vector<CamMode> modes() const;
    int open_count() const { return opens_.load(); }
    int streamon_count() const { return streamons_.load(); }
    bool is_open() const;
    bool plugged() const;
    bool can_make_mjpeg() const { return mjpeg_ok_; }
    std::string canned_error() const { return canned_error_; }
    CamIdentity identity() const;
    std::string card() const;
    std::string path() const { return path_; }
    int options_index() const { return opt_.index; }
    int orientation() const { return opt_.orientation; }
    int ctrl_value() const;            /* exposure_auto_priority now */
    /* 0.1.2: the exposure controls as the camera holds them */
    int exp_auto() const;              /* auto_exposure: 1 manual, 3 aperture priority */
    int exp_abs() const;               /* exposure_time_absolute (stale in auto, as on UVC) */
    int exp_writes() const { return exp_writes_.load(); }
    double exp_gain() const;           /* the picture's brightness factor now */
    int focus_auto() const;
    int gain() const;                  /* 0.1.2 draft 3: the gain control (default 64) */
    std::vector<int> exp_abs_history() const; /* every exposure_time_absolute written, in order */
    std::vector<int> gain_history() const;    /* every gain written, in order */
    void set_refuse_area(int area);
    int ctrl_sets() const { return ctrl_sets_.load(); }
    /* 0.4.0 (P2c): the basic controls as the camera holds them, and every write in order (cid, value) */
    int wb_auto() const;
    int wb_temp() const;
    int zoom_value() const;
    int power_value() const;
    std::vector<std::pair<std::uint32_t, int>> ctl_history() const;
    void forget_controls();            /* back to the camera's own defaults (what a re-enumeration does) */
    int extra_value(std::uint32_t cid) const; /* 0.6.0: one of the other controls now (focus_automatic_continuous and the
                                                * exposure option's gain included); -1 when the camera does not have it */
    int fps_now() const;               /* the pace frames come at (15 for a C270 left at priority 1) */

private:
    void build_modes();
    const std::vector<std::vector<std::uint8_t>> &frames_for(std::uint32_t fourcc, int w, int h, int gain_q);
    void advance(std::int64_t now);
    void produce(std::int64_t now);
    int pace_fps() const;
    int fail(int err) const;

    mutable std::mutex m_;
    FakeOptions opt_;
    std::unique_ptr<JpegEncoder> enc_; /* used under m_ */
    std::vector<CamMode> modes_;
    std::vector<std::vector<std::uint8_t>> canned_;
    std::string canned_error_;
    bool mjpeg_ok_ = false;
    std::map<std::uint64_t, std::vector<std::vector<std::uint8_t>>> cache_;
    CamIdentity id_;
    std::string path_;
    bool probe_open_ = false;
    FakeCtrl ctrl_ = FakeCtrl::Absent;
    int ctrl_value_ = 1;
    bool exposure_ = false, autofocus_ = false;
    int exp_auto_ = 3, exp_abs_ = 166, focus_auto_ = 1;
    int hunt_left_ = 0;
    int gain_q_ = 0;                  /* the gain in quarter stops (0 = as drawn) */
    std::atomic<int> exp_writes_{0};
    int gain_q_now() const;
    int gain_ = 64;
    std::vector<int> abs_hist_, gain_hist_;
    int wb_auto_ = 1, wb_temp_ = 4600, zoom_ = 100, power_ = 1; /* 0.4.0 */
    std::vector<std::pair<std::uint32_t, int>> ctl_hist_;
    /* 0.6.0: the other controls */
    struct XCtl {
        std::uint32_t type = 1;      /* V4L2_CTRL_TYPE_* */
        std::string name;
        int min = 0, max = 0, step = 1, def = 0;
        std::uint32_t flags = 0;     /* V4L2_CTRL_FLAG_* */
        std::uint32_t auto_id = 0;   /* inactive and refused while this switch is on */
        std::vector<std::string> menu;
    };
    std::map<std::uint32_t, XCtl> xctl_;
    std::map<std::uint32_t, int> xval_;
    void build_extras();
    void reset_extras();               /* under m_ */
    std::vector<std::uint32_t> listed_ids() const; /* under m_: every control id it has, ascending */
    bool x_inactive(const XCtl &x) const;

    int fd_ = -1;
    bool unplugged_ = false, busy_ = false, no_access_ = false, eio_ = false, stalled_ = false;
    bool replugged_ = false; /* the next STREAMON is the first after a replug */
    int skip_every_ = 0, error_every_ = 0;
    UvcEmu emu_; /* report 066 V3: the lists, the format, the buffers (shared with the network camera) */
    std::uint32_t seq_ = 0;
    std::uint64_t produced_ = 0;
    std::int64_t next_due_us_ = 0;
    std::atomic<int> opens_{0}, streamons_{0}, ctrl_sets_{0};
};

/* The fake camera's test card (BGRX, w x h): frame k of n. */
void fake_test_card(int w, int h, int k, int n, std::vector<std::uint8_t> &bgrx);

/* Several fake cameras behind one V4l2Api (0.1.2, the scenes' and tests' two-camera setups): open() by path, every other
 * call by descriptor (kFd + the camera's index, +kProbeFd for a probe open). */
class FakeCameraBus final : public V4l2Api {
public:
    explicit FakeCameraBus(std::vector<FakeCamera *> cams) : cams_(std::move(cams)) {}
    int open(const char *path) override;
    int close(int fd) override;
    int ioctl(int fd, unsigned long req, void *arg) override;
    void *map(std::size_t len, int fd, off_t offset) override;
    int unmap(void *addr, std::size_t len) override;
    int poll_in(int fd, int timeout_ms) override;
    const std::vector<FakeCamera *> &cameras() const { return cams_; }

private:
    FakeCamera *of(int fd) const;
    std::vector<FakeCamera *> cams_;
};

/* The finder over several fake cameras: the remembered key (prefer), else the first plugged; list() = the plugged ones
 * as the chooser shows them (through camera_entries). */
std::unique_ptr<CameraFinder> make_fake_bus_finder(std::vector<FakeCamera *> cams);

/* The finder of the fake camera: FakeCamera::kPath with its identity while it is plugged in. */
std::unique_ptr<CameraFinder> make_fake_finder(FakeCamera &cam);

/* "finecam", "portrait", "c270", "yuyv", "usbfhd", "usb2", "back8mp", "netcam" (VHS_FAKE values; "1" = finecam) -> options; false
 * when unknown. */
bool parse_fake_profile(const std::string &s, FakeOptions &out);

} // namespace vhs

/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the app model (brief 3.1 / 3.2). It owns every thread (the live-view pipeline: capture, decode, sampler; the
 * scenes worker), the settings, the board facts and the toast line; the UI holds one Controller and talks to it on the
 * LVGL thread: commands in, a snapshot out (polled every 250 ms) and the pictures (taken at the display refresh).
 * LVGL-free.
 *
 * M1 (live view): camera discovery and identity (camera_id remembered), the mode per board (select.hpp, settings and the
 * SoC class), the states of section 5 with their notices ("Camera unplugged." at a loss; "Camera busy..." and "No access
 * ..." standing while they last; "Power too weak for the camera." at most once a minute while the camera is open), the
 * Photo / Video mode of the Capture page, and the fake camera's script for the scenes.
 *
 * M2 (photo, brief section 7, 4.1 rule 3, 6.7): the shutter takes the next good frame (Instant) or switches the stream
 * to the Photo size and back (Light: hold, 15 frames, one kept, release); the self-timer counts down first (in Light the
 * switch happens at its start, so zero acts at once) and can be cancelled; the frame goes to the scenes worker, which
 * writes photo_<NNN>_<when>.jpg (EXIF, Annex K tables when missing, atomic); one flash marks the photo. A camera without
 * MJPEG refuses photos. The photo review (minimal, brief 9.5) lists the folder's photos newest first, decodes one at a
 * time on the worker, and deletes one after the UI has asked.
 *
 * M3 (recording, brief section 6, 5.4, 13): R, Space in Video mode or the red shutter start a scene (after the
 * self-timer when one is set; the Video size streams from its start, so zero acts at once): the stream switches to the
 * Video size when the preview runs another (hold), the camera microphone is matched by USB ancestry and opened hw: only
 * (busy or none: video only, with a toast), the capture thread's tap feeds the recorder (record/recorder.hpp), the
 * audio thread feeds it and the Sound-on lamp. Every stop finishes the file: R, Space or the red button (nothing
 * asked), the camera lost ("Camera unplugged."; "Camera turned: recording stopped" when it comes back turned), the
 * disk guard (the red toast), stop() (hide, close, the review, the destructor: SIGTERM ends the loop cleanly and the
 * app's teardown lands here) and Esc at the root (finish, then quit: the UI). "Photo now" takes the recording's
 * current frame. A camera without MJPEG and a system without FFmpeg refuse to record (toasts).
 *
 * M4 (scenes, brief 9.1, 9.2, 6.3): at start the scenes worker repairs every open journal (FFmpeg is loaded only when
 * one is open) and counts the files (the Scenes button). The Scenes page lists the folder on the worker (the metadata
 * cache, libavformat headers for the rest, then one thumbnail at a time; rows fill in as results arrive), filters All /
 * Movies / Photos, and runs the sheet's actions there: rename (the prefix only), lock, delete (refused on a locked file;
 * the thumbnails, the cache entry, the journal part and the lock entry go too). Play on a photo opens the review at that
 * photo. The REC start (M4 items 1-2): rec_starting until the first frame is written (the dot blinks in the UI), a stop
 * before it removes the empty file, and one [vhs] rec-start: line times the start.
 */
#pragma once

#include "app/copy_flow.hpp"
#include "app/edit_flow.hpp"
#include "app/notice_queue.hpp"
#include "audio/alsa/alsa_api.hpp"
#include "audio/bt_capture.hpp"
#include "audio/dsp/meter.hpp"
#include "audio/dsp/processing_sink.hpp"
#include "audio/level.hpp"
#include "audio/mic_level.hpp"
#include "audio/net_capture.hpp"
#include "audio/sound_input.hpp"
#include "camera/camera_store.hpp"
#include "camera/capture.hpp"
#include "camera/controls_model.hpp"
#include "camera/fake_camera.hpp"
#include "live/pipeline.hpp"
#include "launcher/launcher_link.hpp"
#include "play/pulse/pulse_api.hpp"
#include "movie/movie.hpp"
#include "play/audio_player.hpp"
#include "modes/formats.hpp"
#include "convert/service.hpp"
#include "convert/targets.hpp"
#include "modes/select.hpp"
#include "modes/soc.hpp"
#include "app/net_view.hpp"
#include "net/net_cams.hpp"
#include "net/scene_net.hpp"
#include "net/v4l2_router.hpp"
#include "power/undervolt.hpp"
#include "record/behind_watch.hpp"
#include "record/recorder.hpp"
#include "scenes/index.hpp"
#include "scenes/photos.hpp"
#include "scenes/worker.hpp"
#include "screen/screen_off.hpp"
#include "settings/settings.hpp"
#include "timelapse/series.hpp"
#include "timelapse/timelapse.hpp"
#include "timer/self_timer.hpp"

#include <atomic>
#include <future>
#include <map>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace vhs {

/* 0.6.0 (P3b): Time-lapse is the third mode (Tab cycles Photo, Video, Time-lapse; owner, 2026-12-13) */
enum class CaptureMode { Photo, Video, Timelapse };

struct ControllerConfig {
    bool fake = false;
    FakeOptions fake_opt;
    std::vector<FakeOptions> fake_more; /* 0.1.2: more fake cameras behind the first (VHS_FAKE_CAMERAS) */
    std::string fake_script;       /* "unplug@1500,turn@1600,replug@2500,busy@..,free@..,noaccess@..,access@.." (ms
                                      after start): the scenes' events */
    std::string device;            /* --device PATH; "" = discovery */
    std::string dev_root = "/dev";
    std::string sys_root;          /* "" = the real /sys and /proc */
    std::string settings_path;     /* "" = settings_path() */
    std::string settings_overrides;/* the fake camera's "photo_mode=light,self_timer_s=3" (VHS_SET, scenes) */
    std::string folder;            /* "" = Settings > Folder (expanded); the fake camera: a folder of its own */
    bool persist = true;           /* write settings (camera_id); off with the fake camera */
    int clock_synced = -1;         /* -1: systemd-timesyncd's marker; 0 / 1 forced (VHS_CLOCK_SYNCED, tests) */
    bool utc = false;              /* names and EXIF times in UTC (tests) */
    PixFmt fmt = PixFmt::RGB565;
    int box_w = 352, box_h = 198;
    bool fastdct = true;
    int ui_tid = 0;
    int log_every = 10;            /* the stats line every n seconds (VHS_STATS=1: 1) */
    ModeReq mode;                  /* --mode; invalid = the selection's preview */
    int denom = 0;                 /* --scale; 0 = the fit rule */
    bool force_undervolt = false;  /* VHS_FAKE_UNDERVOLT: the scenes' power notice */
    std::string soc_override;      /* VHS_SOC: "bcm2712" ... "other", or a board class ("zero2", "pi3", "pi4", "pi5"); "" = detected */
    int fake_behind_ms = -1;       /* VHS_FAKE_BEHIND (the fake camera only): the question opens this long after REC (scenes) */
    bool fake_hw_h264 = false;     /* VHS_FAKE_HW=1: the fake camera's board has the hardware H.264 encoder (the real one is looked for by its node) */
    std::string fake_mic;          /* VHS_FAKE_MIC: the fake microphone (fake_alsa.hpp); "" = tone */
    long fake_free_mb = -1;        /* VHS_FAKE_FREE_MB: the free space the fake camera's recorder sees */
    std::string demo_scenes;       /* VHS_DEMO_SCENES (the fake camera only): scenes/demo.hpp */
    std::shared_ptr<AlsaApi> alsa; /* tests: the sound system (null: the real one, or the fake with the fake camera) */
    const AvLibs *av = nullptr;    /* tests: FFmpeg (null: real_av_libs() at the first REC) */
    /* tests: the playback's sound (null: AudioPlayer on Settings > Playback output) */
    std::function<std::unique_ptr<AudioPlayer>(const std::string &output)> audio_factory;
    /* 0.3.0: the launcher's status files (tests; null: the real ones, or in the scenes VHS_FAKE_SYSVOL's stand-in) */
    std::function<std::unique_ptr<FactsIo>()> facts_io;
    std::string fake_camctl;       /* VHS_FAKE_CAMCTL (the fake camera only): the saved controls of the camera ("wb_auto=0,wb_k=3200,zoom=150") */
    std::shared_ptr<PulseApi> pulse; /* tests: the sound server for the Bluetooth microphones (null: the real one, or the fake with fake_bt) */
    std::string fake_bt;           /* VHS_FAKE_BT (the fake camera only): "Evolve 80,Beats Fit Pro:off": headsets of a fake sound server; ":off" = paired, not connected */
    std::string fake_sysvol;       /* VHS_FAKE_SYSVOL (the fake camera only): "70@3000,40@6000": the launcher's volume is 70 after 3 s of playback ... */
    /* 0.5.0 (P3a): VHS_FAKE_CONVERT (the fake camera only): the convert queue's fakes, "key=value" items: total=1000 (frames), hold=420 (the engine
     * stalls there: 42 %), sleep=2 (ms of work per frame), fail=<frame> (the encoder stops), full=<frame> (the disk is full), size=150000000 (the
     * finished result's bytes), temp=79 (C), power=battery|mains (battery=1 gives the board one: charging, discharging),
     * disk=1200000000 (free bytes), caps=none|x265|av1|x265+av1 (the encoders FFmpeg "has"), dur=600 (seconds: every movie is that long for the
     * queue), src=1920x1080 (and that size), open_delay=3000 (ms the encoder takes to open: a job
     * is "VHS was closed" meanwhile), seed=Hike:closed:45:1280x720|Sunset:wait|Clip:failed (jobs at start: name:state[:minutes[:WxH]],
     * state run, wait, closed, failed, paused) */
    std::string fake_convert;
    int fake_tl_speed = 1;         /* 0.6.0: VHS_FAKE_TIMELAPSE_SPEED (the fake camera only): the time-lapse's clock runs this many times faster
                                      (intervals, durations and the "Next shot" count; the camera's wake stays 1.5 s of real time) */
    /* 0.7.0: Screen off during the run (core/screen/screen_off.hpp, controller_screen.cpp). screen_call: the `screen off|on` request (0 done,
     * 1 refused, -1 no service), called on the screen worker; tests give a recording fake; null: launcher.sock, or with the fake camera
     * VHS_FAKE_SCREEN's stand-in. fake_screen (VHS_FAKE_SCREEN, the fake camera only): "ok" (the board offers `screen`, the launcher
     * answers ok), "refused" (offered, it answers err), "none" or "" (not offered: the harness has no launcher). screen_idle_ms: the
     * time without input before the screen goes off (tests: shorter) */
    std::function<int(bool on)> screen_call;
    std::string fake_screen;
    std::int64_t screen_idle_ms = kScreenIdleMs;
    /* 0.8.0 (Edit and Merge, controller_edit.cpp): tests' seams of the save. edit_write_fault: asked before each packet a cut or a
     * merge writes, with the piece (Merge: the part, 0-based) and its bytes so far; a negative errno stands for that write's error.
     * edit_kbps: the save writes at most this many kB a second (the scenes' VHS_FAKE_EDIT_KBPS with the fake camera; 0 = full speed) */
    std::function<int(int index, std::uint64_t bytes)> edit_write_fault;
    long edit_kbps = 0;
    /* 0.9.0 (066 V4/V7): the network cameras' searches and checks (tests: a fake mDNS, shorter periods). With the fake
     * camera and no browse given, mDNS finds nothing (no packet leaves); network-cameras.json is read only when a settings
     * file is named, as cameras.json */
    net::NetCamsOptions net_opt;
    /* 0.9.0 (066 V6, N6): while a scene records from a network camera, a lost stream is held this long (the scene goes on,
     * "Waiting for <name>"), then the scene ends and is saved; 3 s otherwise (NetCamConfig::hold_ms). Tests: shorter */
    int net_rec_hold_ms = 10000;
    /* 0.9.0 (066 V8): the headless scenes' network cameras (the fake camera only; net/scene_net.hpp): VHS_FAKE_NET (the saved
     * ones), VHS_FAKE_MDNS (found), VHS_FAKE_PAIR (how a pairing goes), VHS_FAKE_NETCAM (the one the fake camera plays). The
     * fake script's steps nethold, netback, netaway, netrestart, netstop, nettoken, netrefused and netweak play its link. */
    std::string fake_net, fake_mdns, fake_pair, fake_netcam;
};

struct Snapshot {
    CamState state = CamState::Searching;
    ModeReq mode;              /* streaming now (invalid otherwise) */
    std::string camera;        /* "UGREEN FineCam 1080P CM969" (the USB product, else the card name) */
    std::string camera_key;    /* 0.1.2: its stable id (identity.hpp stable_key()) */
    std::string camera_label;  /* 0.1.2: the chooser's distinct label of it ("USB FHD Webcam (USB 9.3)"), "" when not listed */
    int cameras = 0;           /* 0.1.2: usable cameras now (the live view's camera chip shows from two; 0.9.0: or for a lone network camera) */
    bool yuyv = false;         /* the stream is YUYV (a camera without MJPEG) */
    std::string detail;        /* Failed: why (the NoCamera page shows it) */
    bool replug_hint = false;  /* NotBack on a dwc_otg / dwc2 bus (C12) */
    Notice notice;             /* the toast to show ("" = none) */
    CaptureMode capture_mode = CaptureMode::Photo;
    std::uint64_t gen = 0;     /* the capture session */
    int countdown = 0;         /* the self-timer's number (0: no countdown) */
    int timer_total = 0;       /* the self-timer's setting while it counts */
    std::uint64_t flash = 0;   /* +1 at every photo taken (the UI flashes once) */
    bool photo_busy = false;   /* a photo is being taken or saved */
    int photos_saved = 0;      /* in this run */
    std::string last_photo;    /* its file name */
    bool countdown_video = false; /* the countdown starts a video */
    /* 0.1.2: the Exposure row (Photo mode): shown when the camera in use can do manual exposure (exposure_time_absolute and
     * auto_exposure Manual) */
    bool exposure_ok = false;
    int exposure_stop = 0;     /* -2..+2, 0 = Auto */
    bool exposure_seeking = false; /* the feedback loop is still finding the shutter */
    /* recording (canvas Recording-480x320) */
    bool recording = false;    /* REC pressed and not finished (the red shutter, "Photo now") */
    bool rec_started = false;  /* the first frame is written (the REC timer runs) */
    bool rec_starting = false; /* REC pressed, no frame written yet: the dot blinks (app/rec_indicator.hpp) */
    std::int64_t rec_since_ms = 0; /* the REC press (or the self-timer's zero): the blink's phase */
    std::int64_t rec_ms = 0;   /* the REC timer */
    std::uint64_t rec_bytes = 0;
    std::int64_t rec_left_s = -1; /* the time left at the rate written (-1: not known yet) */
    bool rec_audio = false;    /* with sound (the lamp is drawn) */
    bool rec_sound_other = false; /* 0.1.2: the sound is a sound card that is not the camera's own microphone */
    bool lamp = false;         /* Sound on */
    ModeReq rec_mode;          /* the recorded mode */
    /* P2d (0.4.0) */
    bool rec_muted = false;    /* the microphone is muted: the tag "Mic muted" in place of the lamp, the meter dark */
    bool rec_meter = false;    /* a meter runs (sound is recorded) */
    MeterSnapshot meter;       /* the recorded sound's levels (what goes into the file: after gain, low cut, limiter and mute) */
    std::string rec_sound_name; /* the input's name ("USB Audio Device") */
    /* P2a (0.2.0) */
    std::string rec_format;    /* the chip beside the timer: "H.264 720p", "MJPEG 1080p" */
    bool rec_h264 = false;     /* this scene goes through an encoder */
    bool rec_behind = false;   /* the "Recording is falling behind" question is open (behind_cancel / behind_switch answer it) */
    bool rec_photo_ok = true;  /* "Photo now" can take the recording's frame (a YUYV scene has no JPEG to keep) */
    /* 0.9.0 (066 V6, owner ruling D5): a scene from a network camera. While its stream is lost (held, up to rec_net_hold_s) the
     * scene goes on: the REC tag reads "Waiting for <rec_net_name>" (amber), the gap is filled with silence; back: the toast
     * kNoticeIdNetBack; past the hold, or a camera restart: the scene ends and is saved (kNoticeIdNetAway, kNoticeIdNetRestart,
     * notice_queue.hpp) */
    bool rec_net = false;            /* the scene records from a network camera */
    bool rec_net_away = false;       /* its stream is lost and held now */
    std::int64_t rec_net_away_ms = 0; /* for this long */
    int rec_net_hold_s = 10;         /* the hold */
    std::string rec_net_name;        /* the camera's name ("Garden cam") */
    /* 0.9.0 (066 V8): the camera in use, or the one being opened, is a network camera: its name, its Wi-Fi bars (0-4, 0 on its
     * own network or unknown) and the capture page's state for it (net_view.hpp) */
    bool net = false;
    std::string net_name;
    std::string net_key;
    int net_bars = 0;
    bool net_ap = false;             /* 0.9.1: it is on its own network (the camera network): the chip shows no bars */
    NetCapState net_state = NetCapState::None;
    int scenes_recorded = 0;   /* in this run */
    std::string last_scene;    /* its first part's name */
    int scene_count = -1;      /* the folder's movies and photos (the Scenes button; -1: not counted yet) */
    /* 0.6.0 (P3b): the time-lapse (boards A, D, E, F) */
    bool tl_running = false;   /* a run is on: the red shutter, "Shot now", Scenes and Settings dimmed */
    bool tl_asleep = false;    /* the camera sleeps until the next shot (board E) */
    bool tl_saving = false;    /* the movie is being made */
    int tl_frames = 0;         /* pictures saved in this run */
    std::int64_t tl_run_ms = 0;  /* the run's clock (the TIME-LAPSE tag) */
    std::int64_t tl_next_ms = 0; /* to the next scheduled shot */
    std::uint64_t tl_bytes = 0;  /* the run's pictures */
    int tl_interval_s = 5;     /* the run's, else Settings' */
    std::string tl_stop = "hand";
    std::uint64_t tl_free = UINT64_MAX; /* the folder's free space (UINT64_MAX: unknown) */
    std::uint64_t tl_floor = 0;         /* the disk floor (min_free_mb) */
    std::uint64_t tl_frame_bytes = 0;   /* about a frame: the last run's rate, else 160 KB at 1280x960, scaled by the pixels */
    std::uint64_t tl_saved_seq = 0;     /* +1 at every movie made at the end of a run (the dialog of board F) */
    int tl_saved_frames = 0;
    std::uint64_t tl_saved_bytes = 0;
    std::string tl_saved_file;
    /* 0.7.0: Screen off during the run */
    bool screen_cover = false;         /* the black cover is up (the screen off, going off or waking, or the waking finger still down) */
    bool screen_armed = false;         /* the run will switch the screen off: the running note counts down */
    std::int64_t screen_off_in_ms = 0; /* ... in this long */
};

/* The camera chip of this snapshot (net_view.hpp camera_chip(): two or more cameras, or a lone network camera in use). */
inline bool snapshot_net_in_use(const Snapshot &s) { return s.net && !s.net_key.empty() && s.net_key == s.camera_key; }
inline CamChip snapshot_camera_chip(const Snapshot &s) { return camera_chip(s.cameras, snapshot_net_in_use(s)); }

/* The Microphone page (P2d, canvas boards 5a and 5b). */
struct MicView {
    bool open = false;         /* the microphone is open for the meter */
    bool no_sound = false;     /* the chosen input is No sound */
    std::string input;         /* the chosen input's name */
    bool bt = false;           /* a Bluetooth headset: Input level is not applicable */
    bool network = false;      /* 0.9.0 (066 V5): a network camera's microphone (no Input level either) */
    bool waiting = false;      /* ... its sound connection is not up (yet): the camera is connecting, or busy */
    bool level_ok = false;     /* the card has a capture level control */
    int level = 0;             /* percent */
    int gain_db = 0;
    bool mute = false, low_cut = false, limiter = false;
    MeterSnapshot meter;
    bool problem = false;      /* the input could not be opened (a toast says why) */
};

/* The Playback page (canvas PlaybackWindowed-480x320; brief 10). */
struct PlaybackView {
    bool open = false;
    std::string name, title;     /* the file, and its stem (the page's name line) */
    bool playing = false, ended = false;
    std::int64_t pos_ms = 0, duration_ms = -1;
    std::string codec;
    bool has_audio = false;
    int volume = -1;             /* percent; -1 unknown (no output) */
    std::string output;          /* the output's label */
    std::string volume_note;     /* G6: "was off": VHS raised a silent output at its first use */
    std::string error;
    /* 0.3.0 (full screen): the launcher's own level from status.state (-1 unknown) and its mute; the sequence goes up at every
     * change seen while a movie is open (a volume key the launcher acted on): the overlay shows then and reads this level 2 s */
    int sys_volume = -1;
    bool sys_mute = false;
    std::uint64_t sys_volume_seq = 0;
};

enum class SceneFilter { All, Movies, Photos };

/* One row of the Scenes page (brief 9.1). */
struct SceneRow {
    SceneEntry e;
    std::string label, meta, date;   /* the class's form (portrait: short label, the day in the meta, no date) */
    std::shared_ptr<Picture> thumb;  /* null until made (or none for that file) */
    /* 0.5.0 (P3a): a scene in the convert queue shows its state in place of its meta, with a thin bar under it */
    bool converting = false;         /* a job of the queue has this scene as its source */
    std::string conv;                /* "Converting 42 %", "Waiting to convert", "Paused 42 %", "Convert failed" */
    int conv_permille = 0;
    bool conv_running = false, conv_held = false, conv_failed = false;
    /* the pinned first row "Convert queue" (shown while a job exists; no thumbnail, no options): meta holds "2 jobs" */
    bool queue = false;
};

struct ScenesView {
    bool open = false;
    bool loading = false;            /* the first listing is on its way */
    SceneFilter filter = SceneFilter::All;
    int movies = 0, photos = 0;      /* the whole folder */
    std::vector<SceneRow> rows;      /* the filter's, newest first (the pinned queue row first while a job exists) */
    std::uint64_t gen = 0;           /* +1 at every change (rows, a thumbnail) */
    /* 0.8.0: the row to select (an edit's first result, a merge's new scene); select_seq +1 at every new one: the page selects it once */
    std::string select;
    std::uint64_t select_seq = 0;
};

/* The Queue page (0.5.0, P3a): one row per job in the order they run. */
struct ConvertRow {
    std::uint32_t id = 0;
    std::string name;            /* the scene's row name ("Trip") */
    std::string head, tail;      /* "Converting 42 %" + " - about 9 min left"; "Paused" + " - too warm (79 C). Goes on under 65 C." */
    std::string target;          /* "H.264 720p" */
    int permille = 0;
    bool running = false, held = false, failed = false, user_paused = false;
    bool started = false;        /* the job has an encoder open (a running job, paused or not): cancelling it asks first */
    bool fast = false;
    std::string source;          /* the scene's file name (the row's thumbnail) */
};
struct ConvertView {
    std::vector<ConvertRow> rows;
    bool any_active = false;     /* the page's first row reads "Pause all", else "Resume all" */
    std::string speed_note;      /* "Fast: off" (the footer's right text; empty on the Pi 4B) */
    std::uint64_t gen = 0;
};

/* The photo review's state (brief 9.5). */
struct ReviewView {
    bool open = false;
    bool loading = false;      /* the list or a picture is on its way */
    int index = 0, count = 0;  /* "1 of 14": index + 1 of count */
    std::string name;          /* the file name */
    std::string meta;          /* "1920x1080, 98 KB, Nov 14 2026 18:47" */
    std::uint64_t picture_gen = 0; /* +1 for every new picture */
};

class Controller {
public:
    explicit Controller(ControllerConfig cfg);
    ~Controller();
    Controller(const Controller &) = delete;
    Controller &operator=(const Controller &) = delete;

    /* The camera opens (start) and is released (stop): the Capture page shown / left, the app shown / hidden. */
    void start();
    void stop();
    bool running() const;

    void set_box(int w, int h);

    /* LVGL thread, every 250 ms (and on demand): advances the notices, the photo, the worker's completions and the
     * fake script; returns the snapshot. */
    Snapshot step(std::int64_t now_ms);

    /* Photo, Video, Time-lapse, Photo ... (refused during a countdown, a recording, a time-lapse run or its saving). 0.7.0: the new
     * mode is stored in settings.json (`capture_mode`) unless `save` is false (a caller that steps through several modes saves once
     * with save_capture_mode()). */
    void toggle_capture_mode(bool save = true);
    void save_capture_mode();
    CaptureMode capture_mode() const { return capture_mode_; }
    void dismiss_notice(std::int64_t now_ms);
    /* A toast from outside (the scenes' VHS_DEMO_NOTICE, later the recorder). */
    void push_notice(const Notice &n);

    /* 0.1.2: the Exposure row. exposure_set(stop): Auto (0) or -2, -1, +1, +2 stops around what the camera's automatic exposure
     * picks (camera/exposure.hpp); exposure_step(+-1) moves one stop (not past the ends). Per camera and per run: another
     * camera opening brings Auto back; photo size changes, Photo / Video and reopens keep it. Refused while recording or
     * counting down, and on a camera that cannot do it. */
    void exposure_set(int stop, bool persist = true); /* persist false: the restore at open (nothing is written to cameras.json) */
    void exposure_step(int delta);
    int exposure_stop() const { return exp_meter_.stop(); }

    /* The shutter (the button, Space in Photo mode): a photo now, or the self-timer's countdown first. */
    void shutter(std::int64_t now_ms);
    /* A tap on the picture, Cancel, Esc or Stop during the countdown: nothing is taken. False when none ran. */
    bool cancel_countdown();
    bool counting_down() const { return timer_.active(); }

    /* The photo review: open (lists the folder), move, delete the shown photo (after the UI asked), close. */
    void review_open(int box_w, int box_h, const std::string &start = std::string());
    void review_move(int delta);
    void review_delete();
    void review_close();
    ReviewView review() const;
    /* The review's picture (LVGL thread; valid until the next step()). */
    const Picture *review_picture() const { return review_pic_.get(); }

    /* R, Space in Video mode, the red shutter: start (after the self-timer when one is set) or stop a scene. */
    void record(std::int64_t now_ms);
    bool recording() const { return rec_ != nullptr; }
    /* "Photo now" during a recording: the recording's current frame. */
    void photo_now(std::int64_t now_ms);
    /* 0.6.0 (P3b, controller_timelapse.cpp): the time-lapse. The shutter (Space) starts a run in Time-lapse mode and stops it; R stops it
     * too (it asks nothing). A start is refused (a toast says why) without MJPEG, FFmpeg or room for the chosen stop. A run ends by hand,
     * at its stop, when the camera is unplugged, when the disk is nearly full, and at stop() (hidden, closed): the movie is made from the
     * pictures on the scenes worker (after a close: before the worker is joined). shot_now(): an extra picture (it counts as a frame). */
    void timelapse_start(std::int64_t now_ms);
    void timelapse_stop();
    void timelapse_shot_now(std::int64_t now_ms);
    bool timelapse_running() const { return tl_ != nullptr; }
    bool timelapse_busy() const { return tl_ != nullptr || tl_saving_; } /* a run, or its movie being made */
    std::uint64_t timelapse_frame_bytes() const { return tl_frame_bytes(); } /* about a frame (the set-up page's note) */
    /* 0.7.0 (controller_screen.cpp): Screen off during the run. screen_offered(): board.state's requests lists `screen` (the set-up row
     * shows). The UI says before each step() whether the Capture page is in front with no dialog (screen_front), and passes every touch
     * and key: screen_touch() and screen_key() (true: the key is swallowed: it only woke the screen). step() switches the screen off and
     * on (on the screen worker) and says whether the black cover is up (Snapshot::screen_cover; screen_covered() between steps). The run's
     * end, stop() (hidden, closed) and the destructor bring the light back at once. */
    bool screen_offered();
    void screen_front(bool front) { screen_front_ = front; }
    void screen_touch(bool press, std::int64_t now_ms);
    bool screen_key(std::uint32_t evdev, int state, std::int64_t now_ms);
    bool screen_covered() const { return screen_.covered(); }
    /* the screen worker's answers between steps (the UI's frame timer while the cover is up: it goes as soon as `on` is confirmed);
     * true when the cover changed */
    bool screen_poll();
    const ScreenOff &screen_model() const { return screen_; }
    int screen_calls() const { return screen_worker_ ? screen_worker_->calls() : 0; } /* tests */
    bool screen_idle() const { return !screen_worker_ || screen_worker_->idle(); }    /* tests: no request on its way */
    /* Stops a recording and waits until its file is finished (Esc at the root, hide, close, the destructor). */
    void finish_recording(RecStop why = RecStop::Released);
    /* The scene's status (tests). */
    RecorderStatus last_recording() const { return last_rec_; }

    /* P2a (0.2.0): the recording format. format_rows(): the Format page's rows for this board and camera (the format in force
     * marked "current"); format_in_force(): what a recording would use now; set_format(id): a selectable row's id, saved
     * (false for a row that is not offered or is Too slow); the hint row of a user of 0.1.3 (shown until the page is opened
     * or a format picked). behind_cancel() / behind_switch(): the answers of the "falling behind" question. */
    struct FormatPlan {
        RecFormat fmt;           /* in force */
        EncKind enc = EncKind::Copy;
        EncoderPlan plan;
        ModeReq mode;            /* the camera mode it records from (invalid: none) */
        std::string note;        /* why the stored format was replaced ("" = it was not) */
        bool known = false;      /* a camera's list was seen */
    };
    std::vector<FormatRow> format_rows() const;
    RecFormat format_in_force() const;
    bool set_format(const std::string &id);
    bool format_hint_shown() const;
    void format_hint_seen();
    BoardProfile board_profile() const { return profile_; }
    FormatPlan format_plan() const;
    void behind_cancel(std::int64_t now_ms);
    void behind_switch(std::int64_t now_ms);

    /* 0.4.0 (P2c): the Camera controls pages. The controls are those of the camera Settings shows (the remembered one, else the
     * one in use). controls_probe() reads the cameras that are not streaming (Settings opens: the row must know whether the camera
     * has any of the four controls and whether they were changed). Every step is applied at once (the capture thread writes it) and
     * saved at once, per camera, in cameras.json; the saved ones are written again at every camera open (capture.hpp). Exposure
     * is the Photo-mode row's setting (exposure_set): the two places show one value. */
    struct ControlRow {
        CtlId id = CtlId::Exposure;
        std::string label, value;
        bool inactive = false;
        /* 0.6.0 (P3c): one of the other controls (cid != 0; id is then meaningless): a Number opens the stepper page, a Switch flips in
         * the list, a Menu opens a pick list; `dimmed`: the row does nothing (the camera marks it inactive) */
        std::uint32_t cid = 0;
        ExtraKind kind = ExtraKind::Number;
        bool dimmed = false;
        bool on = false; /* Switch */
    };
    bool controls_available() const;   /* the camera has at least one of the four: the Settings row "Camera controls" shows */
    bool controls_changed() const;     /* the row's value: Changed, else Default */
    std::vector<ControlRow> control_rows() const;
    const ControlsModel *control_model() const; /* null: no camera known */
    void controls_probe();
    void controls_step(CtlId id, int delta);
    void controls_set_auto(bool on);
    void controls_set_power(int menu_value);
    void controls_reset(CtlId id);     /* Default on an edit page */
    void controls_reset_all();         /* Reset on the list: all of this camera's controls, with a notice, no question */
    /* 0.6.0 (P3c): the other controls (ControlsModel's extra_*), applied and saved at once like the four */
    void controls_extra_step(std::uint32_t cid, int delta);
    void controls_extra_auto(std::uint32_t cid, bool on);
    void controls_extra_set(std::uint32_t cid, int value); /* a switch (0 / 1) or a menu value */
    void controls_extra_reset(std::uint32_t cid);          /* Default on its stepper page */
    CameraControlsStore &camera_store() { return cstore_; }

    /* 0.9.0 (066 V5): with a network camera in use, the first row is its microphone ("Garden cam microphone", trail "16 kHz", the
     * Default; sound through its /av while recording, through a sound-only /av on the Microphone page, MicView::network).
     * 0.4.0 (P2d): the Sound input chooser and the Microphone page. sound_choices(): the rows (camera microphone first, the other
     * capture cards, the Bluetooth headsets the sound server lists and the paired ones that are off, No sound; `bt` is asked of the
     * server when the chooser opens: bt_refresh()). set_sound_input(id) saves the choice. The Microphone page opens the microphone
     * while it shows (mic_open / mic_close: the meter, Input level, Soft gain, Mic mute, Low cut, Limiter apply live and are saved at
     * once). While a scene records, rec_mute_toggle() (the tag, M) mutes and unmutes it, saved. */
    std::vector<SoundChoice> sound_choices() const;
    std::string sound_value() const;      /* the chosen row's label: the Settings row's value */
    bool bt_listed() const { return !bt_list_.empty(); }
    void bt_refresh();
    void set_sound_input(const std::string &id);
    void mic_open();
    void mic_close();
    bool mic_is_open() const { return mic_ != nullptr; } /* the page's input exists (opened, closed on hide, reopened on show: design QA D-68) */
    MicView mic_view();
    void mic_set_level(int percent);
    void mic_step_level(int dir); /* a press of minus (-1) or plus (+1): 5 % or one raw step of the card, whichever is more (MicLevel::step_level) */
    void mic_set_gain(int db);
    void mic_set_mute(bool on);
    void mic_set_low_cut(bool on);
    void mic_set_limiter(bool on);
    bool mic_changed() const;             /* the Settings row's value: Changed, else Default */
    void rec_mute_toggle();
    /* The recorded sound's levels now (LVGL thread; every display refresh: the meter): false when no sound is recorded. */
    bool rec_meter(MeterSnapshot &m, bool &muted) const;

    /* 0.5.0 (P3a): the convert queue (core/convert). convert_picker(): the model of the Convert page for a scene of the list (the target chosen,
     * Speed, Replace original; -1 = the default); convert_start() queues it (a refusal says why in a toast). The queue page reads convert_view();
     * the commands are per job and for all. The scenes list shows the state of every scene in the queue and a pinned "Convert queue" row. */
    ConvertBoard convert_board();
    bool convert_available(const std::string &scene_name);          /* some target is offered for this scene (the sheet's row is dimmed otherwise) */
    PickerModel convert_picker(const std::string &scene_name, int target, Speed speed, bool replace, bool closes_with_esc);
    void convert_note_seen();                                       /* the once line was shown */
    bool convert_start(const std::string &scene_name, int target, Speed speed, bool replace);
    ConvertView convert_view();
    bool convert_pause(std::uint32_t id);
    bool convert_resume(std::uint32_t id);
    bool convert_cancel(std::uint32_t id);
    void convert_pause_all();
    void convert_resume_all();
    bool convert_battery_board();                                   /* the board has a battery: Settings > Only while charging shows */
    bool convert_on_battery();
    std::vector<SettingsTargetRow> convert_settings_rows();
    std::string convert_value_text();                               /* Settings > Convert to: "Small (H.264) 720p" */
    void set_convert_target(const std::string &id);
    void set_convert_only_charging(bool on);
    /* hidden by the launcher: the notices of the queue go to the launcher's toast */
    void convert_hidden_tick();
    ConvertService *convert_service() { return convert_.get(); }

    /* The Scenes page: open (lists on the worker), the filter, the sheet's actions, close. */
    void scenes_open(int thumb_w, int thumb_h, bool short_form);
    void scenes_close();
    void scenes_set_filter(SceneFilter f);
    const ScenesView &scenes() const { return scenes_; }
    void scene_rename(const std::string &name, const std::string &prefix);
    void scene_toggle_lock(const std::string &name);
    void scene_delete(const std::string &name);
    /* Copy to a USB drive (brief 9.3): the sheet's Copy (one drive: at once; several: the drive list), the list's
     * choice or no choice, Cancel; the dialog's state (polled by step()). */
    void copy_request(const std::string &name);
    void copy_choose(int index);
    void copy_dismiss();
    void copy_cancel();
    const CopyView &copy_view() const;
    /* The folder counted again (after a recording, a photo, a change): the Scenes button's number. */
    void recount();

    /* 0.8.0 (controller_edit.cpp; report 065 task E7): Edit and Merge.
     * Edit opens a movie of the Scenes list (the sheet's Edit, T) or the movie on the Playback page at its frame (T there): refused
     * with a toast during a recording or a time-lapse, while a save or a copy runs, for a scene in the convert queue, a damaged
     * one and one that is not MJPEG in MKV, H.264 in MP4 or a time-lapse. The page is the windowed player (playback_picture()
     * gives its pictures) plus the marks; nothing is dragged. Steps: a frame (H.264: a key frame), seconds, a position (the bar's
     * tap), the next / previous mark; Play / Pause. Start, End and Split use the frame on show (H.264: the picture first jumps to
     * the key frame the mark really uses); Split on a mark removes it. A refused mark says why in a toast. */
    bool edit_open(const std::string &name, int box_w, int box_h);
    bool edit_from_playback();
    EditView edit_view() const;
    void edit_step_frame(int dir);              /* -1 / +1 */
    void edit_step_seconds(int seconds);        /* -10, -1, +1, +10 ... */
    void edit_seek(std::int64_t ms);            /* the bar's tap */
    void edit_toggle_play();
    void edit_set_start();
    void edit_set_end();
    void edit_split();                          /* Split, or Remove on a mark */
    void edit_jump_mark(int dir);               /* Tab (+1) / Shift+Tab (-1) */
    /* Esc: a save box or confirmation goes back a step; the leave question is closed (staying); with marks the question opens
     * ("Leave without saving?"); else Edit closes. During the progress it presses Cancel. */
    enum class EditEsc { Closed, Asked, Back, Stayed, Cancelling };
    EditEsc edit_escape();
    void edit_leave(bool leave);                /* the leave question's answer */
    void edit_close();                          /* Edit closes, the marks are dropped (no question) */
    /* The save (both flows): Save opens the box (Save as new files by default), the box's choice, Save / Merge (Replace and Delete
     * originals ask once more), back, Cancel during the progress. The save runs on its own thread and goes on while VHS is
     * hidden; its commit runs on the scenes worker; the done toast comes at the next step() and the Scenes list selects the result. */
    void edit_save();
    void save_set_replace(bool on);
    void save_set_delete(bool on);
    void save_go();
    void save_back();
    void save_cancel();
    const SaveView &save_view() const { return save_; }
    bool save_running() const { return job_ != nullptr; }
    /* Merge mode on the Scenes list: from a movie (number 1), pick / drop rows in order (a dimmed row repeats its reason as a
     * toast), Merge (the box), Cancel. The join facts of the rows are read on the scenes worker when it opens. */
    bool merge_open(const std::string &name);
    void merge_toggle(const std::string &name);
    void merge_request();
    void merge_close();
    MergeView merge_view() const;

    /* Playback (brief 10): open a movie of the folder (plays at once), pause / play, seek, volume, close. */
    void playback_open(const std::string &name, int box_w, int box_h);
    void playback_close();
    void playback_toggle();
    /* Pauses a playing movie (the hide, brief 13 step 4): true when it was playing. Idempotent. */
    bool playback_pause();
    void playback_seek_to(std::int64_t ms);
    void playback_seek_by(std::int64_t delta_ms);
    void playback_volume(int dir);
    /* 0.3.0 full screen: the picture box changes (the whole panel, or the windowed page's). The movie thread fits its next pictures
     * to it (at the decode scale, as always); pictures already queued for the old box are not shown; a paused (or ended) movie
     * decodes its current frame again at once. Nothing restarts: the position, the clock and the sound are not touched. */
    void playback_set_box(int box_w, int box_h);
    /* the picture last shown (the page that takes over draws it until the first one of its size comes) */
    std::shared_ptr<Picture> playback_last_picture() const { return play_pic_; }
    const PlaybackView &playback() const { return play_view_; }
    /* The frame timer: the picture due now (null: keep the one shown). */
    std::shared_ptr<Picture> playback_picture();
    MovieStatus last_playback() const { return last_play_; }
    /* how the picture's clock runs ("steered to the sound", "monotonic (...)"; tests) and the pictures shown */
    const std::string &playback_clock_mode() const { return clock_mode_; }
    std::uint64_t playback_shown() const { return shown_n_; }

    Pipeline &pipeline() { return *pipe_; }
    const Settings &settings() const { return store_.get(); }
    /* The Settings page (brief 11): new values saved (the stream rows apply at the next open: the page releases the
     * camera); the Playback output row lists Vinyl's outputs while the page is open. */
    int settings_apply(const Settings &s);
    void settings_open();
    void settings_close();
    std::vector<AudioOutputRow> output_rows() const;
    void set_output(const std::string &key);
    const std::string &folder() const { return folder_; }
    SocClass soc() const { return soc_; }
    /* 0.1.2: the camera chooser. cameras(): the list as last scanned (every 3 s while the live view runs, and at
     * refresh_cameras()); refresh_cameras() scans now (the Settings page: the camera is released then). select_camera():
     * remembers it, closes the live camera and opens that one (refused while recording or counting down: a toast says why);
     * next_camera(): the next one of the list (the quick switch). */
    std::vector<CameraEntry> cameras() const { return cams_; }
    void refresh_cameras();
    bool select_camera(const std::string &key);
    bool next_camera();
    /* 0.1.2: the camera in use (or the last one): its stable id and chooser label ("" when none yet) */
    std::string current_camera_key() const;
    std::string camera_label_of(const std::string &key) const;
    /* 0.1.2: the sound input chooser's rows (Settings; marks the stored choice) */
    std::vector<SoundRow> sound_rows() const;
    Selection selection() const;
    FakeCamera *fake() { return fake_.get(); }

    /* 0.9.0 (report 066, V4/V7): network cameras. The Camera pick list is cameras(): the USB cameras, then the saved network
     * cameras (CameraEntry::network, its row state `net`: WiFi, CameraNetwork, NotReachable, Refused, Checking; `bars`
     * 0-4), kept up to date as checks come in; the "Add network camera" row is the page's own. The camera chip and C cycle
     * through the usable ones (CameraEntry::usable()). The models of the other pages are net/net_cams.hpp's:
     *   net_watch(on)        a page showing row states is open (checks every 10 s, one at once)
     *   Add page             net_find_start() / net_find_stop() / net_find_again(), net_found() (rows New / Saved)
     *   Pairing              net_pair_found(id), net_pair_address(address, token) (token "": the BOOT button; else checked),
     *                        net_pair() (Waiting + remaining_s, Checking, Paired, NotPressed, NoAnswer, Refused + why,
     *                        Cancelled), net_pair_retry(), net_pair_cancel(), net_pair_close() (the page left). Paired: the
     *                        camera is saved and listed; the name field is net_rename(key, name)
     *   Camera page          net_page(key); net_rename(), net_set_quality(), net_set_rate(); net_forget() (after the page's
     *                        question): Busy while that camera records, counts down or runs a time-lapse; the remembered
     *                        camera is cleared when it was this one, and a live camera that was this one is reopened on
     *                        another. Each returns net::NetResult (Ok, Unknown, Invalid, Busy, Full, WriteFailed). */
    net::NetCams &netcams() { return *net_; }
    const net::NetCams &netcams() const { return *net_; }
    net::NetRouter &net_router() { return *router_; }
    void net_watch(bool on);
    void net_find_start();
    void net_find_stop();
    void net_find_again();
    net::NetFoundView net_found() const;
    net::NetResult net_pair_found(const std::string &id);
    net::NetResult net_pair_address(const std::string &address, const std::string &token);
    bool net_pair_retry();
    void net_pair_cancel();
    void net_pair_close();
    net::NetPairView net_pair() const;
    net::NetCamPage net_page(const std::string &key) const;
    net::NetResult net_rename(const std::string &key, const std::string &name);
    net::NetResult net_set_quality(const std::string &key, net::NetQuality q);
    net::NetResult net_set_rate(const std::string &key, net::NetRate r);
    net::NetResult net_forget(const std::string &key);
    /* 0.9.0 (066 V8): the capture page's "Pair again" (a saved camera at its address, with the BOOT button) */
    net::NetResult net_pair_saved(const std::string &key);
    /* The Format page's head and notes for a network camera in use: its name ("" for a USB camera) and its /info */
    bool net_format_info(std::string &name, net::NetInfo &info) const;

private:
    void net_rows_sync(bool force);
    enum class PhotoStep { Idle, Countdown, Waiting, Saving };
    ModeReq choose(const std::vector<CamMode> &listed, const CamIdentity &id);
    void run_script(std::int64_t now_ms);
    bool photo_needs_switch(const Selection &s) const;
    void fire(std::int64_t now_ms);
    void photo_step(std::int64_t now_ms, const CaptureStatus &cam);
    void exposure_step_loop(std::int64_t now_ms, const CaptureStatus &cam);
    void exposure_apply(const ExposureMeter::Action &a);
    void release_hold();
    bool synced() const;
    void review_list();
    void review_decode();
    void scenes_scan();
    void scenes_thumbs(std::uint64_t id);
    void scenes_filter_rows();
    void startup_repair();
    void log_rec_start(std::int64_t now_ms, const RecorderStatus &st);
    std::int64_t play_clock_ms() const;
    bool play_running() const;
    void play_step();
    void send_dim(bool deny);
    void launcher_dim(bool deny);
    std::unique_ptr<AudioPlayer> make_audio_player(const std::string &output);
    struct RecSession;
    void start_recording(std::int64_t now_ms);
    void stop_recording(RecStop why, bool wait);
    void end_recording();
    void rec_step(std::int64_t now_ms, const CaptureStatus &cam, Snapshot &s);
    ModeReq video_mode(const CaptureStatus &cam) const;
    FormatPlan plan_format(const std::vector<CamMode> &listed, const std::string &stored, std::vector<std::string> *log,
                           bool net = false) const;
    CameraSizes camera_sizes_now() const;
    void switch_to_copy(std::int64_t now_ms, bool notify);
    std::uint64_t free_bytes(const std::string &folder) const;
    MicCard camera_mic_card(const CaptureStatus &cam) const;
    /* 0.9.0 (066 V5): the network camera of a status (null for a USB camera) and its microphone as a sound input */
    net::NetCamera *net_camera_of(const CaptureStatus &cam) const;
    NetMic net_mic_of(const CaptureStatus &cam) const;
    /* 0.9.0 (066 V6): the toast of a network scene's end by a loss (empty: none of D5's, the usual "Camera unplugged.") */
    Notice net_rec_end_notice() const;
    /* 0.9.0 (066 V8): the network camera in use (or wanted), from the router's camera or the scenes' stand-in */
    NetFacts net_facts_of(const CaptureStatus &cam) const;
    void scene_link_step(const CaptureStatus &cam, std::int64_t now_ms);
    void adopt_camera_sizes(const std::string &key);
    void scan_cameras_step(std::int64_t now_ms, bool want);
    /* 0.6.0 (P3b): the time-lapse */
    enum class TlEnd { User, Done, CameraLost, DiskFull, Released };
    struct TlRun {
        TlSchedule sched;              /* the run's clock: run ms = (now - t0) * the fake speed */
        std::string stem;              /* <prefix>_<NNN>_<when>: the movie's name and the pictures' folder */
        std::string dir;
        ModeReq mode;                  /* the stream it shoots (MJPEG at the Format's size) */
        const AvLibs *av = nullptr;
        std::int64_t t0_ms = 0;
        std::uint64_t losses = 0;      /* the camera's losses at the start: one more ends the run */
        std::uint64_t bytes = 0;       /* the pictures written */
        int next_n = 1;                /* the next picture's number */
        int saving = 0;                /* pictures on their way to the disk (the scenes worker) */
        bool pending = false;          /* a picture asked for and not taken yet */
        bool pending_extra = false;    /* ... a "Shot now" */
        std::int64_t pending_ms = 0;
        std::uint64_t photo_id = 0;
        bool asleep = false;           /* the camera was told to sleep */
        bool lock = false, locked = false; /* Lock exposure and colour (after the first picture) */
        std::int64_t disk_at = 0;      /* the last look at the free space */
    };
    void tl_step(std::int64_t now_ms, const CaptureStatus &cam, Snapshot &s);
    void tl_request(std::int64_t now_ms, bool extra);
    void tl_end(TlEnd why);
    void tl_built(const TlBuild &b, int w, int h); /* w x h: the run's picture size */
    ModeReq tl_mode() const;
    std::uint64_t tl_frame_bytes() const;
    std::int64_t tl_speed() const;
    /* 0.7.0: Screen off during the run */
    void screen_step(std::int64_t now_ms, Snapshot &s);
    void screen_apply(const ScreenOff::Out &o, const char *why);
    void screen_answers(); /* the worker's answers to the model */
    void screen_exit();

    ControllerConfig cfg_;
    /* 0.4.0 (P2c): the controls of each camera seen (LVGL thread; the capture thread only reads cstore_) */
    struct CamCtl {
        ControlsModel model;
        std::vector<std::string> keys;
        std::string name;
        std::uint64_t basic_gen = 0;
        bool configured = false;
    };
    CamCtl *ctl_current();
    const CamCtl *ctl_current() const;
    CamCtl *ctl_live(); /* the camera streaming now */
    void controls_sync(const CaptureStatus &cam);
    void controls_apply(CamCtl &c, const std::vector<CtlWrite> &w);
    void controls_persist(CamCtl &c);
    void controls_note_exposure();
    /* 0.4.0 (P2d): the Bluetooth microphones and the Microphone page's open input */
    struct MicProbe;
    PulseApi *pulse_api();
    std::vector<BtInput> bt_scan();
    void apply_mic_settings(ProcessingSink &p, SoundLevel &lv, const Settings &s) const;
    std::shared_ptr<PulseApi> pulse_;
    std::vector<BtInput> bt_list_;
    std::map<std::string, std::string> bt_names_;
    std::unique_ptr<MicProbe> mic_;
    struct BtFeeder;
    std::unique_ptr<BtFeeder> bt_feeder_;
    CameraControlsStore cstore_;
    std::map<std::string, CamCtl> camctl_;
    V4l2Api *api_ = nullptr;
    int exp_restore_ = 0;              /* the saved exposure stop of the camera that just opened, applied once its picture has a luma */
    SocClass soc_ = SocClass::Other;
    BoardProfile profile_;           /* P2a: the board class and the hardware H.264 node */
    FormatPlan fplan_;               /* sel_m_: the plan of the last camera open */
    std::vector<CamMode> listed_;    /* sel_m_: that camera's modes */
    bool listed_net_ = false;        /* sel_m_: 0.9.0: that camera is a network camera (its sizes at their own rates) */
    CameraSizes cam_sizes_;          /* sel_m_: that camera's 30 fps sizes (the Format page's filter) */
    bool copy_override_ = false;     /* the next scene is MJPEG copy (a switch from H.264): cleared when it starts */
    BehindWatch behind_;
    bool behind_open_ = false;       /* the question is on screen */
    bool keep_hold_ = false;         /* end_recording leaves the Video size held (a scene continues at once) */
    bool behind_forced_ = false;     /* the scenes' VHS_FAKE_BEHIND fired for this scene */
    std::unique_ptr<FakeCamera> fake_;
    std::vector<std::unique_ptr<FakeCamera>> fake_more_; /* 0.1.2 */
    std::unique_ptr<FakeCameraBus> bus_;
    std::unique_ptr<V4l2Api> real_api_;
    /* 0.9.0 (066 V4): the saved network cameras and the router in front of the camera API (both outlive the finder and the
     * pipeline, declared after them) */
    std::unique_ptr<net::NetCams> net_;
    std::unique_ptr<net::NetRouter> router_;
    int net_rows_seen_ = -1;
    /* 0.9.0 (066 V8): the scenes' network cameras and the link of the one the fake camera plays (run_script's net* steps) */
    net::SceneNetSpec scene_net_;
    bool scene_net_on_ = false;
    struct SceneLink {
        net::NetLink link = net::NetLink::Streaming;
        net::NetEvent last = net::NetEvent::Unreachable;
        bool any_event = false;
        std::string end_reason;
        std::int64_t held_since = 0, last_hold_ms = 0;
        std::uint64_t holds = 0;
        long long skipped = 0;
    };
    SceneLink scene_link_;
    NetWeakWatch weak_;
    /* the last stream's rate of each network camera (the camera page's Speed: Settings releases the camera) */
    std::map<std::string, std::pair<double, double>> net_speed_;
    std::uint64_t weak_gen_ = 0;
    std::unique_ptr<CameraFinder> finder_;
    SettingsStore store_;
    std::unique_ptr<Pipeline> pipe_;
    Worker worker_;
    std::string folder_;

    mutable std::mutex sel_m_;
    Selection sel_;
    Settings sel_settings_;  /* the settings the chooser reads (a copy: the capture thread's) */
    int box_w_ = 0, box_h_ = 0;

    NoticeQueue notices_;
    UndervoltNotice undervolt_;
    std::uint64_t losses_seen_ = 0;
    std::uint64_t interval_seen_ = 0;
    CaptureMode capture_mode_ = CaptureMode::Photo;
    std::atomic<bool> video_preview_{false}; /* the chooser's (capture thread) view of the mode */
    std::atomic<bool> tl_preview_{false};    /* 0.6.0: Time-lapse mode streams the Format's size as MJPEG */
    /* 0.7.0: a mode restored from settings.json waits for the first camera state: no camera, or a camera that cannot record in it,
     * goes back to Photo (in memory only: the file keeps the mode); a change by the user ends the wait */
    bool mode_check_ = false;
    void set_capture_mode(CaptureMode m);
    void mode_restore_step(const CaptureStatus &cam);
    ModeReq tl_mode_;                        /* sel_m_: that mode for the camera open (invalid: no MJPEG) */
    std::unique_ptr<TlRun> tl_;              /* 0.6.0: the run */
    bool tl_saving_ = false;                 /* its movie is being made (the scenes worker) */
    bool tl_ready_ = false;                  /* the start's look for leftovers is done (a run before it would race it) */
    std::uint64_t tl_bytes_per_mpx_ = 0;     /* the last run's bytes a frame per million pixels (0: none, kTlFrameBytes) */
    std::uint64_t tl_saved_seq_ = 0;
    int tl_saved_frames_ = 0;
    std::uint64_t tl_saved_bytes_ = 0;
    std::string tl_saved_file_;
    std::uint64_t tl_free_ = UINT64_MAX;     /* the folder's free space, looked at every 2 s in Time-lapse mode */
    std::int64_t tl_free_at_ = 0;
    /* 0.7.0: Screen off during the run (LVGL thread; the worker makes the calls) */
    ScreenOff screen_;
    std::unique_ptr<ScreenWorker> screen_worker_; /* made at the first request */
    bool screen_front_ = false;
    bool screen_ever_off_ = false;               /* an `off` was asked: the exit sends `on` at once */
    bool screen_exited_ = false;                 /* the destructor's last `on` was sent: nothing more */
    std::int64_t started_ms_ = 0;
    struct ScriptStep {
        std::int64_t at_ms;
        std::string action;
        bool done;
    };
    std::vector<ScriptStep> script_;

    /* the photo */
    SelfTimer timer_;
    PhotoStep photo_ = PhotoStep::Idle;
    std::uint64_t photo_id_ = 0;
    std::int64_t photo_t0_ms_ = 0;
    ModeReq photo_want_;       /* the size a held photo asked for (invalid: whatever streams) */
    bool held_ = false;
    std::uint64_t flash_ = 0;
    int photos_saved_ = 0;
    std::string last_photo_;

    /* the exposure (0.1.2; LVGL thread) */
    ExposureMeter exp_meter_;
    std::string exp_ident_;            /* the camera the meter belongs to */
    bool exp_wait_ = false;            /* a value was commanded and has not been seen written */
    std::uint64_t exp_wait_n_ = 0;     /* the write count at that command */
    std::uint64_t exp_last_n_ = 0;     /* the last picture whose luma was used */
    std::uint64_t exp_failed_seen_ = 0;
    std::int64_t exp_t0_ms_ = 0;       /* when the loop started */

    /* the review */
    ReviewView review_;
    std::vector<PhotoEntry> review_list_;
    std::shared_ptr<Picture> review_pic_;
    int review_box_w_ = 0, review_box_h_ = 0;
    std::uint64_t review_req_ = 0; /* drops stale decodes */
    std::string review_start_;

    /* the scenes */
    ScenesView scenes_;
    std::vector<SceneRow> all_rows_;
    int thumb_w_ = 64, thumb_h_ = 36;
    bool short_form_ = false;
    std::shared_ptr<std::atomic<std::uint64_t>> scan_id_ = std::make_shared<std::atomic<std::uint64_t>>(0);
    std::string cache_dir_;
    int scene_count_ = -1;

    /* the convert queue (0.5.0) */
    /* the scenes' fakes of VHS_FAKE_CONVERT (controller_convert.cpp) */
    struct ConvertFakes {
        FakeScript script;
        FakeThermal thermal;
        FakePower power;
        FakeDisk disk;
        bool caps_set = false;
        bool x265 = false, av1 = false;
        int dur_s = 0;                   /* dur=600: every movie is that long for the queue (the demo movies are 10 s) */
        int src_w = 0, src_h = 0;        /* src=1920x1080: every movie has that picture size for the queue */
        struct Seed {
            std::string name, state;
            int minutes = 10;
            int w = 1280, h = 720;
        };
        std::vector<Seed> seeds;
    };
    void convert_init();
    ConvSource conv_source(const SceneRow &r) const;
    void convert_pump(bool hidden);
    void convert_overlay(std::vector<SceneRow> &rows, int &queue_jobs);
    bool convert_find(const std::string &scene_name, const SceneRow *&row) const;
    std::unique_ptr<ConvertFakes> conv_fakes_;
    std::unique_ptr<EngineFactory> conv_factory_;
    std::unique_ptr<ThermalSource> conv_thermal_;
    std::unique_ptr<PowerSource> conv_power_;
    std::unique_ptr<DiskSource> conv_disk_;
    std::unique_ptr<ConvertService> convert_;
    ConvertBoard conv_board_;
    bool conv_caps_known_ = false;
    std::uint64_t conv_gen_ = 0;
    bool conv_rescan_ = false; /* a conversion finished (or replaced a scene) while hidden: rescan the folder when shown */
    /* playback */
    std::unique_ptr<Movie> movie_;
    std::unique_ptr<AudioPlayer> audio_;
    std::unique_ptr<AudioPlayer> settings_audio_; /* the output list while Settings shows */
    std::unique_ptr<FileOps> copy_ops_;            /* the scenes' slow copy (before copy_: it outlives the job) */
    std::unique_ptr<CopyFlow> copy_;               /* made at the first Copy */
    mutable std::mutex play_m_;
    PlayClock mono_clock_;   /* play_m_: the picture's clock (steered toward the sound, G6) */
    bool clock_held_ = true; /* play_m_: waits for the first picture after open or a seek (G6) */
    std::uint64_t wait_gen_ = 0; /* play_m_: the seek whose first picture releases it */
    AudioClock audio_clock_; /* play_m_ */
    bool playing_ = false;   /* play_m_ */
    std::atomic<bool> audio_ready_{false}; /* the engine opened the file (off the LVGL thread) */
    std::future<bool> audio_open_;
    PlaybackView play_view_;
    std::shared_ptr<Picture> play_pic_;
    MovieStatus last_play_;
    std::int64_t play_t0_us_ = 0, play_cpu0_ = 0, seek_shown_ms_ = -1;
    /* G6: the sound's clock checked against real time (1 s windows) before it steers the picture; the stats line */
    std::string clock_mode_;                    /* "steered to the sound", "monotonic (...)" */
    bool sound_trusted_ = false, sound_distrust_ = false, rate_ok_ = false, steered_once_ = false;
    int rate_bad_ = 0, clock_jumps_ = 0;
    std::int64_t rw_audio0_ = -1, rw_mono0_ = 0;
    int play_box_w_ = 0, play_box_h_ = 0;       /* the picture box the movie is fitted to now */
    bool sys_vol_seen_ = false, sys_mute_ = false;
    int sys_vol_ = -1;
    std::uint64_t sys_vol_seq_ = 0;
    std::int64_t stats_at_ = 0, shown_pts_ = -1;
    std::uint64_t shown_n_ = 0, stats_shown0_ = 0, stats_late0_ = 0, stats_unshown0_ = 0;
    LauncherStatusReader &status_reader();
    std::uint64_t movie_seek(std::int64_t ms);
    void play_hold(std::uint64_t gen);
    void play_release_hold();
    void play_steer(const AudioClock &c, std::int64_t now);
    void play_stats(const MovieStatus &ms, std::int64_t now);
    bool dim_denied_ = false;
    std::unique_ptr<LauncherStatusReader> launcher_status_;
    std::unique_ptr<LauncherRequests> launcher_req_;

    /* 0.8.0: Edit and Merge (controller_edit.cpp) */
    enum class Pending { None, Start, End, Split };
    struct EditState {
        bool open = false;
        std::string name;
        bool from_playback = false;
        std::int64_t src_mtime = 0;      /* the row's (the size is in facts): the save checks the file is still that one */
        SourceFacts facts;
        std::unique_ptr<EditModel> model;
        std::vector<std::int64_t> keys;  /* H.264: the key frames known (the movie's index and every key frame a step showed) */
        std::int64_t shown_ms = -1;      /* the frame the last step showed */
        bool chain = false;              /* the next step goes on from the last step's frame (from_ms -1) */
        bool step_wait = false;
        std::uint64_t step_n = 0;
        Pending pending = Pending::None; /* a mark waits for its step (H.264: the key frame it uses) */
        bool audio_stale = false;        /* steps moved the picture: the sound seeks there before it plays */
        bool at_first = false, at_last = false;
        bool leave_asking = false;
    };
    struct MergeState {
        bool open = false;
        std::vector<std::string> chosen;
        bool probing = false;
        std::map<std::string, bool> tried; /* name|size|mtime: its join facts were asked for */
        std::uint64_t gen = 0;
    };
    bool edit_refused(bool merge);
    bool in_queue(const std::string &name) const;
    const SceneRow *row_of(const std::string &name) const;
    SourceFacts facts_of(const SceneRow &r) const;
    bool edit_begin(const SceneRow &r, bool from_playback);
    std::int64_t edit_pos() const;
    void edit_pause();
    void edit_issue(VideoDecoder::Step kind, std::int64_t arg_ms);
    void edit_sync_step();
    void edit_refresh_keys();
    void edit_rebuild_model();
    bool edit_is_key(std::int64_t t) const;
    void edit_mark(Pending kind);
    void edit_apply(Pending kind, std::int64_t t);
    void edit_box_refresh();
    void merge_box_refresh();
    void merge_probe();
    void job_start_edit();
    void job_start_merge();
    void job_poll();
    void job_finish();
    std::uint64_t floor_bytes() const;
    EditState edit_;
    MergeState merge_;
    SaveView save_;
    std::shared_ptr<SaveJob> job_;
    std::thread job_thread_;
    SaveView::Kind job_kind_ = SaveView::Kind::Edit;
    CommitMode job_mode_ = CommitMode::NewFiles;
    int job_scenes_ = 0;

    /* the recording */
    std::shared_ptr<AlsaApi> alsa_;
    std::unique_ptr<RecSession> rec_;
    RecorderStatus last_rec_;
    int scenes_recorded_ = 0;
    std::string last_scene_;
    std::uint64_t watch_turns_ = 0;  /* a loss stopped a recording: a turn seen before watch_until_ gets its toast */
    std::int64_t watch_until_ = 0;
    int ram_mb_ = -1;

    /* the cameras (0.1.2) */
    std::vector<CameraEntry> cams_;       /* the LVGL thread's copy */
    std::string cur_key_;                 /* the camera whose sizes photo_size / video_size mirror */
    std::string told_wanted_;             /* the fallback already announced */
    std::string switch_to_;               /* a switch asked for and not yet open: the old camera streams meanwhile */
    std::int64_t switch_at_ms_ = 0;
    std::uint64_t switch_gen_ = 0;        /* 0.9.1: the streaming session (CaptureStatus::gen) at the last switch asked for */
    std::int64_t cams_at_ms_ = 0;
    std::future<std::vector<CameraEntry>> cams_job_; /* last: joined first */
};

/* 0.4.0 (P2d): the scenes' fake headsets (VHS_FAKE_BT "Evolve 80,Beats Fit Pro:off"): the launcher's status files that list them as
 * paired (":off": not connected), and the names by address. */
std::unique_ptr<FactsIo> make_fake_bt_facts(const std::string &spec);

/* MemTotal of root/proc/meminfo in MB (board.state's ram_mb), -1 when unknown. */
int ram_mb(const std::string &root = "");

} // namespace vhs

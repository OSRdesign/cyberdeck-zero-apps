/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.6.0 (P3b, plan 14.1, owner's canvas "VHS 0.6.0: time-lapse and camera controls", boards A to H): the time-lapse's
 * pure parts, LVGL-free and unit-tested (tests/test_p3b.cpp).
 *
 *   - the choices: the intervals (1, 2, 5, 10, 30 s, 1, 5, 10, 30 min; 5 s by default) and the stop rules (By hand, 10 min,
 *     30 min, 1 h, 2 h, 100, 500, 1000 frames), with their words and their Settings ids;
 *   - the schedule: shot k is due k intervals after the start (the first at once); a shot that comes late is not made up
 *     (the next one due after it is); "Shot now" adds a picture without moving the schedule; a run with a duration ends after
 *     the last shot that fits it (10 min at 5 s = 120 frames), one with a count when that many pictures are saved;
 *   - the camera's sleep: from a 30 s interval the camera stops streaming after a picture when the next one is more than
 *     3 s away, and wakes 1.5 s before it is due (a streaming webcam draws about 1 W; plan 14.1); 0.9.0: a network camera
 *     wakes 4 s before (kTlWakeEarlyNetMs) and sleeps only when the shot is more than 5.5 s away;
 *   - the space: about 100 KB a frame until the run has measured its own; the movie is made by copying the pictures, so a
 *     run needs twice its pictures; a run with a stop refuses to start without that much above the disk floor, a run by
 *     hand warns under 100 MB;
 *   - the words of the capture page, the set-up page and the saved dialog (boards A, B, D, E, F).
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace vhs {

constexpr int kTlDefaultIntervalS = 5;
constexpr int kTlSleepFromS = 30;                      /* from this interval the camera sleeps between shots */
constexpr std::int64_t kTlWakeEarlyMs = 1500;          /* the camera wakes this long before a shot is due */
constexpr std::int64_t kTlSleepMarginMs = 1500;        /* it sleeps only when the shot is more than wake + this away */
/* About a frame until a run has measured one (0.6.0 release, the board test of 2026-12-13): the camera's MJPEG frames were 80 to 157 KB
 * at 1280x720 and 1280x960. The estimate takes the top of that range, 160 KB at 1280x960, and scales it by the picture's pixels (120 KB
 * at 1280x720), so a run's space is over-estimated a little rather than under (it was 100 KB for every size). */
constexpr std::uint64_t kTlFrameBytes = 160000;        /* at kTlFramePixels */
constexpr std::uint64_t kTlFramePixels = 1280ull * 960;
constexpr int kTlMovieFps = 30;                        /* the movie's pace: one picture a frame */
constexpr std::uint64_t kTlHandWarnBytes = 100000000;  /* By hand: the warning under 100 MB above the floor */
constexpr const char *kTlStopHand = "hand";

/* ------------------------------------------------------------------------------------------------ the choices */

const std::vector<int> &tl_intervals();       /* seconds, in the pick list's order */
int tl_interval_nearest(int seconds);         /* a stored value that is not on the list: the nearest one */
std::string tl_interval_text(int seconds);    /* "5 s", "1 min", "30 min" */
bool tl_sleeps(int interval_s);               /* the camera sleeps between shots (30 s and longer) */

enum class TlStopKind { Hand, Minutes, Frames };
struct TlStop {
    std::string id;                           /* Settings: "hand", "10min", "60min", "100frames" */
    TlStopKind kind = TlStopKind::Hand;
    int value = 0;                            /* minutes or frames */
};
const std::vector<TlStop> &tl_stops();        /* in the pick list's order */
TlStop tl_stop_of(const std::string &id);     /* an unknown id: By hand */
bool tl_stop_valid(const std::string &id);
std::string tl_stop_text(const TlStop &s);    /* "By hand", "10 min", "1 h", "100 frames" */

/* The pictures a run takes (0: by hand, open-ended): a duration's shots (ceil(duration / interval)), or the count. */
int tl_planned_frames(int interval_s, const TlStop &stop);

/* ------------------------------------------------------------------------------------------------ the schedule */

/* The run's clock is in "run ms" since the start (the scenes' VHS_FAKE_TIMELAPSE_SPEED makes it run faster than the wall). */
struct TlSchedule {
    int interval_s = kTlDefaultIntervalS;
    TlStop stop;
    int next = 0;    /* the index of the next scheduled shot (due at next * interval) */
    int frames = 0;  /* pictures saved (scheduled ones and "Shot now") */

    std::int64_t interval_ms() const { return static_cast<std::int64_t>(interval_s) * 1000; }
    std::int64_t next_due_ms() const { return static_cast<std::int64_t>(next) * interval_ms(); }
    bool due(std::int64_t run_ms) const { return run_ms >= next_due_ms(); }
    /* A scheduled shot was asked for at run_ms: the next one is the first due after it (a late one is not made up). */
    void taken(std::int64_t run_ms);
    /* The run is over: the count reached, or the next scheduled shot is past the duration. */
    bool finished(std::int64_t run_ms) const;
};

/* 0.9.0 (report 066 7.5, 7.6): a network camera's wake is a connection, its sensor's start and its warm-up: it wakes 4 s
 * before a shot (to be measured on the board: B142). */
constexpr std::int64_t kTlWakeEarlyNetMs = 4000;
/* The wake lead of the camera open: kTlWakeEarlyNetMs for a network camera, else kTlWakeEarlyMs. */
inline std::int64_t tl_wake_lead_ms(bool network) { return network ? kTlWakeEarlyNetMs : kTlWakeEarlyMs; }

/* After a picture: sleep when the interval sleeps and the next shot is far enough (in wall ms): more than the wake lead plus
 * kTlSleepMarginMs. */
bool tl_should_sleep(int interval_s, std::int64_t wall_gap_ms, std::int64_t lead_ms = kTlWakeEarlyMs);
/* Asleep: wake when the next shot is this close (in wall ms): the wake lead. */
bool tl_should_wake(std::int64_t wall_gap_ms, std::int64_t lead_ms = kTlWakeEarlyMs);

/* ------------------------------------------------------------------------------------------------ the space */

enum class TlSpace { Ok, Low, Refuse };
/* About a frame of w x h (0 x 0: 1280x720): `bytes_per_mpx` (a run's measured bytes a frame per million pixels) when there is one,
 * else kTlFrameBytes scaled by the pixels; never under 1 KB. */
std::uint64_t tl_frame_estimate(int w, int h, std::uint64_t bytes_per_mpx = 0);
/* A finished run's bytes a frame per million pixels (0 when it has no frames or no size). */
std::uint64_t tl_bytes_per_mpx(std::uint64_t bytes, int frames, int w, int h);
/* frame_bytes: tl_frame_estimate(). A run with a stop: Refuse when free - floor is under twice its pictures;
 * by hand: Refuse under the floor (as REC), Low when less than 100 MB is above it. */
TlSpace tl_space(std::uint64_t free_bytes, std::uint64_t floor_bytes, int planned_frames, std::uint64_t frame_bytes);
/* What a run with `frames` pictures needs: the pictures and the movie copied from them. */
std::uint64_t tl_need_bytes(int frames, std::uint64_t frame_bytes);
/* Frames that fit above the floor (pictures and movie). */
std::uint64_t tl_frames_fit(std::uint64_t free_bytes, std::uint64_t floor_bytes, std::uint64_t frame_bytes);
/* During a run: stop when the movie would no longer fit above the floor. */
bool tl_disk_stop(std::uint64_t free_bytes, std::uint64_t floor_bytes, std::uint64_t pictures_bytes);

/* ------------------------------------------------------------------------------------------------ the words */

std::string tl_movie_text(int frames);              /* the movie's length at 30 fps: "8 s", "1 min 4 s", "under 1 s" */
std::string tl_about_text(std::int64_t seconds);    /* "about 40 minutes", "about 22 hours", "about 3 days" */
std::string tl_wait_text(std::int64_t ms);          /* "3 s", "4 min 10 s" (rounded up, at least 1 s) */
std::string tl_frames_text(int n);                  /* "1 frame", "150 frames" */
/* Board A: the ready line (title "Time-lapse"). */
std::string tl_ready_note(int interval_s, const TlStop &stop, std::uint64_t free_bytes, std::uint64_t floor_bytes,
                          std::uint64_t frame_bytes);
/* Board B: the set-up page's note. */
std::string tl_setup_note(int interval_s, std::uint64_t frame_bytes);
/* Boards D and E: the running note. 0.7.0: `last` (not empty) replaces its last sentence (the camera's sleep, or how to stop): the screen
 * that goes off soon ("Screen off in 8 s. A touch or a key wakes it.", core/screen/screen_off.hpp). */
std::string tl_running_note(int interval_s, const TlStop &stop, std::uint64_t pictures_bytes, std::uint64_t left_bytes, bool asleep,
                            const std::string &last = std::string());
/* Board F: the saved dialog's text. */
std::string tl_saved_text(int frames, std::uint64_t movie_bytes);
/* The refusal of a run with a stop (what to do). */
std::string tl_refuse_text(std::uint64_t need_bytes);
/* The set-up page's note in lines (one sentence each, the page's footer). */
std::vector<std::string> tl_setup_lines(int interval_s, std::uint64_t frame_bytes);

/* The fixed words of the capture page, the set-up page and its pick lists, and the saved dialog (boards A to H). */
constexpr const char *kTlModeName = "Time-lapse";             /* the mode button, the mode word, the set-up page's title */
constexpr const char *kTlChip = "TIME-LAPSE";                 /* the chip over the picture (board A); "TIME-LAPSE 00:12:30" running */
constexpr const char *kTlSetUp = "Set up";                    /* the capture page's button */
constexpr const char *kTlShotNow = "Shot now";                /* in the mode button's place while a run is on */
constexpr const char *kTlAsleep = "Camera asleep\nWakes 1.5 s before the shot"; /* over the dimmed picture (board E) */
constexpr const char *kTlNextShot = "Next shot in ";          /* + tl_wait_text */
constexpr const char *kTlSaving = "Saving";                   /* the mode word while the movie is made (board F) */
constexpr const char *kTlSavingNote = "The movie is being made from the pictures.";
constexpr const char *kTlNoMjpegNote = "Time-lapse needs a camera that sends MJPEG: this one sends YUYV only.";
constexpr const char *kTlSavedTitle = "Time-lapse saved";
constexpr const char *kTlOk = "OK";
constexpr const char *kTlPlay = "Play";
/* Esc during a run asks first (owner decision of 2026-12-13, fix round 1): Keep going is focused (the Cancel role; Esc is it too) */
constexpr const char *kTlLeaveTitle = "Stop the time-lapse and save it?";
constexpr const char *kTlLeaveKeep = "Keep going";
constexpr const char *kTlLeaveStop = "Stop and save";
constexpr const char *kTlRowInterval = "Interval";
constexpr const char *kTlRowStop = "Stop after";
constexpr const char *kTlRowLock = "Lock exposure and colour";
constexpr const char *kTlRowKeep = "Keep the single pictures";
constexpr const char *kTlAwakeDetail = "camera stays on";       /* the Interval list's grey line (board C) */
constexpr const char *kTlSleepDetail = "camera sleeps between shots";

/* ------------------------------------------------------------------------------------------------ the pictures */

std::string tl_picture_name(int n);                 /* "frame_00001.jpg" (1-based) */
bool tl_is_picture_name(const std::string &name);
/* A JPEG's size from its SOF marker (false when there is none). */
bool tl_jpeg_size(const std::uint8_t *data, std::size_t n, int &w, int &h);

} // namespace vhs

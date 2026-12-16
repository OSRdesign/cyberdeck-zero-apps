/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the toast line (brief 12.1, canvas board Notices-480x320; Cassette's notice pattern): timed notices shown one
 * after the other, each for show_ms (4 s, Cassette's), a tap dismisses the one shown; a standing notice (Cassette's
 * standing_notice: Busy, NoAccess) shows while no timed one does, until its cause goes (a tap hides it until it changes).
 * Pure (unit-tested). LVGL-free.
 */
#pragma once

#include <cstdint>
#include <deque>
#include <string>

namespace vhs {

/* The canvas texts (Notices-480x320); the last three come with recording (M3) and playback (milestone 5). */
constexpr const char *kNoticeUnplugged = "Camera unplugged.";
constexpr const char *kNoticeBusy = "Camera busy: another program uses it.";
constexpr const char *kNoticeNoAccess = "No access to the camera: add your user to the video group.";
constexpr const char *kNoticePower = "Power too weak for the camera.";
constexpr const char *kNoticeDiskFull = "Disk almost full: recording stopped."; /* red */
constexpr const char *kNoticeNoSound = "No sound from the camera microphone.";
constexpr const char *kNoticeDrops = "This board drops frames at this size.";
/* Not on the canvas: provisional wording (brief 12.4 item 3, the Controller's at the gates). */
constexpr const char *kNoticeNoMjpegPhoto = "Photos need a camera that sends MJPEG.";
constexpr const char *kNoticePhotoFailed = "Photo not saved: "; /* + the reason */
/* Recording (M3). Brief 5.5 / plan 3.7 gives the first; the others are provisional (brief 5.4 "wording: Controller",
 * 12.4 item 3). */
constexpr const char *kNoticeRecTurned = "Camera turned: recording stopped";
constexpr const char *kNoticeMicBusy = "Camera microphone busy: recording without sound.";
constexpr const char *kNoticeNoMic = "No camera microphone: recording without sound.";
constexpr const char *kNoticeMicFailed = "Camera microphone failed: recording without sound.";
constexpr const char *kNoticeInputBusy = "Sound input busy: recording without sound."; /* 0.1.2: Automatic on a card */
constexpr const char *kNoticeInputFailed = "Sound input failed: recording without sound.";
constexpr const char *kNoticeNoMjpegVideo = "Recording needs a camera that sends MJPEG.";
constexpr const char *kNoticeNoFfmpeg = "Recording needs FFmpeg: its libraries are missing.";
constexpr const char *kNoticeRecFailed = "Recording stopped: "; /* + the reason */
/* The scenes (M4): Cassette's "Not renamed: <reason>" pattern; provisional. */
constexpr const char *kNoticeNotRenamed = "Not renamed: "; /* + Cassette's reason */
constexpr const char *kNoticeNotDeleted = "Not deleted: "; /* + the reason ("the file is locked") */
/* Playback (milestone 5, brief 4.4 "wording: Controller"): provisional. */
constexpr const char *kNoticeCannotPlay = "This video cannot be played.";
/* P2a (0.2.0): the canvas's notice board "5 Notice after the encoder fell back", the same line whether the user tapped Switch
 * or the app switched after the encoder failed; it shows 5 s. */
constexpr const char *kNoticeFellBehind = "Fell behind: new scene now in full quality";
constexpr int kNoticeFellBehindMs = 5000;
/* 0.6.0 (P3b): the time-lapse. The refusal for a run with a stop is timelapse.hpp's tl_refuse_text (it names the space needed). */
constexpr const char *kNoticeNoMjpegTimelapse = "Time-lapse needs a camera that sends MJPEG.";
constexpr const char *kNoticeTlNoFfmpeg = "Time-lapse needs FFmpeg: its libraries are missing.";
constexpr const char *kNoticeTlNoSpace = "Disk almost full: free some space for the time-lapse."; /* red: under the disk floor */
constexpr const char *kNoticeTlLowSpace = "Little space left: the time-lapse stops when the disk is almost full.";
constexpr const char *kNoticeTlDiskFull = "Disk almost full: time-lapse stopped and saved."; /* red */
constexpr const char *kNoticeTlEmpty = "No picture was taken: nothing saved.";
constexpr const char *kNoticeTlFailed = "Time-lapse movie not made, the pictures are kept: "; /* + the reason */
constexpr const char *kNoticeTlRecovered = "The last time-lapse was saved from its pictures.";
constexpr const char *kNoticeTlFolder = "Time-lapse not started: the folder cannot be written.";
constexpr const char *kNoticeTlCamera = "Stop the time-lapse to change the camera.";

struct Notice {
    std::string text; /* "" = none */
    bool red = false; /* the red toast (#e0553a) */
    int ms = 0;       /* 0.2.0: how long it shows (0: the queue's own, 4 s) */
    /* 0.9.0 (066 V6): what a toast is about, for a page that words or draws it its own way: an id (kNoticeId*, "" for the
     * older toasts) and the camera's name it carries */
    std::string id = std::string();
    std::string name = std::string();
    bool operator==(const Notice &o) const { return text == o.text && red == o.red; }
};

/* 0.9.0 (report 066 7.7, owner ruling D5): a network camera that went away while a scene recorded. The scene goes on while
 * it is away (the REC tag "Waiting for <name>": Snapshot::rec_net_away); these are the toasts with their ids:
 *   kNoticeIdNetBack      "<name> is back."                                    it came back within the hold
 *   kNoticeIdNetAway      "<name> was away for 10 seconds. The scene is saved." the hold ran out: the scene ended
 *   kNoticeIdNetRestart   "<name> restarted. The scene is saved."             a camera restart (a new boot) ended it */
constexpr const char *kNoticeIdNetBack = "net-back";
constexpr const char *kNoticeIdNetAway = "net-away-saved";
constexpr const char *kNoticeIdNetRestart = "net-restarted";
enum class NetRecToast { Back, Away, Restarted };
/* The toast (its text, id and name); hold_s: the hold that ran out (Away). */
Notice net_rec_notice(NetRecToast kind, const std::string &name, int hold_s = 10);

class NoticeQueue {
public:
    explicit NoticeQueue(std::int64_t show_ms = 4000) : show_ms_(show_ms) {}
    /* Queued behind the one shown; a text already shown or waiting is not queued twice. */
    void push(const Notice &n);
    /* The standing notice ("" = none). */
    void set_standing(const Notice &n);
    /* A tap: the timed notice shown goes (the next one follows); a standing one hides until it changes. */
    void dismiss(std::int64_t now_ms);
    /* The notice to show at now_ms (advances the queue). */
    Notice current(std::int64_t now_ms);
    std::size_t waiting() const { return queue_.size(); }

private:
    std::int64_t show_ms_;
    std::deque<Notice> queue_;
    Notice shown_;
    std::int64_t since_ = 0;
    Notice standing_;
    bool standing_hidden_ = false;
};

} // namespace vhs

/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.6.0: the time-lapse's pure parts (see timelapse.hpp).
 */
#include "timelapse.hpp"

#include "record/disk_guard.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace vhs {

const std::vector<int> &tl_intervals()
{
    static const std::vector<int> k = {1, 2, 5, 10, 30, 60, 300, 600, 1800};
    return k;
}

int tl_interval_nearest(int s)
{
    int best = kTlDefaultIntervalS;
    long gap = -1;
    for (int v : tl_intervals()) {
        const long d = std::labs(static_cast<long>(v) - s);
        if (gap < 0 || d < gap) {
            gap = d;
            best = v;
        }
    }
    return best;
}

std::string tl_interval_text(int s)
{
    if (s >= 60 && s % 60 == 0) return std::to_string(s / 60) + " min";
    return std::to_string(s) + " s";
}

bool tl_sleeps(int interval_s)
{
    return interval_s >= kTlSleepFromS;
}

const std::vector<TlStop> &tl_stops()
{
    static const std::vector<TlStop> k = {
        {kTlStopHand, TlStopKind::Hand, 0},         {"10min", TlStopKind::Minutes, 10},     {"30min", TlStopKind::Minutes, 30},
        {"60min", TlStopKind::Minutes, 60},         {"120min", TlStopKind::Minutes, 120},   {"100frames", TlStopKind::Frames, 100},
        {"500frames", TlStopKind::Frames, 500},     {"1000frames", TlStopKind::Frames, 1000},
    };
    return k;
}

TlStop tl_stop_of(const std::string &id)
{
    for (const TlStop &s : tl_stops())
        if (s.id == id) return s;
    return tl_stops().front();
}

bool tl_stop_valid(const std::string &id)
{
    for (const TlStop &s : tl_stops())
        if (s.id == id) return true;
    return false;
}

std::string tl_stop_text(const TlStop &s)
{
    switch (s.kind) {
    case TlStopKind::Hand: return "By hand";
    case TlStopKind::Minutes: return s.value % 60 == 0 ? std::to_string(s.value / 60) + " h" : std::to_string(s.value) + " min";
    case TlStopKind::Frames: return tl_frames_text(s.value);
    }
    return "By hand";
}

int tl_planned_frames(int interval_s, const TlStop &stop)
{
    if (stop.kind == TlStopKind::Frames) return stop.value;
    if (stop.kind == TlStopKind::Minutes && interval_s > 0) {
        const long long d = static_cast<long long>(stop.value) * 60;
        return static_cast<int>((d + interval_s - 1) / interval_s);
    }
    return 0;
}

/* ------------------------------------------------------------------------------------------------ the schedule */

void TlSchedule::taken(std::int64_t run_ms)
{
    const std::int64_t iv = std::max<std::int64_t>(1, interval_ms());
    const int after = static_cast<int>(std::max<std::int64_t>(0, run_ms) / iv) + 1;
    next = std::max(next + 1, after);
}

bool TlSchedule::finished(std::int64_t run_ms) const
{
    switch (stop.kind) {
    case TlStopKind::Hand: return false;
    case TlStopKind::Frames: return frames >= stop.value;
    case TlStopKind::Minutes: {
        const std::int64_t end = static_cast<std::int64_t>(stop.value) * 60000;
        return next_due_ms() >= end || run_ms >= end;
    }
    }
    return false;
}

bool tl_should_sleep(int interval_s, std::int64_t wall_gap_ms, std::int64_t lead_ms)
{
    return tl_sleeps(interval_s) && wall_gap_ms > lead_ms + kTlSleepMarginMs;
}

bool tl_should_wake(std::int64_t wall_gap_ms, std::int64_t lead_ms)
{
    return wall_gap_ms <= lead_ms;
}

/* ------------------------------------------------------------------------------------------------ the space */

std::uint64_t tl_frame_estimate(int w, int h, std::uint64_t bytes_per_mpx)
{
    const std::uint64_t px = w > 0 && h > 0 ? static_cast<std::uint64_t>(w) * static_cast<std::uint64_t>(h) : 1280ull * 720;
    const std::uint64_t b = bytes_per_mpx > 0 ? px * bytes_per_mpx / 1000000 : px * kTlFrameBytes / kTlFramePixels;
    return std::max<std::uint64_t>(1000, b);
}

std::uint64_t tl_bytes_per_mpx(std::uint64_t bytes, int frames, int w, int h)
{
    if (frames <= 0 || w <= 0 || h <= 0) return 0;
    const std::uint64_t px = static_cast<std::uint64_t>(w) * static_cast<std::uint64_t>(h);
    return bytes / static_cast<std::uint64_t>(frames) * 1000000 / px;
}

std::uint64_t tl_need_bytes(int frames, std::uint64_t frame_bytes)
{
    return frames <= 0 ? 0 : 2ull * static_cast<std::uint64_t>(frames) * std::max<std::uint64_t>(1, frame_bytes);
}

std::uint64_t tl_frames_fit(std::uint64_t free_bytes, std::uint64_t floor_bytes, std::uint64_t frame_bytes)
{
    if (free_bytes <= floor_bytes) return 0;
    return (free_bytes - floor_bytes) / (2 * std::max<std::uint64_t>(1, frame_bytes));
}

TlSpace tl_space(std::uint64_t free_bytes, std::uint64_t floor_bytes, int planned_frames, std::uint64_t frame_bytes)
{
    if (free_bytes == UINT64_MAX) return TlSpace::Ok; /* unknown: not refused (as REC) */
    if (free_bytes < floor_bytes) return TlSpace::Refuse;
    const std::uint64_t usable = free_bytes - floor_bytes;
    if (planned_frames > 0) return usable < tl_need_bytes(planned_frames, frame_bytes) ? TlSpace::Refuse : TlSpace::Ok;
    return usable < kTlHandWarnBytes ? TlSpace::Low : TlSpace::Ok;
}

bool tl_disk_stop(std::uint64_t free_bytes, std::uint64_t floor_bytes, std::uint64_t pictures_bytes)
{
    if (free_bytes == UINT64_MAX) return false;
    return free_bytes < floor_bytes + pictures_bytes;
}

/* ------------------------------------------------------------------------------------------------ the words */

std::string tl_frames_text(int n)
{
    return n == 1 ? std::string("1 frame") : std::to_string(n) + " frames";
}

std::string tl_movie_text(int frames)
{
    if (frames <= 0) return "0 s";
    const std::int64_t ms = static_cast<std::int64_t>(frames) * 1000 / kTlMovieFps;
    if (ms < 1000) return "under 1 s";
    const std::int64_t s = (ms + 500) / 1000;
    if (s < 60) return std::to_string(s) + " s";
    return std::to_string(s / 60) + " min" + (s % 60 ? " " + std::to_string(s % 60) + " s" : std::string());
}

std::string tl_about_text(std::int64_t s)
{
    if (s < 3600) {
        const std::int64_t m = std::max<std::int64_t>(1, (s + 30) / 60);
        return "about " + std::to_string(m) + (m == 1 ? " minute" : " minutes");
    }
    if (s < 48 * 3600) {
        const std::int64_t h = s / 3600;
        return "about " + std::to_string(h) + (h == 1 ? " hour" : " hours");
    }
    return "about " + std::to_string(s / 86400) + " days";
}

std::string tl_wait_text(std::int64_t ms)
{
    const std::int64_t s = std::max<std::int64_t>(1, (ms + 999) / 1000);
    if (s < 60) return std::to_string(s) + " s";
    return std::to_string(s / 60) + " min" + (s % 60 ? " " + std::to_string(s % 60) + " s" : std::string());
}

namespace {

constexpr const char *kReadyKeys = " Space starts, Tab changes the mode, S sets up.";

std::string run_words(const TlStop &stop)
{
    switch (stop.kind) {
    case TlStopKind::Hand: return "until you stop";
    case TlStopKind::Minutes: return "for " + tl_stop_text(stop);
    case TlStopKind::Frames: return "until " + tl_stop_text(stop);
    }
    return "until you stop";
}

} // namespace

std::string tl_ready_note(int interval_s, const TlStop &stop, std::uint64_t free_bytes, std::uint64_t floor_bytes,
                          std::uint64_t frame_bytes)
{
    const std::string every = "Every " + tl_interval_text(interval_s);
    const int planned = tl_planned_frames(interval_s, stop);
    if (stop.kind == TlStopKind::Hand) {
        std::string s = every + " until you stop. About " + bytes_text(frame_bytes) + " a frame";
        if (free_bytes != UINT64_MAX) {
            const std::uint64_t fit = tl_frames_fit(free_bytes, floor_bytes, frame_bytes);
            s += ": " + bytes_text(free_bytes) + " free is " +
                 tl_about_text(static_cast<std::int64_t>(std::min<std::uint64_t>(fit, 1ull << 40)) * interval_s);
        }
        return s + "." + kReadyKeys;
    }
    const std::string pics = bytes_text(static_cast<std::uint64_t>(planned) * frame_bytes);
    if (stop.kind == TlStopKind::Minutes)
        return every + " for " + tl_stop_text(stop) + ": " + tl_frames_text(planned) + ", a movie of " + tl_movie_text(planned) +
               ", about " + pics + "." + kReadyKeys;
    return every + " until " + tl_stop_text(stop) + ": a movie of " + tl_movie_text(planned) + ", about " + pics + "." + kReadyKeys;
}

std::string tl_setup_note(int interval_s, std::uint64_t frame_bytes)
{
    const int iv = std::max(1, interval_s);
    const bool hour = 3600 / iv >= kTlMovieFps; /* fewer than 30 frames an hour (5 min and more): a day */
    const int n = (hour ? 3600 : 86400) / iv;
    const char *unit = hour ? "hour" : "day";
    return std::to_string(n) + " frames a" + (hour ? "n " : " ") + unit + ". One " + unit + " is a movie of " + tl_movie_text(n) +
           " and about " + bytes_text(static_cast<std::uint64_t>(n) * frame_bytes) +
           ". Under 30 s the camera keeps streaming; from 30 s it sleeps between shots.";
}

std::vector<std::string> tl_setup_lines(int interval_s, std::uint64_t frame_bytes)
{
    const std::string note = tl_setup_note(interval_s, frame_bytes);
    std::vector<std::string> lines;
    std::size_t from = 0;
    for (;;) {
        const std::size_t dot = note.find(". ", from);
        if (dot == std::string::npos) {
            lines.push_back(note.substr(from));
            return lines;
        }
        lines.push_back(note.substr(from, dot + 1 - from));
        from = dot + 2;
    }
}

std::string tl_running_note(int interval_s, const TlStop &stop, std::uint64_t pictures_bytes, std::uint64_t left_bytes, bool asleep,
                            const std::string &last)
{
    std::string s = tl_interval_text(interval_s) + " interval, " + run_words(stop) + ". " + bytes_text(pictures_bytes) + " so far";
    if (!last.empty()) { /* 0.7.0: the screen goes off soon: that sentence in place of the last one, the rest as always */
        if (!asleep && left_bytes != UINT64_MAX) s += ", " + bytes_text(left_bytes) + " left";
        return s + ". " + last;
    }
    if (asleep) return s + ". The last picture is not shown while the camera sleeps.";
    if (left_bytes != UINT64_MAX) s += ", " + bytes_text(left_bytes) + " left";
    return s + ". Stop with R, Space or the red button; it saves the movie.";
}

std::string tl_saved_text(int frames, std::uint64_t movie_bytes)
{
    return tl_frames_text(frames) + " in a movie of " + tl_movie_text(frames) + ", " + bytes_text(movie_bytes) + ". It is in Scenes.";
}

std::string tl_refuse_text(std::uint64_t need_bytes)
{
    return "Not enough space for this time-lapse: it needs about " + bytes_text(need_bytes) +
           ". Free some space, or choose a shorter Stop after.";
}

/* ------------------------------------------------------------------------------------------------ the pictures */

std::string tl_picture_name(int n)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, "frame_%05d.jpg", n);
    return buf;
}

bool tl_is_picture_name(const std::string &name)
{
    if (name.size() < 11 || name.compare(0, 6, "frame_") != 0 || name.compare(name.size() - 4, 4, ".jpg") != 0) return false;
    for (std::size_t i = 6; i < name.size() - 4; ++i)
        if (name[i] < '0' || name[i] > '9') return false;
    return true;
}

bool tl_jpeg_size(const std::uint8_t *d, std::size_t n, int &w, int &h)
{
    if (!d || n < 4 || d[0] != 0xFF || d[1] != 0xD8) return false;
    std::size_t i = 2;
    while (i + 4 <= n) {
        if (d[i] != 0xFF) return false;
        const std::uint8_t m = d[i + 1];
        if (m == 0xFF) {
            ++i;
            continue;
        }
        if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) {
            i += 2;
            continue;
        }
        const std::size_t len = (static_cast<std::size_t>(d[i + 2]) << 8) | d[i + 3];
        if (len < 2) return false;
        const bool sof = m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC;
        if (sof) {
            if (i + 9 > n) return false;
            h = (d[i + 5] << 8) | d[i + 6];
            w = (d[i + 7] << 8) | d[i + 8];
            return w > 0 && h > 0;
        }
        if (m == 0xDA) return false; /* the scan before any frame header */
        i += 2 + len;
    }
    return false;
}

} // namespace vhs

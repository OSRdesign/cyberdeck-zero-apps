/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the movie thread (brief 3.2, 10): owns the VideoDecoder, decodes ahead into the presenter (2-3 pictures), applies
 * the drop rule (a frame more than one frame period behind the clock is dropped before decoding; MJPEG: any frame;
 * others: the decoder skips non-reference frames), seeks on request (the presenter is emptied, the decoder lands on the
 * exact frame for MJPEG) and reports its status. The clock comes from the controller (the engine's heard position, else
 * the monotonic PlayClock), read through a thread-safe function. LVGL-free.
 * 0.8.0 (Edit, report 065 task E6): steps (step(): a frame, a key frame, a second, a position; VideoDecoder::step) run on
 * the movie thread in the order asked; each empties the presenter, pushes the one picture it shows (none when it stays)
 * and then holds: nothing is decoded ahead until the playing function says it plays again (playback then goes on from
 * the frame shown) or a seek comes. The shown frame's pts, number, key flag and the first / last flags are in status()
 * (MovieStatus::step_*), with the step's number (picture_ready(n) as for a seek). A seek drops the steps not done yet.
 * Without steps nothing changes for playback.
 */
#pragma once

#include "movie/presenter.hpp"
#include "movie/video_decoder.hpp"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace vhs {

struct MovieStatus {
    /* 0.8.0 (E6): the last step done (0: none since the open) and the frame it shows */
    std::uint64_t step_done = 0;
    int step_result = VideoDecoder::Stayed; /* VideoDecoder::Moved / Stayed / Failed */
    std::int64_t step_pts_ms = -1;          /* the frame on show after it (exact: the packet's time) */
    std::int64_t step_index = -1;           /* its number in the file, -1 unknown */
    bool step_key = false;
    bool step_first = false, step_last = false; /* the file's first / last frame (a step that stayed there says why) */
    std::string step_error;
    bool open = false;
    bool ended = false;          /* the last frame was decoded */
    std::string error;           /* "This video cannot be played" ... */
    std::int64_t duration_ms = -1;
    std::string codec;
    int w = 0, h = 0;
    double frame_ms = 33.3;
    bool frame_measured = false; /* 0.9.0: frame_ms is the packets' (the file declares no rate: VideoDecoder::measure_rate) */
    std::uint64_t decoded = 0, dropped = 0, shown_dropped = 0;
    double decode_ms = 0;        /* the mean time to decode and fit one frame */
    bool drops_notice = false;   /* 2 s of drops happened (DropWindow) */
};

class Movie {
public:
    /* clock_ms: the playback clock (any thread); playing: whether it runs (late frames matter only then). */
    Movie(const AvLibs &av, std::function<std::int64_t()> clock_ms, std::function<bool()> playing);
    ~Movie();
    Movie(const Movie &) = delete;
    Movie &operator=(const Movie &) = delete;

    bool open(const std::string &path, int box_w, int box_h, PixFmt fmt, std::string *why);
    /* Returns the seek's number: picture_ready(n) once its first picture is in the presenter. */
    std::uint64_t seek(std::int64_t ms);
    /* The first picture after open (n = 0) or after seek n is in the presenter (the clock waits for it). */
    bool picture_ready(std::uint64_t n) const { return ready_gen_.load() >= static_cast<std::int64_t>(n); }
    void close();
    /* 0.3.0: fit the next pictures to another box (any thread); the pictures queued keep the old one (see Picture::box_w). */
    void set_box(int box_w, int box_h) { dec_.set_box(box_w, box_h); }
    Presenter &presenter() { return pres_; }
    MovieStatus status() const;
    /* True once when the drop notice fires. */
    bool take_drops_notice() { return notice_.exchange(false); }

    /* 0.8.0 (E6): a step, done in order after the ones asked before (at most kMaxSteps waiting: older ones go). from_ms: the
     * frame on show (the Controller's shown pts) for the first step after playback or a seek; -1 chains on the last step's
     * (or the last decoded) frame. arg_ms as VideoDecoder::step. Returns its number: picture_ready(n) once it is done. */
    static constexpr std::size_t kMaxSteps = 32;
    std::uint64_t step(VideoDecoder::Step kind, std::int64_t arg_ms = 0, std::int64_t from_ms = -1);
    /* The key frames read so far (rising ms; MJPEG: none, every frame is one) and whether that is the whole file. */
    std::vector<std::int64_t> keyframes(bool *complete = nullptr) const;

private:
    struct StepReq {
        VideoDecoder::Step kind = VideoDecoder::Step::NextFrame;
        std::int64_t arg_ms = 0, from_ms = -1;
        std::uint64_t gen = 0;
    };
    void run();
    const AvLibs &av_;
    std::function<std::int64_t()> clock_;
    std::function<bool()> playing_;
    VideoDecoder dec_;
    Presenter pres_;
    std::thread th_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    bool stop_ = false;
    std::int64_t seek_to_ = -1; /* m_ */
    std::uint64_t seek_gen_ = 0; /* m_: the seeks (and E6 steps) asked for */
    std::uint64_t seek_req_gen_ = 0; /* m_: the number of the seek in seek_to_ */
    std::deque<StepReq> steps_;  /* m_: E6, the steps not done yet */
    bool step_hold_ = false;     /* movie thread: E6, a step's picture is shown: nothing decoded ahead while paused */
    std::vector<std::int64_t> keys_snap_; /* m_: E6, the decoder's key frames */
    bool keys_complete_ = false;          /* m_ */
    std::uint64_t keys_ver_ = ~0ull;      /* movie thread */
    std::atomic<std::int64_t> ready_gen_{-1}; /* the seek whose first picture was pushed (-1: none since open) */
    MovieStatus st_;            /* m_ */
    std::atomic<bool> notice_{false};
};

} // namespace vhs

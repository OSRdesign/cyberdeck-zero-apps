/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.2.0 (P2a): the live encoder watchdog (plan 062 4.1: "when the encoder's input queue keeps growing, it warns and
 * offers to finish the scene and continue in MJPEG copy"). Pure and clock-free: the controller feeds it, every 250 ms while
 * a scene records, the number of frames waiting for the encoder (the recorder's ring plus its pending list), the most it can
 * hold and the frames dropped so far; the clock is the caller's (tests use a fake one).
 *
 * The queue is "falling behind" when, over the last window_ms (the samples cover at least 80 % of it):
 *   - it holds at least min_depth_pct of its capacity now, and
 *   - it grew by at least grow_min frames without ever shrinking by more than shrink_tolerance between two samples, or
 *     the recorder dropped drops_trigger frames in the window (the ring was full).
 * The question is asked once when that first holds; after Cancel it may come back ONCE after retry_ms (the owner's ruling,
 * 2026-12-02); it never switches by itself. reset() starts a new scene.
 */
#pragma once

#include <cstdint>
#include <deque>

namespace vhs {

struct BehindConfig {
    int window_ms = 6000;
    int min_depth_pct = 30;
    int grow_min = 3;
    int shrink_tolerance = 2;
    int drops_trigger = 8;
    int retry_ms = 60000;
    int max_asks = 2; /* the first question and one more after Cancel */
};

class BehindWatch {
public:
    explicit BehindWatch(BehindConfig cfg = BehindConfig()) : cfg_(cfg) {}
    void reset();
    /* One sample. depth: frames waiting for the encoder; capacity: the most it holds (0: no queue to watch). */
    void feed(std::int64_t now_ms, int depth, int capacity, std::uint64_t drops_total);
    /* The condition holds now (as of the last feed). */
    bool falling_behind() const { return behind_; }
    /* True once each time the question is to be shown: the condition holds, none is open, the retry time has come and the
     * count of questions is not used up. */
    bool should_ask(std::int64_t now_ms);
    /* The user pressed Cancel (or the dialog went away without a switch): the next question is allowed retry_ms later. */
    void cancelled(std::int64_t now_ms);
    int asks() const { return asks_; }
    bool open() const { return open_; }

private:
    struct Sample {
        std::int64_t t;
        int depth;
        std::uint64_t drops;
    };
    BehindConfig cfg_;
    std::deque<Sample> samples_;
    bool behind_ = false;
    bool open_ = false;
    int asks_ = 0;
    std::int64_t next_ok_ms_ = 0;
};

} // namespace vhs

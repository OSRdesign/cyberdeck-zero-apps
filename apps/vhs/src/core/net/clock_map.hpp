/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the network camera's clock on the deck's (report 066 4.4, task V1). Pure and LVGL-free: the caller gives every
 * time (the camera's in microseconds since its start, the deck's CLOCK_MONOTONIC in microseconds, live/clock.hpp).
 *
 * The camera stamps every record with its own clock. Records stamped "at sending" (HELLO, CLOCK once a second, STATS,
 * EVENT, END) arrive after a delay of at least the one-way latency, often more (Wi-Fi retries, a busy deck). So:
 *   - Offset: deck time minus camera time from the least-delayed record of the window (30 s): only the smallest one-way
 *     latency is left in it, a few ms on a LAN; late records and bursts after a stall never pull it.
 *   - Drift: crystals differ by tens of ppm. A line through the least-delayed record of each 10 s bucket (the last
 *     10 minutes, at least 3 buckets) gives the drift; the map follows it between updates. Clamped to +-500 ppm.
 *   - Smooth: after the first 2 s (settle) the offset moves by at most 1 ms per second of camera time (1000 ppm): the
 *     mapped times of a stream never step, they only slew. In the settle time it may step (down to the best record).
 *   - Stall: no update for 3 s of deck time (stalled()); the offset holds meanwhile.
 *   - Restart: begin(boot_id) at every connection. Another boot id, or a camera time going back by more than 1 s with
 *     the same one, forgets everything (the old times are not comparable). The same boot id after a reconnect keeps
 *     the offset and the drift, so a recording held across a Wi-Fi drop stays in step (7.7).
 * JPEG and PCM times are capture times, not sending times: they are mapped with to_host(), never observed.
 */
#pragma once

#include <cstdint>
#include <deque>
#include <string>

namespace vhs {
namespace net {

/* one record stamped at sending: its camera time and deck minus camera time */
struct ClockMapSample {
    std::uint64_t dev;
    std::int64_t raw;
};

struct ClockMapConfig {
    std::int64_t window_us = 30000000;         /* the offset's minimum over this much camera time */
    std::int64_t settle_us = 2000000;          /* steps allowed in the first part of a boot's map */
    double slew_ppm = 1000;                    /* then at most this much change: 1 ms a second */
    std::int64_t drift_bucket_us = 10000000;   /* one least-delayed record per bucket for the drift line */
    std::int64_t drift_history_us = 600000000; /* buckets kept */
    int drift_min_buckets = 3;
    double max_drift_ppm = 500;
    std::int64_t stall_us = 3000000;           /* no update for this long (deck time): stalled */
    std::int64_t back_tolerance_us = 1000000;  /* a camera time this far below the last one: a restart */
};

class ClockMap {
public:
    enum class Seen {
        Ok,      /* taken */
        Restart, /* the camera's time went back: the map started again from this record */
    };

    explicit ClockMap(ClockMapConfig cfg = ClockMapConfig()) : cfg_(cfg) {}

    /* At every connection, with HELLO's boot id: true when it differs from the last one (a camera restart; the map is
     * empty again), false for the first connection and a reconnect to the same boot. */
    bool begin(const std::string &boot_id);
    /* A record stamped at sending (HELLO, CLOCK, STATS, EVENT, END): its camera time and when it arrived (deck). */
    Seen observe(std::uint64_t dev_us, std::int64_t host_us);
    /* Forgets everything, the boot id included. */
    void reset();

    bool ready() const { return have_; }
    /* The deck time of a camera time (capture times included); the camera time itself before ready(). */
    std::int64_t to_host(std::uint64_t dev_us) const;
    /* The camera time of a deck time (inverse of to_host). */
    std::uint64_t to_dev(std::int64_t host_us) const;

    bool stalled(std::int64_t host_now_us) const { return have_ && host_now_us - last_host_ > cfg_.stall_us; }
    std::int64_t offset_us() const;  /* deck minus camera at the last update */
    double drift_ppm() const { return drift_ * 1e6; }
    bool drift_known() const { return drift_known_; }
    /* How much later than the best record the last one arrived (us; 0 for the best). */
    std::int64_t last_delay_us() const { return last_delay_; }
    /* The median of that delay over the window: the link's jitter. */
    std::int64_t jitter_us() const;
    std::uint64_t restarts() const { return restarts_; }
    std::uint64_t observed() const { return observed_; }
    const std::string &boot_id() const { return boot_id_; }

private:
    using Sample = ClockMapSample;
    void forget();
    double best_offset_at(std::uint64_t dev) const;
    void fit_drift();

    ClockMapConfig cfg_;
    std::string boot_id_;
    bool have_ = false, drift_known_ = false;
    std::uint64_t first_dev_ = 0, ref_dev_ = 0, last_dev_ = 0;
    double off_ = 0;   /* host - dev at ref_dev_ */
    double drift_ = 0; /* d(offset) / d(dev) */
    std::int64_t last_host_ = 0, last_delay_ = 0;
    std::deque<Sample> window_;
    std::deque<Sample> buckets_; /* the least-delayed sample of each drift bucket, in order */
    std::int64_t bucket_index_ = -1;
    std::uint64_t restarts_ = 0, observed_ = 0;
};

} // namespace net
} // namespace vhs

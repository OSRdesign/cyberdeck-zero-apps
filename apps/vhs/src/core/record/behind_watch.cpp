/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the live encoder watchdog (see behind_watch.hpp).
 */
#include "behind_watch.hpp"

namespace vhs {

void BehindWatch::reset()
{
    samples_.clear();
    behind_ = false;
    open_ = false;
    asks_ = 0;
    next_ok_ms_ = 0;
}

void BehindWatch::feed(std::int64_t now_ms, int depth, int capacity, std::uint64_t drops_total)
{
    samples_.push_back(Sample{now_ms, depth, drops_total});
    while (samples_.size() > 1 && now_ms - samples_.front().t > cfg_.window_ms) samples_.pop_front();
    behind_ = false;
    if (capacity <= 0 || samples_.size() < 2) return;
    const Sample &first = samples_.front();
    if (now_ms - first.t < cfg_.window_ms * 8 / 10) return; /* not enough history yet */
    if (depth * 100 < capacity * cfg_.min_depth_pct) return;
    bool monotone = true;
    for (std::size_t i = 1; i < samples_.size(); ++i)
        if (samples_[i].depth < samples_[i - 1].depth - cfg_.shrink_tolerance) monotone = false;
    const bool growing = monotone && depth - first.depth >= cfg_.grow_min;
    const bool dropping = drops_total >= first.drops && drops_total - first.drops >= static_cast<std::uint64_t>(cfg_.drops_trigger);
    behind_ = growing || dropping;
}

bool BehindWatch::should_ask(std::int64_t now_ms)
{
    if (!behind_ || open_ || asks_ >= cfg_.max_asks || now_ms < next_ok_ms_) return false;
    open_ = true;
    ++asks_;
    return true;
}

void BehindWatch::cancelled(std::int64_t now_ms)
{
    open_ = false;
    next_ok_ms_ = now_ms + cfg_.retry_ms;
    samples_.clear(); /* the window starts again: the next question rests on a fresh minute of the queue */
}

} // namespace vhs

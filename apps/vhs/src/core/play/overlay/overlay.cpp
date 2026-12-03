/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the pure rules of full-screen playback (see overlay.hpp).
 */
#include "overlay.hpp"

#include <algorithm>
#include <cstdlib>

namespace vhs {

bool FormState::enter(bool can)
{
    if (!can || full()) return false;
    form_ = PlayForm::Full;
    return true;
}

bool FormState::leave()
{
    if (!full()) return false;
    form_ = PlayForm::Windowed;
    return true;
}

bool DoubleTap::tap(std::int64_t now, int x, int y)
{
    if (have_ && now - at_ >= 0 && now - at_ <= kWindowMs && std::abs(x - x_) <= slop_ && std::abs(y - y_) <= slop_) {
        have_ = false;
        return true;
    }
    have_ = true;
    at_ = now;
    x_ = x;
    y_ = y;
    return false;
}

std::int64_t seek_clamped(std::int64_t pos_ms, std::int64_t delta_ms, std::int64_t duration_ms)
{
    const std::int64_t t = pos_ms + delta_ms;
    if (duration_ms <= 0) return std::max<std::int64_t>(0, t);
    return std::max<std::int64_t>(0, std::min(t, duration_ms - 1));
}

} // namespace vhs

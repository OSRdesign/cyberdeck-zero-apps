/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the card's capture level as a percent (see mic_level.hpp).
 */
#include "mic_level.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace vhs {

int MicLevel::clamp_step(int pct)
{
    pct = std::max(0, std::min(100, pct));
    return (pct + kLevelStepPercent / 2) / kLevelStepPercent * kLevelStepPercent;
}

int MicLevel::raw_to_percent(long raw, long lo, long hi)
{
    if (hi <= lo) return 0;
    const double f = static_cast<double>(std::max(lo, std::min(hi, raw)) - lo) / static_cast<double>(hi - lo);
    return static_cast<int>(std::lround(f * 100.0));
}

long MicLevel::percent_to_raw(int pct, long lo, long hi, long step)
{
    if (hi <= lo) return lo;
    pct = std::max(0, std::min(100, pct));
    long raw = lo + static_cast<long>(std::lround(static_cast<double>(pct) / 100.0 * static_cast<double>(hi - lo)));
    if (step > 1) raw = lo + ((raw - lo) + step / 2) / step * step;
    return std::max(lo, std::min(hi, raw));
}

bool MicLevel::discover()
{
    found_ = false;
    std::vector<CtlInfo> ctls;
    if (api_.mixer_list(dev_, ctls) != 0) return false;
    auto usable = [](const CtlInfo &c) { return c.type == CtlInfo::Type::Integer && c.writable && c.readable && c.max > c.min; };
    const CtlInfo *pick = nullptr;
    for (const char *want : {"Mic Capture Volume", "Capture Volume"})
        for (const CtlInfo &c : ctls)
            if (!pick && c.name == want && usable(c)) pick = &c;
    for (const CtlInfo &c : ctls) /* another "... Capture Volume" (not a boost) */
        if (!pick && usable(c) && c.name.find("Capture Volume") != std::string::npos && c.name.find("Boost") == std::string::npos) pick = &c;
    if (!pick) return false;
    name_ = pick->name;
    lo_ = pick->min;
    hi_ = pick->max;
    step_ = pick->step > 0 ? pick->step : 1;
    found_ = true;
    return true;
}

int MicLevel::percent()
{
    if (!found_) return -1;
    long raw = 0;
    if (api_.mixer_get(dev_, name_, raw) != 0) return -1;
    return raw_to_percent(raw, lo_, hi_);
}

int MicLevel::set_percent(int pct, int *applied)
{
    if (!found_) return -2; /* -ENOENT */
    const long raw = percent_to_raw(pct, lo_, hi_, step_);
    const int r = api_.mixer_set(dev_, name_, raw);
    if (r != 0) return r < 0 ? r : -5;
    if (applied) *applied = raw_to_percent(raw, lo_, hi_);
    return 0;
}

long MicLevel::press_delta(long lo, long hi, long step)
{
    if (step < 1) step = 1;
    if (hi <= lo) return step;
    const long five = std::lround(static_cast<double>(hi - lo) * kLevelStepPercent / 100.0 / static_cast<double>(step));
    return std::max(1L, five) * step;
}

int MicLevel::step_level(int dir, int *applied)
{
    if (!found_) return -2;
    if (dir == 0) return 0;
    long raw = 0;
    if (api_.mixer_get(dev_, name_, raw) != 0) return -5;
    raw = std::max(lo_, std::min(hi_, raw));
    const long d = press_delta(lo_, hi_, step_);
    long to = dir > 0 ? raw + d : raw - d;
    to = std::max(lo_, std::min(hi_, to));
    if (to != raw) {
        const int r = api_.mixer_set(dev_, name_, to);
        if (r != 0) return r < 0 ? r : -5;
    }
    if (applied) *applied = raw_to_percent(to, lo_, hi_);
    return 0;
}

} // namespace vhs

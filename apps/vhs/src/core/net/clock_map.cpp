/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the network camera's clock on the deck's (see clock_map.hpp).
 */
#include "net/clock_map.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <vector>

namespace vhs {
namespace net {

void ClockMap::forget()
{
    have_ = false;
    drift_known_ = false;
    first_dev_ = ref_dev_ = last_dev_ = 0;
    off_ = 0;
    drift_ = 0;
    last_host_ = 0;
    last_delay_ = 0;
    window_.clear();
    buckets_.clear();
    bucket_index_ = -1;
}

void ClockMap::reset()
{
    forget();
    boot_id_.clear();
}

bool ClockMap::begin(const std::string &boot_id)
{
    if (!boot_id_.empty() && boot_id != boot_id_) {
        forget();
        ++restarts_;
        boot_id_ = boot_id;
        return true;
    }
    boot_id_ = boot_id;
    return false;
}

double ClockMap::best_offset_at(std::uint64_t dev) const
{
    double best = 0;
    bool any = false;
    for (const Sample &s : window_) {
        const double v = static_cast<double>(s.raw) +
                         drift_ * static_cast<double>(static_cast<std::int64_t>(dev - s.dev));
        if (!any || v < best) best = v;
        any = true;
    }
    return best;
}

namespace {

/* Least squares through the points (use[i] only): slope and the point's offsets from the line. */
bool line_fit(const std::deque<ClockMapSample> &pts, const std::vector<bool> &use, double &slope, double &icpt)
{
    if (pts.empty()) return false;
    const double x0 = static_cast<double>(pts.front().dev), y0 = static_cast<double>(pts.front().raw);
    double n = 0, mx = 0, my = 0;
    for (std::size_t i = 0; i < pts.size(); ++i) {
        if (!use[i]) continue;
        n += 1;
        mx += static_cast<double>(pts[i].dev) - x0;
        my += static_cast<double>(pts[i].raw) - y0;
    }
    if (n < 2) return false;
    mx /= n;
    my /= n;
    double sxx = 0, sxy = 0;
    for (std::size_t i = 0; i < pts.size(); ++i) {
        if (!use[i]) continue;
        const double dx = static_cast<double>(pts[i].dev) - x0 - mx;
        sxx += dx * dx;
        sxy += dx * (static_cast<double>(pts[i].raw) - y0 - my);
    }
    if (sxx <= 0) return false;
    slope = sxy / sxx;
    icpt = y0 + my - slope * (x0 + mx);
    return true;
}

} // namespace

void ClockMap::fit_drift()
{
    /* the finished buckets only: an open one may hold nothing but late records (a burst after a stall) */
    if (buckets_.size() < 2) return;
    std::deque<ClockMapSample> pts(buckets_.begin(), buckets_.end() - 1);
    if (static_cast<int>(pts.size()) < cfg_.drift_min_buckets || pts.size() < 2) return;
    std::vector<bool> use(pts.size(), true);
    double slope = 0, icpt = 0;
    if (!line_fit(pts, use, slope, icpt)) return;
    /* a second pass without the buckets well above the line (a long congested spell) */
    std::vector<double> res(pts.size());
    for (std::size_t i = 0; i < pts.size(); ++i)
        res[i] = static_cast<double>(pts[i].raw) - (icpt + slope * static_cast<double>(pts[i].dev));
    std::vector<double> sorted(res);
    std::sort(sorted.begin(), sorted.end());
    const double cut = std::max(2000.0, 3.0 * std::fabs(sorted[sorted.size() / 2]));
    std::size_t kept = 0;
    for (std::size_t i = 0; i < pts.size(); ++i) kept += (use[i] = res[i] <= cut) ? 1 : 0;
    if (kept >= 2 && kept < pts.size()) line_fit(pts, use, slope, icpt);
    const double lim = cfg_.max_drift_ppm / 1e6;
    drift_ = std::max(-lim, std::min(lim, slope));
    drift_known_ = true;
}

ClockMap::Seen ClockMap::observe(std::uint64_t dev, std::int64_t host)
{
    ++observed_;
    Seen seen = Seen::Ok;
    if (have_ && dev + static_cast<std::uint64_t>(cfg_.back_tolerance_us) < last_dev_) {
        /* the camera's time went back: a restart the boot id did not tell */
        forget();
        ++restarts_;
        seen = Seen::Restart;
    }
    const std::int64_t raw = host - static_cast<std::int64_t>(dev);
    last_host_ = host;
    if (!have_) {
        have_ = true;
        first_dev_ = ref_dev_ = last_dev_ = dev;
        off_ = static_cast<double>(raw);
        window_.push_back({dev, raw});
        buckets_.push_back({dev, raw});
        bucket_index_ = 0;
        last_delay_ = 0;
        return seen;
    }
    if (dev < last_dev_) dev = last_dev_; /* within the tolerance: hold the time */
    /* the map until now, at this camera time (with the drift it had) */
    const double cur = off_ + drift_ * static_cast<double>(static_cast<std::int64_t>(dev - ref_dev_));

    window_.push_back({dev, raw});
    while (window_.size() > 1 && static_cast<std::int64_t>(dev - window_.front().dev) > cfg_.window_us)
        window_.pop_front();
    const std::int64_t idx =
        static_cast<std::int64_t>(dev - first_dev_) / std::max<std::int64_t>(1, cfg_.drift_bucket_us);
    if (idx != bucket_index_) {
        buckets_.push_back({dev, raw});
        bucket_index_ = idx;
    } else if (raw < buckets_.back().raw) {
        buckets_.back() = {dev, raw};
    }
    while (buckets_.size() > 1 && static_cast<std::int64_t>(dev - buckets_.front().dev) > cfg_.drift_history_us)
        buckets_.pop_front();
    fit_drift();

    const double target = best_offset_at(dev);
    double step = target - cur;
    if (static_cast<std::int64_t>(dev - first_dev_) >= cfg_.settle_us) {
        const double lim = cfg_.slew_ppm / 1e6 * static_cast<double>(dev - ref_dev_);
        step = std::max(-lim, std::min(lim, step));
    }
    off_ = cur + step;
    ref_dev_ = last_dev_ = dev;
    last_delay_ = static_cast<std::int64_t>(std::llround(static_cast<double>(raw) - target));
    return seen;
}

std::int64_t ClockMap::to_host(std::uint64_t dev) const
{
    if (!have_) return static_cast<std::int64_t>(dev);
    const double dt = static_cast<double>(static_cast<std::int64_t>(dev - ref_dev_));
    return static_cast<std::int64_t>(dev) + static_cast<std::int64_t>(std::llround(off_ + drift_ * dt));
}

std::uint64_t ClockMap::to_dev(std::int64_t host) const
{
    if (!have_) return host > 0 ? static_cast<std::uint64_t>(host) : 0;
    const double d = (static_cast<double>(host) - off_ - static_cast<double>(ref_dev_)) / (1.0 + drift_);
    const double dev = static_cast<double>(ref_dev_) + d;
    return dev > 0 ? static_cast<std::uint64_t>(std::llround(dev)) : 0;
}

std::int64_t ClockMap::offset_us() const { return static_cast<std::int64_t>(std::llround(off_)); }

std::int64_t ClockMap::jitter_us() const
{
    if (window_.empty()) return 0;
    const double best = best_offset_at(last_dev_);
    std::vector<double> d;
    d.reserve(window_.size());
    for (const Sample &s : window_) {
        const double age = static_cast<double>(static_cast<std::int64_t>(last_dev_ - s.dev));
        d.push_back(static_cast<double>(s.raw) + drift_ * age - best);
    }
    std::nth_element(d.begin(), d.begin() + static_cast<long>(d.size() / 2), d.end());
    return static_cast<std::int64_t>(std::llround(d[d.size() / 2]));
}

} // namespace net
} // namespace vhs

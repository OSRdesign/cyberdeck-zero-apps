/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): the picture scaler (see scale.hpp).
 */
#include "scale.hpp"

#include <algorithm>
#include <cstring>

namespace vhs {

namespace {
constexpr int kOne = 1 << 16;
}

/* For each of d destinations the s sources it covers: the destination i covers [i*s/d, (i+1)*s/d) of the source axis. Weights are 16.16
 * fixed point and add up to exactly 1.0 for each destination. */
void PlaneScaler::build(int s, int d, std::vector<Tap> &taps, std::vector<std::int32_t> &weights)
{
    taps.assign(static_cast<std::size_t>(d), Tap());
    weights.clear();
    for (int i = 0; i < d; ++i) {
        const double a = static_cast<double>(i) * s / d, b = static_cast<double>(i + 1) * s / d;
        int first = static_cast<int>(a);
        int last = static_cast<int>(b);
        if (last >= s) last = s - 1;
        if (b - last <= 1e-9 && last > first) --last; /* b falls on a sample boundary: the sample at b is not covered */
        Tap t;
        t.first = std::min(first, s - 1);
        t.count = std::max(1, last - t.first + 1);
        t.off = static_cast<int>(weights.size());
        double sum = 0;
        std::vector<double> w(static_cast<std::size_t>(t.count));
        for (int k = 0; k < t.count; ++k) {
            const double lo = std::max(a, static_cast<double>(t.first + k)), hi = std::min(b, static_cast<double>(t.first + k + 1));
            w[static_cast<std::size_t>(k)] = std::max(0.0, hi - lo);
            sum += w[static_cast<std::size_t>(k)];
        }
        if (sum <= 0) { /* a destination narrower than a sample's width: the sample under its centre */
            std::fill(w.begin(), w.end(), 0.0);
            w[0] = 1;
            sum = 1;
        }
        int total = 0, big = 0;
        std::vector<int> iw(w.size());
        for (std::size_t k = 0; k < w.size(); ++k) {
            iw[k] = static_cast<int>(w[k] / sum * kOne + 0.5);
            total += iw[k];
            if (iw[k] > iw[static_cast<std::size_t>(big)]) big = static_cast<int>(k);
        }
        iw[static_cast<std::size_t>(big)] += kOne - total;
        for (int v : iw) weights.push_back(v);
        taps[static_cast<std::size_t>(i)] = t;
    }
}

void PlaneScaler::set(int sw, int sh, int dw, int dh)
{
    if (sw == sw_ && sh == sh_ && dw == dw_ && dh == dh_) return;
    sw_ = sw;
    sh_ = sh;
    dw_ = dw;
    dh_ = dh;
    build(sw_, dw_, xt_, xw_);
    build(sh_, dh_, yt_, yw_);
    acc_.assign(static_cast<std::size_t>(dw_), 0);
    row_.assign(static_cast<std::size_t>(dw_), 0);
}

void PlaneScaler::scale(const std::uint8_t *src, int ss, std::uint8_t *dst, int ds)
{
    if (sw_ <= 0 || dw_ <= 0) return;
    for (int y = 0; y < dh_; ++y) {
        const Tap &vt = yt_[static_cast<std::size_t>(y)];
        std::fill(acc_.begin(), acc_.end(), 0u);
        for (int k = 0; k < vt.count; ++k) {
            const std::uint8_t *line = src + static_cast<std::size_t>(vt.first + k) * static_cast<std::size_t>(ss);
            /* the source line scaled across: 16.16 weights on 8-bit samples give a value of 8.16, kept as 8.8 */
            for (int x = 0; x < dw_; ++x) {
                const Tap &t = xt_[static_cast<std::size_t>(x)];
                std::uint32_t v = 0;
                const std::int32_t *w = &xw_[static_cast<std::size_t>(t.off)];
                for (int i = 0; i < t.count; ++i) v += static_cast<std::uint32_t>(w[i]) * line[t.first + i];
                row_[static_cast<std::size_t>(x)] = static_cast<std::uint16_t>((v + 128) >> 8); /* 8.8 */
            }
            const std::uint32_t wy = static_cast<std::uint32_t>(yw_[static_cast<std::size_t>(vt.off + k)]);
            for (int x = 0; x < dw_; ++x) acc_[static_cast<std::size_t>(x)] += (wy >> 4) * row_[static_cast<std::size_t>(x)]; /* 12 + 8.8 bits */
        }
        std::uint8_t *out = dst + static_cast<std::size_t>(y) * static_cast<std::size_t>(ds);
        for (int x = 0; x < dw_; ++x) {
            /* wy>>4 sums to 4096 (12 bits), row_ is 8.8: the sum is 8.20 */
            const std::uint32_t v = (acc_[static_cast<std::size_t>(x)] + (1u << 19)) >> 20;
            out[x] = static_cast<std::uint8_t>(std::min<std::uint32_t>(255, v));
        }
    }
}

void I420Scaler::set(int sw, int sh, int dw, int dh)
{
    sw_ = sw;
    sh_ = sh;
    dw_ = dw;
    dh_ = dh;
    y_.set(sw, sh, dw, dh);
    c_.set(sw / 2, sh / 2, dw / 2, dh / 2);
}

void I420Scaler::scale(const PlanarSrc &src, const I420Dst &dst)
{
    y_.scale(src.y, src.ys, dst.y, dst.ys);
    c_.scale(src.u, src.us, dst.u, dst.us);
    c_.scale(src.v, src.vs, dst.v, dst.vs);
}

} // namespace vhs

/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): the picture scaler of a conversion, own code (no libswscale: it is not a dependency). Area averaging in fixed
 * point, one plane at a time: every destination sample is the weighted mean of the source samples it covers (a 2:1 reduction is a
 * 2x2 mean, 3:2 weights the edge samples), which is the right filter for the reductions a conversion does (1080p to 720p, 720p to
 * 480 lines) and keeps edges clean; a destination larger than the source repeats samples (the conversion never asks for it).
 * Tables are built once per (source size, destination size); a frame is two passes over the source. LVGL-free.
 */
#pragma once

#include "record/pixconv.hpp"

#include <cstdint>
#include <vector>

namespace vhs {

class PlaneScaler {
public:
    PlaneScaler() = default;
    PlaneScaler(int sw, int sh, int dw, int dh) { set(sw, sh, dw, dh); }
    void set(int sw, int sh, int dw, int dh);
    int sw() const { return sw_; }
    int sh() const { return sh_; }
    int dw() const { return dw_; }
    int dh() const { return dh_; }
    /* One plane: src has sh rows of sw samples at stride ss, dst dh rows of dw samples at stride ds. */
    void scale(const std::uint8_t *src, int ss, std::uint8_t *dst, int ds);

private:
    struct Tap {
        int first = 0;
        int count = 0;
        int off = 0; /* index into weights_ */
    };
    static void build(int s, int d, std::vector<Tap> &taps, std::vector<std::int32_t> &weights);
    int sw_ = 0, sh_ = 0, dw_ = 0, dh_ = 0;
    std::vector<Tap> xt_, yt_;
    std::vector<std::int32_t> xw_, yw_;
    std::vector<std::uint32_t> acc_;
    std::vector<std::uint16_t> row_;
};

/* A planar 4:2:0 picture (the planes of an I420 frame): the three planes' scalers of one size pair. */
class I420Scaler {
public:
    void set(int sw, int sh, int dw, int dh);
    bool same_size() const { return sw_ == dw_ && sh_ == dh_; }
    /* The source is video-range I420 (yuv420p) of sw x sh: the three planes into dst (dw x dh). */
    void scale(const PlanarSrc &src, const I420Dst &dst);

private:
    int sw_ = 0, sh_ = 0, dw_ = 0, dh_ = 0;
    PlaneScaler y_, c_;
};

} // namespace vhs

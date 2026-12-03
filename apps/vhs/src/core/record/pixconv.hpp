/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.2.0 (P2a): the pixel conversions that feed an H.264 encoder, own code (no libswscale: it is not a dependency).
 * The encoders (x264 and the V4L2 memory-to-memory one) take I420 (planar 4:2:0) in the video range (Y 16-235, C 16-240):
 *   yuyv_to_i420    a camera's packed YUYV (limited range, as UVC sends it) at the size of the frame
 *   planar_to_i420  the planes libavcodec's MJPEG decoder gives (yuvj420p / yuvj422p, full range; or the same layouts in
 *                   the video range): 4:2:2 chroma is averaged over line pairs, a full-range source is squeezed to 16-235
 *                   so a player's default (video range) shows the colours the camera sent
 * Sizes must be even. LVGL-free.
 */
#pragma once

#include <cstdint>

namespace vhs {

struct I420Dst {
    std::uint8_t *y = nullptr, *u = nullptr, *v = nullptr;
    int ys = 0, us = 0, vs = 0; /* strides */
};

void yuyv_to_i420(const std::uint8_t *src, int src_stride, int w, int h, const I420Dst &dst);

struct PlanarSrc {
    const std::uint8_t *y = nullptr, *u = nullptr, *v = nullptr;
    int ys = 0, us = 0, vs = 0;
    bool chroma_422 = false; /* the chroma planes have h lines (4:2:2), else h / 2 (4:2:0) */
    bool full_range = false; /* a JPEG's 0-255 */
};
void planar_to_i420(const PlanarSrc &src, int w, int h, const I420Dst &dst);

/* One sample's range squeeze (full range to the video range), exposed for the tests. */
std::uint8_t luma_full_to_video(std::uint8_t y);
std::uint8_t chroma_full_to_video(std::uint8_t c);

} // namespace vhs

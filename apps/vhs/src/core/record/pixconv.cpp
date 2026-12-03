/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the encoder input conversions (see pixconv.hpp).
 */
#include "pixconv.hpp"

#include <cstring>

namespace vhs {

std::uint8_t luma_full_to_video(std::uint8_t y)
{
    return static_cast<std::uint8_t>(16 + ((static_cast<int>(y) * 7036 + 4096) >> 13)); /* 219 / 255 */
}

std::uint8_t chroma_full_to_video(std::uint8_t c)
{
    return static_cast<std::uint8_t>(128 + (((static_cast<int>(c) - 128) * 7196 + 4096) >> 13)); /* 224 / 255 */
}

void yuyv_to_i420(const std::uint8_t *src, int src_stride, int w, int h, const I420Dst &dst)
{
    for (int row = 0; row < h; ++row) {
        const std::uint8_t *s = src + static_cast<std::size_t>(row) * static_cast<std::size_t>(src_stride);
        std::uint8_t *y = dst.y + static_cast<std::size_t>(row) * static_cast<std::size_t>(dst.ys);
        for (int x = 0; x < w; ++x) y[x] = s[2 * x];
        if (row & 1) continue; /* the chroma of a line pair: the average of its two lines */
        const std::uint8_t *s2 = row + 1 < h ? s + src_stride : s;
        std::uint8_t *u = dst.u + static_cast<std::size_t>(row / 2) * static_cast<std::size_t>(dst.us);
        std::uint8_t *v = dst.v + static_cast<std::size_t>(row / 2) * static_cast<std::size_t>(dst.vs);
        for (int x = 0; x < w / 2; ++x) {
            u[x] = static_cast<std::uint8_t>((s[4 * x + 1] + s2[4 * x + 1] + 1) >> 1);
            v[x] = static_cast<std::uint8_t>((s[4 * x + 3] + s2[4 * x + 3] + 1) >> 1);
        }
    }
}

void planar_to_i420(const PlanarSrc &src, int w, int h, const I420Dst &dst)
{
    for (int row = 0; row < h; ++row) {
        const std::uint8_t *s = src.y + static_cast<std::size_t>(row) * static_cast<std::size_t>(src.ys);
        std::uint8_t *d = dst.y + static_cast<std::size_t>(row) * static_cast<std::size_t>(dst.ys);
        if (src.full_range) {
            for (int x = 0; x < w; ++x) d[x] = static_cast<std::uint8_t>(16 + ((s[x] * 7036 + 4096) >> 13));
        } else {
            std::memcpy(d, s, static_cast<std::size_t>(w));
        }
    }
    const int cw = w / 2, ch = h / 2;
    for (int row = 0; row < ch; ++row) {
        const std::uint8_t *su0, *su1, *sv0, *sv1;
        if (src.chroma_422) { /* two source lines per output line */
            su0 = src.u + static_cast<std::size_t>(2 * row) * static_cast<std::size_t>(src.us);
            su1 = 2 * row + 1 < h ? su0 + src.us : su0;
            sv0 = src.v + static_cast<std::size_t>(2 * row) * static_cast<std::size_t>(src.vs);
            sv1 = 2 * row + 1 < h ? sv0 + src.vs : sv0;
        } else {
            su0 = su1 = src.u + static_cast<std::size_t>(row) * static_cast<std::size_t>(src.us);
            sv0 = sv1 = src.v + static_cast<std::size_t>(row) * static_cast<std::size_t>(src.vs);
        }
        std::uint8_t *du = dst.u + static_cast<std::size_t>(row) * static_cast<std::size_t>(dst.us);
        std::uint8_t *dv = dst.v + static_cast<std::size_t>(row) * static_cast<std::size_t>(dst.vs);
        for (int x = 0; x < cw; ++x) {
            const int u = (su0[x] + su1[x] + 1) >> 1, v = (sv0[x] + sv1[x] + 1) >> 1;
            du[x] = src.full_range ? static_cast<std::uint8_t>(128 + (((u - 128) * 7196 + 4096) >> 13)) : static_cast<std::uint8_t>(u);
            dv[x] = src.full_range ? static_cast<std::uint8_t>(128 + (((v - 128) * 7196 + 4096) >> 13)) : static_cast<std::uint8_t>(v);
        }
    }
}

} // namespace vhs

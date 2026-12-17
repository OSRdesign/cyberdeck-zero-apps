/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: mode selection per board (see select.hpp).
 */
#include "select.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace vhs {
namespace {

ModeReq mjpeg30(const Size &s)
{
    ModeReq m;
    m.fourcc = kMJPG;
    m.w = s.w;
    m.h = s.h;
    m.fps = 30;
    return m;
}

long area_diff(const Size &a, long area)
{
    return std::labs(a.area() - area);
}

} // namespace

const char *photo_mode_name(PhotoMode m)
{
    return m == PhotoMode::Light ? "light" : "instant";
}

bool parse_photo_mode(const std::string &s, PhotoMode &out)
{
    if (s == "instant") {
        out = PhotoMode::Instant;
        return true;
    }
    if (s == "light") {
        out = PhotoMode::Light;
        return true;
    }
    return false;
}

PhotoMode default_photo_mode(SocClass soc)
{
    switch (soc) {
    case SocClass::Bcm2712:
    case SocClass::Bcm2711:
    case SocClass::Bcm2837: return PhotoMode::Instant;
    case SocClass::Other: break;
    }
    return PhotoMode::Light;
}

std::string size_text(const Size &s)
{
    return std::to_string(s.w) + "x" + std::to_string(s.h);
}

std::string photo_size_text(const Size &s)
{
    const long a = s.area();
    if (a < 3000000) return size_text(s);
    return size_text(s) + " (" + std::to_string((a + 500000) / 1000000) + " MP)";
}

bool parse_size(const std::string &text, Size &out)
{
    int w = 0, h = 0, n = 0;
    if (std::sscanf(text.c_str(), "%dx%d%n", &w, &h, &n) != 2 || static_cast<std::size_t>(n) != text.size()) return false;
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return false;
    out.w = w;
    out.h = h;
    return true;
}

int mjpeg_video_rate(const std::vector<CamMode> &listed)
{
    int top = 0;
    bool yuyv_view = false; /* the YUYV live view of a camera without MJPEG at 30 (select_modes): kept as it was */
    for (const CamMode &m : listed) {
        if (m.fourcc == kYUYV && m.has_fps(30) && std::max(m.w, m.h) <= 1280) yuyv_view = true;
        if (m.fourcc != kMJPG) continue;
        if (m.has_fps(30)) return 30;
        for (int f : m.fps) top = std::max(top, f);
    }
    return top > 0 && yuyv_view ? 30 : top;
}

std::vector<Size> mjpeg30_sizes(const std::vector<CamMode> &listed)
{
    std::vector<Size> out;
    const int rate = mjpeg_video_rate(listed); /* 30, or (066 7.6) the camera's highest listed rate when none is at 30 */
    if (rate <= 0) return out;
    for (const CamMode &m : listed) {
        if (m.fourcc != kMJPG || !m.has_fps(rate)) continue;
        Size s{m.w, m.h};
        if (std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s);
    }
    std::stable_sort(out.begin(), out.end(), [](const Size &a, const Size &b) { return a.area() > b.area(); });
    return out;
}

std::vector<Size> mjpeg_sizes(const std::vector<CamMode> &listed)
{
    std::vector<Size> out;
    for (const CamMode &m : listed) {
        if (m.fourcc != kMJPG) continue;
        Size s{m.w, m.h};
        if (std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s);
    }
    std::stable_sort(out.begin(), out.end(), [](const Size &a, const Size &b) { return a.area() > b.area(); });
    return out;
}

std::vector<Size> net_video_sizes(const std::vector<CamMode> &listed)
{
    std::vector<Size> out;
    for (const Size &s : mjpeg_sizes(listed))
        if (s.area() >= kNetVideoMinArea && s.area() <= kNetVideoMaxArea) out.push_back(s);
    return out;
}

ModeReq mjpeg_mode_for(const std::vector<CamMode> &listed, const Size &s)
{
    ModeReq m = mjpeg30(s);
    int best = 0;
    for (const CamMode &c : listed) {
        if (c.fourcc != kMJPG || c.w != s.w || c.h != s.h) continue;
        if (c.has_fps(30)) return m;
        for (int f : c.fps) best = std::max(best, f);
    }
    if (best > 0) m.fps = best;
    return m;
}

ModeReq hold_choice(const std::vector<CamMode> &listed, const ModeReq &hold, const std::vector<Size> &refused)
{
    auto is_refused = [&refused](const Size &z) { return std::find(refused.begin(), refused.end(), z) != refused.end(); };
    const Size want{hold.w, hold.h};
    if (!is_refused(want)) return hold;
    ModeReq out;
    for (const Size &z : mjpeg_sizes(listed)) {
        if (z.area() >= want.area() || is_refused(z)) continue;
        return mjpeg_mode_for(listed, z); /* the list is largest first */
    }
    return out;
}

bool camera_portrait(const std::vector<CamMode> &listed)
{
    const CamMode *best = nullptr;
    for (const CamMode &m : listed)
        if (m.fourcc == kMJPG && (!best || static_cast<long>(m.w) * m.h > static_cast<long>(best->w) * best->h)) best = &m;
    if (!best)
        for (const CamMode &m : listed)
            if (!best || static_cast<long>(m.w) * m.h > static_cast<long>(best->w) * best->h) best = &m;
    return best && best->h > best->w;
}

Size remap_size(const std::vector<Size> &listed, const Size &stored, bool portrait)
{
    if (listed.empty()) return Size();
    if (!stored.valid()) return Size();
    for (const Size &s : listed)
        if (s == stored) return s;
    const Size t{stored.h, stored.w};
    for (const Size &s : listed)
        if (s == t) return s;
    const Size *best = nullptr;
    for (const Size &s : listed) {
        if (s.portrait() != portrait) continue;
        if (!best || area_diff(s, stored.area()) < area_diff(*best, stored.area())) best = &s;
    }
    if (!best)
        for (const Size &s : listed)
            if (!best || area_diff(s, stored.area()) < area_diff(*best, stored.area())) best = &s;
    return *best;
}

Selection select_modes(const SelectInput &in)
{
    Selection r;
    r.sizes = mjpeg30_sizes(in.listed);
    r.photo_sizes = mjpeg_sizes(in.listed);
    r.mode = in.have_photo_mode ? in.photo_mode : default_photo_mode(in.soc);
    r.mode_from_soc = !in.have_photo_mode;
    if (r.sizes.empty()) {
        /* no MJPEG at 30 fps: the YUYV live view (the largest YUYV 30 fps mode up to 1280 on the long side) */
        const CamMode *best = nullptr;
        for (const CamMode &m : in.listed) {
            if (m.fourcc != kYUYV || !m.has_fps(30) || std::max(m.w, m.h) > 1280) continue;
            if (!best || static_cast<long>(m.w) * m.h > static_cast<long>(best->w) * best->h) best = &m;
        }
        if (!best) return r;
        r.ok = true;
        r.yuyv_only = true;
        r.preview.fourcc = kYUYV;
        r.preview.w = best->w;
        r.preview.h = best->h;
        r.preview.fps = 30;
        return r;
    }
    r.ok = true;
    /* 0.9.0 (066 7.6): a camera with no 30 fps size streams its sizes at the rate they are listed at (30 as before otherwise) */
    const bool at30 = mjpeg_video_rate(in.listed) == 30;
    auto video_mode = [&](const Size &s) { return at30 ? mjpeg30(s) : mjpeg_mode_for(in.listed, s); };
    const bool cam_portrait = camera_portrait(in.listed);
    Size photo = remap_size(r.photo_sizes, in.photo_size, cam_portrait);
    if (!photo.valid()) photo = r.sizes.front(); /* nothing stored: the largest at 30 fps (as 0.1.1) */
    r.photo = mjpeg_mode_for(in.listed, photo);

    /* Light: nearest 1280x720 in the photo size's orientation, long side <= 1280 */
    const bool por = photo.portrait();
    const Size target = por ? Size{720, 1280} : Size{1280, 720};
    const Size *light = nullptr;
    for (const Size &s : r.sizes) {
        if (s.portrait() != por || std::max(s.w, s.h) > 1280) continue;
        if (!light || area_diff(s, target.area()) < area_diff(*light, target.area())) light = &s;
    }
    if (!light) { /* else the smallest mode that covers the box */
        for (const Size &s : r.sizes)
            if (s.w >= in.box_w && s.h >= in.box_h && (!light || s.area() < light->area())) light = &s;
    }
    r.light = video_mode(light ? *light : photo);
    r.light_is_instant = r.light.same(r.photo);
    r.preview = (r.mode == PhotoMode::Light && !r.light_is_instant) ? r.light : r.photo;

    Size video = remap_size(r.sizes, in.video_size, cam_portrait);
    if (!video.valid()) {
        const Size hd = cam_portrait ? Size{720, 1280} : Size{1280, 720};
        video = std::find(r.sizes.begin(), r.sizes.end(), hd) != r.sizes.end() ? hd : Size{r.light.w, r.light.h};
    }
    r.video = video_mode(video);
    return r;
}

std::string selection_text(const Selection &s, SocClass soc)
{
    if (!s.ok) return "modes: nothing to stream";
    if (s.yuyv_only) return "modes: no MJPEG at 30 fps: live view only, " + mode_text(s.preview);
    std::string t = "modes: photo " + mode_text(s.photo) + ", light " + mode_text(s.light) + ", video " +
                    mode_text(s.video) + ", preview " + mode_text(s.preview) + " (" + photo_mode_name(s.mode) +
                    (s.mode_from_soc ? std::string(" by soc ") + soc_name(soc) : std::string(" stored")) +
                    (s.light_is_instant ? ", light = photo size" : "") + ")";
    return t;
}

} // namespace vhs

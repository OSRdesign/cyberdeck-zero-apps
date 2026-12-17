/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: mode selection per board (brief section 4). Pure, unit-tested; the capture thread calls it at every open with
 * the list the camera gives then (so a turned camera gets its portrait sizes).
 *
 *   - Only MJPEG modes the camera lists at 30 fps are offered; a mode that is not listed is never requested (C14). 0.9.0
 *     (report 066 7.6): a camera that lists no MJPEG size at 30 fps and no YUYV live view (a network camera) offers the
 *     sizes listed at its highest rate instead, and streams them at that rate (mjpeg_video_rate()).
 *   - A stored size that is not listed maps to its transposed size (1280x720 -> 720x1280 after a turn), then to the
 *     listed size nearest in area with the camera's orientation (that of its largest listed mode).
 *   - Photo size: the stored one (remapped), else the largest listed MJPEG mode at 30 fps. 0.1.2: the Photo size row
 *     offers every MJPEG size the camera lists, at any rate (3264x2448 at 15 fps on a phone-sensor camera), labelled with
 *     its megapixels from 3 MP up (photo_size_text); such a size streams at the highest rate listed for it.
 *   - Light mode: the listed MJPEG mode nearest 1280x720 (by area) in the Photo size's orientation with at most 1280 on
 *     the long side, else the smallest mode that covers the picture box.
 *   - Photo (Settings > Photo): the stored choice, else the SoC default: Instant on BCM2712, BCM2711, BCM2837 (Pi 5,
 *     CM5, Pi 4B, Pi 3A+, Zero 2 W), Light elsewhere (D6 ruling 2026-11-15). Light with Photo size == Light mode acts as
 *     Instant.
 *   - Preview: Instant streams the Photo-size mode; Light streams the Light mode.
 *   - Video size: the stored one (remapped), else 1280x720 MJPEG when listed, else the Light mode. P1 records 30 fps.
 *   - A camera without MJPEG: the YUYV live view only (largest YUYV mode at 30 fps with at most 1280 on the long side);
 *     photo and record are refused (section 20).
 */
#pragma once

#include "camera/camera.hpp"
#include "soc.hpp"

#include <string>
#include <vector>

namespace vhs {

enum class PhotoMode { Instant, Light };
const char *photo_mode_name(PhotoMode m); /* "instant", "light" */
bool parse_photo_mode(const std::string &s, PhotoMode &out);

PhotoMode default_photo_mode(SocClass soc);

struct Size {
    int w = 0, h = 0;
    bool valid() const { return w > 0 && h > 0; }
    bool operator==(const Size &o) const { return w == o.w && h == o.h; }
    bool operator!=(const Size &o) const { return !(*this == o); }
    long area() const { return static_cast<long>(w) * h; }
    bool portrait() const { return h > w; }
};
std::string size_text(const Size &s);                 /* "1920x1080" */
/* "3264x2448 (8 MP)": the size, and from 3 MP up the megapixels rounded to the nearest. */
std::string photo_size_text(const Size &s);
bool parse_size(const std::string &text, Size &out);  /* "1920x1080" */

/* The rate the video sizes are offered at: 30 when the camera lists any MJPEG size at 30 fps, or a YUYV mode for the live
 * view (as before 0.9.0: a USB camera with MJPEG only under 30 fps and YUYV at 30 keeps the YUYV live view); else (0.9.0,
 * report 066 7.6: a network camera lists 5-25 fps and no YUYV, a camera VHS could not use at all before) the highest rate it
 * lists for any MJPEG size; 0 without MJPEG. */
int mjpeg_video_rate(const std::vector<CamMode> &listed);
/* The MJPEG sizes listed at mjpeg_video_rate() (30 fps on every camera that lists a 30 fps size, as before 0.9.0), largest
 * area first. */
std::vector<Size> mjpeg30_sizes(const std::vector<CamMode> &listed);
/* 0.1.2: every MJPEG size listed at any rate, largest area first (the Photo size row). */
std::vector<Size> mjpeg_sizes(const std::vector<CamMode> &listed);
/* 0.9.0 (the network camera's board test): the video sizes of a NETWORK camera: every MJPEG size it lists from 640x480 to
 * 1920x1080 (by area, the span of the format table's sizes), largest area first; each streams at the highest rate listed for
 * it (mjpeg_mode_for). A network camera lists every size at the rate it really reaches (the OV3660's HD tops at 17.4 fps, XGA
 * at the cap of 20): the rule of mjpeg30_sizes() would keep only the sizes at its top rate and drop 1280x720. USB cameras keep
 * mjpeg30_sizes(). */
std::vector<Size> net_video_sizes(const std::vector<CamMode> &listed);
constexpr long kNetVideoMinArea = 640L * 480, kNetVideoMaxArea = 1920L * 1080;
/* The MJPEG mode for a size: 30 fps when listed, else the highest rate listed for it (30 when the list says nothing). */
ModeReq mjpeg_mode_for(const std::vector<CamMode> &listed, const Size &s);
/* 0.1.2: the stream a held photo (hold_mode) asks for when the camera refused some sizes: `hold` itself unless its size is
 * in `refused`, else the largest listed MJPEG size smaller in area than `hold` and not refused (never a size that was
 * refused). Invalid when none is left. */
ModeReq hold_choice(const std::vector<CamMode> &listed, const ModeReq &hold, const std::vector<Size> &refused);
/* The camera's orientation: that of its largest listed MJPEG (else any) mode. */
bool camera_portrait(const std::vector<CamMode> &listed);
/* A stored size on the sizes listed now: itself, else transposed, else the nearest in area with orientation
 * `portrait`. Invalid when the list is empty. */
Size remap_size(const std::vector<Size> &listed, const Size &stored, bool portrait);

struct SelectInput {
    std::vector<CamMode> listed;
    SocClass soc = SocClass::Other;
    bool have_photo_mode = false;   /* settings photo_mode present */
    PhotoMode photo_mode = PhotoMode::Instant;
    Size photo_size;                /* settings photo_size (invalid: none) */
    Size video_size;                /* settings video_size (invalid: none) */
    int box_w = 352, box_h = 198;   /* the picture box (Light's fallback) */
};

struct Selection {
    bool ok = false;          /* a mode to stream exists */
    bool yuyv_only = false;   /* no MJPEG: live view only */
    PhotoMode mode = PhotoMode::Instant; /* in force (stored or SoC default) */
    bool mode_from_soc = true;
    bool light_is_instant = false;       /* Light with Photo size == Light mode */
    ModeReq photo, light, video, preview;
    std::vector<Size> sizes;  /* the MJPEG 30 fps sizes offered (Video size) */
    std::vector<Size> photo_sizes; /* 0.1.2: every MJPEG size, any rate (Photo size) */
};

Selection select_modes(const SelectInput &in);

/* One line for the log: "modes: photo MJPG 1920x1080 30 fps, light MJPG 1280x720 30 fps, video ..., preview ...
 * (instant, soc bcm2837)". */
std::string selection_text(const Selection &s, SocClass soc);

} // namespace vhs

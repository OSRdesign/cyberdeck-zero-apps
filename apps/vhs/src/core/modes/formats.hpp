/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.2.0 (P2a): the recording formats. One Settings row, "Format", decides the codec and the size; the camera's mode
 * follows from it (a format is MJPEG copy or H.264 at a size; the encoder, hardware or x264, is the board's, never the
 * user's). Pure, unit-tested, LVGL-free.
 *
 * The badge table is DATA (plan 062 4.2 / 16.3 and rule 4.1: per board class, never board names in logic): one row per
 * encoder candidate with a badge per board class,
 *   OK          measured real time on at most half the board's CPU: selectable
 *   Borderline  0.98x to 1.0x, or above half the CPU: selectable, with the line "May drop frames on this board"
 *   Too slow    under 0.98x: listed, not selectable for recording
 *   Unknown     not measured on that class: not listed
 * and a "listed" flag for rows that are measured but not offered on a class (the approved screens show the 640x480 size
 * on the Zero 2 W and the Pi 3A+ only). Where two candidates differ only by the encoder (hardware or software), the
 * board's own choice is the one row: the hardware encoder when the board has one (by capability: the codec node), else
 * the software candidate with the best badge. A hardware candidate whose device is missing falls through to the next
 * entry of the table; format_rows() says so in its log.
 *
 * Defaults (owner accepted plan 16.3, 2026-12-02): Zero 2 W hardware H.264 640x480 (from YUYV when the camera lists it, else
 * MJPEG), Pi 3A+ and Pi 4B hardware H.264 720p at 4 Mbit/s, Pi 5 and the HackBerry x264 veryfast 1080p; other boards MJPEG
 * 720p. A new install starts on the board default; a user of 0.1.3 (a settings file without "format") keeps MJPEG copy at
 * their video size and gets the one-time hint row.
 */
#pragma once

#include "modes/select.hpp"
#include "modes/soc.hpp"
#include "record/mkv_writer.hpp"

#include <string>
#include <vector>

namespace vhs {

enum class Badge { Ok, Borderline, TooSlow, Unknown };
const char *badge_name(Badge b); /* "OK", "Borderline", "Too slow", "Unknown" */

enum class EncKind { Copy, Hardware, Software };
const char *enc_kind_name(EncKind e); /* "copy", "hardware", "software" */

/* What the user chooses: a codec and a landscape size ("720p"); a portrait camera gets the turned size. */
struct RecFormat {
    VideoCodec codec = VideoCodec::Mjpeg;
    Size size;
    bool valid() const { return size.valid(); }
    bool operator==(const RecFormat &o) const { return codec == o.codec && size == o.size; }
    bool operator!=(const RecFormat &o) const { return !(*this == o); }
    std::string id() const;    /* "h264:1280x720", "mjpeg:1920x1080" */
    std::string label() const; /* "H.264 720p", "MJPEG 1080p", "H.264 640x480" */
};
bool parse_format_id(const std::string &id, RecFormat &out); /* a portrait size is turned to landscape */
/* "720p", "1080p" (16:9 only), else "WxH": a portrait size reads as its landscape one ("640x480" for 480x640). */
std::string size_word(const Size &s);
Size landscape(const Size &s);

/* One cell of the table: the badge, and whether the board class is offered the row at all. */
struct Cell {
    Badge badge = Badge::Unknown;
    bool listed = true;
};

/* One encoder candidate of the table. cell[] is indexed by BoardClass (Zero2, Pi3, Pi4, Pi5, Other). */
struct FormatCandidate {
    EncKind enc;
    VideoCodec codec;
    int w, h;
    const char *preset;  /* x264 preset ("" for hardware and copy) */
    int crf;             /* x264 CRF (0: not used) */
    int kbps;            /* hardware: the set bit rate */
    int gb_tenths;       /* the picker's "GB per hour" x 10, rounded from plan 3.4 (MJPEG: the most per hour) */
    const char *basis;   /* the plan's evidence for the row (documentation) */
    Cell cell[5];
};
const std::vector<FormatCandidate> &candidate_table();
inline const Cell &cell_of(const FormatCandidate &c, BoardClass cls) { return c.cell[static_cast<int>(cls)]; }

/* The board as the formats see it: its class and whether the hardware H.264 encoder node exists (codec_caps). */
struct BoardProfile {
    BoardClass cls = BoardClass::Other;
    bool hw_h264 = false;
};

/* The camera's 30 fps sizes (the Selection's lists); known = false: no camera listed yet, nothing is filtered. 0.9.0: net = a
 * network camera: `mjpeg` holds its video sizes (net_video_sizes(), at their own rates) and each of them is also offered as an
 * MJPEG copy row (format_rows()), so the page lists the sizes the camera really has (640x480, 1024x768, 1280x720 ...). */
struct CameraSizes {
    bool known = false;
    bool net = false;
    std::vector<Size> mjpeg;
    std::vector<Size> yuyv;
};

/* One row of the Format page. */
struct FormatRow {
    RecFormat fmt;
    EncKind enc = EncKind::Copy;
    const FormatCandidate *cand = nullptr; /* null: a legacy MJPEG size outside the table */
    Badge badge = Badge::Ok;
    bool selectable = true;          /* OK or Borderline */
    bool is_default = false;
    bool current = false;
    std::string name;      /* "Small (H.264)", "Full quality (MJPEG)" */
    std::string size_text; /* "720p" */
    std::string detail;    /* "About 1.8 GB per hour", "Up to 12 GB per hour"; a Too slow row: "Too slow for this board" */
    std::string warn;      /* a Borderline row: "May drop frames on this board" */
};

constexpr const char *kBorderlineLine = "May drop frames on this board";
constexpr const char *kTooSlowLine = "Too slow for this board";
constexpr const char *kDefaultMark = "Default";

RecFormat board_default(const BoardProfile &p);
/* The rows offered, in the page's order: the default first, then the others by file size (smallest first), the Borderline
 * ones after the OK ones, the Too slow ones last. `current` (may be null or invalid) is marked, and a legacy MJPEG size
 * outside the table is added as an OK row. `log` (may be null) receives the table fall-backs ("hardware encoder missing:
 * ..."). */
std::vector<FormatRow> format_rows(const BoardProfile &p, const CameraSizes &cam, const RecFormat *current,
                                   std::vector<std::string> *log = nullptr);
/* The candidate the board uses for a format (null: none usable, the format is not offered). */
const FormatCandidate *pick_candidate(const BoardProfile &p, const RecFormat &f, std::vector<std::string> *log = nullptr);

/* The format in force for the stored id: itself when it is an offered selectable row, else the board default when that is,
 * else the first selectable row, else MJPEG at the stored size (the camera can always copy). `note` (may be null) says why
 * a stored format was replaced. */
RecFormat effective_format(const std::string &stored_id, const std::vector<FormatRow> &rows, const BoardProfile &p,
                           std::string *note = nullptr);

/* The camera mode a format records from: MJPEG at the (remapped) size, or YUYV 640x480 for the hardware 640x480 format when
 * the camera lists it at 30 fps. Invalid when the camera lists neither. 0.9.0: `net` (a network camera) remaps on its
 * net_video_sizes(), so a chosen size records at exactly that size, at the rate the camera lists for it. */
ModeReq format_mode(const RecFormat &f, EncKind enc, const std::vector<CamMode> &listed, bool net = false);

/* The encoder parameters of a format on a board (FFmpeg names): empty name for MJPEG copy. */
struct EncoderPlan {
    EncKind enc = EncKind::Copy;
    std::string ffname;  /* "libx264", "h264_v4l2m2m" */
    std::string preset;  /* x264 */
    int crf = 0;
    int kbps = 0;        /* hardware (and the x264 VBV ceiling is not used) */
    int gop_seconds = 1; /* a keyframe every second: fragments of about 2 s cut at a keyframe */
    bool global_header = true; /* AV_CODEC_FLAG_GLOBAL_HEADER (the tests clear it to try the in-band path) */
    int threads = 0;     /* 0.5.0 (conversion): the encoder's threads (0: the codec's own choice, as the recorder always did) */
};
EncoderPlan encoder_plan(const BoardProfile &p, const RecFormat &f);

/* Settings migration (pure): the stored "format" and "format_hint" for the first start of 0.2.0.
 *   format present                      unchanged
 *   absent, settings file existed       MJPEG copy at the stored video size (default 1280x720), hint "pending"
 *   absent, no file (a new install)     the board default, hint "done" */
struct FormatState {
    std::string format;
    std::string hint; /* "", "pending", "done" */
};
FormatState migrate_format(const std::string &format, const std::string &hint, bool file_existed, const Size &video_size,
                           const BoardProfile &p);

/* The hint row's rule: shown while pending and the board offers at least one selectable H.264 row. */
bool hint_row_shown(const std::string &hint, const std::vector<FormatRow> &rows);

/* A number of GB for the picker ("1.8", "12"). */
std::string gb_text(int tenths);

} // namespace vhs

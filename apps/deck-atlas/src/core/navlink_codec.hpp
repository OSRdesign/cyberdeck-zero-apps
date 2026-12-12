/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase A), Routes (0.7.0, P5a phase A) and Follow route (0.8.0, phase A): the NavLink codec (frames,
 * stream reassembly, the waypoint, route and navigation state records and the fourteen messages Atlas speaks). A clean C++ port, for this
 * app, of the reference codec tools/navlink/navlink.py and of lib/navlink/navlink.cpp of the T114 firmware repository (MIT, OSRdesign;
 * NavLink v1 and v1.1 of docs/NAVLINK.md, firmware 0.11.0). Pure: no Bluetooth, no LVGL, no clock, no allocation surprises (every length
 * is bounded before it is used).
 *
 *   frame  0xC0 | COBS( type seq payload crc16le ) | 0x00      crc16: CCITT-FALSE; at most 240 bytes between the markers
 *                                                                 once decoded (type to crc), so a frame is at most 243 bytes.
 *
 * What exists here, and what deliberately does not: Atlas reads the device's lists, puts waypoints on it, uploads routes to it and has
 * it follow one of its routes. This file has fourteen request types and nothing else:
 *   waypoints   HELLO, WP_PUT, WP_LIST, WP_PUT2, WP_LIST2                       (0.5.0)
 *   routes      RT_BEGIN, RT_POINTS, RT_END, RT_ABORT (the upload of one route,  (0.7.0)
 *               RT_ABORT only to drop Atlas's own staged upload) and RT_LIST, RT_GET (read only)
 *   navigation  NAV_ROUTE (follow a route the device holds), NAV_CTRL (stop,      (0.8.0)
 *               pause, resume, next point, previous point, reverse; not the lap
 *               restart) and NAV_STATE_GET (read only)
 * No delete (of a waypoint or a route), no go-to (0x30), no configuration, no track, no stream message: encode_request() refuses any
 * other type, so a message that could remove something on the device or change what it keeps cannot be built, whoever calls it
 * (docs/decisions.md, "T114 waypoints", "Routes, P5a, phase A" and "Follow route, phase A"). The frames the device sends on its own
 * (its navigation state, 0x40, and its events, 0x41) are not answers: the client ignores them, and nothing here asks for them.
 *
 * Privacy: a HELLO answer carries the device's 8 byte identity. It is checked for length and then dropped: Hello has no field
 * for it, and nothing here logs a byte of a frame.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace atlas {
namespace navlink {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint8_t kSof = 0xC0;
constexpr std::size_t kMaxBody = 240;                  /* type .. crc, decoded (what HELLO's max_frame is on the T114) */
constexpr std::size_t kMaxPayload = kMaxBody - 4;      /* minus type, seq and the crc */
constexpr std::size_t kMaxCobs = kMaxBody + kMaxBody / 254 + 1;   /* the longest COBS body: 241 bytes */
constexpr std::size_t kMaxFrame = 1 + kMaxCobs + 1;    /* with both markers: 243 bytes */
constexpr int kProtoVersion = 1;
constexpr std::size_t kWpNameMax = 24;                 /* bytes of a waypoint name on the device */
constexpr std::size_t kWpFixed = 19;                   /* a v1 record is this plus the name text */
constexpr int kAltUnknown = -32768;

/* The request types Atlas may send. Responses carry type | 0x80. 0x24 (the route delete) and 0x30 (go to a waypoint or a point) are
 * missing on purpose. */
enum Type : std::uint8_t {
    kHello = 0x01,
    kWpPut = 0x10,
    kWpList = 0x12,
    kWpPut2 = 0x13,
    kWpList2 = 0x14,
    kRtBegin = 0x20,
    kRtPoints = 0x21,
    kRtEnd = 0x22,
    kRtAbort = 0x23,
    kRtList = 0x25,
    kRtGet = 0x26,
    kNavRoute = 0x31,
    kNavCtrl = 0x32,
    kNavStateGet = 0x33,
};
constexpr std::uint8_t kReplyBit = 0x80;

enum class Status : std::uint8_t {
    Ok = 0, UnknownType = 1, Malformed = 2, BadParam = 3, NotFound = 4, Exists = 5, Full = 6, Busy = 7, NotPermitted = 8,
    BadState = 9, CrcMismatch = 10, Internal = 11,
};
const char *status_name(std::uint8_t status);

/* HELLO features bits */
constexpr std::uint32_t kFeatWaypoints = 1u << 0;
constexpr std::uint32_t kFeatRoutes = 1u << 1;         /* RT_BEGIN .. RT_GET (NAVLINK.md 5.1 HELLO features) */
constexpr std::uint32_t kFeatNav = 1u << 2;            /* NAV_ROUTE, NAV_CTRL, NAV_STATE_GET (with routes: firmware 0.5 and later) */
constexpr std::uint32_t kFeatWpTime = 1u << 8;         /* WP_PUT2 and WP_LIST2: waypoint records with time (v1.1) */
constexpr std::uint32_t kFeatDigest = 1u << 9;         /* STORE_DIGEST (v1.1; Atlas does not use it in P2) */

/* ------------------------------------------------------------------------------------------------ frames */

std::uint16_t crc16(const std::uint8_t *d, std::size_t n, std::uint16_t crc = 0xFFFF);
Bytes cobs_encode(const std::uint8_t *d, std::size_t n);
/* false for a zero code, a block that passes the end. */
bool cobs_decode(const std::uint8_t *d, std::size_t n, Bytes &out);

struct Frame {
    std::uint8_t type = 0, seq = 0;
    Bytes payload;
};

/* zlib's CRC-32 (the one RT_END carries, NAVLINK.md 5.5); crc: the value so far, to continue over several pieces (0 to start). */
std::uint32_t crc32(const std::uint8_t *d, std::size_t n, std::uint32_t crc = 0);

/* A whole frame (0xC0 ... 0x00). Empty when the payload is longer than kMaxPayload. No type check: see encode_request. */
Bytes encode_frame(std::uint8_t type, std::uint8_t seq, const Bytes &payload);
/* The only way a request is built for the wire: encode_frame for the eleven allowed types, empty for any other. */
bool request_allowed(std::uint8_t type);
Bytes encode_request(std::uint8_t type, std::uint8_t seq, const Bytes &payload);

/* Splits a byte stream into frames. The stream may arrive in pieces of any size (a notification carries at most MTU - 3 bytes);
 * bytes between frames are ignored; a frame with a bad COBS body, a bad CRC or a length over the limit is dropped (counted),
 * and the parser waits for the next 0x00. Never throws, never reads past its buffer, memory bounded by one frame. */
class StreamParser {
public:
    /* Appends the frames completed by these bytes to out. */
    void feed(const std::uint8_t *d, std::size_t n, std::vector<Frame> &out);
    std::size_t dropped() const { return dropped_; }
    void reset();

private:
    bool in_frame_ = false, skipping_ = false;
    Bytes buf_;
    std::size_t dropped_ = 0;
};

/* ------------------------------------------------------------------------------------------------ records */

struct Waypoint {
    std::uint32_t id = 0;                   /* chosen by the host; bit 31 set = made on the device ("mark here") */
    std::int32_t lat = 0, lon = 0;          /* degrees x 1e7 */
    std::int16_t alt = kAltUnknown;         /* metres */
    std::uint16_t radius = 0;               /* 0 = the device's default */
    std::uint8_t symbol = 0, flags = 0;     /* flags bit 0: hidden */
    std::string name;                       /* UTF-8, at most 24 bytes when sent */
    std::uint32_t time = 0;                 /* UTC seconds since 1970, 0 unknown; only carried by wp2 records */
    bool has_time_field = false;            /* the record came from WP_LIST2 (the time field was there) */
};

/* Fields the device accepts: lat and lon in range, a name of 1 to 24 bytes of well formed UTF-8 without control characters. */
bool waypoint_valid(const Waypoint &w);
std::size_t waypoint_size(const Waypoint &w, bool v2);   /* bytes in a request: v1 19 + name, wp2 1 + 19 + name + 4 */
/* Appends one record (v1, or wp2 with its length byte and time). False (nothing appended) when the waypoint is not valid. */
bool encode_waypoint(const Waypoint &w, bool v2, Bytes &out);

/* How many waypoints from first on fit one WP_PUT / WP_PUT2 payload of at most max_payload bytes (the count byte included),
 * at most limit. Greedy, in order. 0 when not even the first fits. */
std::size_t fit_count(const std::vector<Waypoint> &wps, std::size_t first, bool v2, std::size_t max_payload, std::size_t limit);

/* ---- routes (NAVLINK.md 5.3 and 5.4) ---- */

constexpr std::size_t kRtNameMax = 24;                 /* bytes of a route name (route header) */
constexpr std::size_t kRtLabelMax = 12;                /* bytes of a point label (route point; may be empty) */
constexpr std::size_t kRtPointFixed = 10;              /* a point record is lat i32, lon i32, flags u8, the label's length u8, then the label */
constexpr std::size_t kRtChunkMax = 24;                /* points in one RT_POINTS: the firmware answers MALFORMED above 24 */
constexpr std::uint8_t kRtFlagAnnounce = 1u << 0;      /* point flags: announce on arrival */
constexpr std::uint8_t kRtFlagMustReach = 1u << 1;     /* point flags: must be reached (not skipped) */
constexpr std::uint8_t kRtRouteLoop = 1u << 0;         /* route flags: a loop (Atlas sends 0) */

struct RoutePointRec {
    std::int32_t lat = 0, lon = 0;          /* degrees x 1e7 */
    std::uint8_t flags = 0;
    std::string label;                      /* UTF-8, 0 to 12 bytes */
};
/* lat and lon in range, a label of 0 to 12 bytes of well formed UTF-8 without control characters. */
bool route_point_rec_valid(const RoutePointRec &p);
std::size_t route_point_size(const RoutePointRec &p);  /* kRtPointFixed + label */
bool encode_route_point(const RoutePointRec &p, Bytes &out);   /* false (nothing appended) when not valid */
/* the CRC-32 of the records as they go on the wire, in order (what RT_END carries) */
std::uint32_t route_points_crc(const std::vector<RoutePointRec> &pts);

struct RouteHeader {
    std::uint32_t id = 0;
    std::uint8_t flags = 0;                 /* bit 0 loop */
    std::uint16_t corridor = 0;             /* metres, 0 = the device's default, else 5 .. 5000 */
    std::uint16_t npoints = 0;              /* at least 2 */
    std::uint32_t length_m = 0;             /* ignored by the device (it computes it): Atlas sends 0 */
    std::string name;                       /* UTF-8, 1 to 24 bytes */
};
/* What the device accepts in RT_BEGIN (lib/navlink/navlink.cpp rtBegin): a name of 1 to 24 bytes, flags 0 or 1, corridor 0 or 5..5000,
 * at least 2 points. */
bool route_header_valid(const RouteHeader &h);

/* One row of RT_LIST. */
struct RouteEntry {
    std::uint32_t id = 0;
    std::uint8_t flags = 0;
    std::uint16_t corridor = 0, npoints = 0;
    std::uint32_t length_m = 0;
    std::string name;
};

/* How many points from first on fit one RT_POINTS payload of at most max_payload bytes (start and count included), at most limit
 * (and kRtChunkMax). Greedy, in order. 0 when not even the first fits. */
std::size_t rt_points_fit(const std::vector<RoutePointRec> &pts, std::size_t first, std::size_t max_payload, std::size_t limit = kRtChunkMax);

/* ------------------------------------------------------------------------------------------------ requests */

Bytes hello_payload(const std::string &client);
/* count waypoints from first, as a WP_PUT (v1) or WP_PUT2 payload. False when any of them is not valid or there are none or more than 255. */
bool put_payload(const std::vector<Waypoint> &wps, std::size_t first, std::size_t count, bool v2, Bytes &out);
Bytes list_payload(std::uint16_t start, std::uint8_t max);
/* RT_BEGIN; false when the header is not valid. */
bool rt_begin_payload(const RouteHeader &h, Bytes &out);
/* RT_POINTS of count points from first (start = first); false when any is not valid, count is 0 or over kRtChunkMax, or it is too long. */
bool rt_points_payload(const std::vector<RoutePointRec> &pts, std::size_t first, std::size_t count, Bytes &out);
Bytes rt_end_payload(std::uint32_t crc);
Bytes rt_list_payload(std::uint16_t start, std::uint8_t max);
Bytes rt_get_payload(std::uint32_t id, std::uint16_t start, std::uint8_t max);

/* ------------------------------------------------------------------------------------------------ responses */

struct Hello {
    std::uint8_t ver = 0;
    std::uint16_t max_frame = 0;
    std::uint32_t features = 0;
    std::uint16_t max_wp = 0, max_rt = 0, max_pts = 0, wp_count = 0, rt_count = 0;
    std::uint32_t store_rev = 0, free_bytes = 0;
    std::string model, fw;                  /* the identity bytes are not kept */
    bool has_waypoints() const { return (features & kFeatWaypoints) != 0; }
    bool has_wp2() const { return (features & kFeatWpTime) != 0; }
};

/* The answer to request `type` with `seq`: its payload starts with the status byte. False for any other frame (an event, a
 * late answer to an older request, another type). */
bool is_reply_to(const Frame &f, std::uint8_t type, std::uint8_t seq);

/* The body after the status byte (status 0). A body longer than the fields known is fine (later versions append fields). */
bool parse_hello(const std::uint8_t *body, std::size_t n, Hello &out);
bool parse_put(const std::uint8_t *body, std::size_t n, std::uint8_t &stored);
/* total on the device, and the records of this page appended to out. v2: WP_LIST2 records. */
bool parse_list(const std::uint8_t *body, std::size_t n, bool v2, std::uint16_t &total, std::vector<Waypoint> &out);

/* RT_POINTS: next_expected (also in a BAD_STATE / BAD_PARAM answer: the body is the same). */
bool parse_rt_points(const std::uint8_t *body, std::size_t n, std::uint16_t &next_expected);
/* RT_END: the length the device computed and its store revision. */
bool parse_rt_end(const std::uint8_t *body, std::size_t n, std::uint32_t &length_m, std::uint32_t &store_rev);
/* RT_LIST: total on the device, the entries of this page appended to out. */
bool parse_rt_list(const std::uint8_t *body, std::size_t n, std::uint16_t &total, std::vector<RouteEntry> &out);
/* RT_GET: the route's point count, the first index of this page, its points appended to out. */
bool parse_rt_get(const std::uint8_t *body, std::size_t n, std::uint16_t &npoints, std::uint16_t &start, std::vector<RoutePointRec> &out);

/* "0.11.0" -> 0, 11, 0 (leading numbers; false when the text does not start with a number). */
bool parse_fw(const std::string &fw, int &major, int &minor, int &patch);

/* ------------------------------------------------------------------------------------------------ navigation (0.8.0) */
/* NAVLINK.md 5.3 (NAV_ROUTE 0x31, NAV_CTRL 0x32, NAV_STATE_GET 0x33), 5.4 (the nav state record) and 6.1 (the engine). Only what the
 * owner's "Follow route" scope needs (docs/decisions.md, "Follow route, phase A"): follow a route the device holds, forward or reversed,
 * from its nearest leg or its first point, and the six controls. Start mode 2 (an explicit leg) and the lap restart (op 5) are not
 * offered and cannot be built. */

/* NAV_ROUTE's start_mode, the two Atlas offers ("Start at"). */
enum class NavStart : std::uint8_t {
    FirstPoint = 0,                    /* the first leg */
    NearestLeg = 1,                    /* the leg nearest the next fix (6.1 Start); the default */
};

struct NavRouteRequest {
    std::uint32_t id = 0;              /* the device's route id (an RT_LIST entry) */
    bool reverse = false;              /* walk the route from its end (6.1 Reverse) */
    NavStart start = NavStart::NearestLeg;
};
/* id u32, reverse u8 (0 or 1), start_mode u8 (0 or 1), start_index u16 (always 0): 8 bytes. Empty for a start value that is not one of
 * the two (a cast). */
Bytes nav_route_payload(const NavRouteRequest &r);
constexpr std::size_t kNavRoutePayload = 8;
/* NAV_ROUTE's answer: the leg the device starts with (the index of the target point, 0 based, as in the nav state record). */
bool parse_nav_route(const std::uint8_t *body, std::size_t n, std::uint16_t &leg);

/* NAV_CTRL's op: the six controls Atlas offers. 5 (restart a lap) is not one of them. */
enum class NavOp : std::uint8_t {
    Stop = 0,
    Pause = 1,
    Resume = 2,
    Next = 3,                          /* next point */
    Previous = 4,                      /* previous point */
    Reverse = 6,                       /* walk the route the other way (the leg to join is chosen from the next fix) */
};
bool nav_op_valid(std::uint8_t op);    /* 0, 1, 2, 3, 4 or 6 */
bool nav_op_route_only(NavOp op);      /* Next, Previous, Reverse: the device answers BAD_STATE to them unless it follows a route */
/* op u8: 1 byte. False (out empty) for any other value. */
bool nav_ctrl_payload(NavOp op, Bytes &out);

/* The nav state record (40 bytes; NAVLINK.md 5.4). A longer record is read and its extra bytes are ignored (5.7: fields may be
 * appended). */
constexpr std::size_t kNavStateLen = 40;
constexpr std::uint8_t kNavModeNone = 0, kNavModeGoto = 1, kNavModeRoute = 2;
constexpr std::uint16_t kNavHeadingUnknown = 0xFFFF;
constexpr std::uint32_t kNavEtaUnknown = 0xFFFFFFFFu;
struct NavState {
    std::uint8_t flags = 0;            /* bit 0 active, 1 paused, 2 GPS fix ok, 3 arrived, 4 off route */
    std::uint8_t mode = kNavModeNone;  /* 0 none, 1 a go-to target, 2 a route */
    std::uint32_t route_id = 0;        /* 0 when not a route */
    std::uint16_t leg = 0;             /* the index of the target point, 0 based */
    std::uint16_t legs = 0;            /* the route's points (one more for a loop), 1 for a go-to */
    std::int32_t target_lat = 0, target_lon = 0;   /* degrees x 1e7 */
    std::uint16_t bearing = 0;         /* degrees x 100 */
    std::uint16_t heading = kNavHeadingUnknown;    /* degrees x 100 */
    std::uint32_t distance_dm = 0;     /* to the target, decimetres */
    std::int32_t xte_cm = 0;           /* cross-track, centimetres, + right of the leg */
    std::uint32_t remaining_m = 0;     /* to the end of the route */
    std::uint32_t eta_s = kNavEtaUnknown;
    std::uint16_t speed_cms = 0;
    bool active() const { return (flags & 0x01) != 0; }
    bool paused() const { return (flags & 0x02) != 0; }
    /* the firmware's engine sets this bit only while it navigates (an idle device answers 0 whatever its fix): read it with active() */
    bool gps_ok() const { return (flags & 0x04) != 0; }
    bool arrived() const { return (flags & 0x08) != 0; }
    bool off_route() const { return (flags & 0x10) != 0; }
    bool following_route() const { return active() && mode == kNavModeRoute; }
};
bool parse_nav_state(const std::uint8_t *body, std::size_t n, NavState &out);

} // namespace navlink
} // namespace atlas

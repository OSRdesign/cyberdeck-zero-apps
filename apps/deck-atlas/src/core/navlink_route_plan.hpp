/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes (0.7.0, P5a phase A): the route upload plan. A pure function that decides, before anything is written, what an
 * upload of one Atlas route would put on the BLE GPS: the name it gets (cut to 24 bytes at a character boundary, with a notice), its
 * points (consecutive points at the same position merged, then fitted to the device's per-route limit by routes_fit.hpp, every named
 * point kept), each point's label (its name cut to 12 bytes) and flags, the route's id, the CRC-32 RT_END carries, the requests it
 * takes, and whether the device can take it at all (route feature, a free route slot, free bytes, no leg over 200 km). The preview
 * (phase B) shows this; the user confirms; only confirm() makes the ConfirmedRouteSend the client (navlink_client.hpp) writes from.
 * No Bluetooth, no LVGL, no file.
 *
 * THE ROUTE ID RULE (docs/DEVELOPMENT.md, docs/decisions.md "Routes, P5a, phase A"): an upload must never replace a route on the
 * device (an RT_END on an id the device holds REPLACES that route, NAVLINK.md 5.5, and the owner allows no delete), so
 *     id = crc32("atlas-route:" + device name + ":" + points + ":" + round(lat0 * 1e5) + ":" + round(lon0 * 1e5)) & 0x7FFFFFFF  (0: 1)
 *   (lat0, lon0: the first point), then, while the id is one the device lists, id + 1 (31 bits, skipping 0), the waypoint rule's
 *   free_id(). A plan is therefore only valid against a COMPLETE route listing (RT_LIST read to its total), and confirm() refuses
 *   any other. Sending the same route twice makes a second copy on the device; same_on_device tells the preview.
 *
 * Point flags: the announce bit for a named point between the first and the last, as the T114's reference tool does
 * (tools/navlink/navlink_cli.py route_records); never "must reach". Route flags 0 (no loop), corridor 0 (the device's default).
 */
#pragma once

#include "navlink_codec.hpp"
#include "navlink_plan.hpp"
#include "routes_model.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace atlas {
namespace navlink {

/* What the route plan needs from HELLO. */
struct RouteDeviceInfo {
    bool routes = false;                       /* features bit 1 */
    int max_rt = kDevRoutesDefault;            /* HELLO max_rt; NAVLINK.md 6.3's T114 value when it says 0 */
    int max_pts = kDevRoutePointsDefault;      /* HELLO max_pts; the same */
    int rt_count = 0;
    std::uint32_t free_bytes = 0xFFFFFFFFu;
    std::size_t max_frame = kMaxBody;
    std::string fw;
};
RouteDeviceInfo route_device_info(const Hello &h);
bool firmware_has_routes(const Hello &h);

enum class RoutePlanProblem {
    None,
    NoRoutes,          /* the firmware has no route feature: "Firmware too old for routes" */
    ListIncomplete,    /* the device's route list was not read to its end: no id can be chosen safely */
    NoName,
    TooFewPoints,      /* fewer than 2 points (after merging repeats) */
    BadPoint,          /* a position out of range */
    TooManyNamed,      /* more named points (with the first and last) than the device keeps per route */
    LegTooLong,        /* a leg over 200 km (the device refuses the route) */
    NoSlot,            /* every route slot of the device is used */
    NoSpace,           /* not enough free bytes */
};

struct RoutePlan {
    RoutePlanProblem problem = RoutePlanProblem::None;
    int bad_point = -1;                        /* BadPoint: the index in the route */

    /* the route as Atlas holds it */
    std::string name;
    int points_in = 0;
    int named = 0;

    /* what the device gets */
    std::string dev_name;
    bool name_cut = false;
    std::size_t name_bytes = 0;                /* the whole name's size (the preview says "was 31 bytes") */
    int labels_cut = 0;                        /* point names cut to 12 bytes */
    int repeats_merged = 0;                    /* consecutive points at the same position (1e-7 degree) made one */
    int points_sent = 0;
    int points_dropped = 0;                    /* by the fit */
    double max_dev_m = 0;                      /* the fit's largest distance of a dropped point from the kept line */
    int announce = 0;                          /* points with the announce flag */
    double length_m = 0;                       /* of the points sent, on the device's sphere (it reports the same) */
    double longest_leg_m = 0;
    int longest_leg = -1;                      /* index in points of the longest leg's first point */

    /* the device's room */
    int slots_free = 0;                        /* max_rt minus the routes it holds (HELLO rt_count or the listing, the larger) */
    std::uint64_t bytes_needed = 0;            /* points x 21 + 40 (the firmware's own estimate) */
    std::uint32_t free_bytes = 0;
    bool list_complete = true;
    bool same_on_device = false;               /* a listed route has the same name and point count */

    /* the upload */
    RouteHeader header;                        /* id from the id rule, flags 0, corridor 0, npoints, length 0, dev_name */
    std::vector<RoutePointRec> points;
    std::uint32_t crc = 0;
    std::size_t max_frame = kMaxBody;
    int requests = 0;                          /* RT_BEGIN + the RT_POINTS chunks + RT_END */

    bool ok() const { return problem == RoutePlanProblem::None; }
    bool has_notices() const { return name_cut || labels_cut > 0 || repeats_merged > 0 || points_dropped > 0; }
};

/* route: as stored in Atlas. device_routes: the device's routes, all of them (RT_LIST). */
RoutePlan plan_route_send(const Route &route, const std::vector<RouteEntry> &device_routes, const RouteDeviceInfo &dev,
                          bool list_complete = true);
std::uint32_t route_base_id(const std::string &dev_name, int npoints, double lat0, double lon0);

/* What the client takes to upload a route. It can only be made by confirm(), called when the user has pressed the final button of
 * the preview: no other way leads to a route write. */
class ConfirmedRouteSend {
public:
    const RouteHeader &header() const { return header_; }
    const std::vector<RoutePointRec> &points() const { return points_; }
    std::uint32_t crc() const { return crc_; }
    std::size_t max_frame() const { return max_frame_; }
private:
    ConfirmedRouteSend() = default;
    friend std::optional<ConfirmedRouteSend> confirm(const RoutePlan &plan);
    RouteHeader header_;
    std::vector<RoutePointRec> points_;
    std::uint32_t crc_ = 0;
    std::size_t max_frame_ = kMaxBody;
};
/* Nothing (no object) when the plan has a problem, the listing was not complete, the id is 0 or has bit 31, the header or a record is
 * not valid, the point count does not match, or the CRC does not match the records. */
std::optional<ConfirmedRouteSend> confirm(const RoutePlan &plan);

} // namespace navlink
} // namespace atlas

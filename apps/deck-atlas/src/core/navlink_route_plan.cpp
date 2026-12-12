/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes: the route upload plan (see navlink_route_plan.hpp).
 */
#include "navlink_route_plan.hpp"

#include "routes_fit.hpp"

#include <algorithm>
#include <cmath>

namespace atlas {
namespace navlink {

static_assert(kRtNameMax == kDevRouteNameBytes, "the route name limit is NAVLINK.md 5.4's, in routes_model.hpp");
static_assert(kRtLabelMax == kDevPointLabelBytes, "the point label limit is NAVLINK.md 5.4's, in routes_model.hpp");
static_assert(kRtPointFixed - 1 + kRtLabelMax == kDevPointBytes,
              "a stored point is 21 bytes (NAVLINK.md 6.3): lat, lon, flags (9) and a fixed 12 byte label (no length byte)");

RouteDeviceInfo route_device_info(const Hello &h)
{
    RouteDeviceInfo d;
    d.routes = firmware_has_routes(h);
    d.max_rt = h.max_rt > 0 ? h.max_rt : kDevRoutesDefault;
    d.max_pts = h.max_pts > 0 ? h.max_pts : kDevRoutePointsDefault;
    d.rt_count = h.rt_count;
    d.free_bytes = h.free_bytes;
    d.max_frame = h.max_frame >= 16 && h.max_frame < kMaxBody ? h.max_frame : kMaxBody;
    d.fw = h.fw;
    return d;
}

bool firmware_has_routes(const Hello &h) { return (h.features & kFeatRoutes) != 0; }

std::uint32_t route_base_id(const std::string &dev_name, int npoints, double lat0, double lon0)
{
    const long long la = std::llround(lat0 * 1e5), lo = std::llround(lon0 * 1e5);
    const std::string s = "atlas-route:" + dev_name + ":" + std::to_string(npoints) + ":" + std::to_string(la) + ":" + std::to_string(lo);
    const std::uint32_t id = crc32(reinterpret_cast<const std::uint8_t *>(s.data()), s.size()) & 0x7FFFFFFFu;
    return id == 0 ? 1 : id;
}

namespace {

RoutePoint at_e7(const RoutePoint &p)
{
    RoutePoint q = p;
    q.lat = to_e7(p.lat) / 1e7;
    q.lon = to_e7(p.lon) / 1e7;
    return q;
}

} // namespace

RoutePlan plan_route_send(const Route &route, const std::vector<RouteEntry> &device_routes, const RouteDeviceInfo &dev, bool list_complete)
{
    RoutePlan plan;
    plan.list_complete = list_complete;
    plan.max_frame = dev.max_frame >= 16 && dev.max_frame <= kMaxBody ? dev.max_frame : kMaxBody;
    plan.free_bytes = dev.free_bytes;
    plan.name = clean_route_name(route.name);
    plan.points_in = route.size();
    plan.named = named_points(route);
    const DeviceText dn = device_route_name(plan.name);
    plan.dev_name = dn.text;
    plan.name_cut = dn.cut;
    plan.name_bytes = dn.bytes;
    const int held = std::max(dev.rt_count, static_cast<int>(device_routes.size()));
    plan.slots_free = std::max(0, dev.max_rt - held);
    auto problem = [&](RoutePlanProblem p) {
        if (plan.problem == RoutePlanProblem::None) plan.problem = p;
    };
    if (!dev.routes) problem(RoutePlanProblem::NoRoutes);
    if (!list_complete) problem(RoutePlanProblem::ListIncomplete);
    if (plan.dev_name.empty()) problem(RoutePlanProblem::NoName);

    /* positions, then repeats merged at the device's precision (a name moves to the point that stays) */
    Route work;
    work.name = plan.name;
    for (std::size_t i = 0; i < route.pts.size(); ++i) {
        const RoutePoint &p = route.pts[i];
        if (!route_point_valid(p)) {
            if (plan.bad_point < 0) plan.bad_point = static_cast<int>(i);
            continue;
        }
        RoutePoint q = at_e7(p);
        q.name = clean_route_name(p.name);
        if (!work.pts.empty() && work.pts.back().lat == q.lat && work.pts.back().lon == q.lon) {
            ++plan.repeats_merged;
            if (!work.pts.back().named() && q.named()) work.pts.back().name = q.name;
            continue;
        }
        work.pts.push_back(std::move(q));
    }
    if (plan.bad_point >= 0) problem(RoutePlanProblem::BadPoint);
    if (work.size() < 2) {
        problem(RoutePlanProblem::TooFewPoints);
        return plan;
    }

    /* the device's per-route limit */
    const FitResult fit = fit_route(work, dev.max_pts);
    if (!fit.ok()) {
        problem(fit.error == FitError::TooManyNamed ? RoutePlanProblem::TooManyNamed : RoutePlanProblem::TooFewPoints);
        return plan;
    }
    plan.points_dropped = fit.dropped;
    plan.max_dev_m = fit.max_dev_m;
    const Route &sent = fit.route;
    plan.points_sent = sent.size();

    /* the records */
    plan.points.reserve(sent.pts.size());
    for (std::size_t i = 0; i < sent.pts.size(); ++i) {
        const RoutePoint &p = sent.pts[i];
        RoutePointRec rec;
        rec.lat = to_e7(p.lat);
        rec.lon = to_e7(p.lon);
        const DeviceText label = device_point_label(p.name);
        rec.label = label.text;
        if (label.cut) ++plan.labels_cut;
        if (!rec.label.empty() && i > 0 && i + 1 < sent.pts.size()) {
            rec.flags = kRtFlagAnnounce;
            ++plan.announce;
        }
        if (!route_point_rec_valid(rec)) problem(RoutePlanProblem::BadPoint);   /* not reached: positions and names are checked above */
        plan.points.push_back(std::move(rec));
    }

    /* the legs, as the device measures them */
    for (std::size_t i = 1; i < sent.pts.size(); ++i) {
        const double leg = device_leg_m(sent.pts[i - 1], sent.pts[i]);
        plan.length_m += leg;
        if (leg > plan.longest_leg_m) {
            plan.longest_leg_m = leg;
            plan.longest_leg = static_cast<int>(i - 1);
        }
    }
    if (plan.longest_leg_m > kDevLegMaxM) problem(RoutePlanProblem::LegTooLong);

    /* the device's room */
    plan.bytes_needed = static_cast<std::uint64_t>(plan.points.size()) * kDevPointBytes + kDevRouteOverheadBytes;
    if (plan.slots_free <= 0) problem(RoutePlanProblem::NoSlot);
    if (plan.bytes_needed > dev.free_bytes) problem(RoutePlanProblem::NoSpace);

    /* the id, the header, the CRC, the requests */
    std::vector<std::uint32_t> taken;
    taken.reserve(device_routes.size());
    for (const RouteEntry &e : device_routes) {
        taken.push_back(e.id);
        if (e.name == plan.dev_name && e.npoints == plan.points.size()) plan.same_on_device = true;
    }
    plan.header.id = free_id(route_base_id(plan.dev_name, plan.points_sent, sent.pts[0].lat, sent.pts[0].lon), taken);
    plan.header.flags = 0;
    plan.header.corridor = 0;
    plan.header.npoints = static_cast<std::uint16_t>(std::min<std::size_t>(plan.points.size(), 0xFFFF));
    plan.header.length_m = 0;
    plan.header.name = plan.dev_name;
    plan.crc = route_points_crc(plan.points);
    const std::size_t max_payload = plan.max_frame - 4;
    int chunks = 0;
    for (std::size_t at = 0; at < plan.points.size();) {
        const std::size_t n = rt_points_fit(plan.points, at, max_payload);
        if (n == 0) break;
        at += n;
        ++chunks;
    }
    plan.requests = 2 + chunks;
    return plan;
}

std::optional<ConfirmedRouteSend> confirm(const RoutePlan &plan)
{
    if (!plan.ok() || !plan.list_complete) return std::nullopt;
    if (plan.header.id == 0 || (plan.header.id & 0x80000000u) != 0) return std::nullopt;
    if (!route_header_valid(plan.header) || plan.header.npoints != plan.points.size() || plan.points.size() < 2) return std::nullopt;
    for (const RoutePointRec &p : plan.points)
        if (!route_point_rec_valid(p)) return std::nullopt;
    if (route_points_crc(plan.points) != plan.crc) return std::nullopt;
    ConfirmedRouteSend c;
    c.header_ = plan.header;
    c.points_ = plan.points;
    c.crc_ = plan.crc;
    c.max_frame_ = plan.max_frame;
    return c;
}

} // namespace navlink
} // namespace atlas

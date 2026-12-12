/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Follow route: the follow plan and the controls (see navlink_follow_plan.hpp).
 */
#include "navlink_follow_plan.hpp"

#include <algorithm>
#include <cmath>

namespace atlas {
namespace navlink {

bool firmware_has_nav(const Hello &h) { return (h.features & kFeatNav) != 0; }

bool follow_length_matches(std::uint32_t device_m, double atlas_m)
{
    if (!(atlas_m >= 0)) return false;
    const double tol = std::max(10.0, atlas_m * 0.01);
    return std::fabs(static_cast<double>(device_m) - atlas_m) <= tol;
}

namespace {

/* Atlas's id rule (navlink_route_plan.cpp): the base id, then + 1 while the device held the id, at most once per route it held. */
bool follows_id_rule(std::uint32_t id, std::uint32_t base, std::size_t held)
{
    if (base == 0) return false;
    std::uint32_t at = base;
    for (std::size_t step = 0; step <= held; ++step) {
        if (id == at) return true;
        at = (at + 1) & 0x7FFFFFFFu;
        if (at == 0) at = 1;
    }
    return false;
}

} // namespace

FollowPlan plan_follow(const FollowRoute &route, const DeviceRouteList &routes, const NavStateRead &nav, const Hello &hello,
                       const FollowOptions &options)
{
    FollowPlan plan;
    plan.options = options;

    /* the copy Atlas would send now: the same name cut, merge and fit as Send to BLE GPS, against no listed route (its base id) */
    {
        RouteDeviceInfo info = route_device_info(hello);
        info.routes = true;
        const RoutePlan copy = plan_route_send(route.route, std::vector<RouteEntry>(), info, true);
        plan.dev_name = copy.dev_name;
        plan.points = static_cast<int>(copy.points.size());
        plan.length_m = copy.length_m;
        plan.base_id = copy.points.size() >= 2 ? copy.header.id : 0;
    }

    /* what the device does now (not blocking) */
    plan.warn.nav_known = nav.known;
    if (nav.known && nav.state.active()) {
        plan.warn.replaces = true;
        plan.warn.current = nav.state;
        if (nav.state.mode == kNavModeRoute)
            for (const RouteEntry &e : routes.items)
                if (e.id == nav.state.route_id) {
                    plan.warn.current_name = e.name;
                    break;
                }
    }
    plan.warn.no_fix = nav.fix == GpsFix::No || (nav.known && nav.state.active() && !nav.state.gps_ok());

    auto problem = [&](FollowProblem p) {
        if (plan.problem == FollowProblem::None) plan.problem = p;
    };
    if (!firmware_has_routes(hello)) problem(FollowProblem::NoRoutes);
    if (!firmware_has_nav(hello)) problem(FollowProblem::NoNavigation);
    if (routes.busy) problem(FollowProblem::Busy);
    if (!routes.complete) problem(FollowProblem::ListIncomplete);
    if (plan.problem != FollowProblem::None) return plan;

    /* 1. the id saved at the send */
    if (route.sent_id != 0) {
        for (const RouteEntry &e : routes.items) {
            if (e.id != route.sent_id) continue;
            FollowCandidate c;
            c.entry = e;
            c.sent_here = true;
            c.atlas_id = follows_id_rule(e.id, plan.base_id, routes.items.size());
            plan.candidates.push_back(c);
            plan.match = 0;
            plan.matched_by_id = true;
            plan.copy_differs = e.name != plan.dev_name || e.npoints != plan.points || !follow_length_matches(e.length_m, plan.length_m);
            break;
        }
    }

    /* 2. by name, points and length */
    if (!plan.matched_by_id && plan.points >= 2) {
        for (const RouteEntry &e : routes.items) {
            if (e.name != plan.dev_name || e.npoints != plan.points || !follow_length_matches(e.length_m, plan.length_m)) continue;
            FollowCandidate c;
            c.entry = e;
            c.atlas_id = follows_id_rule(e.id, plan.base_id, routes.items.size());
            plan.candidates.push_back(c);
        }
        std::stable_sort(plan.candidates.begin(), plan.candidates.end(),
                         [](const FollowCandidate &a, const FollowCandidate &b) { return a.atlas_id && !b.atlas_id; });
        if (plan.candidates.size() == 1) {
            plan.match = 0;
        } else if (plan.candidates.size() > 1 && options.chosen != 0) {
            for (std::size_t i = 0; i < plan.candidates.size(); ++i)
                if (plan.candidates[i].entry.id == options.chosen) plan.match = static_cast<int>(i);
        }
    }
    if (plan.candidates.empty()) {
        problem(FollowProblem::NotOnDevice);
        return plan;
    }
    if (plan.match < 0) return plan;   /* several: the user picks */

    /* the request */
    const RouteEntry &m = plan.candidates[static_cast<std::size_t>(plan.match)].entry;
    plan.request.id = m.id;
    plan.request.reverse = options.reverse;
    plan.request.start = options.start;
    plan.payload = nav_route_payload(plan.request);
    plan.warn.same_route = plan.warn.replaces && plan.warn.current.mode == kNavModeRoute && plan.warn.current.route_id == m.id;
    return plan;
}

std::optional<ConfirmedFollow> confirm(const FollowPlan &plan)
{
    if (!plan.ok() || plan.needs_choice()) return std::nullopt;
    const RouteEntry *m = plan.matched();
    if (!m || m->id == 0 || m->id != plan.request.id) return std::nullopt;
    if (plan.request.start != NavStart::NearestLeg && plan.request.start != NavStart::FirstPoint) return std::nullopt;
    const Bytes again = nav_route_payload(plan.request);
    if (again.size() != kNavRoutePayload || again != plan.payload) return std::nullopt;
    ConfirmedFollow c;
    c.request_ = plan.request;
    c.payload_ = plan.payload;
    return c;
}

bool control_available(NavOp op, const NavStateRead &nav)
{
    if (!nav_op_valid(static_cast<std::uint8_t>(op))) return false;
    if (op == NavOp::Stop) return true;
    if (!nav.known || !nav.state.active()) return false;
    const NavState &s = nav.state;
    const bool route = s.mode == kNavModeRoute;
    switch (op) {
    case NavOp::Pause: return !s.paused();
    case NavOp::Resume: return s.paused();
    case NavOp::Next: return route && static_cast<unsigned>(s.leg) + 1u < s.legs;
    case NavOp::Previous: return route && s.leg > 0;
    case NavOp::Reverse: return route;
    case NavOp::Stop: return true;
    }
    return false;
}

std::optional<ConfirmedControl> press_control(NavOp op, const NavStateRead &nav)
{
    if (!control_available(op, nav)) return std::nullopt;
    ConfirmedControl c;
    c.op_ = op;
    return c;
}

} // namespace navlink
} // namespace atlas

/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Follow route (0.8.0, phase A): the follow plan and the navigation controls. A pure function that decides, before anything
 * is written, which of the BLE GPS's routes "follow this Atlas route" means, whether the device can do it, what it is doing now, and
 * the exact NAV_ROUTE request that the Follow button would write. The preview (phase B) shows this; the user confirms with Follow;
 * only confirm() makes the ConfirmedFollow the client (navlink_client.hpp) writes from. The six controls go the same way: only
 * press_control(), called when the user presses one, makes the ConfirmedControl the client writes NAV_CTRL from. No Bluetooth, no
 * LVGL, no file, no clock.
 *
 * The owner's rulings (docs/decisions.md, "Follow route, phase A"): follow a route the device already holds, never upload or change
 * one here (Send to BLE GPS does that); always previewed and confirmed: nothing starts before Follow; Direction Forward or Reverse;
 * Start at Nearest leg (the default) or First point (an explicit leg is not offered); controls Pause, Resume, Next point, Previous
 * point, Reverse and Stop, Stop always possible; no go-to, no status stream; nothing stored on the device is ever changed or deleted
 * (NAV_ROUTE and NAV_CTRL change what the device does, never what it keeps: lib/navlink/navlink.cpp navRoute and navCtrl).
 *
 * WHICH ROUTE ON THE DEVICE (NAV_ROUTE names a device route by its id):
 *   1. the id this deck's last send of the route got (the upload's id, kept in settings.conf since 0.8.0), when the device lists it;
 *   2. else every listed route with the name, the point count and the length (within max(10 m, 1 %)) of the copy Atlas would send now
 *      (navlink_route_plan.hpp: the same name cut, merge and fit). One: that one. Several: the user picks ("Which route?"), the plan
 *      lists them, the one sent from this deck first, then those whose id follows Atlas's id rule, then the device's order. None: the
 *      route is not on the device ("Send it first").
 * The device's route list must be complete (the listing read to its total): a match against part of a list could miss the copy meant.
 */
#pragma once

#include "navlink_codec.hpp"
#include "navlink_route_plan.hpp"
#include "routes_model.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace atlas {
namespace navlink {

/* The Atlas route to follow. */
struct FollowRoute {
    Route route;                         /* as Atlas holds it now */
    std::uint32_t sent_id = 0;           /* the id its last send from this deck got on the BLE GPS (settings.hpp sent_route_gps_id); 0 unknown */
};

/* The device's routes as the client listed them (list_routes). */
struct DeviceRouteList {
    std::vector<RouteEntry> items;
    bool complete = false;               /* read to its total (RouteListResult::complete()) */
    bool busy = false;                   /* a read was answered BUSY to the end: another app is connected */
};

/* What Atlas knows of the device's fix. The nav state's own bit says it only while the device navigates (the firmware's engine sets
 * it while active; an idle device answers 0 whatever its fix), so the caller passes what its position stream from the BLE GPS says. */
enum class GpsFix { Unknown, Yes, No };

/* NAV_STATE_GET's answer, or nothing (not read, or the read failed). */
struct NavStateRead {
    bool known = false;
    NavState state;
    GpsFix fix = GpsFix::Unknown;
};

/* What HELLO says about following: route feature (bit 1) and navigation feature (bit 2). */
bool firmware_has_nav(const Hello &h);

/* The user's choices on the preview. */
struct FollowOptions {
    bool reverse = false;                       /* Direction: Forward or Reverse */
    NavStart start = NavStart::NearestLeg;      /* Start at: Nearest leg (the default) or First point */
    std::uint32_t chosen = 0;                   /* "Which route?": the device id the user picked among the candidates; 0 none */
};

enum class FollowProblem {
    None,
    NoRoutes,            /* the firmware has no route feature (HELLO bit 1) */
    NoNavigation,        /* the firmware has no navigation feature (HELLO bit 2) */
    Busy,                /* another app is connected to the BLE GPS */
    ListIncomplete,      /* the device's route list was not read to its end */
    NotOnDevice,         /* no listed route is this one: send it first */
};

struct FollowCandidate {
    RouteEntry entry;                    /* as the device lists it */
    bool sent_here = false;              /* its id is the one this deck's last send got (settings.conf) */
    bool atlas_id = false;               /* its id follows Atlas's id rule for this route: sent by Atlas, earlier or from another deck */
};

/* Not blocking: what the preview says before Follow. */
struct FollowWarnings {
    bool nav_known = false;              /* the device's navigation state was read */
    bool replaces = false;               /* it navigates now: following this route replaces that */
    NavState current;                    /* what it navigates now (replaces) */
    std::string current_name;            /* the listed name of the route it follows now; "" for a go-to or an id it does not list */
    bool same_route = false;             /* it follows this very copy now: Follow starts it again with the options chosen */
    bool no_fix = false;                 /* the BLE GPS has no fix: it joins the route at its first fix */
};

struct FollowPlan {
    FollowProblem problem = FollowProblem::None;

    /* the copy Atlas would send now (for the match by name, points and length) */
    std::string dev_name;
    int points = 0;
    double length_m = 0;
    std::uint32_t base_id = 0;           /* Atlas's id rule for that copy (navlink_route_plan.hpp); 0 when the route cannot be sent */

    /* the device's routes that are this one */
    std::vector<FollowCandidate> candidates;
    int match = -1;                      /* index into candidates; -1 none, or several and none chosen yet */
    bool matched_by_id = false;          /* the id saved at the send found it */
    bool copy_differs = false;           /* the matched copy's name, points or length are not the route's now (changed since the send) */

    FollowWarnings warn;
    FollowOptions options;

    /* exactly what Follow writes: NAV_ROUTE (type kNavRoute) with this payload; the client adds the sequence number */
    NavRouteRequest request;
    Bytes payload;                       /* nav_route_payload(request), 8 bytes; empty without a match */

    bool ok() const { return problem == FollowProblem::None && match >= 0 && payload.size() == kNavRoutePayload; }
    bool needs_choice() const { return problem == FollowProblem::None && match < 0 && candidates.size() > 1; }
    const RouteEntry *matched() const { return match >= 0 && static_cast<std::size_t>(match) < candidates.size() ? &candidates[static_cast<std::size_t>(match)].entry : nullptr; }
};

/* route: the Atlas route and its saved id. routes: the device's listing. nav: NAV_STATE_GET (may be unknown). hello: the last HELLO. */
FollowPlan plan_follow(const FollowRoute &route, const DeviceRouteList &routes, const NavStateRead &nav, const Hello &hello,
                       const FollowOptions &options);
/* The tolerance of the match by length: max(10 m, 1 %) of the length Atlas computes. */
bool follow_length_matches(std::uint32_t device_m, double atlas_m);

/* What the client takes to start following. It can only be made by confirm(), called when the user has pressed Follow: no other way
 * leads to a NAV_ROUTE write. */
class ConfirmedFollow {
public:
    const NavRouteRequest &request() const { return request_; }
    const Bytes &payload() const { return payload_; }
private:
    ConfirmedFollow() = default;
    friend std::optional<ConfirmedFollow> confirm(const FollowPlan &plan);
    NavRouteRequest request_;
    Bytes payload_;
};
/* Nothing (no object) when the plan has a problem, needs a choice, has no match, or its request does not encode to its payload. */
std::optional<ConfirmedFollow> confirm(const FollowPlan &plan);

/* The controls. Which ones the device takes now (the firmware's navCtrl answers BAD_STATE otherwise): Pause while it navigates and is
 * not paused, Resume while paused, Next point and Previous point while it follows a route and such a point exists, Reverse while it
 * follows a route. Stop always (an idle device answers it OK), also when the state is unknown. */
bool control_available(NavOp op, const NavStateRead &nav);

/* What the client takes to send one control. It can only be made by press_control(), called when the user presses that control: no
 * other way leads to a NAV_CTRL write. */
class ConfirmedControl {
public:
    NavOp op() const { return op_; }
private:
    ConfirmedControl() = default;
    friend std::optional<ConfirmedControl> press_control(NavOp op, const NavStateRead &nav);
    NavOp op_ = NavOp::Stop;
};
/* Nothing when control_available() says no or the op is not one of the six. */
std::optional<ConfirmedControl> press_control(NavOp op, const NavStateRead &nav);

} // namespace navlink
} // namespace atlas

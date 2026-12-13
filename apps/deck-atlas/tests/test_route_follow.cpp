/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests, Follow route (0.8.0, phase B): the words of the pages (core/route_follow_model.hpp). The preview (artboard B) with the
 * defaults, each amber warning (what the device follows now in its own numbering, a go-to, this very copy, a copy changed since the send,
 * no fix, the state not read) and the neutral line; every blocked preview (artboard F: not on the device, firmware without navigation,
 * busy, the list not read to its end, the link lost while reading): Follow off, Back, the reason, no choice; "Which route?" (C); the
 * dialog Follow ends with (D: started from the nearest leg or the first point, no answer, nothing started) and never an "again"; the
 * controls sheet (E: following, paused, a go-to, not navigating, the state unknown with Stop still there, a control on its way); what a
 * control's answer says; the fix from Atlas's own position stream.
 */
#include "check.hpp"

#include "navlink_follow_plan.hpp"
#include "route_follow_model.hpp"

#include <cmath>

using namespace atlas;
using namespace atlas::navlink;
using namespace atlas::rfollow;

namespace {

/* a route of n points on a meridian in the open sea, 0.001 degree (111 m) apart */
Route mk(const std::string &name, int n)
{
    Route r;
    r.name = name;
    for (int i = 0; i < n; ++i) {
        RoutePoint p;
        p.lat = 12.3 + 0.001 * i;
        p.lon = 65.4;
        r.pts.push_back(p);
    }
    return r;
}

Hello hello_nav(std::uint32_t features = 0x35F)
{
    Hello h;
    h.ver = 1;
    h.max_frame = 240;
    h.features = features;
    h.max_rt = 16;
    h.max_pts = 1000;
    h.fw = "0.11.0";
    return h;
}

/* the device's entry of the copy Atlas would send (name, points, length as the plan computes them) */
RouteEntry copy_of(const Route &r, std::uint32_t id)
{
    const FollowPlan p = plan_follow(FollowRoute{r, 0}, DeviceRouteList{}, NavStateRead{}, hello_nav(), FollowOptions{});
    RouteEntry e;
    e.id = id ? id : p.base_id;
    e.name = p.dev_name;
    e.npoints = static_cast<std::uint16_t>(p.points);
    e.length_m = static_cast<std::uint32_t>(std::llround(p.length_m));
    return e;
}

RouteEntry other(std::uint32_t id, const std::string &name, int n, std::uint32_t len)
{
    RouteEntry e;
    e.id = id;
    e.name = name;
    e.npoints = static_cast<std::uint16_t>(n);
    e.length_m = len;
    return e;
}

DeviceRouteList list_of(std::vector<RouteEntry> items, bool complete = true, bool busy = false)
{
    DeviceRouteList l;
    l.items = std::move(items);
    l.complete = complete;
    l.busy = busy;
    return l;
}

NavStateRead idle(GpsFix fix = GpsFix::Unknown)
{
    NavStateRead n;
    n.known = true;
    n.fix = fix;
    return n;
}

NavStateRead on_route(std::uint32_t id, std::uint16_t leg, std::uint16_t legs, bool paused = false)
{
    NavStateRead n;
    n.known = true;
    n.state.flags = static_cast<std::uint8_t>(0x05 | (paused ? 0x02 : 0));
    n.state.mode = kNavModeRoute;
    n.state.route_id = id;
    n.state.leg = leg;
    n.state.legs = legs;
    return n;
}

bool has(const std::string &h, const std::string &n) { return h.find(n) != std::string::npos; }

} // namespace

void test_route_follow()
{
    const Route t13 = mk("T13 test route", 3);
    const RouteEntry dev = copy_of(t13, 0);
    const Reading fine;

    /* ---- the preview with the defaults: Forward, Nearest leg; nothing amber; the neutral line; Cancel first ---- */
    {
        const FollowPlan p = plan_follow(FollowRoute{t13, 0}, list_of({other(0x3001, "Ridge walk", 7, 1800), dev}), idle(), hello_nav(), FollowOptions{});
        CHECK(p.ok());
        const Preview v = preview(p, "T13 test route", fine, Units::Km);
        CHECK_EQ(v.head, std::string("Follow on the BLE GPS"));
        CHECK_EQ(v.rows.size(), 2u);
        CHECK_EQ(v.rows[0].name, std::string("Route"));
        CHECK_EQ(v.rows[0].value, std::string("T13 test route"));
        CHECK_EQ(v.rows[1].name, std::string("On the BLE GPS"));
        CHECK_EQ(v.rows[1].value, std::string("3 points, 0.2 km"));
        CHECK(v.rows[1].tone == t114::Tone::Normal);   /* a plain value: white, never green */
        CHECK(!v.blocked && v.choices && v.can_follow);
        CHECK(v.warnings.empty());
        CHECK_EQ(v.neutral, std::string("Nothing stored on the device is changed or removed."));
        CHECK_EQ(v.footer, std::string("Nothing starts before Follow"));
        CHECK_EQ(v.left, std::string("Cancel"));
        CHECK(p.options.start == NavStart::NearestLeg && !p.options.reverse);
        /* miles */
        CHECK(has(preview(p, "T13 test route", fine, Units::Mi).rows[1].value, " mi"));
    }

    /* ---- the amber warnings: what the device follows now, in its own numbering (point leg + 1 of legs) ---- */
    {
        const FollowPlan p = plan_follow(FollowRoute{t13, 0}, list_of({other(0x3001, "Harbour loop", 9, 4200), dev}), on_route(0x3001, 2, 9), hello_nav(),
                                         FollowOptions{});
        const Preview v = preview(p, "T13 test route", fine, Units::Km);
        CHECK(v.can_follow);
        CHECK_EQ(v.warnings.size(), 1u);
        CHECK_EQ(v.warnings[0], std::string("The BLE GPS follows Harbour loop now (point 3 of 9). Follow replaces it. Nothing stored on the device is changed "
                                            "or removed."));
        CHECK(v.neutral.empty());   /* the amber line says it */
    }
    {   /* a route it does not list */
        const FollowPlan p = plan_follow(FollowRoute{t13, 0}, list_of({dev}), on_route(0x7777, 0, 4), hello_nav(), FollowOptions{});
        const Preview v = preview(p, "T13 test route", fine, Units::Km);
        CHECK_EQ(v.warnings.size(), 1u);
        CHECK(has(v.warnings[0], "follows another route now (point 1 of 4). Follow replaces it."));
    }
    {   /* this very copy */
        const FollowPlan p = plan_follow(FollowRoute{t13, 0}, list_of({dev}), on_route(dev.id, 1, 3), hello_nav(), FollowOptions{});
        const Preview v = preview(p, "T13 test route", fine, Units::Km);
        CHECK(p.warn.same_route);
        CHECK_EQ(v.warnings.size(), 1u);
        CHECK(has(v.warnings[0], "follows T13 test route now (point 2 of 3). Follow starts it again"));
    }
    {   /* a go-to started on the device */
        NavStateRead g;
        g.known = true;
        g.state.flags = 0x05;
        g.state.mode = kNavModeGoto;
        g.state.legs = 1;
        const Preview v = preview(plan_follow(FollowRoute{t13, 0}, list_of({dev}), g, hello_nav(), FollowOptions{}), "T13 test route", fine, Units::Km);
        CHECK_EQ(v.warnings.size(), 1u);
        CHECK(has(v.warnings[0], "going to a point now. Follow replaces it."));
    }
    {   /* the state could not be read (not blocking), and no fix (not blocking): two lines, the neutral one stays */
        NavStateRead unk;
        unk.fix = GpsFix::No;
        const FollowPlan p = plan_follow(FollowRoute{t13, 0}, list_of({dev}), unk, hello_nav(), FollowOptions{});
        const Preview v = preview(p, "T13 test route", fine, Units::Km);
        CHECK(v.can_follow);
        CHECK_EQ(v.warnings.size(), 2u);
        CHECK_EQ(v.warnings[0], std::string(txt::kFollowNavUnknown));
        CHECK_EQ(v.warnings[1], std::string("The BLE GPS has no GPS fix yet: it joins the route at its first fix."));
        CHECK(!v.neutral.empty());
    }
    {   /* the copy found by the saved id is not the route as it is now */
        RouteEntry changed = dev;
        changed.id = 0x4444;
        changed.npoints = 4;
        const FollowPlan p = plan_follow(FollowRoute{t13, 0x4444}, list_of({changed}), idle(), hello_nav(), FollowOptions{});
        CHECK(p.matched_by_id && p.copy_differs);
        const Preview v = preview(p, "T13 test route", fine, Units::Km);
        CHECK_EQ(v.rows[1].value.substr(0, 8), std::string("4 points"));
        CHECK_EQ(v.warnings.size(), 1u);
        CHECK(has(v.warnings[0], "changed in Atlas after it was sent"));
    }

    /* ---- blocked (artboard F): Follow off, Back, the reason; no choice, no warning ---- */
    {
        const FollowPlan p = plan_follow(FollowRoute{mk("Dune walk to the lighthouse", 9), 0}, list_of({dev}), idle(), hello_nav(), FollowOptions{});
        const Preview v = preview(p, "Dune walk to the lighthouse", fine, Units::Km);
        CHECK(v.blocked && !v.can_follow && !v.choices);
        CHECK_EQ(v.rows[1].value, std::string("not found"));
        CHECK(v.rows[1].tone == t114::Tone::Warn);
        CHECK_EQ(v.problem, std::string("This route is not on the BLE GPS. Send it first (Send to BLE GPS), then follow it."));
        CHECK_EQ(v.left, std::string("Back"));
        CHECK_EQ(v.footer, std::string("Nothing starts before Follow"));
        CHECK(v.warnings.empty() && v.neutral.empty());
    }
    {
        Reading r;
        r.fw = "0.4.2";
        const FollowPlan p = plan_follow(FollowRoute{t13, 0}, DeviceRouteList{}, NavStateRead{}, hello_nav(0x35F & ~kFeatNav), FollowOptions{});
        const Preview v = preview(p, "T13 test route", r, Units::Km);
        CHECK(v.blocked && !v.can_follow);
        CHECK_EQ(v.problem, std::string("Firmware too old for navigation"));
        CHECK_EQ(v.problem_detail, std::string("This BLE GPS has firmware 0.4.2. Update its firmware to follow routes."));
        CHECK_EQ(v.rows[1].value, std::string("not read"));
        CHECK(v.rows[1].tone == t114::Tone::Muted);
    }
    {
        const Preview v = preview(plan_follow(FollowRoute{t13, 0}, list_of({}, false, true), idle(), hello_nav(), FollowOptions{}), "T13 test route", fine, Units::Km);
        CHECK(v.blocked);
        CHECK_EQ(v.problem, std::string("The BLE GPS is busy: another app is connected"));
    }
    {
        const Preview v = preview(plan_follow(FollowRoute{t13, 0}, list_of({dev}, false), idle(), hello_nav(), FollowOptions{}), "T13 test route", fine, Units::Km);
        CHECK(v.blocked);
        CHECK_EQ(v.problem, std::string(txt::kFollowListIncomplete));
    }
    {
        Reading lost;
        lost.link_lost = true;
        const Preview v = preview(plan_follow(FollowRoute{t13, 0}, list_of({}, false), NavStateRead{}, hello_nav(), FollowOptions{}), "T13 test route", lost,
                                  Units::Km);
        CHECK(v.blocked && !v.can_follow);
        CHECK_EQ(v.problem, std::string("Link lost: nothing was started. Check the BLE GPS is on and connected, then try again."));
        CHECK_EQ(v.rows.size(), 2u);   /* no Copy line */
    }
    /* fix round 1: every lost link and every read that failed says the way forward */
    for (const char *t : {txt::kFollowLinkLost, txt::kNavLinkLost, txt::kNavStateUnknown, txt::kFollowListIncomplete})
        CHECK(has(t, "Check the BLE GPS is on and connected, then try again."));

    /* ---- Which route? (artboard C): the copies, an Atlas id first ---- */
    {
        const RouteEntry foreign = copy_of(t13, 0x5005);
        const FollowPlan p = plan_follow(FollowRoute{t13, 0}, list_of({foreign, dev}), idle(), hello_nav(), FollowOptions{});
        CHECK(p.needs_choice());
        const Which w = which(p, "", Units::Km);
        CHECK_EQ(w.text, std::string("The BLE GPS holds 2 routes called \"T13 test route\". Which one?"));
        CHECK_EQ(w.rows.size(), 2u);
        CHECK_EQ(w.rows[0].id, dev.id);
        CHECK_EQ(w.rows[0].label, std::string("T13 test route"));
        CHECK_EQ(w.rows[0].value, std::string("3 points"));
        CHECK_EQ(w.rows[0].detail, std::string("0.2 km \xC2\xB7 sent by Atlas, earlier or from another deck"));
        CHECK_EQ(w.rows[1].detail, std::string("0.2 km \xC2\xB7 copy, sent earlier or by another host"));
        CHECK_EQ(w.footer, std::string("Atlas never deletes: copies stay until you remove them on the device"));
        /* the choice makes the plan whole */
        FollowOptions o;
        o.chosen = 0x5005;
        const FollowPlan q = plan_follow(FollowRoute{t13, 0}, list_of({foreign, dev}), idle(), hello_nav(), o);
        CHECK(q.ok() && q.matched()->id == 0x5005u);
        const Preview qv = preview(q, "T13 test route", fine, Units::Km);
        CHECK(qv.can_follow);
        /* fix round 1: the card says which copy was chosen (its place on "Which route?") */
        CHECK_EQ(qv.rows.size(), 3u);
        CHECK_EQ(qv.rows[2].name, std::string("Copy"));
        CHECK_EQ(qv.rows[2].value, std::string("2 of 2"));
        o.chosen = dev.id;
        CHECK_EQ(preview(plan_follow(FollowRoute{t13, 0}, list_of({foreign, dev}), idle(), hello_nav(), o), "T13 test route", fine, Units::Km).rows[2].value,
                 std::string("1 of 2"));
    }

    /* ---- the dialog Follow ends with (artboard D): OK and Controls; never an "again" ---- */
    {
        NavWriteResult r;
        r.done = true;
        r.follow = true;
        r.leg = 2;
        r.leg_known = true;
        const Started s = started(r, "Harbour loop", 12, NavStart::NearestLeg);
        CHECK_EQ(s.title, std::string("Following"));
        CHECK_EQ(s.text, std::string("The BLE GPS follows Harbour loop from the nearest leg: point 3 of 12. Use its NAVIGATE page. Pause, skip and stop are in the "
                                     "Navigation controls."));
        CHECK(s.controls);
        r.leg = 0;
        CHECK(has(started(r, "Harbour loop", 12, NavStart::FirstPoint).text, "from the first point: point 1 of 12."));
    }
    {
        NavWriteResult r;
        r.outcome = Outcome::NoAnswer;
        r.sent = true;
        r.unknown = true;
        const Started s = started(r, "Harbour loop", 12, NavStart::NearestLeg);
        CHECK_EQ(s.title, std::string("No answer"));
        CHECK_EQ(s.text, std::string("Unknown whether it was done: check the BLE GPS."));
        CHECK(s.controls);
        CHECK(!has(s.text, "again") && !has(s.text, "Try"));
    }
    {
        NavWriteResult r;
        r.outcome = Outcome::LinkLost;
        Started s = started(r, "Harbour loop", 12, NavStart::NearestLeg);
        CHECK_EQ(s.title, std::string("Not started"));
        CHECK_EQ(s.text, std::string(txt::kFollowLinkLost));
        CHECK(!s.controls);
        r.outcome = Outcome::NotFound;
        CHECK(has(started(r, "x", 3, NavStart::NearestLeg).text, "no longer holds this route"));
        r.outcome = Outcome::Busy;
        CHECK_EQ(started(r, "x", 3, NavStart::NearestLeg).text, std::string(txt::kFollowBusy));
        r.outcome = Outcome::DeviceError;
        r.status = 3;
        CHECK_EQ(started(r, "x", 3, NavStart::NearestLeg).text, std::string("The BLE GPS did not start it (status 3): nothing was started."));
    }

    /* ---- the controls sheet (artboard E) ---- */
    {
        NavStateRead n = on_route(0x3001, 1, 2);
        n.state.remaining_m = 120;
        CHECK_EQ(status_line(n.state, "T13 test route", Units::Km), std::string("Following T13 test route \xC2\xB7 point 2 of 2 \xC2\xB7 120 m to go"));
        /* the parts the page breaks the line between (never inside "120 m to go") */
        const std::vector<std::string> parts = status_parts(n.state, "T13 test route", Units::Km);
        CHECK_EQ(parts.size(), 3u);
        CHECK_EQ(parts[0], std::string("Following T13 test route"));
        CHECK_EQ(parts[1], std::string("point 2 of 2"));
        CHECK_EQ(parts[2], std::string("120 m to go"));
        const Sheet sh = sheet(Phase::Ready, n, "T13 test route", Units::Km, "");
        CHECK(sh.parts == parts);
        CHECK_EQ(sh.rows.size(), 6u);
        CHECK_EQ(sh.rows[0].label, std::string("Pause"));
        CHECK_EQ(sh.rows[1].label, std::string("Next point"));
        CHECK_EQ(sh.rows[2].label, std::string("Previous point"));
        CHECK_EQ(sh.rows[3].label, std::string("Reverse"));
        CHECK_EQ(sh.rows[4].label, std::string("Stop navigation"));
        CHECK_EQ(sh.rows[5].label, std::string("Back"));   /* fix round 1: Back the last, also under the controls */
        CHECK(sh.rows[0].on && !sh.rows[1].on && sh.rows[2].on && sh.rows[3].on && sh.rows[4].on && sh.rows[5].on);   /* the last point: no Next */
        CHECK(sh.rows[4].op == NavOp::Stop);
        for (int i = 0; i < 5; ++i) CHECK(!sh.rows[static_cast<std::size_t>(i)].back);
        CHECK(sh.rows[5].back);
        /* the highlight: Back until the user moves it (never a control); then the row the user chose, by its place */
        CHECK_EQ(sheet_focus(sh, -1), 5);
        CHECK_EQ(sheet_focus(sh, row_slot(sh.rows[3])), 3);
        CHECK_EQ(sheet_focus(sh, row_slot(sh.rows[1])), 1);   /* a dimmed row the user moved to stays highlighted */
        CHECK_EQ(row_slot(sh.rows[5]), 5);
    }
    {
        const NavStateRead n = on_route(0x3001, 0, 12, true);
        CHECK_EQ(status_line(n.state, "Harbour loop", Units::Km), std::string("Paused on Harbour loop \xC2\xB7 point 1 of 12"));
        const Sheet sh = sheet(Phase::Ready, n, "Harbour loop", Units::Km, "");
        CHECK_EQ(sh.rows[0].label, std::string("Resume"));
        CHECK(sh.rows[0].op == NavOp::Resume && sh.rows[0].on);
        CHECK(!sh.rows[2].on);   /* the first point: no Previous */
        CHECK(has(status_line(on_route(1, 0, 3).state, "", Units::Km), "Following a route \xC2\xB7 point 1 of 3"));
        /* Pause and Resume share their place: the user's Pause row is the Resume row once it is paused */
        CHECK_EQ(row_slot(sh.rows[0]), 0);
        CHECK_EQ(sheet_focus(sh, 0), 0);
        NavStateRead p = n;
        p.state.remaining_m = 2700;
        CHECK_EQ(status_line(p.state, "Lighthouse and dune path", Units::Km), std::string("Paused on Lighthouse and dune path \xC2\xB7 point 1 of 12 \xC2\xB7 2.7 km to go"));
    }
    {   /* a go-to: no route controls */
        NavStateRead g;
        g.known = true;
        g.state.flags = 0x05;
        g.state.mode = kNavModeGoto;
        g.state.legs = 1;
        g.state.distance_dm = 3500;
        CHECK_EQ(status_line(g.state, "", Units::Km), std::string("Going to a point \xC2\xB7 350 m to go"));
        const Sheet sh = sheet(Phase::Ready, g, "", Units::Km, "");
        CHECK(sh.rows[0].on && !sh.rows[1].on && !sh.rows[2].on && !sh.rows[3].on && sh.rows[4].on && sh.rows[5].back);
        g.state.flags = 0x07;   /* paused */
        CHECK_EQ(status_line(g.state, "", Units::Km), std::string("Paused \xC2\xB7 Going to a point \xC2\xB7 350 m to go"));
    }
    {   /* not navigating: the message and Back only */
        const Sheet sh = sheet(Phase::Ready, idle(), "", Units::Km, "");
        CHECK_EQ(sh.status, std::string("The BLE GPS is not navigating."));
        CHECK_EQ(sh.rows.size(), 1u);
        CHECK(sh.rows[0].back);
        CHECK_EQ(sh.rows[0].label, std::string("Back"));
        CHECK_EQ(sheet_focus(sh, 4), 0);   /* the user's Stop is gone: Back */
    }
    {   /* the state unknown: Stop is still offered; the highlight starts on Back (fix round 1), never on Stop */
        const Sheet sh = sheet(Phase::Unknown, NavStateRead{}, "", Units::Km, "");
        CHECK_EQ(sh.rows.size(), 2u);
        CHECK(sh.rows[0].op == NavOp::Stop && sh.rows[0].on && !sh.rows[0].back);
        CHECK(sh.rows[1].back);
        CHECK(sh.tone == t114::Tone::Warn);
        CHECK_EQ(sh.status, std::string("Could not read what the BLE GPS is doing now. Check the BLE GPS is on and connected, then try again."));
        CHECK(sh.parts.empty());
        CHECK_EQ(sheet_focus(sh, -1), 1);
        CHECK_EQ(sheet_focus(sh, 1), 1);   /* the user's Next is not there: Back */
        CHECK_EQ(sheet_focus(sh, 4), 0);
        CHECK_EQ(sheet(Phase::Ready, NavStateRead{}, "", Units::Km, "").rows.size(), 2u);
    }
    {   /* a control on its way: the rows wait (Back too); the link's words while the link comes; the state being read */
        const Sheet sh = sheet(Phase::Sending, on_route(1, 1, 4), "x", Units::Km, "");
        CHECK_EQ(sh.status, std::string("Sending to the BLE GPS..."));
        CHECK_EQ(sh.rows.size(), 6u);
        CHECK(sh.rows[5].back);
        for (const SheetRow &r : sh.rows) CHECK(!r.on);
        const Sheet unk = sheet(Phase::Sending, NavStateRead{}, "", Units::Km, "");
        CHECK_EQ(unk.rows.size(), 2u);
        for (const SheetRow &r : unk.rows) CHECK(!r.on);
        const Sheet l = sheet(Phase::Link, NavStateRead{}, "", Units::Km, "Connecting...");
        CHECK_EQ(l.status, std::string("Connecting..."));
        CHECK(l.rows.size() == 1u && l.rows[0].back);
        CHECK_EQ(sheet(Phase::Reading, NavStateRead{}, "", Units::Km, "").status, std::string("Reading the BLE GPS..."));
        CHECK_EQ(sheet(Phase::Reading, NavStateRead{}, "", Units::Km, "").rows.size(), 1u);
        /* read again after a control: the rows stay where they were (dimmed), Back on: the highlight does not move */
        const Sheet again = sheet(Phase::Reading, on_route(1, 1, 4), "x", Units::Km, "");
        CHECK_EQ(again.rows.size(), 6u);
        for (int i = 0; i < 5; ++i) CHECK(!again.rows[static_cast<std::size_t>(i)].on);
        CHECK(again.rows[5].back && again.rows[5].on);
        CHECK_EQ(sheet_focus(again, 3), 3);
    }
    {   /* what a control's answer says */
        NavWriteResult r;
        r.done = true;
        CHECK(control_said(r).text.empty());
        r.done = false;
        r.unknown = true;
        r.outcome = Outcome::NoAnswer;
        CHECK_EQ(control_said(r).text, std::string("Unknown whether it was done: check the BLE GPS."));
        r.unknown = false;
        r.outcome = Outcome::DeviceError;
        r.status = static_cast<std::uint8_t>(Status::BadState);
        CHECK_EQ(control_said(r).text, std::string("The BLE GPS did not take it: its navigation changed."));
        r.outcome = Outcome::LinkLost;
        CHECK_EQ(control_said(r).text, std::string("Link lost: nothing was done. Check the BLE GPS is on and connected, then try again."));
        CHECK(control_said(r).tone == t114::Tone::Bad);
    }

    /* ---- the fix: from Atlas's position stream of this very device; unknown otherwise ---- */
    {
        GpsStatus s;
        CHECK(gps_fix(false, s) == GpsFix::Unknown);
        s.kind = GpsStatus::Kind::Searching;
        CHECK(gps_fix(true, s) == GpsFix::No);
        s.kind = GpsStatus::Kind::Fix3D;
        CHECK(gps_fix(true, s) == GpsFix::Yes);
        s.stale = true;
        CHECK(gps_fix(true, s) == GpsFix::No);
        s.kind = GpsStatus::Kind::Off;
        CHECK(gps_fix(true, s) == GpsFix::Unknown);
    }
    CHECK_EQ(point_number(0), 1u);
}

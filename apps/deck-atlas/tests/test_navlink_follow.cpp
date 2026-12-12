/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests, Follow route (0.8.0, phase A). The codec's three navigation messages (the spec's NAV_ROUTE example, every control,
 * the nav state record with every truncation and a longer record, the unsolicited state frame that is not an answer), the navigation
 * vectors of the firmware (tests/fixtures/navlink/nav-vectors.json: the requests rebuilt byte for byte, the answers parsed, the scripted
 * device answering the same requests the same way) and the T114 repository's own nav state vectors; the follow plan (every problem,
 * the match by saved id and by name, points and length, the candidates and the choice, the warnings, the exact request, confirm());
 * the controls (which apply, press_control); the client against the scripted device (tests/fake_t114.hpp): a follow and each control
 * answered OK, BUSY then OK, BUSY to the end, NOT_FOUND, BAD_STATE, no answer, a lost request, the link lost after the device did it,
 * a link down before, a cancel during a BUSY wait and one ignored while the request is in flight, firmware without navigation, the
 * state read and its retry, and the write gates: no navigation write is ever sent twice blindly, and the result says "unknown" exactly
 * when nobody can tell; the id of a sent route in settings.conf (the new line, the old files, a 0.7.0 reader).
 */
#include "check.hpp"

#include "fake_t114.hpp"
#include "mini_json.hpp"
#include "navlink_client.hpp"
#include "navlink_follow_plan.hpp"
#include "settings.hpp"

#include <cmath>
#include <memory>
#include <optional>

using namespace atlas;
using namespace atlas::navlink;
using fake::FakeT114;
using fake::ManualClock;

namespace {

Bytes unhex(const std::string &h)
{
    Bytes b;
    for (std::size_t i = 0; i + 1 < h.size(); i += 2) b.push_back(static_cast<std::uint8_t>(std::stoi(h.substr(i, 2), nullptr, 16)));
    return b;
}

RoutePoint P(double lat, double lon, const std::string &name = std::string())
{
    RoutePoint p;
    p.lat = lat;
    p.lon = lon;
    p.name = name;
    return p;
}

/* a route of n points on a meridian in the open sea, 0.001 degree (111 m) apart */
Route mk(const std::string &name, int n, double lat0 = 12.3, double lon = 65.4)
{
    Route r;
    r.name = name;
    for (int i = 0; i < n; ++i) r.pts.push_back(P(lat0 + 0.001 * i, lon, i == 0 ? "Start" : std::string()));
    return r;
}

Hello hello_011(std::uint32_t features = 0x35F)
{
    Hello h;
    h.ver = 1;
    h.max_frame = 240;
    h.features = features;
    h.max_wp = 128;
    h.max_rt = 16;
    h.max_pts = 1000;
    h.free_bytes = 159000;
    h.fw = "0.11.0";
    h.model = "T114";
    return h;
}

/* the device's listing entry of a route Atlas sent (the copy plan_route_send makes) */
RouteEntry entry_of(const Route &r, std::uint32_t id = 0, const Hello &h = hello_011())
{
    const RoutePlan p = plan_route_send(r, {}, route_device_info(h), true);
    RouteEntry e;
    e.id = id ? id : p.header.id;
    e.npoints = static_cast<std::uint16_t>(p.points.size());
    e.length_m = static_cast<std::uint32_t>(std::llround(p.length_m));
    e.name = p.dev_name;
    return e;
}

RouteEntry other_entry(std::uint32_t id, const std::string &name, int npoints, std::uint32_t length_m)
{
    RouteEntry e;
    e.id = id;
    e.name = name;
    e.npoints = static_cast<std::uint16_t>(npoints);
    e.length_m = length_m;
    return e;
}

DeviceRouteList listing(std::vector<RouteEntry> items, bool complete = true, bool busy = false)
{
    DeviceRouteList l;
    l.items = std::move(items);
    l.complete = complete;
    l.busy = busy;
    return l;
}

NavStateRead idle_nav(GpsFix fix = GpsFix::Unknown)
{
    NavStateRead n;
    n.known = true;
    n.fix = fix;
    return n;
}

NavStateRead route_nav(std::uint32_t id, std::uint16_t leg, std::uint16_t legs, bool paused = false, bool fix = true)
{
    NavStateRead n;
    n.known = true;
    n.state.flags = static_cast<std::uint8_t>(0x01 | (paused ? 0x02 : 0) | (fix ? 0x04 : 0));
    n.state.mode = kNavModeRoute;
    n.state.route_id = id;
    n.state.leg = leg;
    n.state.legs = legs;
    return n;
}

NavStateRead goto_nav()
{
    NavStateRead n;
    n.known = true;
    n.state.flags = 0x05;
    n.state.mode = kNavModeGoto;
    n.state.legs = 1;
    return n;
}

const Json *find_vec(const Json &root, const char *name)
{
    for (const Json &v : root["vectors"].a)
        if (v["name"].s == name) return &v;
    return nullptr;
}

/* ---------------------------------------------------------------- codec */

void codec_messages()
{
    /* NAVLINK.md 5.6: NAV_ROUTE id 0x1234, forward, nearest leg, seq 7 */
    NavRouteRequest r;
    r.id = 0x1234;
    const Bytes p = nav_route_payload(r);
    CHECK(p == unhex("34120000" "00" "01" "0000"));
    CHECK_EQ(p.size(), kNavRoutePayload);
    CHECK(encode_request(kNavRoute, 7, p) == unhex("c00531073412010102010103" "55bb00"));
    /* reverse, first point */
    r.reverse = true;
    r.start = NavStart::FirstPoint;
    CHECK(nav_route_payload(r) == unhex("34120000" "01" "00" "0000"));
    /* a start that is not one of the two (an explicit leg, start mode 2, is not offered) cannot be built */
    r.start = static_cast<NavStart>(2);
    CHECK(nav_route_payload(r).empty());
    r.start = static_cast<NavStart>(9);
    CHECK(nav_route_payload(r).empty());
    /* the controls: the six of the scope, never 5 (lap restart) or above 6 */
    const std::pair<NavOp, int> ops[] = {{NavOp::Stop, 0}, {NavOp::Pause, 1}, {NavOp::Resume, 2}, {NavOp::Next, 3}, {NavOp::Previous, 4}, {NavOp::Reverse, 6}};
    for (const auto &o : ops) {
        Bytes c;
        CHECK(nav_ctrl_payload(o.first, c));
        CHECK(c == Bytes{static_cast<std::uint8_t>(o.second)});
        CHECK(nav_op_valid(static_cast<std::uint8_t>(o.second)));
    }
    for (int bad : {5, 7, 8, 255}) {
        Bytes c = {9};
        CHECK(!nav_ctrl_payload(static_cast<NavOp>(bad), c));
        CHECK(c.empty());
        CHECK(!nav_op_valid(static_cast<std::uint8_t>(bad)));
    }
    CHECK(nav_op_route_only(NavOp::Next) && nav_op_route_only(NavOp::Previous) && nav_op_route_only(NavOp::Reverse));
    CHECK(!nav_op_route_only(NavOp::Stop) && !nav_op_route_only(NavOp::Pause) && !nav_op_route_only(NavOp::Resume));
    /* NAV_STATE_GET has no payload */
    CHECK(encode_request(kNavStateGet, 13, Bytes()) == unhex("c005330d649c00"));
    /* NAV_ROUTE's answer: the leg */
    std::uint16_t leg = 99;
    const Bytes two = {3, 0};
    CHECK(parse_nav_route(two.data(), 2, leg) && leg == 3);
    CHECK(!parse_nav_route(two.data(), 1, leg));
    CHECK(!parse_nav_route(two.data(), 0, leg));
    CHECK(kFeatNav == 4u);
}

void codec_state()
{
    /* the T114 repository's vectors: NAV_STATE_GET answered while going to waypoint 7 */
    Json root;
    CHECK(json_parse(test_read_file(test_app_dir() + "/tests/fixtures/navlink/navlink-vectors.json"), root));
    const Json *g = find_vec(root, "nav_state_get"), *ev = find_vec(root, "nav_state_event");
    CHECK(g && ev);
    if (!g || !ev) return;
    CHECK(encode_request(kNavStateGet, static_cast<std::uint8_t>((*g)["request"]["seq"].i()), Bytes()) == unhex((*g)["request"]["framed"].s));
    const Bytes resp = unhex((*g)["response"]["payload"].s);
    CHECK_EQ(resp.size(), 41u);
    CHECK_EQ(resp[0], 0);
    NavState s;
    CHECK(parse_nav_state(resp.data() + 1, resp.size() - 1, s));
    const Json &d = (*g)["decoded"];
    CHECK_EQ(s.active(), d["active"].b);
    CHECK_EQ(s.paused(), d["paused"].b);
    CHECK_EQ(s.gps_ok(), d["gps_ok"].b);
    CHECK_EQ(s.arrived(), d["arrived"].b);
    CHECK_EQ(s.off_route(), d["off_route"].b);
    CHECK_EQ(s.mode, kNavModeGoto);
    CHECK_EQ(d["mode"].s, "goto");
    CHECK_EQ(s.route_id, static_cast<std::uint32_t>(d["route_id"].i()));
    CHECK_EQ(s.leg, d["leg"].i());
    CHECK_EQ(s.legs, d["legs"].i());
    CHECK_NEAR(s.target_lat / 1e7, d["target"].a[0].n, 1e-7);
    CHECK_NEAR(s.target_lon / 1e7, d["target"].a[1].n, 1e-7);
    CHECK_NEAR(s.bearing / 100.0, d["bearing"].n, 1e-9);
    CHECK_NEAR(s.heading / 100.0, d["heading"].n, 1e-9);
    CHECK_NEAR(s.distance_dm / 10.0, d["distance_m"].n, 1e-9);
    CHECK_NEAR(s.xte_cm / 100.0, d["xte_m"].n, 1e-9);
    CHECK_EQ(s.remaining_m, static_cast<std::uint32_t>(d["remaining_m"].i()));
    CHECK_EQ(s.eta_s, static_cast<std::uint32_t>(d["eta_s"].i()));
    CHECK_NEAR(s.speed_cms / 100.0, d["speed_ms"].n, 1e-9);
    CHECK(s.following_route() == false);
    /* every truncation is refused, a longer record (fields appended by a later firmware) is read */
    for (std::size_t n = 0; n < kNavStateLen; ++n) {
        NavState t;
        t.leg = 77;
        CHECK(!parse_nav_state(resp.data() + 1, n, t));
        CHECK_EQ(t.leg, 77);
    }
    Bytes longer(resp.begin() + 1, resp.end());
    longer.insert(longer.end(), {1, 2, 3, 4, 5});
    NavState l;
    CHECK(parse_nav_state(longer.data(), longer.size(), l));
    CHECK(l.route_id == s.route_id && l.leg == s.leg && l.speed_cms == s.speed_cms && l.eta_s == s.eta_s && l.target_lon == s.target_lon);
    /* the state the device sends on its own (0x40, STREAM_SET) is no answer to NAV_STATE_GET, whatever its seq */
    StreamParser sp;
    std::vector<Frame> frames;
    const Bytes evf = unhex((*ev)["response"]["framed"].s);
    sp.feed(evf.data(), evf.size(), frames);
    CHECK_EQ(frames.size(), 1u);
    if (!frames.empty()) {
        CHECK_EQ(frames[0].type, 0x40);
        for (int seq = 0; seq < 256; ++seq) CHECK(!is_reply_to(frames[0], kNavStateGet, static_cast<std::uint8_t>(seq)));
    }
}

/* the navigation vectors of the firmware (tests/fixtures/navlink/nav-vectors.json) */
void codec_nav_vectors()
{
    Json root;
    CHECK(json_parse(test_read_file(test_app_dir() + "/tests/fixtures/navlink/nav-vectors.json"), root));
    CHECK(root["vectors"].a.size() >= 20u);
    int routes = 0, ctrls = 0, states = 0;
    for (const Json &v : root["vectors"].a) {
        const std::string name = v["name"].s;
        const int type = static_cast<int>(v["request"]["type"].i());
        const std::uint8_t seq = static_cast<std::uint8_t>(v["request"]["seq"].i());
        const Bytes payload = unhex(v["request"]["payload"].s), framed = unhex(v["request"]["framed"].s), resp = unhex(v["response"]["payload"].s);
        CHECK_EQ(static_cast<int>(v["response"]["type"].i()), type | 0x80);
        CHECK(!resp.empty());
        if (resp.empty()) continue;
        if (type == kNavRoute) {
            ++routes;
            if (payload.size() != kNavRoutePayload || payload[4] > 1) {   /* the error vectors Atlas never builds */
                CHECK(name.rfind("err_", 0) == 0);
                continue;
            }
            NavRouteRequest r;
            r.id = static_cast<std::uint32_t>(payload[0] | (payload[1] << 8) | (payload[2] << 16) | (static_cast<std::uint32_t>(payload[3]) << 24));
            r.reverse = payload[4] == 1;
            r.start = static_cast<NavStart>(payload[5]);
            CHECK(nav_route_payload(r) == payload);
            CHECK(encode_request(kNavRoute, seq, nav_route_payload(r)) == framed);
            if (resp[0] == 0) {
                std::uint16_t leg = 0;
                CHECK(parse_nav_route(resp.data() + 1, resp.size() - 1, leg));
                CHECK_EQ(leg, v["decoded"]["leg"].i());
            }
        } else if (type == kNavCtrl) {
            ++ctrls;
            Bytes c;
            if (!nav_ctrl_payload(static_cast<NavOp>(payload[0]), c)) {   /* op 7: Atlas never builds it */
                CHECK(name.rfind("err_", 0) == 0);
                continue;
            }
            CHECK(c == payload);
            CHECK(encode_request(kNavCtrl, seq, c) == framed);
            CHECK_EQ(resp.size(), 1u);   /* no body */
        } else if (type == kNavStateGet) {
            ++states;
            CHECK(encode_request(kNavStateGet, seq, Bytes()) == framed);
            NavState s;
            CHECK(resp[0] == 0 && parse_nav_state(resp.data() + 1, resp.size() - 1, s));
            const Json &d = v["decoded"];
            CHECK_EQ(s.active(), d["active"].b);
            CHECK_EQ(s.paused(), d["paused"].b);
            CHECK_EQ(s.gps_ok(), d["gps_ok"].b);
            CHECK_EQ(std::string(s.mode == kNavModeRoute ? "route" : s.mode == kNavModeGoto ? "goto" : "none"), d["mode"].s);
            CHECK_EQ(s.route_id, static_cast<std::uint32_t>(d["route_id"].i()));
            CHECK_EQ(s.leg, d["leg"].i());
            CHECK_EQ(s.legs, d["legs"].i());
            CHECK_NEAR(s.target_lat / 1e7, d["target"].a[0].n, 1e-7);
            CHECK_EQ(s.heading == kNavHeadingUnknown, d["heading"].t == Json::T::Null);
            CHECK_EQ(s.eta_s == kNavEtaUnknown, d["eta_s"].t == Json::T::Null);
        } else {
            CHECK(false);
        }
    }
    CHECK(routes >= 4 && ctrls >= 8 && states >= 6);
    /* the statuses of the firmware's rules: BAD_STATE for next at the last point and for controls when idle, OK for stop when idle */
    const Json *nl = find_vec(root, "nav_ctrl_next_at_last"), *ni = find_vec(root, "nav_ctrl_next_idle"), *si = find_vec(root, "nav_ctrl_stop_idle"),
               *nf = find_vec(root, "err_nav_route_not_found");
    CHECK(nl && ni && si && nf);
    if (nl && ni && si && nf) {
        CHECK_EQ((*nl)["response"]["status"].i(), static_cast<int>(Status::BadState));
        CHECK_EQ((*ni)["response"]["status"].i(), static_cast<int>(Status::BadState));
        CHECK_EQ((*si)["response"]["status"].i(), 0);
        CHECK_EQ((*nf)["response"]["status"].i(), static_cast<int>(Status::NotFound));
    }

    /* the scripted device: the same requests, in the same order, get the same statuses and the same fields (byte for byte where the
     * record has no measured value: the answers to NAV_ROUTE and NAV_CTRL and the idle state) */
    FakeT114 dev;
    FakeT114::StoredRoute paris;
    paris.h.id = 0x1234;
    paris.h.npoints = 3;
    paris.h.name = "Paris walk";
    for (const auto &pt : {std::make_pair(48.8584, 2.2945), std::make_pair(48.8606, 2.3376), std::make_pair(48.8530, 2.3499)}) {
        RoutePointRec q;
        q.lat = to_e7(pt.first);
        q.lon = to_e7(pt.second);
        paris.pts.push_back(q);
    }
    dev.routes.push_back(paris);
    dev.fix_lat = to_e7(48.8584);
    dev.fix_lon = to_e7(2.2870);
    Bytes heard;
    dev.set_on_data([&](const std::uint8_t *d, std::size_t n) { heard.insert(heard.end(), d, d + n); });
    for (const Json &v : root["vectors"].a) {
        const std::string name = v["name"].s;
        if (name == "err_nav_route_not_found") {   /* the generator stopped the navigation before its errors (seq 26) */
            const Bytes stop = encode_request(kNavCtrl, 26, Bytes{0});
            dev.write(stop.data(), stop.size());
        }
        heard.clear();
        const Bytes q = unhex(v["request"]["framed"].s);
        CHECK(dev.write(q.data(), q.size()));
        const Bytes want = unhex(v["response"]["framed"].s);
        const bool exact_kind = v["request"]["type"].i() != kNavStateGet || !v["decoded"]["active"].b;
        std::vector<Frame> got, exp;
        StreamParser a, b;
        a.feed(heard.data(), heard.size(), got);
        b.feed(want.data(), want.size(), exp);
        CHECK(got.size() == 1 && exp.size() == 1);
        if (got.size() != 1 || exp.size() != 1) continue;
        CHECK_EQ(got[0].payload[0], exp[0].payload[0]);
        if (exact_kind) {
            CHECK(heard == want);
            if (heard != want) std::fprintf(stderr, "fake differs from nav vector %s\n", name.c_str());
        } else {
            NavState x, y;
            CHECK(parse_nav_state(got[0].payload.data() + 1, got[0].payload.size() - 1, x));
            CHECK(parse_nav_state(exp[0].payload.data() + 1, exp[0].payload.size() - 1, y));
            CHECK(x.flags == y.flags && x.mode == y.mode && x.route_id == y.route_id && x.leg == y.leg && x.legs == y.legs && x.target_lat == y.target_lat &&
                  x.target_lon == y.target_lon);
        }
    }
    CHECK(!dev.nav.active);
}

/* ---------------------------------------------------------------- the plan */

void plan_problems()
{
    const Route r = mk("Coast walk", 6);
    const std::vector<RouteEntry> held = {entry_of(r)};
    /* firmware: no routes, no navigation (before busy, the listing and the match) */
    FollowPlan p = plan_follow({r, 0}, listing(held, false, true), idle_nav(), hello_011(0x35F & ~kFeatRoutes), {});
    CHECK(p.problem == FollowProblem::NoRoutes);
    CHECK(!p.ok() && !confirm(p).has_value());
    p = plan_follow({r, 0}, listing(held, false, true), idle_nav(), hello_011(0x35F & ~kFeatNav), {});
    CHECK(p.problem == FollowProblem::NoNavigation);
    CHECK(!confirm(p).has_value());
    CHECK(!firmware_has_nav(hello_011(0x5B)) && firmware_has_nav(hello_011(0x5F)));
    /* busy, then the listing */
    p = plan_follow({r, 0}, listing(held, false, true), idle_nav(), hello_011(), {});
    CHECK(p.problem == FollowProblem::Busy);
    CHECK(p.candidates.empty() && p.payload.empty());
    p = plan_follow({r, 0}, listing(held, false), idle_nav(), hello_011(), {});
    CHECK(p.problem == FollowProblem::ListIncomplete);
    CHECK(!confirm(p).has_value());
    /* not on the device: other routes, a copy with another point count, another name, a length off by more than the tolerance */
    const RouteEntry e = entry_of(r);
    RouteEntry fewer = e, renamed = e, longer = e;
    fewer.npoints = static_cast<std::uint16_t>(e.npoints - 1);
    renamed.name = "Coast walk 2";
    longer.length_m = e.length_m + 11;   /* 555 m: the tolerance is 10 m */
    p = plan_follow({r, 0}, listing({other_entry(5, "Ridge", 4, 900), fewer, renamed, longer}), idle_nav(), hello_011(), {});
    CHECK(p.problem == FollowProblem::NotOnDevice);
    CHECK(p.candidates.empty() && !p.ok() && !p.needs_choice());
    CHECK(!confirm(p).has_value());
    p = plan_follow({r, 0}, listing({}), idle_nav(), hello_011(), {});
    CHECK(p.problem == FollowProblem::NotOnDevice);
    /* a route Atlas cannot send (one point) is on no device, unless the saved id names a copy */
    const Route one = mk("Lone", 1);
    p = plan_follow({one, 0}, listing(held), idle_nav(), hello_011(), {});
    CHECK(p.problem == FollowProblem::NotOnDevice);
    CHECK_EQ(p.base_id, 0u);
    /* the nav state unknown is no problem */
    p = plan_follow({r, 0}, listing(held), NavStateRead(), hello_011(), {});
    CHECK(p.ok());
    CHECK(!p.warn.nav_known && !p.warn.replaces);
}

void plan_match()
{
    const Route r = mk("Coast walk", 6);
    const RouteEntry e = entry_of(r);
    CHECK_EQ(e.npoints, 6);
    CHECK(e.length_m > 500 && e.length_m < 600);
    /* one copy, by name, points and length */
    FollowPlan p = plan_follow({r, 0}, listing({other_entry(5, "Ridge", 4, 900), e}), idle_nav(), hello_011(), {});
    CHECK(p.ok());
    CHECK(!p.needs_choice() && !p.matched_by_id && !p.copy_differs);
    CHECK_EQ(p.candidates.size(), 1u);
    CHECK(p.candidates[0].atlas_id && !p.candidates[0].sent_here);
    CHECK_EQ(p.dev_name, "Coast walk");
    CHECK_EQ(p.points, 6);
    CHECK_EQ(p.base_id, e.id);
    CHECK(p.matched() && p.matched()->id == e.id);
    /* the exact request: NAV_ROUTE, the copy's id, forward, nearest leg (the defaults) */
    CHECK_EQ(p.request.id, e.id);
    Bytes want = {static_cast<std::uint8_t>(e.id), static_cast<std::uint8_t>(e.id >> 8), static_cast<std::uint8_t>(e.id >> 16), static_cast<std::uint8_t>(e.id >> 24), 0, 1, 0, 0};
    CHECK(p.payload == want);
    std::optional<ConfirmedFollow> c = confirm(p);
    CHECK(c.has_value());
    if (c) {
        CHECK(c->payload() == want);
        CHECK_EQ(c->request().id, e.id);
        CHECK(!c->request().reverse && c->request().start == NavStart::NearestLeg);
    }
    /* the options: reverse, first point */
    FollowOptions o;
    o.reverse = true;
    o.start = NavStart::FirstPoint;
    p = plan_follow({r, 0}, listing({e}), idle_nav(), hello_011(), o);
    want[4] = 1;
    want[5] = 0;
    CHECK(p.ok() && p.payload == want);
    CHECK(confirm(p).has_value() && confirm(p)->payload() == want);
    /* the length tolerance: max(10 m, 1 %) */
    RouteEntry near = e;
    near.length_m = e.length_m + 9;
    CHECK(plan_follow({r, 0}, listing({near}), idle_nav(), hello_011(), {}).ok());
    near.length_m = e.length_m - 9;   /* (the listed length is rounded: 9 m stays within 10 m of Atlas's) */
    CHECK(plan_follow({r, 0}, listing({near}), idle_nav(), hello_011(), {}).ok());
    CHECK(follow_length_matches(5000, 5049.0) && !follow_length_matches(5000, 5051.0));
    CHECK(follow_length_matches(100, 110.0) && !follow_length_matches(100, 110.5));
    CHECK(!follow_length_matches(100, std::nan("")));
    /* a name cut to 24 bytes matches the cut name the device holds */
    const Route longname = mk("Harbour walk to the old lighthouse", 4);
    const RouteEntry le = entry_of(longname);
    CHECK_EQ(le.name, "Harbour walk to the old");
    CHECK(plan_follow({longname, 0}, listing({le}), idle_nav(), hello_011(), {}).ok());
}

void plan_saved_id()
{
    const Route r = mk("Coast walk", 6);
    const RouteEntry e = entry_of(r);
    /* the id saved at the send finds the copy, even after the route was renamed and lengthened in Atlas (copy_differs says so) */
    Route changed = mk("Coast walk (new)", 7);
    FollowPlan p = plan_follow({changed, e.id}, listing({other_entry(5, "Ridge", 4, 900), e}), idle_nav(), hello_011(), {});
    CHECK(p.ok());
    CHECK(p.matched_by_id && p.copy_differs);
    CHECK_EQ(p.candidates.size(), 1u);
    CHECK(p.candidates[0].sent_here);
    CHECK_EQ(p.request.id, e.id);
    /* unchanged: by id, no difference; other copies with the same name are not asked about */
    RouteEntry copy2 = e;
    copy2.id = 0x0BADCAFE;
    p = plan_follow({r, e.id}, listing({copy2, e}), idle_nav(), hello_011(), {});
    CHECK(p.ok() && p.matched_by_id && !p.copy_differs && !p.needs_choice());
    CHECK_EQ(p.request.id, e.id);
    /* the saved id is no longer on the device: back to the name rule */
    p = plan_follow({r, 0x01020304}, listing({copy2}), idle_nav(), hello_011(), {});
    CHECK(p.ok() && !p.matched_by_id);
    CHECK_EQ(p.request.id, 0x0BADCAFEu);
    CHECK(!p.candidates[0].sent_here && !p.candidates[0].atlas_id);
    p = plan_follow({changed, 0x01020304}, listing({e}), idle_nav(), hello_011(), {});
    CHECK(p.problem == FollowProblem::NotOnDevice);
}

void plan_candidates()
{
    const Route r = mk("Coast walk", 6);
    const RouteEntry base = entry_of(r);
    /* three copies: one from another tool (its own id), two by Atlas's id rule (the base id, then + 1 because the base was taken) */
    RouteEntry foreign = base, second = base;
    foreign.id = 0x00C0FFEE;
    second.id = (base.id + 1) & 0x7FFFFFFFu;
    const DeviceRouteList l = listing({foreign, other_entry(5, "Ridge", 4, 900), base, second});
    FollowPlan p = plan_follow({r, 0}, l, idle_nav(), hello_011(), {});
    CHECK(p.problem == FollowProblem::None);
    CHECK(p.needs_choice() && !p.ok());
    CHECK(p.match < 0 && p.payload.empty());
    CHECK(!confirm(p).has_value());
    CHECK_EQ(p.candidates.size(), 3u);
    if (p.candidates.size() == 3) {   /* Atlas's ids first, then the device's order */
        CHECK_EQ(p.candidates[0].entry.id, base.id);
        CHECK_EQ(p.candidates[1].entry.id, second.id);
        CHECK_EQ(p.candidates[2].entry.id, foreign.id);
        CHECK(p.candidates[0].atlas_id && p.candidates[1].atlas_id && !p.candidates[2].atlas_id);
    }
    /* the user picks one */
    FollowOptions o;
    o.chosen = foreign.id;
    p = plan_follow({r, 0}, l, idle_nav(), hello_011(), o);
    CHECK(p.ok() && !p.needs_choice());
    CHECK_EQ(p.request.id, foreign.id);
    CHECK(confirm(p).has_value() && confirm(p)->request().id == foreign.id);
    /* a choice that is not a candidate is no choice */
    o.chosen = 5;
    p = plan_follow({r, 0}, l, idle_nav(), hello_011(), o);
    CHECK(p.needs_choice() && !confirm(p).has_value());
}

void plan_warnings()
{
    const Route r = mk("Coast walk", 6);
    const RouteEntry e = entry_of(r);
    const DeviceRouteList l = listing({other_entry(5, "Ridge", 4, 900), e});
    /* idle, fix unknown: nothing to say */
    FollowPlan p = plan_follow({r, 0}, l, idle_nav(), hello_011(), {});
    CHECK(p.warn.nav_known && !p.warn.replaces && !p.warn.no_fix && !p.warn.same_route);
    /* it follows another listed route: replaces it, its name and leg */
    p = plan_follow({r, 0}, l, route_nav(5, 2, 9), hello_011(), {});
    CHECK(p.ok());
    CHECK(p.warn.replaces && !p.warn.same_route);
    CHECK_EQ(p.warn.current_name, "Ridge");
    CHECK(p.warn.current.leg == 2 && p.warn.current.legs == 9);
    /* this very copy */
    p = plan_follow({r, 0}, l, route_nav(e.id, 1, 6, true), hello_011(), {});
    CHECK(p.warn.replaces && p.warn.same_route);
    CHECK_EQ(p.warn.current_name, "Coast walk");
    /* a route it does not list, a go-to: no name */
    p = plan_follow({r, 0}, l, route_nav(77, 0, 3), hello_011(), {});
    CHECK(p.warn.replaces && p.warn.current_name.empty());
    p = plan_follow({r, 0}, l, goto_nav(), hello_011(), {});
    CHECK(p.warn.replaces && p.warn.current_name.empty() && p.warn.current.mode == kNavModeGoto);
    /* no fix: from the position stream, or from the state while it navigates (never blocking) */
    p = plan_follow({r, 0}, l, idle_nav(GpsFix::No), hello_011(), {});
    CHECK(p.ok() && p.warn.no_fix);
    p = plan_follow({r, 0}, l, idle_nav(GpsFix::Yes), hello_011(), {});
    CHECK(!p.warn.no_fix);
    p = plan_follow({r, 0}, l, route_nav(5, 0, 4, false, false), hello_011(), {});
    CHECK(p.ok() && p.warn.no_fix);
    /* warnings come with a blocking problem too (the device's state is known all the same) */
    p = plan_follow({r, 0}, listing({}), route_nav(5, 0, 4), hello_011(), {});
    CHECK(p.problem == FollowProblem::NotOnDevice && p.warn.replaces);
}

void plan_confirm_guards()
{
    const Route r = mk("Coast walk", 6);
    const RouteEntry e = entry_of(r);
    const FollowPlan good = plan_follow({r, 0}, listing({e}), idle_nav(), hello_011(), {});
    CHECK(confirm(good).has_value());
    FollowPlan t = good;
    t.payload[0] ^= 1;   /* a payload that is not the request's */
    CHECK(!confirm(t).has_value());
    t = good;
    t.request.id = 999;  /* a request that is not the match's */
    CHECK(!confirm(t).has_value());
    t = good;
    t.request.start = static_cast<NavStart>(2);
    CHECK(!confirm(t).has_value());
    t = good;
    t.match = 3;
    CHECK(!confirm(t).has_value());
    t = good;
    t.problem = FollowProblem::Busy;
    CHECK(!confirm(t).has_value());
}

void controls()
{
    /* Stop always, even with the state unknown or idle */
    CHECK(control_available(NavOp::Stop, NavStateRead()));
    CHECK(control_available(NavOp::Stop, idle_nav()));
    CHECK(press_control(NavOp::Stop, NavStateRead()).has_value());
    CHECK(press_control(NavOp::Stop, NavStateRead())->op() == NavOp::Stop);
    for (NavOp op : {NavOp::Pause, NavOp::Resume, NavOp::Next, NavOp::Previous, NavOp::Reverse}) {
        CHECK(!control_available(op, NavStateRead()));
        CHECK(!control_available(op, idle_nav()));
        CHECK(!press_control(op, idle_nav()).has_value());
    }
    /* a route, leg 0 of 3, running */
    NavStateRead n = route_nav(9, 0, 3);
    CHECK(control_available(NavOp::Pause, n) && !control_available(NavOp::Resume, n));
    CHECK(control_available(NavOp::Next, n) && !control_available(NavOp::Previous, n) && control_available(NavOp::Reverse, n));
    /* the middle, paused */
    n = route_nav(9, 1, 3, true);
    CHECK(!control_available(NavOp::Pause, n) && control_available(NavOp::Resume, n));
    CHECK(control_available(NavOp::Next, n) && control_available(NavOp::Previous, n));
    /* the last point */
    n = route_nav(9, 2, 3);
    CHECK(!control_available(NavOp::Next, n) && control_available(NavOp::Previous, n));
    CHECK(!press_control(NavOp::Next, n).has_value());
    CHECK(press_control(NavOp::Previous, n).has_value() && press_control(NavOp::Previous, n)->op() == NavOp::Previous);
    /* a go-to: pause, resume and stop; no point to skip, nothing to reverse */
    n = goto_nav();
    CHECK(control_available(NavOp::Pause, n) && control_available(NavOp::Stop, n));
    CHECK(!control_available(NavOp::Next, n) && !control_available(NavOp::Previous, n) && !control_available(NavOp::Reverse, n));
    /* not one of the six */
    CHECK(!press_control(static_cast<NavOp>(5), route_nav(9, 1, 3)).has_value());
    CHECK(!press_control(static_cast<NavOp>(7), route_nav(9, 1, 3)).has_value());
}

/* ---------------------------------------------------------------- the client against the scripted device */

struct Rig {
    ManualClock clk;
    FakeT114 dev;
    std::unique_ptr<Client> c;
    ClientConfig cfg;
    Rig()
    {
        cfg.now = clk.fn();
        c = std::make_unique<Client>(dev, cfg);
    }
    template <class F> bool until(F done, int max_ms = 120000)
    {
        for (int t = 0; t < max_ms && !done(); t += 50) {
            dev.pump();
            clk.t += 50;
            c->tick();
        }
        return done();
    }
    void idle(int ms)
    {
        for (int t = 0; t < ms; t += 50) {
            dev.pump();
            clk.t += 50;
            c->tick();
        }
    }
    bool hello()
    {
        std::optional<HelloResult> r;
        c->hello([&](const HelloResult &x) { r = x; });
        until([&] { return r.has_value(); });
        return r && r->outcome == Outcome::Ok;
    }
    DeviceRouteList list()
    {
        std::optional<RouteListResult> r;
        c->list_routes(nullptr, [&](const RouteListResult &x) { r = x; });
        until([&] { return r.has_value(); });
        DeviceRouteList l;
        if (r) {
            l.items = r->items;
            l.complete = r->complete();
            l.busy = r->outcome == Outcome::Busy;
        }
        return l;
    }
    /* Send to BLE GPS, as 0.7.0 does it: the id it got */
    std::uint32_t upload(const Route &route)
    {
        const DeviceRouteList l = list();
        std::optional<ConfirmedRouteSend> p = confirm(plan_route_send(route, l.items, route_device_info(c->hello_info().hello), l.complete));
        if (!p) return 0;
        std::optional<RouteSendResult> r;
        c->send_route(*p, nullptr, [&](const RouteSendResult &x) { r = x; });
        until([&] { return r.has_value(); });
        return r && r->committed ? r->id : 0;
    }
    NavStateRead state()
    {
        std::optional<NavStateResult> r;
        c->nav_state([&](const NavStateResult &x) { r = x; });
        until([&] { return r.has_value(); });
        NavStateRead n;
        if (r && r->outcome == Outcome::Ok) {
            n.known = true;
            n.state = r->state;
        }
        return n;
    }
    std::optional<ConfirmedFollow> plan(const Route &route, std::uint32_t sent_id, FollowOptions o = FollowOptions())
    {
        return confirm(plan_follow({route, sent_id}, list(), state(), c->hello_info().hello, o));
    }
    std::optional<NavWriteResult> follow(const ConfirmedFollow &f)
    {
        std::optional<NavWriteResult> r;
        CHECK(c->follow(f, [&](const NavWriteResult &x) { r = x; }));
        until([&] { return r.has_value(); });
        return r;
    }
    std::optional<NavWriteResult> control(NavOp op)
    {
        std::optional<ConfirmedControl> cc = press_control(op, state());
        if (!cc) return std::nullopt;
        std::optional<NavWriteResult> r;
        CHECK(c->control(*cc, [&](const NavWriteResult &x) { r = x; }));
        until([&] { return r.has_value(); });
        return r;
    }
};

/* the device got only the messages of the codec */
bool only_known_types(const FakeT114 &dev)
{
    for (std::uint8_t t : dev.types)
        if (!request_allowed(t)) return false;
    return true;
}

bool done_of(const std::optional<NavWriteResult> &r) { return r && r->done; }

void client_follow_ok()
{
    Rig g;
    CHECK(g.hello());
    const Route r = mk("Coast walk", 6);
    const std::uint32_t id = g.upload(r);
    CHECK(id != 0);
    /* follow by the id saved at the send, from the nearest leg: the fix is near point 3 */
    g.dev.fix_lat = to_e7(12.3031);
    g.dev.fix_lon = to_e7(65.4);
    std::optional<ConfirmedFollow> f = g.plan(r, id);
    CHECK(f.has_value());
    if (!f) return;
    CHECK_EQ(g.c->requests_written(kNavRoute), 0u);   /* nothing before Follow */
    const std::optional<NavWriteResult> res = g.follow(*f);
    CHECK(res.has_value());
    if (!res) return;
    CHECK(res->outcome == Outcome::Ok);
    CHECK(res->done && !res->unknown && res->sent && res->follow);
    CHECK_EQ(res->route_id, id);
    CHECK(res->leg_known);
    CHECK_EQ(res->leg, 3);
    CHECK_EQ(g.dev.nav_routes_done, 1);
    CHECK(g.dev.nav.active && g.dev.nav.route_id == id && !g.dev.nav.reversed);
    /* what went out is the plan's payload, byte for byte */
    CHECK(!g.dev.payloads.empty() && g.dev.payloads.back() == f->payload());
    /* the controls, each once */
    const std::optional<NavWriteResult> pa = g.control(NavOp::Pause);
    CHECK(pa && pa->outcome == Outcome::Ok && pa->done && !pa->follow && pa->op == NavOp::Pause);
    CHECK(g.dev.nav.paused);
    CHECK(!g.control(NavOp::Pause).has_value());   /* not offered while paused: nothing written */
    CHECK(done_of(g.control(NavOp::Resume)));
    CHECK(done_of(g.control(NavOp::Next)));
    CHECK_EQ(g.dev.nav.leg, 4);
    CHECK(done_of(g.control(NavOp::Previous)));
    CHECK(done_of(g.control(NavOp::Reverse)));
    CHECK(g.dev.nav.reversed);
    CHECK(done_of(g.control(NavOp::Stop)));
    CHECK(!g.dev.nav.active);
    CHECK(done_of(g.control(NavOp::Stop)));   /* stop when idle: answered OK */
    CHECK((g.dev.ctrl_ops_done == std::vector<std::uint8_t>{1, 2, 3, 4, 6, 0, 0}));
    CHECK_EQ(g.dev.nav_ctrls_done, 7);
    CHECK_EQ(g.c->requests_written(kNavCtrl), 7u);
    CHECK(only_known_types(g.dev));
    /* the device's stored routes did not change */
    CHECK_EQ(g.dev.routes.size(), 1u);
}

void client_follow_answers()
{
    const Route r = mk("Coast walk", 6);
    {   /* NOT_FOUND: the route was removed on the device after the preview */
        Rig g;
        CHECK(g.hello());
        const std::uint32_t id = g.upload(r);
        std::optional<ConfirmedFollow> f = g.plan(r, id);
        CHECK(f.has_value());
        if (!f) return;
        g.dev.routes.clear();
        const std::optional<NavWriteResult> res = g.follow(*f);
        CHECK(res && res->outcome == Outcome::NotFound);
        CHECK(res && !res->done && !res->unknown && res->sent);
        CHECK_EQ(res ? res->status : 0, static_cast<int>(Status::NotFound));
        CHECK_EQ(g.c->requests_written(kNavRoute), 1u);
    }
    {   /* BUSY twice, then OK: the same request again after each wait (BUSY: nothing was done) */
        Rig g;
        CHECK(g.hello());
        const std::uint32_t id = g.upload(r);
        std::optional<ConfirmedFollow> f = g.plan(r, id);
        if (!f) return;
        g.dev.busy_for[kNavRoute] = 2;
        const std::optional<NavWriteResult> res = g.follow(*f);
        CHECK(res && res->outcome == Outcome::Ok && res->done && !res->unknown);
        CHECK_EQ(res ? res->busy_waits : -1, 2);
        CHECK_EQ(g.dev.count_type(kNavRoute), 3);
        CHECK_EQ(g.dev.nav_routes_done, 1);
    }
    {   /* BUSY to the end: Busy, nothing done, nothing unknown */
        Rig g;
        CHECK(g.hello());
        const std::uint32_t id = g.upload(r);
        std::optional<ConfirmedFollow> f = g.plan(r, id);
        if (!f) return;
        g.dev.busy_for[kNavRoute] = 100;
        const std::optional<NavWriteResult> res = g.follow(*f);
        CHECK(res && res->outcome == Outcome::Busy && !res->done && !res->unknown);
        CHECK_EQ(g.dev.count_type(kNavRoute), g.cfg.busy_retries + 1);
        CHECK_EQ(g.dev.nav_routes_done, 0);
        CHECK(!g.dev.nav.active);
    }
    {   /* INTERNAL, BAD_PARAM: DeviceError with the status */
        Rig g;
        CHECK(g.hello());
        const std::uint32_t id = g.upload(r);
        std::optional<ConfirmedFollow> f = g.plan(r, id);
        if (!f) return;
        g.dev.force_status[kNavRoute] = static_cast<int>(Status::Internal);
        std::optional<NavWriteResult> res = g.follow(*f);
        CHECK(res && res->outcome == Outcome::DeviceError && res->status == static_cast<std::uint8_t>(Status::Internal) && !res->done && !res->unknown);
        g.dev.force_status[kNavRoute] = static_cast<int>(Status::NotPermitted);
        res = g.follow(*f);
        CHECK(res && res->outcome == Outcome::NotPermitted && !res->unknown);
        g.dev.force_status[kNavRoute] = static_cast<int>(Status::UnknownType);
        res = g.follow(*f);
        CHECK(res && res->outcome == Outcome::Unsupported && !res->unknown);
    }
}

/* the rule of this feature: a navigation write without an answer is never sent again, and the result says unknown */
void client_no_retry()
{
    const Route r = mk("Coast walk", 6);
    {   /* the answer is lost: the device did it, Atlas cannot know */
        Rig g;
        CHECK(g.hello());
        const std::uint32_t id = g.upload(r);
        std::optional<ConfirmedFollow> f = g.plan(r, id);
        if (!f) return;
        g.dev.lose_answer[kNavRoute] = 1;
        const std::optional<NavWriteResult> res = g.follow(*f);
        CHECK(res && res->outcome == Outcome::NoAnswer);
        CHECK(res && res->unknown && !res->done && res->sent);
        g.idle(20000);   /* long after: still one */
        CHECK_EQ(g.dev.count_type(kNavRoute), 1);
        CHECK_EQ(g.dev.nav_routes_done, 1);
        CHECK_EQ(g.c->requests_written(kNavRoute), 1u);
        CHECK(!g.c->busy() && !g.c->write_unanswered());
    }
    {   /* the request is lost on the way: not done, but Atlas cannot tell that either */
        Rig g;
        CHECK(g.hello());
        const std::uint32_t id = g.upload(r);
        std::optional<ConfirmedFollow> f = g.plan(r, id);
        if (!f) return;
        g.dev.lose_request[kNavRoute] = 1;
        const std::optional<NavWriteResult> res = g.follow(*f);
        CHECK(res && res->outcome == Outcome::NoAnswer && res->unknown);
        CHECK_EQ(g.dev.nav_routes_done, 0);
        CHECK_EQ(g.c->requests_written(kNavRoute), 1u);
    }
    {   /* done, then the link drops before the answer */
        Rig g;
        CHECK(g.hello());
        const std::uint32_t id = g.upload(r);
        std::optional<ConfirmedFollow> f = g.plan(r, id);
        if (!f) return;
        g.dev.done_then_down[kNavRoute] = 1;
        const std::optional<NavWriteResult> res = g.follow(*f);
        CHECK(res && res->outcome == Outcome::LinkLost);
        CHECK(res && res->unknown && !res->done && res->sent);
        CHECK_EQ(g.dev.nav_routes_done, 1);
        CHECK(g.dev.nav.active);
        CHECK_EQ(g.c->requests_written(kNavRoute), 1u);
    }
    {   /* the link is down before: nothing went out, nothing is unknown */
        Rig g;
        CHECK(g.hello());
        const std::uint32_t id = g.upload(r);
        std::optional<ConfirmedFollow> f = g.plan(r, id);
        if (!f) return;
        g.dev.link = false;
        const std::optional<NavWriteResult> res = g.follow(*f);
        CHECK(res && res->outcome == Outcome::LinkLost);
        CHECK(res && !res->unknown && !res->done && !res->sent);
        CHECK_EQ(g.dev.count_type(kNavRoute), 0);
    }
    {   /* a control: no answer and link lost the same way (a second "next point" would skip two) */
        Rig g;
        CHECK(g.hello());
        const std::uint32_t id = g.upload(r);
        std::optional<ConfirmedFollow> f = g.plan(r, id, FollowOptions{false, NavStart::FirstPoint, 0});
        if (!f) return;
        CHECK(done_of(g.follow(*f)));
        g.dev.lose_answer[kNavCtrl] = 1;
        std::optional<NavWriteResult> res = g.control(NavOp::Next);
        CHECK(res && res->outcome == Outcome::NoAnswer && res->unknown && !res->done);
        g.idle(10000);
        CHECK_EQ(g.dev.count_type(kNavCtrl), 1);
        CHECK_EQ(g.dev.nav.leg, 1);
        g.dev.done_then_down[kNavCtrl] = 1;
        res = g.control(NavOp::Next);
        CHECK(res && res->outcome == Outcome::LinkLost && res->unknown);
        CHECK_EQ(g.dev.nav.leg, 2);
        CHECK_EQ(g.dev.count_type(kNavCtrl), 2);
        CHECK_EQ(g.dev.nav_ctrls_done, 2);
    }
    {   /* BAD_STATE: the device's navigation changed since the sheet read it (stopped on the device) */
        Rig g;
        CHECK(g.hello());
        const std::uint32_t id = g.upload(r);
        std::optional<ConfirmedFollow> f = g.plan(r, id);
        if (!f) return;
        CHECK(done_of(g.follow(*f)));
        std::optional<ConfirmedControl> next = press_control(NavOp::Next, g.state());
        CHECK(next.has_value());
        if (!next) return;
        g.dev.nav = FakeT114::Nav();   /* stopped on the device */
        std::optional<NavWriteResult> res;
        CHECK(g.c->control(*next, [&](const NavWriteResult &x) { res = x; }));
        g.until([&] { return res.has_value(); });
        CHECK(res && res->outcome == Outcome::DeviceError && res->status == static_cast<std::uint8_t>(Status::BadState));
        CHECK(res && !res->done && !res->unknown);
        CHECK_EQ(g.dev.count_type(kNavCtrl), 1);
    }
}

void client_cancel()
{
    const Route r = mk("Coast walk", 6);
    {   /* during a BUSY wait: the request does not go out again, nothing was done */
        Rig g;
        CHECK(g.hello());
        const std::uint32_t id = g.upload(r);
        std::optional<ConfirmedFollow> f = g.plan(r, id);
        if (!f) return;
        g.dev.busy_for[kNavRoute] = 1;
        std::optional<NavWriteResult> res;
        CHECK(g.c->follow(*f, [&](const NavWriteResult &x) { res = x; }));
        CHECK(!res.has_value());
        CHECK(!g.c->write_unanswered());   /* answered BUSY */
        g.c->cancel();
        g.until([&] { return res.has_value(); });
        CHECK(res && res->outcome == Outcome::Cancelled && !res->done && !res->unknown && res->sent);
        CHECK_EQ(g.dev.count_type(kNavRoute), 1);
        CHECK_EQ(g.dev.nav_routes_done, 0);
    }
    {   /* in flight: the cancel waits for the answer, which says what happened */
        Rig g;
        CHECK(g.hello());
        const std::uint32_t id = g.upload(r);
        std::optional<ConfirmedFollow> f = g.plan(r, id);
        if (!f) return;
        g.dev.deferred = true;
        std::optional<NavWriteResult> res;
        CHECK(g.c->follow(*f, [&](const NavWriteResult &x) { res = x; }));
        CHECK(g.c->write_unanswered());
        g.c->cancel();
        g.until([&] { return res.has_value(); });
        CHECK(res && res->outcome == Outcome::Ok && res->done);
        CHECK(!g.c->write_unanswered());
        CHECK_EQ(g.dev.count_type(kNavRoute), 1);
    }
}

void client_gates_and_state()
{
    const Route r = mk("Coast walk", 6);
    {   /* no HELLO, an operation running: refused, nothing written */
        Rig g;
        std::optional<ConfirmedControl> stop = press_control(NavOp::Stop, NavStateRead());
        CHECK(stop.has_value());
        if (!stop) return;
        CHECK(!g.c->control(*stop, nullptr));
        CHECK(!g.c->nav_state(nullptr));
        CHECK(g.hello());
        g.dev.deferred = true;
        CHECK(g.c->nav_state(nullptr));
        CHECK(!g.c->control(*stop, nullptr));
        g.dev.deferred = false;
        g.until([&] { return !g.c->busy(); });
        CHECK_EQ(g.c->requests_written(kNavCtrl), 0u);
        CHECK_EQ(g.c->requests_written(kNavStateGet), 1u);
    }
    {   /* firmware without navigation (0.10-like features without bit 2): FirmwareOld, nothing written */
        Rig g;
        g.dev.features_override = 0x35F & ~kFeatNav;
        CHECK(g.hello());
        std::optional<ConfirmedControl> stop = press_control(NavOp::Stop, NavStateRead());
        if (!stop) return;
        std::optional<NavWriteResult> res;
        CHECK(g.c->control(*stop, [&](const NavWriteResult &x) { res = x; }));
        CHECK(res && res->outcome == Outcome::FirmwareOld && !res->sent && !res->unknown);
        std::optional<NavStateResult> st;
        CHECK(g.c->nav_state([&](const NavStateResult &x) { st = x; }));
        CHECK(st && st->outcome == Outcome::FirmwareOld);
        CHECK_EQ(g.dev.count_type(kNavCtrl) + g.dev.count_type(kNavStateGet), 0);
    }
    {   /* follow without the route feature */
        Rig g;
        CHECK(g.hello());
        const std::uint32_t id = g.upload(r);
        std::optional<ConfirmedFollow> f = g.plan(r, id);
        if (!f) return;
        g.dev.features_override = 0x35F & ~kFeatRoutes;
        CHECK(g.hello());
        std::optional<NavWriteResult> res;
        CHECK(g.c->follow(*f, [&](const NavWriteResult &x) { res = x; }));
        CHECK(res && res->outcome == Outcome::FirmwareOld && !res->sent);
        CHECK_EQ(g.dev.count_type(kNavRoute), 0);
    }
    {   /* the state read: parsed, a longer record, a lost answer read again (read only), INTERNAL, a short record */
        Rig g;
        CHECK(g.hello());
        const std::uint32_t id = g.upload(r);
        std::optional<ConfirmedFollow> f = g.plan(r, id, FollowOptions{true, NavStart::FirstPoint, 0});
        if (!f) return;
        CHECK(done_of(g.follow(*f)));
        g.dev.nav_state_extra = 6;
        NavStateRead n = g.state();
        CHECK(n.known && n.state.following_route() && n.state.route_id == id && n.state.leg == 0 && n.state.legs == 6);
        CHECK_EQ(n.state.target_lat, to_e7(12.305));   /* reversed: the last point first */
        g.dev.lose_answer[kNavStateGet] = 1;
        const int before = g.dev.count_type(kNavStateGet);
        n = g.state();
        CHECK(n.known);
        CHECK_EQ(g.dev.count_type(kNavStateGet) - before, 2);
        g.dev.force_status[kNavStateGet] = static_cast<int>(Status::Internal);
        std::optional<NavStateResult> st;
        g.c->nav_state([&](const NavStateResult &x) { st = x; });
        g.until([&] { return st.has_value(); });
        CHECK(st && st->outcome == Outcome::DeviceError && st->status == static_cast<std::uint8_t>(Status::Internal));
        /* a record cut short (10 bytes): Malformed */
        g.dev.nav_state_extra = -30;
        st.reset();
        g.c->nav_state([&](const NavStateResult &x) { st = x; });
        g.until([&] { return st.has_value(); });
        CHECK(st && st->outcome == Outcome::Malformed);
        g.dev.nav_state_extra = 0;
    }
    {   /* the unsolicited state frame (0x40) and an event (0x41) with the same seq as the request are no answer */
        Rig g;
        CHECK(g.hello());
        g.dev.deferred = true;
        std::optional<NavStateResult> st;
        CHECK(g.c->nav_state([&](const NavStateResult &x) { st = x; }));
        const std::uint8_t seq = 2;   /* HELLO was 1 */
        g.dev.inject(encode_frame(0x40, seq, Bytes(40, 0x07)));
        g.dev.inject(encode_frame(0x41, seq, Bytes{1, 2, 3}));
        CHECK(!st.has_value());
        g.dev.deferred = false;
        g.until([&] { return st.has_value(); });
        CHECK(st && st->outcome == Outcome::Ok && !st->state.active());
    }
    {   /* a callback that starts the next operation inside the answer (the UI reads the state after Follow) */
        Rig g;
        CHECK(g.hello());
        const std::uint32_t id = g.upload(r);
        std::optional<ConfirmedFollow> f = g.plan(r, id);
        if (!f) return;
        std::optional<NavWriteResult> res;
        std::optional<NavStateResult> st;
        CHECK(g.c->follow(*f, [&](const NavWriteResult &x) {
            res = x;
            g.c->nav_state([&](const NavStateResult &y) { st = y; });
        }));
        g.until([&] { return st.has_value(); });
        CHECK(res && res->done && res->sent && !res->unknown);
        CHECK(st && st->state.active());
        CHECK(!g.c->write_unanswered());
        CHECK_EQ(g.dev.count_type(kNavRoute), 1);
    }
}

/* ---------------------------------------------------------------- the id of a sent route in settings.conf */

/* 0.7.0's reader of routes_sent, as it is in the published 0.7.0 (settings.cpp at 4fedc55): a record has exactly three fields */
std::vector<std::string> v070_routes_sent_ids(const std::string &text)
{
    std::vector<std::string> ids;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        if (line.rfind("routes_sent=", 0) != 0) continue;   /* any other key, routes_sent_gps included, is not this one */
        std::string value = line.substr(12), item;
        value += ',';
        for (char ch : value) {
            if (ch != ',') {
                item += ch;
                continue;
            }
            int colons = 0;
            for (char x : item) colons += x == ':';
            if (colons == 2) ids.push_back(item.substr(0, item.find(':')));
            item.clear();
        }
    }
    return ids;
}

void settings_gps_id()
{
    Settings s;
    note_route_sent(s, "coast-walk", "20261210", 0xabcu, 0x1234abcdu);
    note_route_sent(s, "ridge", "20261211", 0x5u);   /* 0.7.0 style: no id */
    CHECK_EQ(sent_route_gps_id(s, "coast-walk"), 0x1234abcdu);
    CHECK_EQ(sent_route_gps_id(s, "ridge"), 0u);
    CHECK_EQ(sent_route_gps_id(s, "nothing"), 0u);
    const std::string text = serialize_settings(s);
    CHECK(text.find("\nroutes_sent=coast-walk:20261210:abc,ridge:20261211:5\n") != std::string::npos);   /* the 0.7.0 line, unchanged */
    CHECK(text.find("\nroutes_sent_gps=coast-walk:1234abcd\n") != std::string::npos);
    /* round trip */
    Settings b = parse_settings(text);
    CHECK_EQ(b.routes_sent.size(), 2u);
    CHECK_EQ(sent_route_gps_id(b, "coast-walk"), 0x1234abcdu);
    CHECK_EQ(sent_route_gps_id(b, "ridge"), 0u);
    CHECK_EQ(serialize_settings(b), text);
    /* what 0.7.0 reads of it: every record (the new line is another key) */
    CHECK((v070_routes_sent_ids(text) == std::vector<std::string>{"coast-walk", "ridge"}));
    /* a 0.7.0 file: no id, nothing lost */
    const std::string old = "v=1\nunits=km\nroutes_on=coast-walk\nroutes_sent=coast-walk:20261210:abc\n";
    Settings o = parse_settings(old);
    CHECK_EQ(o.routes_sent.size(), 1u);
    CHECK(route_sent(o, "coast-walk") && route_sent(o, "coast-walk")->shape == 0xabcu && route_sent(o, "coast-walk")->date == "20261210");
    CHECK_EQ(sent_route_gps_id(o, "coast-walk"), 0u);
    CHECK(serialize_settings(o).find("routes_sent_gps") == std::string::npos);
    /* the id line before the records it belongs to (any order of lines) */
    Settings k = parse_settings("routes_sent_gps=coast-walk:7fffffff\nroutes_sent=coast-walk:20261210:abc\n");
    CHECK_EQ(sent_route_gps_id(k, "coast-walk"), 0x7fffffffu);
    /* an id without a record is dropped; bad values are ignored */
    k = parse_settings("routes_sent=a:20261210:1,b:20261210:2,c:20261210:3,d:20261210:4,e:20261210:5\n"
                       "routes_sent_gps=a:0,b:xyz,c:123456789,d,e:1:2,gone:99,F:5\n");
    for (const char *id : {"a", "b", "c", "d", "e"}) CHECK_EQ(sent_route_gps_id(k, id), 0u);
    CHECK_EQ(k.routes_sent.size(), 5u);
    CHECK(serialize_settings(k).find("routes_sent_gps") == std::string::npos);
    k = parse_settings("routes_sent=a:20261210:1\nroutes_sent_gps=a:FFFFFFFF\n");
    CHECK_EQ(sent_route_gps_id(k, "a"), 0xFFFFFFFFu);
    /* a new send replaces the id (0: this send's id is not known) */
    note_route_sent(s, "coast-walk", "20261212", 0xabdu, 0x22u);
    CHECK_EQ(sent_route_gps_id(s, "coast-walk"), 0x22u);
    note_route_sent(s, "coast-walk", "20261213", 0xabdu);
    CHECK_EQ(sent_route_gps_id(s, "coast-walk"), 0u);
    /* forgotten with the route */
    note_route_sent(s, "coast-walk", "20261213", 0xabdu, 0x23u);
    CHECK(prune_route_choices(s, {"ridge"}));
    CHECK_EQ(sent_route_gps_id(s, "coast-walk"), 0u);
    CHECK(serialize_settings(s).find("routes_sent_gps") == std::string::npos);
    /* the resolved id feeds the plan: what was sent from this deck is found by it */
    const Route r = mk("Coast walk", 6);
    const RouteEntry e = entry_of(r, 0x0BADF00D);
    Settings t;
    note_route_sent(t, "coast-walk", "20261210", 1, e.id);
    const FollowPlan p = plan_follow({r, sent_route_gps_id(parse_settings(serialize_settings(t)), "coast-walk")}, listing({e}), idle_nav(), hello_011(), {});
    CHECK(p.ok() && p.matched_by_id && p.candidates[0].sent_here);
}

} // namespace

void test_navlink_follow()
{
    codec_messages();
    codec_state();
    codec_nav_vectors();
    plan_problems();
    plan_match();
    plan_saved_id();
    plan_candidates();
    plan_warnings();
    plan_confirm_guards();
    controls();
    client_follow_ok();
    client_follow_answers();
    client_no_retry();
    client_cancel();
    client_gates_and_state();
    settings_gps_id();
}

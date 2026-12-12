/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests, Routes: the model (src/core/routes_model.*). The lengths and legs on hand-worked numbers (tests/fixtures/routes/README.md),
 * the box, the checks, the name rules (the cut at a character boundary for the BLE GPS, with its flag; the auto name), the edits and the
 * undo of kRouteUndoDepth steps.
 */
#include "check.hpp"
#include "place.hpp"
#include "places_gpx.hpp"
#include "routes_model.hpp"
#include "routes_text.hpp"

#include <cmath>
#include <limits>

using namespace atlas;

namespace {

const double kStep = 6371000.0 * 3.14159265358979323846 / 180.0 / 1000.0;   /* 0.001 degree of latitude: 111.1949 m */

RoutePoint P(double lat, double lon, const std::string &name = std::string())
{
    RoutePoint p;
    p.lat = lat;
    p.lon = lon;
    p.name = name;
    return p;
}

Route line(int n, double lat0 = 12.3, double lon = 65.4)
{
    Route r;
    r.name = "Line";
    for (int i = 0; i < n; ++i) r.pts.push_back(P(lat0 + 0.001 * i, lon));
    return r;
}

std::int64_t T(const char *iso)
{
    std::int64_t t = 0;
    CHECK(parse_gpx_time(iso, t));
    return t;
}

void numbers()
{
    const Route r = line(4);
    CHECK_NEAR(route_length_m(r), 3 * kStep, 0.001);
    const std::vector<double> legs = route_legs_m(r);
    CHECK_EQ(legs.size(), 3u);
    for (double l : legs) CHECK_NEAR(l, kStep, 0.001);
    CHECK_NEAR(leg_length_m(r.pts[0], r.pts[3]), 3 * kStep, 0.001);
    /* an empty route and a single point: no leg, length 0 */
    CHECK(route_legs_m(Route()).empty());
    CHECK_EQ(route_length_m(Route()), 0.0);
    CHECK(route_legs_m(line(1)).empty());
    /* a right angle: 0.001 north, then 0.001 east at 12.301 (cos 12.301 deg shorter) */
    Route l;
    l.pts = {P(12.3, 65.4), P(12.301, 65.4), P(12.301, 65.401)};
    const double east = kStep * std::cos(12.301 * 3.14159265358979323846 / 180.0);
    CHECK_NEAR(route_length_m(l), kStep + east, 0.01);
    /* the box */
    Box b;
    CHECK(!route_bbox(Route(), b));
    CHECK(route_bbox(l, b));
    CHECK_NEAR(b.west, 65.4, 1e-12);
    CHECK_NEAR(b.east, 65.401, 1e-12);
    CHECK_NEAR(b.south, 12.3, 1e-12);
    CHECK_NEAR(b.north, 12.301, 1e-12);
    /* named points */
    l.pts[1].name = "Corner";
    CHECK_EQ(named_points(l), 1);
    CHECK(l.pts[1].named() && !l.pts[0].named());
    /* an out-and-back counts both ways */
    Route ob;
    ob.pts = {P(12.3, 65.4), P(12.302, 65.4), P(12.3, 65.4)};
    CHECK_NEAR(route_length_m(ob), 4 * kStep, 0.001);
}

void checks()
{
    Route r = line(2);
    CHECK(check_route(r).ok());
    CHECK(check_route(line(1)).problem == RouteProblem::TooFewPoints);
    CHECK(check_route(Route()).problem == RouteProblem::TooFewPoints);
    Route big = line(kRoutePointsMax);
    CHECK(check_route(big).ok());
    big.pts.push_back(P(1, 1));
    CHECK(check_route(big).problem == RouteProblem::TooManyPoints);
    /* positions: out of range, not finite */
    for (const RoutePoint &bad : {P(90.0001, 0), P(-91, 0), P(0, 180.5), P(0, -181), P(std::nan(""), 0), P(0, std::numeric_limits<double>::infinity())}) {
        Route x = line(3);
        x.pts[1] = bad;
        const RouteCheck c = check_route(x);
        CHECK(c.problem == RouteProblem::BadPosition);
        CHECK_EQ(c.index, 1);
        CHECK(!route_point_valid(bad));
    }
    CHECK(route_point_valid(P(90, 180)) && route_point_valid(P(-90, -180)));
    /* a name is needed: blanks and controls only are no name */
    r.name = " \t\x01 ";
    CHECK(check_route(r).problem == RouteProblem::NoName);
    r.name = "Fine";
    CHECK(check_route(r).ok());
}

void names()
{
    CHECK_EQ(clean_route_name("  a\tb\nc  "), "a b c");
    CHECK_EQ(clean_route_name(std::string(300, 'r')).size(), 100u);
    CHECK_EQ(clean_route_name(""), "");
    /* the auto name, in UTC (and with an offset for a later local-time setting) */
    const std::int64_t t = T("2026-12-10T14:32:59Z");
    CHECK_EQ(auto_route_name(t), "Route 2026-12-10 14:32");
    CHECK_EQ(auto_route_name(t, 3600), "Route 2026-12-10 15:32");
    CHECK_EQ(auto_route_name(t).size(), 22u);                     /* fits the BLE GPS's 24 bytes whole */
    CHECK(!device_route_name(auto_route_name(t)).cut);
    CHECK_EQ(route_name_or_auto("", t), "Route 2026-12-10 14:32");
    CHECK_EQ(route_name_or_auto(" \x01 ", t), "Route 2026-12-10 14:32");
    CHECK_EQ(route_name_or_auto(" Coast walk ", t), "Coast walk");
    CHECK_EQ(std::string(txt::kRouteAutoPrefix), "Route");

    /* the cut for the device: exactly 24 bytes stays, 25 is cut, the flag and the size say so */
    const std::string n24(24, 'a'), n25(25, 'b');
    DeviceText d = device_route_name(n24);
    CHECK(!d.cut);
    CHECK_EQ(d.text, n24);
    CHECK_EQ(d.bytes, 24u);
    d = device_route_name(n25);
    CHECK(d.cut);
    CHECK_EQ(d.text, std::string(24, 'b'));
    CHECK_EQ(d.bytes, 25u);
    /* never inside a UTF-8 sequence: 8 CJK characters are 24 bytes, 9 are 27 -> 8 */
    const std::string cjk9 = "\xE6\xB5\xB7\xE8\xBE\xBA\xE3\x81\xAE\xE6\x95\xA3\xE6\xAD\xA9\xE9\x81\x93\xE3\x81\xA8\xE7\x81\xAF\xE5\x8F\xB0";
    CHECK_EQ(cjk9.size(), 27u);
    d = device_route_name(cjk9);
    CHECK(d.cut);
    CHECK_EQ(d.text, cjk9.substr(0, 24));
    /* a 2-byte character across the limit: "x" x 23 then e-acute (2 bytes) -> 23 bytes */
    const std::string accent = std::string(23, 'x') + "\xC3\xA9";
    d = device_route_name(accent);
    CHECK(d.cut);
    CHECK_EQ(d.text, std::string(23, 'x'));
    /* a 4-byte character */
    const std::string emoji = std::string(10, 'y') + "\xF0\x9F\x97\xBA";   /* 14 bytes: label limit 12 -> 10 */
    d = device_point_label(emoji);
    CHECK(d.cut);
    CHECK_EQ(d.text, std::string(10, 'y'));
    /* the cut drops the blank it would leave at the end */
    d = device_point_label("Old harbour gate");
    CHECK(d.cut);
    CHECK_EQ(d.text, "Old harbour");
    d = device_route_name("Harbour walk to the old lighthouse");
    CHECK_EQ(d.text, "Harbour walk to the old");
    /* labels: 12 bytes */
    CHECK(!device_point_label("Turn left").cut);
    CHECK(!device_point_label("").cut);
    CHECK_EQ(device_point_label("").text, "");
    CHECK_EQ(device_point_label("Lighthouse cafe").text, "Lighthouse c");
    /* every cut of every prefix of a mixed text is valid UTF-8 and at most the limit */
    const std::string mixed = "a\xC3\xA9\xE6\xB5\xB7\xF0\x9F\x97\xBA b c\xE3\x81\xAE" + std::string(30, 'z');
    for (std::size_t len = 0; len <= mixed.size(); ++len) {
        for (std::size_t lim : {kDevPointLabelBytes, kDevRouteNameBytes}) {
            const DeviceText x = device_text(mixed.substr(0, len), lim);
            CHECK(x.text.size() <= lim);
            CHECK_EQ(x.cut, len > lim);
            if (x.cut && !x.text.empty()) CHECK((static_cast<unsigned char>(x.text.back()) & 0xC0) != 0xC0);   /* not the lead byte of a cut sequence */
            if (x.cut) CHECK_EQ(utf8_sanitize(x.text), x.text);                                       /* a cut is whole characters */
            CHECK(mixed.compare(0, x.text.size(), x.text) == 0);
        }
    }
}

void edits()
{
    Route r;
    CHECK(route_add(r, P(1, 1, "A")) == EditResult::Ok);
    CHECK(route_add(r, P(2, 2, "C")) == EditResult::Ok);
    CHECK(route_insert(r, 1, P(1.5, 1.5, "B")) == EditResult::Ok);
    CHECK(route_insert(r, 3, P(3, 3, "D")) == EditResult::Ok);   /* at == size: the end */
    CHECK(route_insert(r, 9, P(3, 3)) == EditResult::BadIndex);
    CHECK(route_add(r, P(95, 0)) == EditResult::BadPosition);
    CHECK_EQ(r.size(), 4);
    CHECK(r.pts[0].name == "A" && r.pts[1].name == "B" && r.pts[2].name == "C" && r.pts[3].name == "D");
    CHECK(route_move_up(r, 0) == EditResult::BadIndex);
    CHECK(route_move_down(r, 3) == EditResult::BadIndex);
    CHECK(route_move_up(r, 4) == EditResult::BadIndex);
    CHECK(route_move_up(r, 2) == EditResult::Ok);                /* A C B D */
    CHECK(r.pts[1].name == "C" && r.pts[2].name == "B");
    CHECK(route_move_down(r, 0) == EditResult::Ok);              /* C A B D */
    CHECK(r.pts[0].name == "C" && r.pts[1].name == "A");
    CHECK(route_remove(r, 9) == EditResult::BadIndex);
    CHECK(route_remove(r, 0) == EditResult::Ok);                 /* A B D */
    CHECK_EQ(r.size(), 3);
    CHECK(r.pts[0].name == "A");
    /* full */
    Route f = line(kRoutePointsMax);
    CHECK(route_add(f, P(1, 1)) == EditResult::Full);
    CHECK(route_insert(f, 0, P(1, 1)) == EditResult::Full);
    CHECK_EQ(f.size(), kRoutePointsMax);
    /* a place's id is carried, not written anywhere */
    RoutePoint fromplace = P(12.5, 65.5, "Cafe");
    fromplace.place_id = 42;
    CHECK(route_add(r, fromplace) == EditResult::Ok);
    CHECK_EQ(r.pts.back().place_id, 42u);
}

std::string names_of(const Route &r)
{
    std::string s;
    for (const RoutePoint &p : r.pts) s += p.name.empty() ? std::string("-") : p.name;
    return s;
}

void undo()
{
    RouteEditor e;
    CHECK(!e.can_undo());
    CHECK(!e.undo());
    CHECK(!e.changed());
    CHECK(e.add(P(1, 1, "A")) == EditResult::Ok);
    CHECK(e.add(P(2, 2, "B")) == EditResult::Ok);
    CHECK(e.add(P(3, 3, "C")) == EditResult::Ok);
    CHECK(e.insert(1, P(1.5, 1.5, "X")) == EditResult::Ok);      /* AXBC */
    CHECK(e.move_down(0) == EditResult::Ok);                      /* XABC */
    CHECK(e.move_up(3) == EditResult::Ok);                        /* XACB */
    CHECK(e.remove(1) == EditResult::Ok);                         /* XCB */
    CHECK_EQ(names_of(e.route()), "XCB");
    CHECK(e.changed());
    CHECK_EQ(e.undo_steps(), 7u);
    /* refused edits leave no step */
    CHECK(e.remove(9) == EditResult::BadIndex);
    CHECK(e.move_up(0) == EditResult::BadIndex);
    CHECK(e.add(P(99, 0)) == EditResult::BadPosition);
    CHECK_EQ(e.undo_steps(), 7u);
    /* undo walks back exactly */
    const char *const expect[] = {"XACB", "XABC", "AXBC", "ABC", "AB", "A", ""};
    for (const char *x : expect) {
        CHECK(e.undo());
        CHECK_EQ(names_of(e.route()), std::string(x));
    }
    CHECK(!e.can_undo());
    CHECK(!e.changed());                                          /* back where it started */
    /* the removed point comes back whole (position, name, place id) */
    RoutePoint q = P(4.25, 5.5, "Kept");
    q.place_id = 7;
    q.has_ele = true;
    q.ele = 12.5;
    CHECK(e.add(q) == EditResult::Ok);
    CHECK(e.add(P(6, 6)) == EditResult::Ok);
    CHECK(e.remove(0) == EditResult::Ok);
    CHECK(e.undo());
    const RoutePoint &back = e.route().pts[0];
    CHECK(back.lat == 4.25 && back.lon == 5.5 && back.name == "Kept" && back.place_id == 7u && back.has_ele && back.ele == 12.5);
    /* the depth: only the last kRouteUndoDepth edits can be undone */
    RouteEditor d(line(3));
    for (int i = 0; i < kRouteUndoDepth + 20; ++i) CHECK(d.add(P(20 + i * 0.001, 20)) == EditResult::Ok);
    CHECK_EQ(d.undo_steps(), static_cast<std::size_t>(kRouteUndoDepth));
    int undone = 0;
    while (d.undo()) ++undone;
    CHECK_EQ(undone, kRouteUndoDepth);
    CHECK_EQ(d.route().size(), 3 + 20);                           /* the 20 oldest additions stay */
    CHECK(d.changed());
    d.mark_saved();
    CHECK(!d.changed());
    /* a saved route and an undo after the save: changed again */
    RouteEditor s(line(2));
    CHECK(s.add(P(5, 5)) == EditResult::Ok);
    s.mark_saved();
    CHECK(s.undo());
    CHECK(s.changed());
    Route taken = s.take();
    CHECK_EQ(taken.size(), 2);
}

} // namespace

void test_routes_model()
{
    numbers();
    checks();
    names();
    edits();
    undo();
}

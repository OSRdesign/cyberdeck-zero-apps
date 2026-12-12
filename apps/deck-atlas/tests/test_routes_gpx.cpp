/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests, Routes: the GPX reader and writer (src/core/routes_gpx.*). The fixtures of tests/fixtures/routes with their
 * hand-worked numbers, the file-level answers (cannot read, too big, no routes), the limits (16 MB, kRoutePointsMax points, the routes
 * one file may hold), every truncation of a file (an error until the whole root is read), hostile text, 3000 mutations, the writer's
 * golden text and its round trip, and that the Places reader still ignores routes exactly as before.
 */
#include "check.hpp"
#include "place.hpp"
#include "places_gpx.hpp"
#include "routes_gpx.hpp"
#include "tracks_gpx.hpp"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <string>

using namespace atlas;

namespace {

const double kStep = 6371000.0 * 3.14159265358979323846 / 180.0 / 1000.0;

std::string fixture(const char *name) { return test_read_file(test_app_dir() + "/tests/fixtures/routes/" + name); }

std::int64_t T(const char *iso)
{
    std::int64_t t = 0;
    CHECK(parse_gpx_time(iso, t));
    return t;
}

void coast_fixture()
{
    const std::string text = fixture("coast-walk.gpx");
    CHECK(!text.empty());
    RoutesGpxResult r = parse_routes_gpx(text);
    CHECK(r.ok());
    CHECK_EQ(r.rte_total, 1);                                  /* the <rte> inside <extensions> is not a route */
    CHECK_EQ(r.wpt_count, 1);
    CHECK_EQ(r.trk_count, 1);
    CHECK_EQ(static_cast<int>(r.routes.size()), 1);
    const ParsedRoute &p = r.routes[0];
    CHECK_EQ(p.route.name, "Coast walk");
    CHECK_EQ(p.points_total, 4);
    CHECK_EQ(p.bad_points, 0);
    CHECK(!p.too_long && !p.too_few());
    CHECK_EQ(p.route.size(), 4);
    CHECK_EQ(p.route.pts[0].name, "Start");
    CHECK(p.route.pts[0].has_ele && p.route.pts[0].ele == 5.0);
    CHECK(p.route.pts[0].has_time);
    CHECK_EQ(p.route.pts[0].time, T("2026-12-01T09:00:00Z"));
    CHECK(!p.route.pts[1].named() && !p.route.pts[1].has_ele && !p.route.pts[1].has_time);
    CHECK_EQ(p.route.pts[2].name, "Old harbour gate");
    CHECK_EQ(p.route.pts[3].name, "End");
    CHECK(!p.route.pts[3].has_ele && !p.route.pts[3].has_time);   /* "not a number", "yesterday" */
    CHECK_NEAR(p.route.pts[3].lat, 12.303, 1e-12);
    CHECK_EQ(p.route.pts[0].place_id, 0u);
    /* the numbers */
    CHECK_EQ(p.stats.points, 4);
    CHECK_EQ(p.stats.named, 3);
    CHECK_NEAR(p.stats.length_m, 3 * kStep, 0.001);
    CHECK_NEAR(p.stats.length_m, route_length_m(p.route), 1e-9);
    CHECK(p.stats.has_box);
    CHECK_NEAR(p.stats.box.south, 12.3, 1e-12);
    CHECK_NEAR(p.stats.box.north, 12.303, 1e-12);
    CHECK_NEAR(p.stats.last_lat, 12.303, 1e-12);
    /* the same numbers without the points */
    RoutesParseOptions o;
    o.keep_points = false;
    RoutesGpxResult n = parse_routes_gpx(text, o);
    CHECK(n.ok());
    CHECK(n.routes[0].route.pts.empty());
    CHECK_EQ(n.routes[0].points_total, 4);
    CHECK_NEAR(n.routes[0].stats.length_m, p.stats.length_m, 1e-9);
    CHECK_EQ(n.routes[0].route.name, "Coast walk");
}

void mixed_fixture()
{
    RoutesGpxResult r = parse_routes_gpx(fixture("mixed.gpx"));
    CHECK(r.ok());
    CHECK_EQ(r.rte_total, 5);
    CHECK_EQ(static_cast<int>(r.routes.size()), 5);
    const ParsedRoute &cjk = r.routes[0];
    CHECK_EQ(cjk.route.name, "\xE6\xB5\xB7\xE8\xBE\xBA\xE3\x81\xAE\xE6\x95\xA3\xE6\xAD\xA9\xE9\x81\x93\xE3\x81\xA8\xE7\x81\xAF\xE5\x8F\xB0");
    CHECK_EQ(cjk.route.name.size(), 27u);
    CHECK(device_route_name(cjk.route.name).cut);
    CHECK_EQ(device_route_name(cjk.route.name).text.size(), 24u);
    CHECK_EQ(cjk.route.pts[0].name, "\xE7\x81\xAF\xE5\x8F\xB0");
    CHECK_EQ(cjk.stats.named, 1);
    CHECK(r.routes[1].too_few());
    CHECK_EQ(r.routes[1].points_total, 1);
    CHECK_EQ(r.routes[2].points_total, 2);
    CHECK_EQ(r.routes[2].bad_points, 2);
    CHECK_NEAR(r.routes[2].stats.length_m, kStep, 0.001);
    CHECK_EQ(r.routes[3].route.name, "");                      /* no name: the import gives it the auto name */
    CHECK_EQ(r.routes[3].points_total, 2);
    CHECK(r.routes[4].too_few());
    CHECK_EQ(r.routes[4].points_total, 0);
    CHECK(!r.routes[4].stats.has_box);
    /* the places sample has a route of one point (Places ignores it) */
    RoutesGpxResult sp = parse_routes_gpx(test_read_file(test_app_dir() + "/tests/fixtures/places/sample.gpx"));
    CHECK(sp.ok());
    CHECK_EQ(sp.rte_total, 1);
    CHECK(sp.routes[0].too_few());
    CHECK_EQ(sp.routes[0].route.pts[0].name, "Not a place");
    CHECK_EQ(sp.wpt_count, 14);
    /* the tracks fixture with a route only */
    RoutesGpxResult o = parse_routes_gpx(test_read_file(test_app_dir() + "/tests/fixtures/tracks/routes-only.gpx"));
    CHECK(o.ok());
    CHECK_EQ(o.routes[0].route.name, "Only a route");
    CHECK_EQ(o.routes[0].points_total, 2);
}

void file_errors()
{
    CHECK(parse_routes_gpx("").error == RoutesFileError::CannotRead);
    CHECK(parse_routes_gpx("hello").error == RoutesFileError::CannotRead);
    CHECK(parse_routes_gpx("<html><body/></html>").error == RoutesFileError::CannotRead);
    CHECK(parse_routes_gpx("<html><body/></html>").detail == GpxError::NotGpx);
    /* waypoints only, tracks only, an empty gpx: no routes */
    CHECK(parse_routes_gpx(test_read_file(test_app_dir() + "/tests/fixtures/places/golden-write.gpx")).error == RoutesFileError::NoRoutes);
    CHECK(parse_routes_gpx(test_read_file(test_app_dir() + "/tests/fixtures/tracks/walk-basic.gpx")).error == RoutesFileError::NoRoutes);
    RoutesGpxResult e = parse_routes_gpx("<gpx/>");
    CHECK(e.error == RoutesFileError::NoRoutes);
    CHECK(e.routes.empty());
    /* a mismatched tag, a second root, an unclosed comment */
    CHECK(parse_routes_gpx("<gpx><rte></trk></gpx>").error == RoutesFileError::CannotRead);
    CHECK(parse_routes_gpx("<gpx></gpx><gpx></gpx>").error == RoutesFileError::CannotRead);
    CHECK(parse_routes_gpx("<gpx><!-- x </gpx>").error == RoutesFileError::CannotRead);
    /* too big: over the limit before anything is read; exactly the limit is read */
    RoutesParseOptions small;
    small.max_bytes = 100;
    const std::string text = "<gpx><rte><name>x</name><rtept lat='1' lon='2'/><rtept lat='1.001' lon='2'/></rte></gpx>";
    CHECK(text.size() < 100);
    CHECK(parse_routes_gpx(text, small).ok());
    const std::string padded = text + std::string(100 - text.size(), ' ');
    CHECK(parse_routes_gpx(padded, small).ok());
    RoutesGpxResult big = parse_routes_gpx(padded + " ", small);
    CHECK(big.error == RoutesFileError::TooBig);
    CHECK(big.detail == GpxError::TooBig);
    CHECK(parse_routes_gpx(std::string(kGpxMaxBytes + 1, ' ')).error == RoutesFileError::TooBig);
    /* names: the place rules (controls out, 100 characters), first <name> wins, gpx: prefixes */
    RoutesGpxResult n = parse_routes_gpx("<gpx:gpx xmlns:gpx='x'><gpx:rte><gpx:name> a\tb </gpx:name><gpx:name>second</gpx:name>"
                                         "<gpx:rtept lat='1' lon='2'><gpx:name>p1</gpx:name><gpx:name>p2</gpx:name></gpx:rtept></gpx:rte></gpx:gpx>");
    CHECK(n.ok());
    CHECK_EQ(n.routes[0].route.name, "a b");
    CHECK_EQ(n.routes[0].route.pts[0].name, "p1");
    /* a <name> directly in a point's <extensions> is not the point's name */
    RoutesGpxResult x = parse_routes_gpx("<gpx><rte><rtept lat='1' lon='2'><extensions><name>no</name></extensions></rtept></rte></gpx>");
    CHECK(x.ok());
    CHECK_EQ(x.routes[0].route.pts[0].name, "");
    /* a route name after the points still counts; a point's name is not the route's */
    RoutesGpxResult late = parse_routes_gpx("<gpx><rte><rtept lat='1' lon='2'><name>pt</name></rtept><name>Late</name></rte></gpx>");
    CHECK_EQ(late.routes[0].route.name, "Late");
}

void limits()
{
    auto make = [](int n) {
        std::string s = "<gpx><rte><name>Long</name>";
        s.reserve(static_cast<std::size_t>(n) * 40 + 100);
        char buf[96];
        for (int i = 0; i < n; ++i) {
            std::snprintf(buf, sizeof buf, "<rtept lat=\"%.6f\" lon=\"65.4\"/>", 10.0 + i * 0.00001);
            s += buf;
        }
        s += "</rte></gpx>";
        return s;
    };
    RoutesGpxResult a = parse_routes_gpx(make(kRoutePointsMax));
    CHECK(a.ok());
    CHECK(!a.routes[0].too_long);
    CHECK_EQ(a.routes[0].route.size(), kRoutePointsMax);
    CHECK_EQ(a.routes[0].stats.points, kRoutePointsMax);
    RoutesGpxResult b = parse_routes_gpx(make(kRoutePointsMax + 1));
    CHECK(b.ok());
    CHECK(b.routes[0].too_long);
    CHECK_EQ(b.routes[0].points_total, kRoutePointsMax + 1);
    CHECK_EQ(b.routes[0].route.size(), 0);
    CHECK_EQ(b.routes[0].stats.points, kRoutePointsMax + 1);
    /* the progress counter */
    std::atomic<int> progress(-1);
    RoutesParseOptions o;
    o.progress = &progress;
    parse_routes_gpx(make(1234), o);
    CHECK_EQ(progress.load(), 1234);
    /* more routes than one read keeps */
    std::string many = "<gpx>";
    for (int i = 0; i < kRoutesParseKeep + 50; ++i) many += "<rte><rtept lat='1' lon='2'/><rtept lat='1' lon='3'/></rte>";
    many += "</gpx>";
    RoutesGpxResult m = parse_routes_gpx(many);
    CHECK(m.ok());
    CHECK_EQ(m.rte_total, kRoutesParseKeep + 50);
    CHECK_EQ(static_cast<int>(m.routes.size()), kRoutesParseKeep);
    CHECK_EQ(m.not_kept, 50);
}

void truncations()
{
    for (const char *name : {"coast-walk.gpx", "mixed.gpx"}) {
        const std::string text = fixture(name);
        const std::size_t end = text.rfind("</gpx>") + 6;
        const RoutesGpxResult full = parse_routes_gpx(text);
        CHECK(full.ok());
        for (std::size_t cut = 0; cut < text.size(); ++cut) {
            const RoutesGpxResult r = parse_routes_gpx(text.substr(0, cut));
            if (cut < end) {
                CHECK(r.error == RoutesFileError::CannotRead);
                CHECK(r.routes.empty());
            } else {
                CHECK(r.ok());
                CHECK_EQ(r.routes.size(), full.routes.size());
            }
        }
    }
    /* the writer's own text, cut at every byte */
    Route w;
    w.name = "Cut & paste";
    for (int i = 0; i < 4; ++i) {
        RoutePoint p;
        p.lat = 12.3 + i * 0.001;
        p.lon = 65.4;
        p.name = i % 2 ? "" : "P" + std::to_string(i);
        w.pts.push_back(p);
    }
    const std::string text = write_route_gpx(w);
    const std::size_t end = text.rfind("</gpx>") + 6;
    for (std::size_t cut = 0; cut < text.size(); ++cut) {
        const RoutesGpxResult r = parse_routes_gpx(text.substr(0, cut));
        if (cut < end) CHECK(!r.ok());
        else CHECK(r.ok() && r.routes[0].route.size() == 4);
    }
}

void hostile()
{
    std::string deep = "<gpx>";
    for (int i = 0; i < 200; ++i) deep += "<a>";
    CHECK(parse_routes_gpx(deep).error == RoutesFileError::CannotRead);
    std::string deep_rte = "<gpx><rte>";
    for (int i = 0; i < 200; ++i) deep_rte += "<rtept lat='1' lon='2'>";
    CHECK(parse_routes_gpx(deep_rte).error == RoutesFileError::CannotRead);
    const std::string bomb = "<?xml version='1.0'?><!DOCTYPE g [<!ENTITY a \"aaaaaaaaaa\"><!ENTITY b \"&a;&a;&a;&a;&a;&a;&a;&a;&a;&a;\">]>"
                             "<gpx><rte><name>&b;&b;&b;&a;&unknown;</name></rte></gpx>";
    RoutesGpxResult r = parse_routes_gpx(bomb);
    CHECK(r.ok());
    CHECK_EQ(r.routes[0].route.name, "&b;&b;&b;&a;&unknown;");     /* nothing is expanded */
    RoutesGpxResult big = parse_routes_gpx("<gpx><rte><name>" + std::string(200000, 'x') + "</name></rte></gpx>");
    CHECK(big.ok());
    CHECK_EQ(big.routes[0].route.name.size(), 100u);
    RoutesGpxResult bigpt = parse_routes_gpx("<gpx><rte><rtept lat='1' lon='2'><name>" + std::string(200000, 'y') + "</name></rtept></rte></gpx>");
    CHECK(bigpt.ok());
    CHECK_EQ(bigpt.routes[0].route.pts[0].name.size(), 100u);
    std::string attrs = "<gpx><rte><rtept";
    for (int i = 0; i < 500; ++i) attrs += " a" + std::to_string(i) + "='v'";
    attrs += " lat='1' lon='2'/></rte></gpx>";
    RoutesGpxResult a = parse_routes_gpx(attrs);
    CHECK(a.ok());
    CHECK_EQ(a.routes[0].points_total, 0);                     /* lat and lon came after the 64 attributes kept: a bad point */
    CHECK_EQ(a.routes[0].bad_points, 1);
    std::string bin = "<gpx>";
    for (int i = 0; i < 2000; ++i) bin += static_cast<char>(i * 7 + 3);
    CHECK(parse_routes_gpx(bin).error == RoutesFileError::CannotRead);
    CHECK_EQ(parse_routes_gpx("<gpx><rte><name>&#0;&#xD800;&#x110000;&#65;</name></rte></gpx>").routes[0].route.name, "A");
    CHECK_EQ(parse_routes_gpx(std::string("<gpx><rte><name>ab\xC3(cd</name></rte></gpx>")).routes[0].route.name, "ab(cd");
    /* numbers that are not numbers: hex, inf, nan, blanks, locale commas, duplicates (the first one counts) */
    RoutesGpxResult num = parse_routes_gpx("<gpx><rte>"
                                           "<rtept lat='0x10' lon='2'/><rtept lat='inf' lon='2'/><rtept lat='nan' lon='2'/>"
                                           "<rtept lat='12,5' lon='2'/><rtept lat='' lon='2'/><rtept lat='1e999' lon='2'/>"
                                           "<rtept lat='-90' lon='180'/><rtept lat='1' lat='99' lon='2'/></rte></gpx>");
    CHECK(num.ok());
    CHECK_EQ(num.routes[0].points_total, 2);
    CHECK_EQ(num.routes[0].bad_points, 6);
    CHECK_NEAR(num.routes[0].route.pts[1].lat, 1.0, 1e-12);
    /* <ele> and <time>: unreasonable values are dropped, the point stays */
    RoutesGpxResult et = parse_routes_gpx("<gpx><rte><rtept lat='1' lon='2'><ele>1e9</ele><time>2026-13-40T99:00:00Z</time></rtept></rte></gpx>");
    CHECK(et.ok());
    CHECK(!et.routes[0].route.pts[0].has_ele && !et.routes[0].route.pts[0].has_time);
    /* CDATA in a name */
    CHECK_EQ(parse_routes_gpx("<gpx><rte><name><![CDATA[a<b]]></name></rte></gpx>").routes[0].route.name, "a<b");
}

void mutations()
{
    /* one document: mixed.gpx with the route of coast-walk.gpx added */
    const std::string coast = fixture("coast-walk.gpx");
    std::string base = fixture("mixed.gpx");
    const std::size_t from = coast.find("<rte>"), to = coast.rfind("</rte>") + 6;
    base.insert(base.rfind("</gpx>"), coast.substr(from, to - from) + "\n");
    CHECK(parse_routes_gpx(base).ok());
    CHECK_EQ(parse_routes_gpx(base).rte_total, 6);
    std::uint32_t seed = 4242;
    auto rnd = [&]() {
        seed = seed * 1664525u + 1013904223u;
        return seed >> 8;
    };
    int ok = 0, bad = 0;
    for (int i = 0; i < 3000; ++i) {
        std::string m = base;
        const int edits = 1 + static_cast<int>(rnd() % 4);
        for (int k = 0; k < edits; ++k) {
            const std::size_t at = rnd() % m.size();
            switch (rnd() % 4) {
            case 0: m[at] = static_cast<char>(rnd()); break;
            case 1: m.erase(at, 1 + rnd() % 8); break;
            case 2: m.insert(at, 1, "<>&\"'/="[rnd() % 7]); break;
            default: m.resize(at); break;
            }
            if (m.empty()) m = "x";
        }
        RoutesGpxResult r = parse_routes_gpx(m);
        if (r.ok()) {
            ++ok;
            for (const ParsedRoute &p : r.routes) {
                CHECK(p.route.size() <= p.points_total);
                CHECK(std::isfinite(p.stats.length_m));
                for (const RoutePoint &q : p.route.pts) CHECK(route_point_valid(q));
            }
        } else {
            ++bad;
            CHECK(r.routes.empty());
        }
    }
    CHECK(ok > 100 && bad > 100);
}

void writer()
{
    Route r;
    r.name = "Golden <walk> & \"co\"";
    RoutePoint p;
    p.lat = 12.3;
    p.lon = 65.4;
    p.name = "Start & go";
    p.has_ele = true;
    p.ele = 5.04;
    p.has_time = true;
    p.time = T("2026-12-08T10:00:00Z");
    p.place_id = 99;                                           /* run-local: never written */
    r.pts.push_back(p);
    RoutePoint q;
    q.lat = -12.30011;
    q.lon = -65.4;
    r.pts.push_back(q);
    const std::string golden =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<gpx version=\"1.1\" creator=\"Deck Atlas\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n"
        "  <rte>\n"
        "    <name>Golden &lt;walk&gt; &amp; &quot;co&quot;</name>\n"
        "    <rtept lat=\"12.300000\" lon=\"65.400000\"><ele>5.0</ele><time>2026-12-08T10:00:00Z</time><name>Start &amp; go</name></rtept>\n"
        "    <rtept lat=\"-12.300110\" lon=\"-65.400000\"></rtept>\n"
        "  </rte>\n"
        "</gpx>\n";
    CHECK_EQ(write_route_gpx(r), golden);
    CHECK(golden.find("<desc") == std::string::npos && golden.find("<extensions") == std::string::npos);
    RoutesGpxResult back = parse_routes_gpx(golden);
    CHECK(back.ok());
    CHECK_EQ(back.routes[0].route.name, r.name);
    CHECK_EQ(back.routes[0].route.pts[0].name, "Start & go");
    CHECK_EQ(back.routes[0].route.pts[0].place_id, 0u);
    CHECK(back.routes[0].route.pts[0].has_time && back.routes[0].route.pts[0].time == p.time);
    CHECK_NEAR(back.routes[0].route.pts[1].lat, -12.30011, 1e-9);
    /* several routes in one file, in order */
    Route s = r;
    s.name = "Second";
    const std::string two = write_routes_gpx({r, s});
    RoutesGpxResult t = parse_routes_gpx(two);
    CHECK(t.ok());
    CHECK_EQ(t.rte_total, 2);
    CHECK_EQ(t.routes[1].route.name, "Second");
    CHECK_EQ(write_routes_gpx({}), routes_gpx_head() + routes_gpx_tail());
    /* the pieces */
    CHECK_EQ(rtept_xml(q), "    <rtept lat=\"-12.300110\" lon=\"-65.400000\"></rtept>\n");
    Route empty;
    empty.name = "E";
    CHECK_EQ(route_xml(empty), "  <rte>\n    <name>E</name>\n  </rte>\n");
    /* a fixture goes through the writer and back without changing a number (6 decimals: 0.11 m at most) */
    RoutesGpxResult f = parse_routes_gpx(fixture("coast-walk.gpx"));
    RoutesGpxResult g = parse_routes_gpx(write_route_gpx(f.routes[0].route));
    CHECK(g.ok());
    CHECK_NEAR(g.routes[0].stats.length_m, f.routes[0].stats.length_m, 1e-6);
    CHECK_EQ(g.routes[0].stats.named, 3);
    for (std::size_t i = 0; i < f.routes[0].route.pts.size(); ++i) CHECK_EQ(g.routes[0].route.pts[i].name, f.routes[0].route.pts[i].name);
    /* the name's characters XML cannot hold are dropped on the way out */
    Route c;
    c.name = std::string("a") + '\x01' + "b";
    c.pts.push_back(q);
    CHECK_EQ(parse_routes_gpx(write_route_gpx(c)).routes[0].route.name, "ab");
}

void places_still_ignore_routes()
{
    /* the Places reader: a route is noted (has_tracks), never read as places, exactly as before */
    GpxResult g = parse_gpx(fixture("coast-walk.gpx"));
    CHECK(g.ok());
    CHECK(g.has_tracks);
    CHECK_EQ(g.wpt_total, 1);
    CHECK_EQ(static_cast<int>(g.places.size()), 1);
    CHECK_EQ(g.places[0].name, "A waypoint, not a route");
    GpxResult m = parse_gpx(fixture("mixed.gpx"));
    CHECK(m.ok());
    CHECK(m.has_tracks);
    CHECK(m.places.empty());
    /* a file written by the route writer reads in Places as no place, with the note */
    Route r;
    r.name = "R";
    r.pts.resize(2);
    GpxResult w = parse_gpx(write_route_gpx(r));
    CHECK(w.ok());
    CHECK(w.has_tracks);
    CHECK(w.places.empty());
    /* and the tracks reader only counts routes */
    TracksGpxResult t = parse_tracks_gpx(fixture("coast-walk.gpx"));
    CHECK(t.ok());
    CHECK_EQ(t.trk_total, 1);
    CHECK(parse_tracks_gpx(fixture("mixed.gpx")).error == TracksFileError::NoTracks);
    /* the places and tracks writers never write a route */
    Place a;
    a.name = "x";
    a.lat = 1;
    a.lon = 2;
    CHECK(write_gpx({a}).find("<rte") == std::string::npos);
}

} // namespace

void test_routes_gpx()
{
    coast_fixture();
    mixed_fixture();
    file_errors();
    limits();
    truncations();
    hostile();
    mutations();
    writer();
    places_still_ignore_routes();
}

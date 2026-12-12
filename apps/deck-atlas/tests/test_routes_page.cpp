/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests: the words and numbers of the Routes pages (core/routes_page.*), the Send preview and its result (core/route_send_model.*), and the
 * routes' settings (shown on the map, the record of the last send). Made-up routes in the open sea (12.3 N, 65.4 E).
 */
#include "check.hpp"

#include "route_send_model.hpp"
#include "routes_page.hpp"
#include "tracks_text.hpp"
#include "settings.hpp"

#include <string>
#include <vector>

using namespace atlas;

namespace {

bool has(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }

Route line_route(const std::string &name, int n, double step_deg = 0.001)
{
    Route r;
    r.name = name;
    for (int i = 0; i < n; ++i) {
        RoutePoint p;
        p.lat = 12.3 + step_deg * i;
        p.lon = 65.4;
        r.pts.push_back(p);
    }
    return r;
}

RouteInfo info_of(const std::string &id, const Route &r)
{
    RouteInfo i;
    i.id = id;
    i.name = r.name;
    i.points = r.size();
    i.length_m = route_length_m(r);
    return i;
}

void test_words()
{
    CHECK_EQ(route_distance(4200, Units::Km), std::string("4.2 km"));
    CHECK_EQ(route_distance(0, Units::Km), std::string("0.0 km"));
    CHECK_EQ(route_distance(11840, Units::Km), std::string("11.8 km"));
    CHECK_EQ(route_distance(240000, Units::Km), std::string("240 km"));
    CHECK_EQ(route_distance(99960, Units::Km), std::string("100 km"));
    CHECK_EQ(route_distance(4184, Units::Mi), std::string("2.6 mi"));
    CHECK_EQ(route_distance(-1, Units::Km), std::string());
    CHECK_EQ(route_points_word(1), std::string("1 point"));
    CHECK_EQ(route_points_word(12), std::string("12 points"));
    CHECK_EQ(route_points_word(1200), std::string("1,200 points"));
    CHECK_EQ(route_made_date("route-20261204-101500"), std::string("2026-12-04"));
    CHECK_EQ(route_made_date("route-20261204-101500-2"), std::string("2026-12-04"));
    CHECK_EQ(route_made_date("route-2026"), std::string());
    CHECK_EQ(route_made_date("track-20261204-101500"), std::string());
    CHECK_EQ(route_made_date("route-20261304-101500"), std::string());
    CHECK_EQ(route_count_text(2), std::string("2 of 100 routes"));
    CHECK_EQ(route_count_text(0), std::string("0 of 100 routes"));
    CHECK_EQ(routes_word(1), std::string("1 route"));
    CHECK_EQ(routes_word(3), std::string("3 routes"));
    /* On BLE GPS: the record of the last send from this deck */
    CHECK_EQ(route_on_gps(nullptr, 7), std::string("not sent"));
    RouteSent s{"route-20261204-101500", "20261210", 7};
    CHECK_EQ(route_on_gps(&s, 7), std::string("sent 2026-12-10"));
    CHECK_EQ(route_on_gps(&s, 8), std::string("sent 2026-12-10, changed since"));
    /* never the board's name */
    CHECK(!has(txt::kSendNote, "T114") && !has(txt::kRtDeleteText, "T114") && !has(txt::kRtRenameHint, "T114"));
}

void test_list_and_page()
{
    const Route r = line_route("Harbour loop", 12, 0.003);
    const RouteInfo i = info_of("route-20261204-101500", r);
    const RouteListText t = route_list_text(i, true, "not sent", Units::Km);
    CHECK_EQ(t.label, std::string(txt::kMarkOn) + "Harbour loop");
    CHECK_EQ(t.value, route_distance(i.length_m, Units::Km));
    CHECK(has(t.detail_full, "12 points"));
    CHECK(has(t.detail_full, "made 2026-12-04"));
    CHECK(has(t.detail_full, "on the BLE GPS: not sent"));
    CHECK(t.detail_short.size() < t.detail_full.size());
    CHECK(has(t.detail_short, "not sent"));
    CHECK_EQ(route_list_text(i, false, "not sent", Units::Km).label, std::string(txt::kMarkOff) + "Harbour loop");
    RouteInfo odd = i;
    odd.id = "imported";   /* no date in the id: no "made" */
    CHECK(!has(route_list_text(odd, false, "not sent", Units::Km).detail_full, "made"));

    const std::vector<RouteCardRow> c = route_card_rows(i, "not sent", Units::Km);
    CHECK_EQ(c.size(), 4u);
    CHECK_EQ(c[0].name, std::string("Length"));
    CHECK_EQ(c[1].value, std::string("12"));
    CHECK_EQ(c[2].name, std::string("Legs"));
    CHECK_EQ(c[2].value, std::string("11"));
    CHECK_EQ(c[3].name, std::string("On BLE GPS"));
    CHECK_EQ(c[3].value, std::string("not sent"));
    CHECK_EQ(route_more_variants(true).front(), std::string("More: Navigation controls, Rename, Export GPX, Delete (Ctrl+O or a 3 s hold)"));
    CHECK(!has(route_more_variants(false).front(), "Ctrl"));
    /* the list's hint line: the Tracks list's words; every form names the options */
    CHECK_EQ(route_hint_variants(true).back(), std::string("Ctrl+O: options"));
    CHECK_EQ(route_hint_variants(false).back(), std::string("Hold 3 s: options"));
    for (const bool kb : {true, false})
        for (const std::string &h : route_hint_variants(kb)) CHECK(has(h, "options"));
    CHECK(!has(route_hint_variants(false).front(), "Ctrl"));
    /* the empty list: a point is picked on the map (a tap pans it) */
    CHECK(has(txt::kRtEmptyText, "spots you pick on the map"));

    CHECK_EQ(route_delete_title("Harbour loop"), std::string("Delete Harbour loop?"));
    CHECK_EQ(route_delete_title("Dune walk to the lighthouse and back"), std::string("Delete this route?"));
    const std::vector<std::string> dl = route_delete_lines(i, Units::Km);
    CHECK_EQ(dl.size(), 3u);
    CHECK(has(dl[1], "12 points"));
    CHECK(has(dl[2], "last-deleted.gpx.bak"));
    CHECK(has(dl[2], "BLE GPS stays"));
    CHECK_EQ(export_routes_done(1, "on the USB stick", {"Harbour loop.gpx"}), std::string("1 route on the USB stick as Harbour loop.gpx."));
}

void test_editor_words()
{
    Route r = line_route("Harbour loop", 6, 0.005);
    r.pts[0].name = "Start pier";
    r.pts[2].name = "Water point";
    const std::string plate = route_plate("Harbour loop", r, Units::Km);
    CHECK(has(plate, "Harbour loop"));
    CHECK(has(plate, "6 points"));
    CHECK(has(plate, " km"));
    CHECK(has(route_plate("", Route(), Units::Km), "New route"));
    CHECK(has(route_plate("", Route(), Units::Km), "0 points"));
    CHECK_EQ(route_point_label(r, 0), std::string("1  Start pier"));
    CHECK_EQ(route_point_label(r, 1), std::string("2  Point on the map"));
    CHECK_EQ(route_point_label(r, 1, true), std::string("2  Map point"));
    CHECK_EQ(route_point_label(r, 0, true), std::string("1  Start pier"));   /* a name stays whole: only the made-up words are shorter */
    CHECK_EQ(route_point_label(r, 2), std::string("3  Water point"));
    CHECK_EQ(route_point_label(r, 6), std::string());
    CHECK_EQ(route_point_label(r, -1), std::string());
    const std::vector<double> d = route_distances_so_far(r);
    CHECK_EQ(d.size(), 6u);
    CHECK_NEAR(d[0], 0.0, 1e-9);
    CHECK(d[1] > 500 && d[1] < 600);   /* 0.005 degree of latitude: 556 m */
    CHECK_NEAR(d[5], route_length_m(r), 1e-6);
    const std::vector<std::string> f = route_points_footer(r, Units::Km, true);
    CHECK_EQ(f.size(), 3u);
    CHECK(has(f[0], "6 points"));
    CHECK(has(f[0], "hold or Ctrl+O for options"));
    CHECK(!has(route_points_footer(r, Units::Km, false)[0], "Ctrl"));
    CHECK(f[1].size() < f[0].size());
}

void test_import_words()
{
    RoutesGpxResult file;
    file.rte_total = 3;
    ParsedRoute a;
    a.route = line_route("Coast walk", 4);
    a.points_total = 4;
    a.stats.length_m = 333.6;
    ParsedRoute b;
    b.route.name = "One point only";
    b.points_total = 1;
    ParsedRoute c;
    c.route = line_route("Old town", 3);
    c.points_total = 3;
    file.routes = {a, b, c};
    RoutesImportPlan plan;
    plan.total = 3;
    plan.add.push_back(a.route);
    plan.no_points = 1;
    plan.already_here = 1;
    const RouteImportText t = route_import_text(plan, file, "mixed.gpx", false);
    CHECK(t.can_import);
    CHECK_EQ(t.headline, std::string("1 new route"));
    CHECK_EQ(t.sub, std::string("of 3 routes in mixed.gpx"));
    CHECK_EQ(t.button, std::string("Import 1"));
    CHECK_EQ(t.rows.size(), 3u);
    const auto l = route_import_list(file, plan, Units::Km, 40);
    CHECK_EQ(l.size(), 3u);
    CHECK(has(l[0].second, "new"));
    CHECK_EQ(l[1].second, std::string("no points"));
    CHECK_EQ(l[2].second, std::string("already here"));
    RoutesImportPlan none;
    none.already_here = 3;
    const RouteImportText n = route_import_text(none, file, "x.gpx", false);
    CHECK(!n.can_import);
    CHECK_EQ(n.button, std::string("Import 0"));
    CHECK_EQ(route_import_notice(3, 0), std::string("3 routes imported"));
    CHECK_EQ(route_import_notice(1, 2), std::string("1 route imported, 2 skipped"));
    RoutesGpxResult empty;
    empty.error = RoutesFileError::NoRoutes;
    empty.wpt_count = 2;
    CHECK(has(route_file_problem(empty), "It has no routes"));
    CHECK(has(route_file_problem(empty), "Places or Tracks"));
}

void test_settings_routes()
{
    Settings s;
    CHECK(!route_shown(s, "route-20261204-101500"));
    set_route_shown(s, "route-20261204-101500", true);
    set_route_shown(s, "route-20261201-090000", true);
    set_route_shown(s, "Bad Id", true);
    CHECK(route_shown(s, "route-20261204-101500"));
    CHECK_EQ(s.routes_on.size(), 2u);
    CHECK_EQ(s.routes_on[0], std::string("route-20261201-090000"));   /* sorted */
    note_route_sent(s, "route-20261204-101500", "20261210", 0xABCDEF0123456789ull);
    note_route_sent(s, "route-20261204-101500", "20261211", 5);       /* the last send counts */
    note_route_sent(s, "route-20261201-090000", "2026121", 5);        /* not a day: ignored */
    CHECK_EQ(s.routes_sent.size(), 1u);
    CHECK(route_sent(s, "route-20261204-101500") != nullptr);
    CHECK_EQ(route_sent(s, "route-20261204-101500")->date, std::string("20261211"));
    CHECK(route_sent(s, "route-20261201-090000") == nullptr);
    note_route_sent(s, "route-20261204-101500", "20261210", 0xABCDEF0123456789ull);
    const std::string text = serialize_settings(s);
    CHECK(has(text, "routes_on=route-20261201-090000,route-20261204-101500\n"));
    CHECK(has(text, "routes_sent=route-20261204-101500:20261210:abcdef0123456789\n"));
    const Settings back = parse_settings(text);
    CHECK_EQ(back.routes_on.size(), 2u);
    CHECK(back.routes_sent.size() == 1u && back.routes_sent[0].shape == 0xABCDEF0123456789ull);
    /* bad values are dropped */
    const Settings bad = parse_settings("routes_on=A,route-1,,route-1\nroutes_sent=route-1:2026:1,route-2:20261210:xyz,route-3:20261210:ff\n");
    CHECK_EQ(bad.routes_on.size(), 1u);
    CHECK_EQ(bad.routes_sent.size(), 1u);
    CHECK_EQ(bad.routes_sent[0].shape, 255ull);
    /* the defaults write nothing */
    CHECK(!has(serialize_settings(Settings()), "routes_"));
    set_route_shown(s, "route-20261201-090000", false);
    CHECK(!route_shown(s, "route-20261201-090000"));
    CHECK(prune_route_choices(s, {"route-20261201-090000"}));
    CHECK(s.routes_on.empty() && s.routes_sent.empty());
    CHECK(!prune_route_choices(s, {}));
}

void test_send_preview()
{
    navlink::RouteDeviceInfo d;
    d.routes = true;
    d.max_rt = 16;
    d.max_pts = 1000;
    d.rt_count = 3;
    d.free_bytes = 150000;
    d.fw = "0.12.0";
    std::vector<navlink::RouteEntry> dev(3);
    dev[0].id = 1;
    dev[0].name = "Morning ride";
    dev[1].id = 2;
    dev[1].name = "Dune walk";
    dev[2].id = 3;
    dev[2].name = "Old town";
    Route r = line_route("Harbour loop", 12, 0.003);
    navlink::RoutePlan p = navlink::plan_route_send(r, dev, d, true);
    CHECK(p.ok());
    rsend::Preview v = rsend::preview(p, d, dev, Units::Km);
    CHECK(!v.blocked);
    CHECK_EQ(v.head, std::string("Send 1 route to the BLE GPS"));
    CHECK_EQ(v.rows.size(), 4u);
    CHECK_EQ(v.rows[0].value, std::string("Harbour loop"));
    CHECK_EQ(v.rows[1].value, std::string("12 of 12"));
    CHECK_EQ(v.rows[2].value, std::string("13 of 16"));   /* real values: the device's limit and what it holds */
    CHECK_EQ(v.rows[3].value, std::string("a new route"));
    CHECK_EQ(v.notes.size(), 1u);
    CHECK_EQ(v.notes[0], std::string(txt::kSendNote));
    CHECK_EQ(v.button, std::string("Send 1 route"));
    CHECK_EQ(v.footer, std::string("Nothing is written before Send"));
    CHECK(!rsend::name_on_device(p, dev));
    /* the same name on the device: allowed, said in amber, a second copy */
    dev[1].name = "Harbour loop";
    p = navlink::plan_route_send(r, dev, d, true);
    CHECK(p.ok());
    CHECK(rsend::name_on_device(p, dev));
    v = rsend::preview(p, d, dev, Units::Km);
    CHECK(!v.blocked);
    CHECK_EQ(v.rows[3].value, std::string("a second copy"));
    CHECK(has(v.notes[0], "has a route called Harbour loop already"));
    CHECK(has(v.notes[0], "nothing on the device is changed or removed"));
    /* a long name and point names: the cuts are said */
    Route longr = line_route("Dune walk to the lighthouse and back", 4);
    longr.pts[1].name = "Lighthouse viewpoint";
    p = navlink::plan_route_send(longr, {}, d, true);
    v = rsend::preview(p, d, {}, Units::Km);
    CHECK(v.notes.size() >= 3u);
    CHECK_EQ(v.notes[1], std::string("The name has 36 bytes: the BLE GPS keeps 24, Dune walk to the lightho."));
    CHECK(has(v.notes[2], "point name is cut to 12 bytes"));
    /* more points than the device keeps: the fit is said */
    navlink::RouteDeviceInfo small = d;
    small.max_pts = 50;
    Route big = line_route("Zigzag", 120, 0.0005);
    for (int i = 0; i < big.size(); ++i) big.pts[static_cast<std::size_t>(i)].lon += (i % 2) ? 0.0004 : 0.0;
    p = navlink::plan_route_send(big, {}, small, true);
    CHECK(p.ok());
    v = rsend::preview(p, small, {}, Units::Km);
    CHECK_EQ(v.rows[1].value, std::to_string(p.points_sent) + " of 120");
    bool fit_note = false;
    for (const std::string &n : v.notes) fit_note = fit_note || has(n, "the BLE GPS keeps 50 a route");
    CHECK(fit_note);
    /* blocking problems: Send is dimmed and the problem is said */
    navlink::RouteDeviceInfo full = d;
    full.rt_count = 16;
    p = navlink::plan_route_send(r, {}, full, true);
    v = rsend::preview(p, full, {}, Units::Km);
    CHECK(v.blocked);
    CHECK_EQ(v.problem_title, std::string("No free route on the BLE GPS"));
    CHECK(has(v.problem_text, "It holds 16 routes"));
    CHECK(has(v.problem_text, "never deletes"));
    CHECK_EQ(v.rows[2].value, std::string("0 of 16"));
    CHECK(v.notes.empty());
    navlink::RouteDeviceInfo old = d;
    old.routes = false;
    p = navlink::plan_route_send(r, {}, old, false);
    v = rsend::preview(p, old, {}, Units::Km);
    CHECK(v.blocked);
    CHECK_EQ(v.problem_title, std::string("Firmware too old for routes"));
    CHECK(has(v.problem_text, "firmware 0.12.0"));
    CHECK_EQ(v.rows[2].value, std::string("-"));
    Route far = line_route("Far", 2, 2.5);   /* one leg of 278 km */
    p = navlink::plan_route_send(far, {}, d, true);
    v = rsend::preview(p, d, {}, Units::Km);
    CHECK(v.blocked);
    CHECK_EQ(v.problem_title, std::string("A leg is longer than 200 km"));
    CHECK(has(v.problem_text, "278 km"));
    navlink::RouteDeviceInfo tight = d;
    tight.free_bytes = 100;
    p = navlink::plan_route_send(r, {}, tight, true);
    v = rsend::preview(p, tight, {}, Units::Km);
    CHECK(v.blocked);
    CHECK_EQ(v.problem_title, std::string("Not enough space on the BLE GPS"));
    CHECK(has(v.problem_text, "100 B free"));
    for (const auto &row : v.rows) CHECK(!has(row.name + row.value, "T114"));
}

void test_send_outcome()
{
    navlink::RouteSendResult r;
    r.committed = true;
    r.total = 12;
    r.length_m = 4200;
    t114::Words w = rsend::outcome(r, "Harbour loop", 4100, Units::Km);
    CHECK_EQ(w.title, std::string("Sent"));
    CHECK(has(w.text, "Harbour loop is on the BLE GPS: 12 points, 4.2 km"));
    CHECK(!w.again);
    r = navlink::RouteSendResult();
    r.outcome = navlink::Outcome::LinkLost;
    r.acked = 7;
    r.total = 12;
    w = rsend::outcome(r, "Harbour loop", 4100, Units::Km);
    CHECK_EQ(w.title, std::string("Link lost"));
    CHECK(has(w.text, "after 7 of 12 points"));
    CHECK(has(w.text, "Nothing was added"));
    CHECK(w.again);
    r.outcome = navlink::Outcome::Cancelled;
    w = rsend::outcome(r, "Harbour loop", 4100, Units::Km);
    CHECK_EQ(w.title, std::string("Cancelled"));
    CHECK(has(w.text, "Nothing was added"));
    r.outcome = navlink::Outcome::Full;
    w = rsend::outcome(r, "Harbour loop", 4100, Units::Km);
    CHECK_EQ(w.title, std::string("No room on the BLE GPS"));
    CHECK(!w.again);
    r.outcome = navlink::Outcome::CrcMismatch;
    CHECK(rsend::outcome(r, "x", 0, Units::Km).again);
    for (navlink::Outcome o : {navlink::Outcome::Busy, navlink::Outcome::NoAnswer, navlink::Outcome::Malformed, navlink::Outcome::NotPermitted, navlink::Outcome::FirmwareOld}) {
        r.outcome = o;
        w = rsend::outcome(r, "x", 0, Units::Km);
        CHECK(!w.title.empty() && !w.text.empty());
        CHECK(!has(w.title + w.text, "T114"));
    }
    CHECK_EQ(rsend::sent_day(1796507763), std::string("20261205"));
}

} // namespace

void test_routes_page()
{
    test_words();
    test_list_and_page();
    test_editor_words();
    test_import_words();
    test_settings_routes();
    test_send_preview();
    test_send_outcome();
}

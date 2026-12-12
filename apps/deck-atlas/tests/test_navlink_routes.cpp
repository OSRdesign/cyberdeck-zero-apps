/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests, Routes: NavLink routes (0.7.0, P5a phase A). The codec's route records and messages (validity, sizes, chunking,
 * CRC-32, every truncation of every answer), the firmware's vectors (the requests rebuilt byte for byte from their records, the answers
 * parsed, and the scripted device answering the vector requests with the vector answers), the upload plan (names and labels cut,
 * repeats merged, the fit to the device's limit, the id rule, the device's room, confirm()), and the client's route operations against
 * the scripted device (tests/fake_t114.hpp): an upload, its chunks at a small frame and through BLE notifications of 20 bytes, FULL,
 * BUSY, NOT_PERMITTED, a wrong CRC, lost requests and lost answers of every step, next_expected elsewhere, a cancel between chunks (it
 * aborts: nothing stays staged), a link lost, no answer, firmware without routes, NOT_FOUND, and the write discipline. A manual clock
 * drives the timeouts; one test runs behind the real BLE worker thread.
 */
#include "check.hpp"

#include "ble_thread.hpp"
#include "fake_t114.hpp"
#include "mini_json.hpp"
#include "navlink_bt.hpp"
#include "navlink_client.hpp"
#include "navlink_route_plan.hpp"

#include <chrono>
#include <cmath>
#include <memory>
#include <optional>
#include <thread>

using namespace atlas;
using namespace atlas::navlink;
using fake::FakeNavBle;
using fake::FakeT114;
using fake::ManualClock;

namespace {

Bytes unhex(const std::string &h)
{
    Bytes b;
    for (std::size_t i = 0; i + 1 < h.size(); i += 2) b.push_back(static_cast<std::uint8_t>(std::stoi(h.substr(i, 2), nullptr, 16)));
    return b;
}

RoutePointRec rec(double lat, double lon, const std::string &label = std::string(), std::uint8_t flags = 0)
{
    RoutePointRec p;
    p.lat = to_e7(lat);
    p.lon = to_e7(lon);
    p.label = label;
    p.flags = flags;
    return p;
}

RoutePoint P(double lat, double lon, const std::string &name = std::string())
{
    RoutePoint p;
    p.lat = lat;
    p.lon = lon;
    p.name = name;
    return p;
}

/* a route of n points on a meridian, 0.001 degree apart, every tenth named */
Route mk(const std::string &name, int n, double lat0 = 12.3, double lon = 65.4)
{
    Route r;
    r.name = name;
    for (int i = 0; i < n; ++i) r.pts.push_back(P(lat0 + 0.001 * i, lon, i % 10 == 5 ? "Stop " + std::to_string(i) : std::string()));
    return r;
}

/* ---------------------------------------------------------------- codec */

void records()
{
    /* a point record: 10 bytes and the label */
    Bytes out;
    CHECK(encode_route_point(rec(48.8584, 2.2945, "Start", 1), out));
    CHECK(out == unhex("40331f1d" "e81c5e01" "01" "05" "5374617274"));
    CHECK_EQ(route_point_size(rec(1, 1, "Start")), 15u);
    CHECK_EQ(route_point_size(rec(1, 1)), kRtPointFixed);
    /* labels: 0 to 12 bytes of text */
    CHECK(route_point_rec_valid(rec(1, 1)));
    CHECK(route_point_rec_valid(rec(1, 1, std::string(12, 'x'))));
    CHECK(!route_point_rec_valid(rec(1, 1, std::string(13, 'x'))));
    CHECK(route_point_rec_valid(rec(1, 1, "\xE7\x81\xAF\xE5\x8F\xB0")));
    CHECK(!route_point_rec_valid(rec(1, 1, "a\x01")));
    CHECK(!route_point_rec_valid(rec(1, 1, "a\x7F")));
    CHECK(!route_point_rec_valid(rec(1, 1, "\xC3(")));
    CHECK(!route_point_rec_valid(rec(1, 1, "\xED\xA0\x80")));   /* a surrogate */
    RoutePointRec edge;
    edge.lat = 900000000;
    edge.lon = -1800000000;
    CHECK(route_point_rec_valid(edge));
    edge.lat = 900000001;
    CHECK(!route_point_rec_valid(edge));
    out.clear();
    CHECK(!encode_route_point(edge, out));
    CHECK(out.empty());
    /* the header */
    RouteHeader h;
    h.id = 7;
    h.npoints = 2;
    h.name = "R";
    CHECK(route_header_valid(h));
    h.name = std::string(24, 'n');
    CHECK(route_header_valid(h));
    h.name = std::string(25, 'n');
    CHECK(!route_header_valid(h));
    h.name = "";
    CHECK(!route_header_valid(h));
    h.name = "R";
    h.npoints = 1;
    CHECK(!route_header_valid(h));
    h.npoints = 2;
    h.flags = 2;
    CHECK(!route_header_valid(h));
    h.flags = 1;
    CHECK(route_header_valid(h));
    h.flags = 0;
    for (int c : {1, 4, 5001, 65535}) {
        h.corridor = static_cast<std::uint16_t>(c);
        CHECK(!route_header_valid(h));
    }
    for (int c : {0, 5, 50, 5000}) {
        h.corridor = static_cast<std::uint16_t>(c);
        CHECK(route_header_valid(h));
    }
    Bytes p;
    h.corridor = 0;
    CHECK(rt_begin_payload(h, p));
    CHECK(p == unhex("07000000" "00" "0000" "0200" "00000000" "01" "52"));
    h.npoints = 0;
    CHECK(!rt_begin_payload(h, p));
    CHECK(p.empty());
    /* the CRC-32: zlib's check value, and it continues over pieces */
    const std::string nine = "123456789";
    const auto *d = reinterpret_cast<const std::uint8_t *>(nine.data());
    CHECK_EQ(crc32(d, 9), 0xCBF43926u);
    CHECK_EQ(crc32(d + 4, 5, crc32(d, 4)), 0xCBF43926u);
    CHECK_EQ(crc32(d, 0), 0u);
    /* chunking: 3 bytes of start and count, then whole records, at most 24 */
    std::vector<RoutePointRec> pts;
    for (int i = 0; i < 60; ++i) pts.push_back(rec(10 + i * 0.001, 10));
    CHECK_EQ(rt_points_fit(pts, 0, kMaxPayload), 23u);          /* 3 + 23 x 10 = 233 of 236 */
    CHECK_EQ(rt_points_fit(pts, 0, 1000), kRtChunkMax);          /* never more than 24 */
    CHECK_EQ(rt_points_fit(pts, 0, 1000, 5), 5u);
    CHECK_EQ(rt_points_fit(pts, 55, 1000), 5u);
    CHECK_EQ(rt_points_fit(pts, 60, 1000), 0u);
    CHECK_EQ(rt_points_fit(pts, 0, 12), 0u);                      /* not even one */
    CHECK_EQ(rt_points_fit(pts, 0, 13), 1u);
    pts[1].label = "Twelve bytes";
    CHECK_EQ(rt_points_fit(pts, 0, 3 + 10 + 22), 2u);
    CHECK_EQ(rt_points_fit(pts, 0, 3 + 10 + 21), 1u);
    CHECK(rt_points_payload(pts, 0, 3, p));
    CHECK_EQ(p.size(), 3u + 10 + 22 + 10);
    CHECK(p[0] == 0 && p[1] == 0 && p[2] == 3);
    CHECK(rt_points_payload(pts, 37, 23, p));
    CHECK(p[0] == 37 && p[1] == 0 && p[2] == 23);
    CHECK(!rt_points_payload(pts, 36, 24, p));                    /* 3 + 24 x 10 = 243: over the frame */
    CHECK(!rt_points_payload(pts, 0, 0, p));
    CHECK(!rt_points_payload(pts, 0, 25, p));
    CHECK(!rt_points_payload(pts, 50, 11, p));
    CHECK(!rt_points_payload(pts, 61, 1, p));
    pts[2].label = std::string(13, 'x');
    CHECK(!rt_points_payload(pts, 0, 3, p));
    CHECK(p.empty());
    CHECK(rt_end_payload(0x256EE648u) == unhex("48e66e25"));
    CHECK(rt_list_payload(258, 8) == unhex("020108"));
    CHECK(rt_get_payload(0x1234, 3, 24) == unhex("34120000" "0300" "18"));
    /* the crc of a list of records is that of their wire bytes in order; an invalid record gives 0 */
    std::vector<RoutePointRec> two = {rec(1, 1, "a"), rec(2, 2)};
    Bytes wire;
    encode_route_point(two[0], wire);
    encode_route_point(two[1], wire);
    CHECK_EQ(route_points_crc(two), crc32(wire.data(), wire.size()));
    two[1].label = std::string(20, 'z');
    CHECK_EQ(route_points_crc(two), 0u);
}

void answers()
{
    std::uint16_t next = 0, total = 0, np = 0, start = 0;
    std::uint32_t len = 0, rev = 0;
    CHECK(parse_rt_points(unhex("0300").data(), 2, next));
    CHECK_EQ(next, 3);
    CHECK(!parse_rt_points(unhex("03").data(), 1, next));
    CHECK(parse_rt_end(unhex("2d11000003000000").data(), 8, len, rev));
    CHECK(len == 4397u && rev == 3u);
    CHECK(!parse_rt_end(unhex("2d110000030000").data(), 7, len, rev));
    /* every truncation of a list and a get answer fails cleanly, and leaves nothing appended */
    const Bytes list = unhex("0002" "02" "3412000000000003002d1100000a50617269732077616c6b" "0100000001320003000000000001" "41");
    std::vector<RouteEntry> entries;
    CHECK(parse_rt_list(list.data(), list.size(), total, entries));
    CHECK_EQ(total, 512);
    CHECK_EQ(entries.size(), 2u);
    CHECK_EQ(entries[0].id, 0x1234u);
    CHECK_EQ(entries[0].name, "Paris walk");
    CHECK_EQ(entries[0].length_m, 4397u);
    CHECK_EQ(entries[1].id, 1u);
    CHECK_EQ(entries[1].flags, 1);
    CHECK_EQ(entries[1].corridor, 50);
    CHECK_EQ(entries[1].npoints, 3);
    CHECK_EQ(entries[1].name, "A");
    for (std::size_t cut = 0; cut < list.size(); ++cut) {
        std::vector<RouteEntry> e;
        CHECK(!parse_rt_list(list.data(), cut, total, e));
        CHECK(e.empty());
    }
    const Bytes get = unhex("0300" "0100" "02" "40331f1de81c5e010105537461727430891f1d80b0640101064c6f75767265");
    std::vector<RoutePointRec> pts;
    CHECK(parse_rt_get(get.data(), get.size(), np, start, pts));
    CHECK(np == 3 && start == 1 && pts.size() == 2);
    CHECK_EQ(pts[1].label, "Louvre");
    for (std::size_t cut = 0; cut < get.size(); ++cut) {
        std::vector<RoutePointRec> q;
        CHECK(!parse_rt_get(get.data(), cut, np, start, q));
        CHECK(q.empty());
    }
    /* longer answers (a later version appends fields) still read; random bytes never crash or read past the end */
    std::uint32_t seed = 99;
    for (int i = 0; i < 3000; ++i) {
        Bytes junk(static_cast<std::size_t>(i % 80));
        for (auto &b : junk) {
            seed = seed * 1103515245u + 12345u;
            b = static_cast<std::uint8_t>(seed >> 16);
        }
        std::vector<RouteEntry> e;
        std::vector<RoutePointRec> q;
        if (parse_rt_list(junk.data(), junk.size(), total, e)) CHECK(e.size() == junk[2]);
        if (parse_rt_get(junk.data(), junk.size(), np, start, q)) CHECK(q.size() == junk[4]);
    }
}

/* ---------------------------------------------------------------- the firmware's vectors */

const Json *find_vec(const Json &root, const char *name)
{
    for (const Json &v : root["vectors"].a)
        if (v["name"].s == name) return &v;
    return nullptr;
}

void vectors()
{
    Json root;
    CHECK(json_parse(test_read_file(test_app_dir() + "/tests/fixtures/navlink/navlink-vectors.json"), root));
    const Json *b = find_vec(root, "rt_begin"), *pt = find_vec(root, "rt_points"), *e = find_vec(root, "rt_end"), *l = find_vec(root, "rt_list"),
               *g = find_vec(root, "rt_get"), *nf = find_vec(root, "err_not_found");
    CHECK(b && pt && e && l && g && nf);
    if (!b || !pt || !e || !l || !g || !nf) return;
    /* the requests, rebuilt from their records */
    RouteHeader h;
    h.id = 0x1234;
    h.npoints = 3;
    h.name = "Paris walk";
    Bytes p;
    CHECK(rt_begin_payload(h, p));
    CHECK(p == unhex((*b)["request"]["payload"].s));
    CHECK(encode_request(kRtBegin, 4, p) == unhex((*b)["request"]["framed"].s));
    const std::vector<RoutePointRec> paris = {rec(48.8584, 2.2945, "Start", 1), rec(48.8606, 2.3376, "Louvre", 1), rec(48.853, 2.3499, "Notre-Dame", 0)};
    CHECK(rt_points_payload(paris, 0, 3, p));
    CHECK(p == unhex((*pt)["request"]["payload"].s));
    CHECK(encode_request(kRtPoints, 5, p) == unhex((*pt)["request"]["framed"].s));
    CHECK_EQ(route_points_crc(paris), 0x256EE648u);
    CHECK(encode_request(kRtEnd, 6, rt_end_payload(route_points_crc(paris))) == unhex((*e)["request"]["framed"].s));
    CHECK(encode_request(kRtList, 7, rt_list_payload(0, 0)) == unhex((*l)["request"]["framed"].s));
    CHECK(encode_request(kRtGet, 8, rt_get_payload(0x1234, 0, 0)) == unhex((*g)["request"]["framed"].s));
    CHECK(encode_request(kRtGet, 14, rt_get_payload(0x7777, 0, 0)) == unhex((*nf)["request"]["framed"].s));
    /* the answers, parsed */
    const Bytes pr = unhex((*pt)["response"]["payload"].s), er = unhex((*e)["response"]["payload"].s), lr = unhex((*l)["response"]["payload"].s),
                gr = unhex((*g)["response"]["payload"].s);
    std::uint16_t next = 0, total = 0, np = 0, start = 0;
    std::uint32_t len = 0, rev = 0;
    CHECK(pr[0] == 0 && parse_rt_points(pr.data() + 1, pr.size() - 1, next) && next == 3);
    CHECK(er[0] == 0 && parse_rt_end(er.data() + 1, er.size() - 1, len, rev));
    CHECK_EQ(len, static_cast<std::uint32_t>((*e)["decoded"]["length_m"].i()));
    CHECK_EQ(rev, static_cast<std::uint32_t>((*e)["decoded"]["store_rev"].i()));
    std::vector<RouteEntry> entries;
    CHECK(lr[0] == 0 && parse_rt_list(lr.data() + 1, lr.size() - 1, total, entries));
    CHECK_EQ(total, (*l)["decoded"]["total"].i());
    CHECK_EQ(entries.size(), 1u);
    if (!entries.empty()) {
        const Json &d = (*l)["decoded"]["routes"].a[0];
        CHECK_EQ(entries[0].id, static_cast<std::uint32_t>(d["id"].i()));
        CHECK_EQ(entries[0].npoints, d["npoints"].i());
        CHECK_EQ(entries[0].length_m, static_cast<std::uint32_t>(d["length_m"].i()));
        CHECK_EQ(entries[0].name, d["name"].s);
        CHECK_EQ(entries[0].corridor, d["corridor"].i());
    }
    std::vector<RoutePointRec> got;
    CHECK(gr[0] == 0 && parse_rt_get(gr.data() + 1, gr.size() - 1, np, start, got));
    CHECK(np == 3 && start == 0 && got.size() == 3);
    for (std::size_t i = 0; i < got.size() && i < paris.size(); ++i)
        CHECK(got[i].lat == paris[i].lat && got[i].lon == paris[i].lon && got[i].flags == paris[i].flags && got[i].label == paris[i].label);
    CHECK_EQ(unhex((*nf)["response"]["payload"].s)[0], static_cast<int>(Status::NotFound));
    /* the scripted device answers the vector requests with the vector answers, byte for byte (its route code is the firmware's rules) */
    FakeT114 dev;
    dev.store_rev = 2;
    Bytes heard;
    dev.set_on_data([&](const std::uint8_t *d, std::size_t n) { heard.insert(heard.end(), d, d + n); });
    for (const Json *v : {b, pt, e, l, g, nf}) {
        heard.clear();
        const Bytes q = unhex((*v)["request"]["framed"].s);
        CHECK(dev.write(q.data(), q.size()));
        CHECK(heard == unhex((*v)["response"]["framed"].s));
        if (heard != unhex((*v)["response"]["framed"].s)) std::fprintf(stderr, "fake differs from vector %s\n", (*v)["name"].s.c_str());
    }
    CHECK_EQ(dev.routes.size(), 1u);
    CHECK(!dev.staging);
}

/* ---------------------------------------------------------------- the plan */

RouteDeviceInfo dev_info(int max_rt = 16, int max_pts = 1000, int rt_count = 0, std::uint32_t free_bytes = 159000)
{
    RouteDeviceInfo d;
    d.routes = true;
    d.max_rt = max_rt;
    d.max_pts = max_pts;
    d.rt_count = rt_count;
    d.free_bytes = free_bytes;
    return d;
}

void plan_basics()
{
    Route r;
    r.name = "Harbour walk to the old lighthouse";   /* 34 bytes: the device keeps 23 (the blank the cut would leave is dropped) */
    r.pts = {P(12.3, 65.4, "Start"), P(12.301, 65.4), P(12.302, 65.4, "Old harbour gate"), P(12.303, 65.4, "End")};
    const RoutePlan pl = plan_route_send(r, {}, dev_info());
    CHECK(pl.ok());
    CHECK_EQ(pl.name, "Harbour walk to the old lighthouse");
    CHECK_EQ(pl.dev_name, "Harbour walk to the old");
    CHECK(pl.name_cut);
    CHECK_EQ(pl.name_bytes, 34u);
    CHECK_EQ(pl.points_in, 4);
    CHECK_EQ(pl.points_sent, 4);
    CHECK_EQ(pl.points_dropped, 0);
    CHECK_EQ(pl.named, 3);
    CHECK_EQ(pl.labels_cut, 1);
    CHECK(pl.has_notices());
    CHECK_EQ(pl.points.size(), 4u);
    CHECK_EQ(pl.points[0].label, "Start");
    CHECK_EQ(pl.points[2].label, "Old harbour");
    CHECK_EQ(pl.points[1].label, "");
    /* the announce flag: named points between the first and the last only */
    CHECK_EQ(pl.points[0].flags, 0);
    CHECK_EQ(pl.points[1].flags, 0);
    CHECK_EQ(pl.points[2].flags, kRtFlagAnnounce);
    CHECK_EQ(pl.points[3].flags, 0);
    CHECK_EQ(pl.announce, 1);
    CHECK_EQ(pl.points[1].lat, 123010000);
    /* the header, the crc, the requests, the room */
    CHECK_EQ(pl.header.npoints, 4);
    CHECK_EQ(pl.header.name, pl.dev_name);
    CHECK(pl.header.flags == 0 && pl.header.corridor == 0 && pl.header.length_m == 0);
    CHECK(pl.header.id != 0 && (pl.header.id & 0x80000000u) == 0);
    CHECK_EQ(pl.header.id, route_base_id(pl.dev_name, 4, 12.3, 65.4));
    CHECK_EQ(pl.crc, route_points_crc(pl.points));
    CHECK_EQ(pl.requests, 3);
    CHECK_EQ(pl.slots_free, 16);
    CHECK_EQ(pl.bytes_needed, 4u * 21 + 40);
    CHECK_NEAR(pl.length_m, 3 * 6371008.8 * 3.14159265358979323846 / 180.0 / 1000.0, 0.01);
    CHECK_NEAR(pl.longest_leg_m, 111.195, 0.01);
    CHECK(!pl.same_on_device);
    const auto c = confirm(pl);
    CHECK(c.has_value());
    if (c) {
        CHECK_EQ(c->header().id, pl.header.id);
        CHECK_EQ(c->points().size(), 4u);
        CHECK_EQ(c->crc(), pl.crc);
        CHECK_EQ(c->max_frame(), kMaxBody);
    }
    /* deterministic */
    CHECK_EQ(plan_route_send(r, {}, dev_info()).header.id, pl.header.id);
    /* a route of 100 points: 5 chunks of up to 23 at the full frame; more at a small frame */
    const RoutePlan big = plan_route_send(mk("Hundred", 100), {}, dev_info());
    CHECK(big.ok());
    CHECK(big.requests >= 2 + 5);
    RouteDeviceInfo small = dev_info();
    small.max_frame = 64;
    const RoutePlan sm = plan_route_send(mk("Hundred", 100), {}, small);
    CHECK_EQ(sm.max_frame, 64u);
    CHECK(sm.requests > big.requests);
    /* the HELLO mapping: the spec's T114 numbers when it says 0 */
    Hello hh;
    hh.features = 0x35F;
    const RouteDeviceInfo di = route_device_info(hh);
    CHECK(di.routes && di.max_rt == kDevRoutesDefault && di.max_pts == kDevRoutePointsDefault);
    hh.features = 0x35F & ~kFeatRoutes;
    hh.max_rt = 3;
    hh.max_pts = 50;
    const RouteDeviceInfo dj = route_device_info(hh);
    CHECK(!dj.routes && dj.max_rt == 3 && dj.max_pts == 50);
    CHECK(firmware_has_routes(Hello{}) == false);
}

void plan_rules()
{
    /* repeats at the device's precision are merged; a name moves to the point that stays */
    Route rep;
    rep.name = "Repeats";
    rep.pts = {P(12.3, 65.4), P(12.300000001, 65.4, "Same spot"), P(12.301, 65.4), P(12.301, 65.4), P(12.302, 65.4)};
    RoutePlan pl = plan_route_send(rep, {}, dev_info());
    CHECK(pl.ok());
    CHECK_EQ(pl.repeats_merged, 2);
    CHECK_EQ(pl.points_sent, 3);
    CHECK_EQ(pl.points[0].label, "Same spot");
    /* all the same spot: too few */
    Route same;
    same.name = "Same";
    same.pts = {P(1, 1), P(1, 1), P(1, 1)};
    CHECK(plan_route_send(same, {}, dev_info()).problem == RoutePlanProblem::TooFewPoints);
    CHECK(!confirm(plan_route_send(same, {}, dev_info())).has_value());
    /* no name, a bad point */
    Route nn = mk(" \t ", 3);
    CHECK(plan_route_send(nn, {}, dev_info()).problem == RoutePlanProblem::NoName);
    Route bad = mk("Bad", 3);
    bad.pts[1].lat = 95;
    pl = plan_route_send(bad, {}, dev_info());
    CHECK(pl.problem == RoutePlanProblem::BadPoint);
    CHECK_EQ(pl.bad_point, 1);
    CHECK(!confirm(pl).has_value());
    /* the fit to the device's limit: 1500 points to 1000, the named ones kept */
    const Route long_route = mk("Long", 1500);
    pl = plan_route_send(long_route, {}, dev_info());
    CHECK(pl.ok());
    CHECK(pl.points_sent <= 1000);
    CHECK_EQ(pl.points_dropped, 1500 - pl.points_sent);
    CHECK(pl.has_notices());
    int labels = 0;
    for (const RoutePointRec &p : pl.points)
        if (!p.label.empty()) ++labels;
    CHECK_EQ(labels, named_points(long_route));
    /* a straight line needs only its ends and its named points */
    CHECK_EQ(pl.points_sent, 2 + named_points(long_route));
    /* named points over the device's limit */
    RouteDeviceInfo tiny = dev_info(16, 20);
    pl = plan_route_send(mk("Named", 300), {}, tiny);   /* 30 named + the ends */
    CHECK(pl.problem == RoutePlanProblem::TooManyNamed);
    CHECK(!confirm(pl).has_value());
    /* a leg over 200 km */
    Route far;
    far.name = "Far";
    far.pts = {P(10, 10), P(10.5, 10), P(12.5, 10)};
    pl = plan_route_send(far, {}, dev_info());
    CHECK(pl.problem == RoutePlanProblem::LegTooLong);
    CHECK_EQ(pl.longest_leg, 1);
    CHECK(pl.longest_leg_m > kDevLegMaxM);
    CHECK(!confirm(pl).has_value());
    /* the firmware has no routes */
    RouteDeviceInfo old = dev_info();
    old.routes = false;
    CHECK(plan_route_send(mk("Old", 3), {}, old).problem == RoutePlanProblem::NoRoutes);
    /* no slot: HELLO's count or the listing, the larger */
    CHECK(plan_route_send(mk("Slot", 3), {}, dev_info(16, 1000, 16)).problem == RoutePlanProblem::NoSlot);
    std::vector<RouteEntry> listed;
    for (int i = 0; i < 16; ++i) {
        RouteEntry e;
        e.id = static_cast<std::uint32_t>(i + 1);
        e.npoints = 2;
        e.name = "R" + std::to_string(i);
        listed.push_back(e);
    }
    pl = plan_route_send(mk("Slot", 3), listed, dev_info(16, 1000, 2));
    CHECK(pl.problem == RoutePlanProblem::NoSlot);
    CHECK_EQ(pl.slots_free, 0);
    listed.resize(15);
    pl = plan_route_send(mk("Slot", 3), listed, dev_info(16, 1000, 2));
    CHECK(pl.ok());
    CHECK_EQ(pl.slots_free, 1);
    /* no space: 21 bytes a point and 40 a route */
    CHECK(plan_route_send(mk("Space", 10), {}, dev_info(16, 1000, 0, 10 * 21 + 40)).ok());
    CHECK(plan_route_send(mk("Space", 10), {}, dev_info(16, 1000, 0, 10 * 21 + 39)).problem == RoutePlanProblem::NoSpace);
    /* an incomplete listing: no plan can be confirmed */
    pl = plan_route_send(mk("List", 3), {}, dev_info(), false);
    CHECK(pl.problem == RoutePlanProblem::ListIncomplete);
    CHECK(!confirm(pl).has_value());
}

void id_rule()
{
    const Route r = mk("Twice", 5);
    const RoutePlan first = plan_route_send(r, {}, dev_info());
    CHECK(first.ok());
    /* the id the device lists is never used: the next free one is */
    RouteEntry e;
    e.id = first.header.id;
    e.npoints = 5;
    e.name = "Twice";
    RoutePlan again = plan_route_send(r, {e}, dev_info());
    CHECK(again.ok());
    CHECK(again.header.id != first.header.id);
    CHECK_EQ(again.header.id, free_id(first.header.id, {first.header.id}));
    CHECK(again.same_on_device);                 /* the preview can say "already on the BLE GPS" */
    RouteEntry e2 = e;
    e2.id = again.header.id;
    const RoutePlan third = plan_route_send(r, {e, e2}, dev_info());
    CHECK(third.header.id != e.id && third.header.id != e2.id);
    /* wrapping inside 31 bits, never 0 */
    CHECK_EQ(free_id(0x7FFFFFFFu, {0x7FFFFFFFu}), 1u);
    /* another name, another id */
    CHECK(plan_route_send(mk("Other", 5), {}, dev_info()).header.id != first.header.id);
    /* confirm refuses a plan changed after the fact */
    RoutePlan t = first;
    t.crc ^= 1;
    CHECK(!confirm(t).has_value());
    t = first;
    t.header.id = 0;
    CHECK(!confirm(t).has_value());
    t = first;
    t.header.id |= 0x80000000u;
    CHECK(!confirm(t).has_value());
    t = first;
    t.header.npoints = 4;
    CHECK(!confirm(t).has_value());
    t = first;
    t.points[1].label = std::string(13, 'x');
    t.crc = 0;
    CHECK(!confirm(t).has_value());
    t = first;
    t.list_complete = false;
    CHECK(!confirm(t).has_value());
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
    void remake()
    {
        c.reset();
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
    bool hello()
    {
        std::optional<HelloResult> r;
        c->hello([&](const HelloResult &x) { r = x; });
        until([&] { return r.has_value(); });
        return r && r->outcome == Outcome::Ok;
    }
    std::optional<RouteListResult> list()
    {
        std::optional<RouteListResult> r;
        c->list_routes(nullptr, [&](const RouteListResult &x) { r = x; });
        until([&] { return r.has_value(); });
        return r;
    }
    std::optional<RouteGetResult> get(std::uint32_t id)
    {
        std::optional<RouteGetResult> r;
        c->get_route(id, nullptr, [&](const RouteGetResult &x) { r = x; });
        until([&] { return r.has_value(); });
        return r;
    }
    std::optional<ConfirmedRouteSend> plan(const Route &r)
    {
        std::optional<RouteListResult> l = list();
        if (!l) return std::nullopt;
        return confirm(plan_route_send(r, l->items, route_device_info(c->hello_info().hello), l->complete()));
    }
    std::optional<RouteSendResult> send(const ConfirmedRouteSend &p, ProgressFn pf = nullptr)
    {
        std::optional<RouteSendResult> r;
        c->send_route(p, pf, [&](const RouteSendResult &x) { r = x; });
        until([&] { return r.has_value(); });
        return r;
    }
};

/* the stored route is exactly the plan's */
bool stored_as_planned(FakeT114 &dev, const ConfirmedRouteSend &p)
{
    const FakeT114::StoredRoute *s = dev.find_route(p.header().id);
    if (!s || s->h.name != p.header().name || s->pts.size() != p.points().size()) return false;
    for (std::size_t i = 0; i < s->pts.size(); ++i) {
        const RoutePointRec &a = s->pts[i], &b = p.points()[i];
        if (a.lat != b.lat || a.lon != b.lon || a.flags != b.flags || a.label != b.label) return false;
    }
    return true;
}

void upload()
{
    Rig r;
    CHECK(r.hello());
    const auto l = r.list();
    CHECK(l && l->complete() && l->total == 0);
    const auto plan = r.plan(mk("Coast walk", 120));
    CHECK(plan.has_value());
    if (!plan) return;
    std::vector<std::size_t> progress;
    const auto res = r.send(*plan, [&](const Progress &p) {
        progress.push_back(p.done);
        CHECK_EQ(p.total, 120u);
    });
    CHECK(res && res->outcome == Outcome::Ok);
    if (!res) return;
    CHECK(res->committed && !res->verified_by_list);
    CHECK_EQ(res->id, plan->header().id);
    CHECK_EQ(res->acked, 120u);
    CHECK_EQ(res->total, 120u);
    CHECK(res->chunks >= 6);
    CHECK_EQ(res->resyncs, 0);
    CHECK(!res->abort_sent);
    CHECK_EQ(res->store_rev, r.dev.store_rev);
    CHECK_EQ(res->length_m, r.dev.find_route(plan->header().id)->h.length_m);
    CHECK(std::abs(static_cast<double>(res->length_m) - 119 * 111.195) < 2.0);
    CHECK(stored_as_planned(r.dev, *plan));
    CHECK(!r.dev.staging);
    CHECK(progress.size() == static_cast<std::size_t>(res->chunks) && progress.back() == 120u);
    /* on the wire: HELLO, RT_LIST (twice: the check above and the plan's), then RT_BEGIN, the chunks, RT_END; nothing else */
    const std::vector<std::uint8_t> &ty = r.dev.types;
    CHECK(ty.size() == 3u + 2u + static_cast<std::size_t>(res->chunks));
    if (ty.size() >= 5) {
        CHECK(ty[0] == kHello && ty[1] == kRtList && ty[2] == kRtList && ty[3] == kRtBegin && ty.back() == kRtEnd);
        for (std::size_t i = 4; i + 1 < ty.size(); ++i) CHECK(ty[i] == kRtPoints);
    }
    CHECK_EQ(r.dev.count_type(kRtAbort), 0);
    CHECK_EQ(r.c->requests_written(kWpPut) + r.c->requests_written(kWpPut2), 0u);
    /* read back: the listing shows it, RT_GET gives its points */
    const auto l2 = r.list();
    CHECK(l2 && l2->complete() && l2->items.size() == 1);
    if (l2 && !l2->items.empty()) {
        CHECK_EQ(l2->items[0].id, plan->header().id);
        CHECK_EQ(l2->items[0].npoints, 120);
        CHECK_EQ(l2->items[0].name, "Coast walk");
    }
    const auto g = r.get(plan->header().id);
    CHECK(g && g->complete());
    if (g && g->complete()) {
        for (std::size_t i = 0; i < 120; ++i) CHECK(g->points[i].lat == plan->points()[i].lat && g->points[i].label == plan->points()[i].label);
    }
    /* the same route again: a second copy under a new id, the first untouched (nothing is ever replaced) */
    const auto plan2 = r.plan(mk("Coast walk", 120));
    CHECK(plan2 && plan2->header().id != plan->header().id);
    if (plan2) {
        const auto res2 = r.send(*plan2);
        CHECK(res2 && res2->outcome == Outcome::Ok);
        CHECK_EQ(r.dev.routes.size(), 2u);
        CHECK(stored_as_planned(r.dev, *plan));
    }
    /* busy: the client refuses a second operation while one runs */
    std::optional<RouteListResult> lr;
    r.dev.deferred = true;
    CHECK(r.c->list_routes(nullptr, [&](const RouteListResult &x) { lr = x; }));
    CHECK(!r.c->get_route(1, nullptr, [](const RouteGetResult &) {}));
    CHECK(plan.has_value() && !r.c->send_route(*plan, nullptr, [](const RouteSendResult &) {}));
    r.until([&] { return lr.has_value(); });
    CHECK(lr && lr->complete());
    r.dev.deferred = false;
    /* no HELLO yet: nothing starts */
    Rig fresh;
    CHECK(!fresh.c->list_routes(nullptr, [](const RouteListResult &) {}));
    CHECK(!fresh.c->send_route(*plan, nullptr, [](const RouteSendResult &) {}));
    CHECK(fresh.dev.types.empty());
}

void small_frames()
{
    /* a device with 64 byte frames: chunks of 5 points; every frame within it */
    Rig r;
    r.dev.max_frame = 64;
    CHECK(r.hello());
    const auto plan = r.plan(mk("Small frames", 57));
    CHECK(plan.has_value());
    if (!plan) return;
    CHECK_EQ(plan->max_frame(), 64u);
    const auto res = r.send(*plan);
    CHECK(res && res->outcome == Outcome::Ok);
    CHECK(stored_as_planned(r.dev, *plan));
    CHECK(res && res->chunks >= 57 / 5);
    CHECK(r.dev.max_write <= 64u + 3);
    for (const Bytes &p : r.dev.payloads) CHECK(p.size() <= 60u);
    /* the client's own chunk limit */
    Rig q;
    q.cfg.route_chunk = 3;
    q.remake();
    CHECK(q.hello());
    const auto p3 = q.plan(mk("Threes", 10));
    const auto r3 = q.send(*p3);
    CHECK(r3 && r3->outcome == Outcome::Ok && r3->chunks == 4);
}

void device_says_no()
{
    {   /* FULL at RT_BEGIN (the device's bytes, not seen by HELLO): nothing staged, nothing to abort */
        Rig r;
        CHECK(r.hello());
        r.dev.route_capacity = 100;
        const auto plan = r.plan(mk("Too big", 30));
        const auto res = r.send(*plan);
        CHECK(res && res->outcome == Outcome::Full);
        CHECK(res && res->status == static_cast<std::uint8_t>(Status::Full));
        CHECK(res && !res->abort_sent && !res->committed);
        CHECK_EQ(r.dev.count_type(kRtPoints), 0);
        CHECK(r.dev.routes.empty());
    }
    {   /* FULL by count: the device's 16 routes are used (a plan made before another client filled it) */
        Rig r;
        CHECK(r.hello());
        const auto plan = r.plan(mk("Late", 3));
        for (int i = 0; i < 16; ++i) {
            FakeT114::StoredRoute s;
            s.h.id = static_cast<std::uint32_t>(100 + i);
            s.h.npoints = 2;
            s.h.name = "X";
            s.pts = {rec(1, 1), rec(1, 1.001)};
            r.dev.routes.push_back(s);
        }
        const auto res = r.send(*plan);
        CHECK(res && res->outcome == Outcome::Full);
        CHECK_EQ(r.dev.routes.size(), 16u);
    }
    {   /* BUSY twice, then fine */
        Rig r;
        CHECK(r.hello());
        r.dev.busy_rt_begins = 2;
        const auto plan = r.plan(mk("Busy", 30));
        const auto res = r.send(*plan);
        CHECK(res && res->outcome == Outcome::Ok);
        CHECK_EQ(r.dev.count_type(kRtBegin), 3);
        CHECK(stored_as_planned(r.dev, *plan));
    }
    {   /* another client stages all along: Busy, no abort (ours never started) */
        Rig r;
        CHECK(r.hello());
        const auto plan = r.plan(mk("Busy", 30));
        r.dev.other_client_staging = true;
        const auto res = r.send(*plan);
        CHECK(res && res->outcome == Outcome::Busy);
        CHECK(res && !res->abort_sent);
        CHECK_EQ(r.dev.count_type(kRtAbort), 0);
        CHECK_EQ(r.dev.count_type(kRtBegin), 1 + r.cfg.busy_retries);
    }
    {   /* not permitted (the link is not authenticated) */
        Rig r;
        CHECK(r.hello());
        const auto plan = r.plan(mk("Locked", 3));
        r.dev.force_status[kRtBegin] = static_cast<int>(Status::NotPermitted);
        const auto res = r.send(*plan);
        CHECK(res && res->outcome == Outcome::NotPermitted);
        CHECK(r.dev.routes.empty());
    }
    {   /* a wrong CRC: CrcMismatch, the device dropped the staging, RT_ABORT is sent anyway (harmless), sending again works */
        Rig r;
        CHECK(r.hello());
        const auto plan = r.plan(mk("Crc", 50));
        r.dev.bad_crc_ends = 1;
        const auto res = r.send(*plan);
        CHECK(res && res->outcome == Outcome::CrcMismatch);
        CHECK(res && res->status == static_cast<std::uint8_t>(Status::CrcMismatch));
        CHECK(res && res->abort_sent && res->abort_ok && !res->committed);
        CHECK(r.dev.routes.empty());
        CHECK(!r.dev.staging);
        const auto again = r.send(*plan);
        CHECK(again && again->outcome == Outcome::Ok);
        CHECK(stored_as_planned(r.dev, *plan));
    }
    /* the statuses RT_END can answer: each ends the upload, RT_ABORT follows, nothing is stored */
    for (const Status st : {Status::BadParam, Status::Internal, Status::Full, Status::Malformed, Status::BadState}) {
        Rig r;
        CHECK(r.hello());
        const auto plan = r.plan(mk("End", 30));
        r.dev.force_status[kRtEnd] = static_cast<int>(st);
        const auto res = r.send(*plan);
        CHECK(res && res->outcome == (st == Status::Full ? Outcome::Full : Outcome::DeviceError));
        CHECK(res && res->status == static_cast<std::uint8_t>(st));
        CHECK(res && res->abort_sent && res->abort_ok);
        CHECK(!r.dev.staging);
        CHECK(r.dev.routes.empty());
    }
    /* a refused chunk (BAD_PARAM without next_expected) */
    {
        Rig r;
        CHECK(r.hello());
        const auto plan = r.plan(mk("Chunk", 60));
        r.dev.force_status[kRtPoints] = static_cast<int>(Status::BadParam);
        const auto res = r.send(*plan);
        CHECK(res && res->outcome == Outcome::DeviceError && res->abort_sent);
        CHECK(!r.dev.staging && r.dev.routes.empty());
    }
}

void lost_and_resent()
{
    /* a lost request or a lost answer at every step: the same bytes go again and the route arrives whole, once */
    for (const std::uint8_t type : {kRtBegin, kRtPoints, kRtEnd}) {
        for (int answer = 0; answer < 2; ++answer) {
            Rig r;
            CHECK(r.hello());
            const auto plan = r.plan(mk("Lossy", 80));
            if (answer) r.dev.lose_answer[type] = 1;
            else r.dev.lose_request[type] = 1;
            const auto res = r.send(*plan);
            CHECK(res && res->outcome == Outcome::Ok);
            CHECK(res && res->committed);
            CHECK(stored_as_planned(r.dev, *plan));
            CHECK_EQ(r.dev.routes.size(), 1u);
            CHECK(!r.dev.staging);
            /* a lost RT_END answer: the resent RT_END finds nothing staged, the listing proves the route is there */
            if (type == kRtEnd && answer) {
                CHECK(res && res->verified_by_list);
                CHECK_EQ(res->length_m, r.dev.routes[0].h.length_m);
                CHECK(r.dev.count_type(kRtList) >= 2);
            } else if (res) {
                CHECK(!res->verified_by_list);
            }
            CHECK_EQ(r.dev.count_type(kRtAbort), 0);
        }
    }
    {   /* a lost RT_END answer where the route really did not arrive (another client took the staging): not stored, said so */
        Rig r;
        CHECK(r.hello());
        const auto plan = r.plan(mk("Gone", 20));
        r.dev.lose_request[kRtEnd] = 1;
        r.dev.deferred = true;
        std::optional<RouteSendResult> res;
        r.c->send_route(*plan, nullptr, [&](const RouteSendResult &x) { res = x; });
        /* run until the RT_END went out (and was lost), then the staging is dropped behind the client's back */
        r.until([&] { return r.dev.count_type(kRtPoints) > 0 && !r.dev.pending_replies() && r.c->requests_written(kRtEnd) >= 1; }, 20000);
        r.dev.staging = false;
        r.until([&] { return res.has_value(); });
        CHECK(res && res->outcome == Outcome::DeviceError);
        CHECK(res && !res->committed);
        CHECK(r.dev.routes.empty());
    }
    {   /* next_expected lower than the client thought (once): it resends from there, the device counts the overlap once */
        Rig r;
        CHECK(r.hello());
        const auto plan = r.plan(mk("Resync", 90));
        r.dev.lie_next_by = 7;
        const auto res = r.send(*plan);
        CHECK(res && res->outcome == Outcome::Ok);
        CHECK(res && res->resyncs == 1);
        CHECK(stored_as_planned(r.dev, *plan));
    }
    {   /* no answer at all to the chunks: NoAnswer after the retries, then RT_ABORT (the link is up): nothing staged */
        Rig r;
        CHECK(r.hello());
        const auto plan = r.plan(mk("Silent", 60));
        r.dev.lose_answer[kRtPoints] = 99;
        const auto res = r.send(*plan);
        CHECK(res && res->outcome == Outcome::NoAnswer);
        CHECK(res && res->abort_sent && res->abort_ok);
        CHECK_EQ(r.dev.count_type(kRtPoints), 1 + r.cfg.retries);
        CHECK(!r.dev.staging && r.dev.routes.empty());
    }
    {   /* the RT_ABORT itself unanswered: the result still says why the upload stopped */
        Rig r;
        CHECK(r.hello());
        const auto plan = r.plan(mk("Silent", 60));
        r.dev.lose_answer[kRtPoints] = 99;
        r.dev.lose_answer[kRtAbort] = 99;
        const auto res = r.send(*plan);
        CHECK(res && res->outcome == Outcome::NoAnswer);
        CHECK(res && res->abort_sent && !res->abort_ok);
    }
    {   /* the link goes down after the first chunk: LinkLost, no abort can go out, the device dropped the staging itself */
        Rig r;
        CHECK(r.hello());
        const auto plan = r.plan(mk("Drop", 80));
        r.dev.down_after_rt_points = 1;
        const auto res = r.send(*plan);
        CHECK(res && res->outcome == Outcome::LinkLost);
        CHECK(res && !res->abort_sent);
        CHECK(res && res->acked > 0 && res->acked < 80);
        CHECK(!r.dev.staging && r.dev.routes.empty());
    }
}

void cancel()
{
    {   /* cancel after the first chunk: RT_ABORT, Cancelled, nothing staged, nothing stored */
        Rig r;
        CHECK(r.hello());
        const auto plan = r.plan(mk("Cancel", 100));
        Client *c = r.c.get();
        const auto res = r.send(*plan, [&](const Progress &) { c->cancel(); });
        CHECK(res && res->outcome == Outcome::Cancelled);
        CHECK(res && res->abort_sent && res->abort_ok && !res->committed);
        CHECK(res && res->acked > 0 && res->acked < 100);
        CHECK_EQ(r.dev.count_type(kRtPoints), 1);
        CHECK_EQ(r.dev.rt_aborts, 1);
        CHECK(!r.dev.staging);
        CHECK(r.dev.routes.empty());
        CHECK_EQ(r.dev.types.back(), kRtAbort);
        CHECK(!r.c->busy());
    }
    {   /* cancel while RT_BEGIN is in flight: aborted right after its answer, no chunk sent */
        Rig r;
        CHECK(r.hello());
        const auto plan = r.plan(mk("Cancel", 30));
        r.dev.deferred = true;
        std::optional<RouteSendResult> res;
        r.c->send_route(*plan, nullptr, [&](const RouteSendResult &x) { res = x; });
        r.c->cancel();
        r.until([&] { return res.has_value(); });
        CHECK(res && res->outcome == Outcome::Cancelled && res->abort_sent);
        CHECK_EQ(r.dev.count_type(kRtPoints), 0);
        CHECK(!r.dev.staging);
    }
    {   /* cancel once RT_END is on its way: too late, the route is stored whole (the commit is atomic) */
        Rig r;
        CHECK(r.hello());
        const auto plan = r.plan(mk("Late cancel", 30));
        r.dev.deferred = true;
        std::optional<RouteSendResult> res;
        r.c->send_route(*plan, nullptr, [&](const RouteSendResult &x) { res = x; });
        r.until([&] { return r.c->requests_written(kRtEnd) == 1 || res.has_value(); });
        r.c->cancel();
        r.until([&] { return res.has_value(); });
        CHECK(res && res->outcome == Outcome::Ok && res->committed);
        CHECK(stored_as_planned(r.dev, *plan));
        CHECK_EQ(r.dev.count_type(kRtAbort), 0);
    }
    {   /* cancel a listing and a get between pages */
        Rig r;
        r.dev.max_rt = 40;
        for (int i = 0; i < 30; ++i) {
            FakeT114::StoredRoute s;
            s.h.id = static_cast<std::uint32_t>(500 + i);
            s.h.npoints = 2;
            s.h.name = "Stored " + std::to_string(i);
            s.pts = {rec(1, 1), rec(1, 1.001)};
            r.dev.routes.push_back(s);
        }
        CHECK(r.hello());
        std::optional<RouteListResult> l;
        Client *c = r.c.get();
        r.c->list_routes([&](const Progress &) { c->cancel(); }, [&](const RouteListResult &x) { l = x; });
        r.until([&] { return l.has_value(); });
        CHECK(l && l->outcome == Outcome::Cancelled && !l->complete());
        CHECK_EQ(r.dev.count_type(kRtAbort), 0);   /* reading never aborts anything */
    }
}

void reading()
{
    Rig r;
    r.dev.max_rt = 40;
    for (int i = 0; i < 30; ++i) {
        FakeT114::StoredRoute s;
        s.h.id = static_cast<std::uint32_t>(500 + i);
        s.h.npoints = static_cast<std::uint16_t>(2 + i);
        s.h.name = "Stored route " + std::to_string(i);
        for (int k = 0; k < 2 + i; ++k) s.pts.push_back(rec(1 + k * 0.001, 1, k % 3 ? "" : "Label " + std::to_string(k)));
        r.dev.routes.push_back(s);
    }
    CHECK(r.hello());
    std::vector<std::size_t> seen;
    std::optional<RouteListResult> l;
    r.c->list_routes([&](const Progress &p) { seen.push_back(p.done); }, [&](const RouteListResult &x) { l = x; });
    r.until([&] { return l.has_value(); });
    CHECK(l && l->complete() && l->items.size() == 30);
    CHECK(seen.size() >= 4);
    if (l && l->items.size() == 30) CHECK_EQ(l->items[29].name, "Stored route 29");
    /* a long route, page by page */
    const auto g = r.get(529);
    CHECK(g && g->complete() && g->points.size() == 31);
    if (g && g->complete()) CHECK_EQ(g->points[30].label, "Label 30");
    CHECK(r.dev.count_type(kRtGet) >= 2);
    /* NOT_FOUND */
    const auto nf = r.get(0x7777);
    CHECK(nf && nf->outcome == Outcome::NotFound);
    CHECK(nf && nf->status == static_cast<std::uint8_t>(Status::NotFound));
    /* reading writes nothing that changes the device */
    for (const std::uint8_t t : r.dev.types) CHECK(t == kHello || t == kRtList || t == kRtGet);
    CHECK_EQ(r.dev.routes.size(), 30u);
    /* a malformed listing */
    r.dev.raw_next_reply = encode_frame(static_cast<std::uint8_t>(kRtList | kReplyBit), static_cast<std::uint8_t>(0), Bytes{0, 5, 0, 1});
    std::optional<RouteListResult> bad;
    r.c->list_routes(nullptr, [&](const RouteListResult &x) { bad = x; });
    r.until([&] { return bad.has_value(); });
    CHECK(bad.has_value());
    if (bad) CHECK(bad->outcome != Outcome::Ok || bad->complete());
}

void firmware_without_routes()
{
    Rig r;
    r.dev.features_override = 0x35Fu & ~kFeatRoutes;
    CHECK(r.hello());
    std::optional<RouteListResult> l;
    CHECK(r.c->list_routes(nullptr, [&](const RouteListResult &x) { l = x; }));
    CHECK(l && l->outcome == Outcome::FirmwareOld);
    std::optional<RouteGetResult> g;
    CHECK(r.c->get_route(1, nullptr, [&](const RouteGetResult &x) { g = x; }));
    CHECK(g && g->outcome == Outcome::FirmwareOld);
    /* a plan from a device with routes, sent to one without: refused before a byte */
    Rig ok;
    CHECK(ok.hello());
    const auto plan = ok.plan(mk("Old", 3));
    CHECK(plan.has_value());
    std::optional<RouteSendResult> s;
    CHECK(r.c->send_route(*plan, nullptr, [&](const RouteSendResult &x) { s = x; }));
    CHECK(s && s->outcome == Outcome::FirmwareOld && !s->abort_sent);
    for (const std::uint8_t t : r.dev.types) CHECK(t == kHello);
    CHECK(!r.c->busy());
    CHECK(plan_route_send(mk("Old", 3), {}, route_device_info(r.c->hello_info().hello)).problem == RoutePlanProblem::NoRoutes);
}

void write_discipline()
{
    /* a waypoint send never sends a route message; route reads never send a route write; the codec cannot build a delete */
    Rig r;
    CHECK(r.hello());
    std::vector<Place> sel(3);
    for (int i = 0; i < 3; ++i) {
        sel[static_cast<std::size_t>(i)].name = "Spot " + std::to_string(i);
        sel[static_cast<std::size_t>(i)].lat = 12.3 + i * 0.01;
        sel[static_cast<std::size_t>(i)].lon = 65.4;
    }
    const auto wp = confirm(plan_send(sel, {}, r.c->hello_info().info));
    CHECK(wp.has_value());
    std::optional<SendResult> sr;
    r.c->send(*wp, nullptr, [&](const SendResult &x) { sr = x; });
    r.until([&] { return sr.has_value(); });
    CHECK(sr && sr->outcome == Outcome::Ok);
    r.list();
    r.get(1);
    for (const std::uint8_t t : {kRtBegin, kRtPoints, kRtEnd, kRtAbort}) CHECK_EQ(r.c->requests_written(t), 0u);
    CHECK(encode_request(0x24, 1, Bytes{0, 0}).empty());
    CHECK(encode_request(0x11, 1, Bytes{1, 0, 0, 0, 0}).empty());
    /* after an upload: one RT_BEGIN, one RT_END, and every type the device saw is one of the eleven */
    const auto plan = r.plan(mk("Discipline", 40));
    const auto res = r.send(*plan);
    CHECK(res && res->outcome == Outcome::Ok);
    CHECK_EQ(r.c->requests_written(kRtBegin), 1u);
    CHECK_EQ(r.c->requests_written(kRtEnd), 1u);
    for (const std::uint8_t t : r.dev.types) CHECK(request_allowed(t));
    CHECK_EQ(r.dev.count_type(0x24), 0);
}

/* the whole stack: NavlinkBt under the client, notifications of 20 bytes (MTU 23) up to 244 */
void whole_stack()
{
    for (const int mtu : {23, 50, 247}) {
        std::vector<std::string> log;
        FakeNavBle ble;
        ble.mtu_value = mtu;
        NavlinkBt bt(ble);
        bt.set_log([&](const std::string &s) { log.push_back(s); });
        std::int64_t now = 10000;
        bt.open(ble.address, false, now);
        for (int i = 0; i < 100 && bt.state() != LinkState::Connected; ++i) {
            now += 100;
            bt.tick(now);
        }
        CHECK(bt.state() == LinkState::Connected);
        ClientConfig cfg;
        cfg.now = [&now] { return now; };
        Client c(bt, cfg);
        auto step = [&](auto done) {
            for (int i = 0; i < 4000 && !done(); ++i) {
                now += 20;
                bt.tick(now);
                c.tick();
            }
            return done();
        };
        std::optional<HelloResult> h;
        c.hello([&](const HelloResult &x) { h = x; });
        CHECK(step([&] { return h.has_value(); }));
        CHECK(h && h->outcome == Outcome::Ok);
        std::optional<RouteListResult> l;
        c.list_routes(nullptr, [&](const RouteListResult &x) { l = x; });
        CHECK(step([&] { return l.has_value(); }));
        CHECK(l && l->complete());
        Route route = mk("Through the air", 150);
        for (std::size_t i = 0; i < route.pts.size(); i += 7) route.pts[i].name = "\xE7\x81\xAF\xE5\x8F\xB0 " + std::to_string(i);   /* labels with CJK */
        const auto plan = confirm(plan_route_send(route, l->items, route_device_info(c.hello_info().hello), l->complete()));
        CHECK(plan.has_value());
        if (!plan) continue;
        std::optional<RouteSendResult> s;
        c.send_route(*plan, nullptr, [&](const RouteSendResult &x) { s = x; });
        CHECK(step([&] { return s.has_value(); }));
        CHECK(s && s->outcome == Outcome::Ok);
        CHECK(stored_as_planned(ble.t114, *plan));
        /* the link drops in the middle of the next upload: LinkLost, the device holds no half route */
        std::optional<RouteListResult> l2;
        c.list_routes(nullptr, [&](const RouteListResult &x) { l2 = x; });
        CHECK(step([&] { return l2.has_value(); }));
        CHECK(l2 && l2->complete() && l2->items.size() == 1);
        if (!l2) continue;
        const auto plan2 = confirm(plan_route_send(mk("Dropped", 200, -12.3), l2->items, route_device_info(c.hello_info().hello), l2->complete()));
        CHECK(plan2.has_value());
        std::optional<RouteSendResult> s2;
        if (plan2) {
            int chunks = 0;
            bool dropped = false;
            c.send_route(*plan2, [&](const Progress &) { ++chunks; }, [&](const RouteSendResult &x) { s2 = x; });
            CHECK(step([&] {
                if (chunks >= 2 && !dropped) {
                    ble.drop_link();   /* between ticks: the worker's lock is not held */
                    dropped = true;
                }
                return s2.has_value();
            }));
            CHECK(s2 && s2->outcome == Outcome::LinkLost);
            CHECK(s2 && !s2->committed && s2->acked < 200);
            CHECK(!ble.t114.staging);
            CHECK_EQ(ble.t114.routes.size(), 1u);
        }
    }
}

/* behind the real worker thread, in real time (the thread sanitizer's run) */
void on_thread()
{
    auto fake = std::make_unique<FakeNavBle>();
    FakeNavBle *fp = fake.get();
    fp->mtu_value = 23;
    const std::string address = fp->address;
    ble::BleThread worker(std::move(fake), 5);
    NavlinkBt bt(worker);
    auto now_ms = [] {
        return static_cast<std::int64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    };
    bt.open(address, false, now_ms());
    auto spin = [&](auto done, int max_ms) {
        const std::int64_t end = now_ms() + max_ms;
        while (!done() && now_ms() < end) {
            bt.tick(now_ms());
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return done();
    };
    CHECK(spin([&] { return bt.state() == LinkState::Connected; }, 5000));
    Client c(bt);
    std::optional<HelloResult> h;
    c.hello([&](const HelloResult &x) { h = x; });
    CHECK(spin([&] { c.tick(); return h.has_value(); }, 5000));
    CHECK(h && h->outcome == Outcome::Ok);
    std::optional<RouteListResult> l;
    c.list_routes(nullptr, [&](const RouteListResult &x) { l = x; });
    CHECK(spin([&] { c.tick(); return l.has_value(); }, 5000));
    CHECK(l && l->complete());
    if (!l) return;
    const auto plan = confirm(plan_route_send(mk("Threaded", 60), l->items, route_device_info(c.hello_info().hello), l->complete()));
    CHECK(plan.has_value());
    if (!plan) return;
    std::optional<RouteSendResult> s;
    c.send_route(*plan, nullptr, [&](const RouteSendResult &x) { s = x; });
    CHECK(spin([&] { c.tick(); return s.has_value(); }, 10000));
    CHECK(s && s->outcome == Outcome::Ok && s->committed);
    std::optional<RouteGetResult> g;
    c.get_route(plan->header().id, nullptr, [&](const RouteGetResult &x) { g = x; });
    CHECK(spin([&] { c.tick(); return g.has_value(); }, 5000));
    CHECK(g && g->complete() && g->points.size() == plan->points().size());
    bt.close();
    worker.stop();
}

} // namespace

void test_navlink_routes()
{
    records();
    answers();
    vectors();
    plan_basics();
    plan_rules();
    id_rule();
    upload();
    small_frames();
    device_says_no();
    lost_and_resent();
    cancel();
    reading();
    firmware_without_routes();
    write_discipline();
    whole_stack();
    on_thread();
}

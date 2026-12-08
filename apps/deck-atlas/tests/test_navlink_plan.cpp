/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests: the T114 waypoint plans (src/core/navlink_plan.*): the mapping of a place to a waypoint, the id rule, the send
 * preview's five groups exactly as the design canvas counts them, the 128 limit and the free space, the name cut, duplicates inside
 * a selection, the same-place rule, v1 against v2, confirm(), and the receive preview.
 */
#include "check.hpp"

#include "navlink_plan.hpp"

#include <cmath>
#include <limits>
#include <set>

using namespace atlas;
using namespace atlas::navlink;

namespace {

constexpr double kM = 1.0 / 111195.0;   /* one metre of latitude in degrees (the app's sphere) */

Place pl(const std::string &name, double lat, double lon)
{
    Place p;
    p.name = name;
    p.lat = lat;
    p.lon = lon;
    return p;
}

Waypoint dev_wp(std::uint32_t id, const std::string &name, double lat, double lon)
{
    Waypoint w;
    w.id = id;
    w.name = name;
    w.lat = to_e7(lat);
    w.lon = to_e7(lon);
    return w;
}

DeviceInfo info(bool wp2 = true, int max_wp = 128, int count = 0)
{
    DeviceInfo d;
    d.wp2 = wp2;
    d.max_wp = max_wp;
    d.wp_count = count;
    return d;
}

/* the places of the canvas' 4a example: 15 selected, 9 new, 3 with a long name, 2 on the device already, 1 twice */
std::vector<Place> canvas_selection()
{
    std::vector<Place> s;
    for (int i = 0; i < 9; ++i) s.push_back(pl("Spot " + std::to_string(i), 48.80 + i * 0.01, 2.30));
    for (int i = 0; i < 3; ++i) s.push_back(pl("Car park behind the old railway station " + std::to_string(i), 48.90, 2.40 + i * 0.01));   /* 40+ bytes */
    s.push_back(pl("Cafe", 48.85, 2.35));
    s.push_back(pl("Home", 48.86, 2.36));
    s.push_back(pl("Cafe", 48.85, 2.35));   /* the same place twice */
    return s;
}

std::vector<Waypoint> canvas_device()
{
    return {dev_wp(0x11, "Cafe", 48.85, 2.35), dev_wp(0x12, "Home", 48.86, 2.36), dev_wp(0x80000001u, "Mark 1", 48.5, 2.5)};
}

void mapping()
{
    CHECK_EQ(to_e7(48.8584), 488584000);
    CHECK_EQ(to_e7(-122.4194), -1224194000);
    CHECK_EQ(to_e7(0.00000004), 0);
    CHECK_EQ(to_e7(0.00000006), 1);
    CHECK_EQ(to_e7(std::numeric_limits<double>::quiet_NaN()), 0);
    CHECK_EQ(to_e7(1e12), 2147483647);

    CHECK_EQ(alt_from_ele(false, 100), kAltUnknown);
    CHECK_EQ(alt_from_ele(true, 35.4), 35);
    CHECK_EQ(alt_from_ele(true, 35.5), 36);
    CHECK_EQ(alt_from_ele(true, -422.6), -423);
    CHECK_EQ(alt_from_ele(true, 0), 0);
    CHECK_EQ(alt_from_ele(true, 32767), 32767);
    CHECK_EQ(alt_from_ele(true, 32767.4), 32767);
    CHECK_EQ(alt_from_ele(true, 32768), kAltUnknown);
    CHECK_EQ(alt_from_ele(true, -32767), -32767);
    CHECK_EQ(alt_from_ele(true, -32768), kAltUnknown);   /* the unknown marker itself is never sent as a height */
    CHECK_EQ(alt_from_ele(true, 1e9), kAltUnknown);
    CHECK_EQ(alt_from_ele(true, std::numeric_limits<double>::infinity()), kAltUnknown);
    CHECK_EQ(alt_from_ele(true, std::numeric_limits<double>::quiet_NaN()), kAltUnknown);

    /* symbols: the 16 registered names give their number, back and forth; aliases; case and blanks; unknown is 0 */
    for (int i = 1; i < 16; ++i) {
        CHECK(!sym_text(static_cast<std::uint8_t>(i)).empty());
        CHECK_EQ(symbol_for(sym_text(static_cast<std::uint8_t>(i))), i);
        CHECK_EQ(symbol_for(fold_case(sym_text(static_cast<std::uint8_t>(i)))), i);
    }
    CHECK_EQ(sym_text(0), "");
    CHECK_EQ(sym_text(16), "");
    CHECK_EQ(sym_text(200), "");
    CHECK_EQ(symbol_for(""), 0);
    CHECK_EQ(symbol_for("generic"), 0);
    CHECK_EQ(symbol_for("Summit"), 8);
    CHECK_EQ(symbol_for(" campground "), 3);
    CHECK_EQ(symbol_for("Flag, Blue"), 1);
    CHECK_EQ(symbol_for("Gas Station"), 7);
    CHECK_EQ(symbol_for("Scenic Area"), 9);
    CHECK_EQ(symbol_for("MARINA"), 13);
    CHECK_EQ(symbol_for("Landmark"), 0);
    CHECK_EQ(symbol_for("First Aid"), 12);
    CHECK_EQ(sym_text(12), "First Aid");

    Place p;
    CHECK_EQ(time_for(p), 0u);
    p.has_time = true;
    p.time = 1700000000;
    CHECK_EQ(time_for(p), 1700000000u);
    p.time = 0;
    CHECK_EQ(time_for(p), 0u);
    p.time = -5;
    CHECK_EQ(time_for(p), 0u);
    p.time = 4294967295LL;
    CHECK_EQ(time_for(p), 4294967295u);
    p.time = 4294967296LL;
    CHECK_EQ(time_for(p), 0u);
    p.has_time = false;
    p.time = 1700000000;
    CHECK_EQ(time_for(p), 0u);

    const std::string nine = "123456789";
    CHECK_EQ(crc32(reinterpret_cast<const std::uint8_t *>(nine.data()), nine.size()), 0xCBF43926u);
}

void id_rule()
{
    const std::uint32_t a = base_id("Cafe", 48.85, 2.35);
    CHECK_EQ(a, base_id("Cafe", 48.85, 2.35));
    CHECK((a & 0x80000000u) == 0);
    CHECK(a != 0);
    CHECK(a != base_id("Cafe", 48.86, 2.35));
    CHECK(a != base_id("Cafe", 48.85, 2.36));
    CHECK(a != base_id("Cafe2", 48.85, 2.35));
    CHECK_EQ(a, base_id("Cafe", 48.850001, 2.350001));   /* the same 1 m cell: 1e-5 degrees */
    /* never 0, never bit 31, over many inputs */
    std::set<std::uint32_t> seen;
    for (int i = 0; i < 5000; ++i) {
        const std::uint32_t id = base_id("n" + std::to_string(i), (i % 170) - 85 + i * 1e-4, (i % 350) - 175 + i * 1e-4);
        CHECK(id != 0 && (id & 0x80000000u) == 0);
        seen.insert(id);
    }
    CHECK(seen.size() > 4990);   /* a 31 bit hash: collisions are rare, not impossible */

    CHECK_EQ(free_id(100, {}), 100u);
    CHECK_EQ(free_id(100, {100}), 101u);
    CHECK_EQ(free_id(100, {100, 101, 102}), 103u);
    CHECK_EQ(free_id(100, {99}), 100u);
    CHECK_EQ(free_id(0x7FFFFFFFu, {0x7FFFFFFFu}), 1u);          /* wraps inside 31 bits and skips 0 */
    CHECK_EQ(free_id(0x7FFFFFFFu, {0x7FFFFFFFu, 1}), 2u);
    CHECK_EQ(free_id(0, {}), 1u);
    CHECK_EQ(free_id(0x80000005u, {}), 5u);                      /* bit 31 is cleared */
    CHECK_EQ(free_id(0x80000005u, {5}), 6u);
}

void send_counts()
{
    const std::vector<Place> sel = canvas_selection();
    const SendPlan plan = plan_send(sel, canvas_device(), info(true, 128, 3));
    CHECK_EQ(plan.total, 15);
    CHECK_EQ(plan.n_new, 9);
    CHECK_EQ(plan.n_cut, 3);
    CHECK_EQ(plan.n_there, 2);
    CHECK_EQ(plan.n_noroom, 0);
    CHECK_EQ(plan.n_skipped, 1);
    CHECK_EQ(plan.n_invalid, 0);
    CHECK_EQ(plan.to_send(), 12);
    CHECK_EQ(plan.n_new + plan.n_cut + plan.n_there + plan.n_noroom + plan.n_skipped, plan.total);   /* exclusive, and they add up */
    CHECK_EQ(plan.items.size(), sel.size());
    CHECK_EQ(plan.room, 125);
    CHECK(plan.wp2);
    /* the groups by place, in the selection's order */
    for (int i = 0; i < 9; ++i) CHECK(plan.items[static_cast<std::size_t>(i)].cls == SendClass::New);
    for (int i = 9; i < 12; ++i) CHECK(plan.items[static_cast<std::size_t>(i)].cls == SendClass::NameCut);
    CHECK(plan.items[12].cls == SendClass::AlreadyThere);
    CHECK(plan.items[13].cls == SendClass::AlreadyThere);
    CHECK(plan.items[14].cls == SendClass::Skipped);   /* Cafe twice: the first is on the device, the second is a duplicate */
    /* the cut name and the full size, for "was 63 bytes" */
    CHECK(plan.items[9].cut_name.size() <= 24 && !plan.items[9].cut_name.empty());
    CHECK_EQ(plan.items[9].name_bytes, sel[9].name.size());
    CHECK(sel[9].name.size() > 24);
    CHECK_EQ(plan.items[0].cut_name, "Spot 0");
    /* the records of the sent ones: cut name, e7 coordinates, symbol 0, flags 0, radius 0, ids positive */
    std::set<std::uint32_t> ids;
    for (const SendItem &it : plan.items) {
        if (it.cls != SendClass::New && it.cls != SendClass::NameCut) continue;
        CHECK(waypoint_valid(it.wp));
        CHECK(it.wp.id != 0 && (it.wp.id & 0x80000000u) == 0);
        CHECK(it.wp.name == it.cut_name);
        CHECK_EQ(it.wp.radius, 0);
        CHECK_EQ(it.wp.flags, 0);
        ids.insert(it.wp.id);
    }
    CHECK_EQ(ids.size(), 12u);
    CHECK_EQ(plan.items[0].wp.lat, 488000000);
    CHECK_EQ(plan.items[0].wp.lon, 23000000);

    /* nothing to send */
    const SendPlan none = plan_send({pl("Cafe", 48.85, 2.35), pl("Home", 48.86, 2.36)}, canvas_device(), info());
    CHECK_EQ(none.to_send(), 0);
    CHECK_EQ(none.n_there, 2);
    CHECK(none.nothing_to_send());
    CHECK(!confirm(none).has_value());
    /* an empty selection */
    const SendPlan empty = plan_send({}, canvas_device(), info());
    CHECK_EQ(empty.total, 0);
    CHECK(!confirm(empty).has_value());
    /* an empty device */
    const SendPlan fresh = plan_send(sel, {}, info());
    CHECK_EQ(fresh.n_there, 0);
    CHECK_EQ(fresh.n_new + fresh.n_cut, 14);
    CHECK_EQ(fresh.n_skipped, 1);   /* Cafe twice is still a duplicate of itself */
}

void same_place_rule()
{
    const double lat = 48.85, lon = 2.35;
    const std::vector<Waypoint> dev = {dev_wp(1, "Cafe", lat, lon)};
    auto cls = [&](const Place &p) { return plan_send({p}, dev, info()).items[0].cls; };
    CHECK(cls(pl("Cafe", lat, lon)) == SendClass::AlreadyThere);
    CHECK(cls(pl("Cafe", lat + 4.0 * kM, lon)) == SendClass::AlreadyThere);      /* 4 m away */
    CHECK(cls(pl("Cafe", lat + 6.0 * kM, lon)) == SendClass::New);               /* 6 m away: another place */
    CHECK(cls(pl("cafe", lat, lon)) == SendClass::AlreadyThere);                 /* ASCII case is ignored (as import does) */
    CHECK(cls(pl("CAFE", lat, lon)) == SendClass::AlreadyThere);
    CHECK(cls(pl("Cafe 2", lat, lon)) == SendClass::New);                        /* a rename sends it again: the known weak spot of D2 */
    CHECK(cls(pl("Caf\xC3\xA9", lat, lon)) == SendClass::New);
    CHECK(cls(pl("Cafe", lat + 0.01, lon)) == SendClass::New);
    /* a long name matches the device's cut one */
    const std::string cjk = "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE3\x81\xAE\xE3\x82\xAB\xE3\x83\x95\xE3\x82\xA7\xE3\x81\xA8\xE3\x83\xAC\xE3\x82\xB9\xE3\x83\x88\xE3\x83\xA9\xE3\x83\xB3";   /* 17 characters, 51 bytes */
    CHECK(cjk.size() > 24);
    const std::string cut = t114_name(cjk);
    CHECK_EQ(cut.size(), 24u);                                                   /* 8 characters of 3 bytes: cut on a boundary */
    const std::vector<Waypoint> dev2 = {dev_wp(2, cut, 10, 20)};
    const SendPlan p2 = plan_send({pl(cjk, 10, 20)}, dev2, info());
    CHECK(p2.items[0].cls == SendClass::AlreadyThere);
    CHECK_EQ(p2.items[0].name_bytes, cjk.size());
    /* the cut never splits a character: a name whose 24th byte starts a 3 byte character */
    const std::string edge = std::string(23, 'a') + "\xE6\x97\xA5";
    CHECK_EQ(t114_name(edge), std::string(23, 'a'));
    const SendPlan p3 = plan_send({pl(edge, 1, 1)}, {}, info());
    CHECK(p3.items[0].cls == SendClass::NameCut);
    CHECK(waypoint_valid(p3.items[0].wp));
    /* exactly 24 bytes is not cut */
    CHECK(plan_send({pl(std::string(24, 'x'), 1, 1)}, {}, info()).items[0].cls == SendClass::New);
    CHECK(plan_send({pl(std::string(25, 'x'), 1, 1)}, {}, info()).items[0].cls == SendClass::NameCut);

    /* duplicates inside the selection: two names that are equal once cut, within 5 m, are one place (the second is skipped) */
    const std::string a = std::string(24, 'x') + "AAAA", b = std::string(24, 'x') + "BBBB";
    const SendPlan dup = plan_send({pl(a, 1, 1), pl(b, 1, 1 + 2 * kM)}, {}, info());
    CHECK(dup.items[0].cls == SendClass::NameCut && dup.items[1].cls == SendClass::Skipped);
    CHECK_EQ(dup.n_skipped, 1);
    /* the same names 20 m apart are two places */
    const SendPlan far = plan_send({pl(a, 1, 1), pl(b, 1 + 20 * kM, 1)}, {}, info());
    CHECK_EQ(far.n_skipped, 0);
    CHECK_EQ(far.n_cut, 2);
    CHECK(far.items[0].wp.id != far.items[1].wp.id);
    /* three in a row: the third is a duplicate of the first, not only of the second */
    const SendPlan three = plan_send({pl("Z", 5, 5), pl("Q", 6, 6), pl("Z", 5, 5)}, {}, info());
    CHECK_EQ(three.n_skipped, 1);
    CHECK(three.items[2].cls == SendClass::Skipped);
}

void limits()
{
    /* the T114 holds 126 of 128: only the first two new places fit, in list order; the rest is "No room" */
    std::vector<Waypoint> dev;
    for (int i = 0; i < 126; ++i) dev.push_back(dev_wp(static_cast<std::uint32_t>(1000 + i), "D" + std::to_string(i), 10 + i * 0.001, 20));
    std::vector<Place> sel;
    for (int i = 0; i < 12; ++i) sel.push_back(pl("New " + std::to_string(i), 45 + i * 0.01, 5));
    const SendPlan plan = plan_send(sel, dev, info(true, 128, 126));
    CHECK_EQ(plan.room, 2);
    CHECK_EQ(plan.to_send(), 2);
    CHECK_EQ(plan.n_noroom, 10);
    CHECK(plan.items[0].cls == SendClass::New && plan.items[1].cls == SendClass::New);
    for (std::size_t i = 2; i < 12; ++i) CHECK(plan.items[i].cls == SendClass::NoRoom);
    CHECK(confirm(plan).has_value());
    CHECK_EQ(confirm(plan)->waypoints().size(), 2u);
    /* a place already there and a duplicate after the device is full are still counted as such, not as No room */
    sel.push_back(pl("D5", 10 + 5 * 0.001, 20));
    sel.push_back(pl("New 0", 45, 5));
    const SendPlan p2 = plan_send(sel, dev, info(true, 128, 126));
    CHECK(p2.items[12].cls == SendClass::AlreadyThere);
    CHECK(p2.items[13].cls == SendClass::Skipped);
    CHECK_EQ(p2.n_noroom, 10);
    /* a full device */
    const SendPlan p3 = plan_send(sel, dev, info(true, 126, 126));
    CHECK_EQ(p3.room, 0);
    CHECK_EQ(p3.to_send(), 0);
    CHECK_EQ(p3.n_noroom, 12);
    /* the count the device says counts even when the list is shorter (a list that was not complete: wp_count is the larger) */
    const SendPlan p4 = plan_send({pl("Only", 1, 1)}, {}, info(true, 128, 128));
    CHECK_EQ(p4.n_noroom, 1);
    /* 130 places on an empty device: 128 go, 2 do not */
    std::vector<Place> many;
    for (int i = 0; i < 130; ++i) many.push_back(pl("M" + std::to_string(i), -40 + i * 0.01, 100));
    const SendPlan p5 = plan_send(many, {}, info());
    CHECK_EQ(p5.to_send(), 128);
    CHECK_EQ(p5.n_noroom, 2);
    CHECK(p5.items[127].cls == SendClass::New && p5.items[128].cls == SendClass::NoRoom);
    /* a device with a larger limit (max_wp 1000) takes more; max_wp 0 in HELLO means 128 */
    CHECK_EQ(plan_send(many, {}, info(true, 1000, 0)).to_send(), 130);
    Hello h;
    h.max_wp = 0;
    CHECK_EQ(device_info(h).max_wp, 128);
    h.max_wp = 1000;
    CHECK_EQ(device_info(h).max_wp, 1000);

    /* free space: each waypoint costs at most 1 + 19 + name + 4 bytes; "Abcdefgh" is 32, so 70 bytes hold two */
    std::vector<Place> eight;
    for (int i = 0; i < 4; ++i) eight.push_back(pl("Abcdefgh", 30 + i, 30));
    DeviceInfo tight = info();
    tight.free_bytes = 70;
    const SendPlan p6 = plan_send(eight, {}, tight);
    CHECK_EQ(p6.to_send(), 2);
    CHECK_EQ(p6.n_noroom, 2);
    tight.free_bytes = 31;
    CHECK_EQ(plan_send(eight, {}, tight).to_send(), 0);
    tight.free_bytes = 32;
    CHECK_EQ(plan_send(eight, {}, tight).to_send(), 1);
    tight.free_bytes = 0;
    CHECK_EQ(plan_send(eight, {}, tight).n_noroom, 4);
    /* once something does not fit nothing after it is sent, even a shorter name (the first that fit are the ones sent) */
    DeviceInfo t2 = info();
    t2.free_bytes = 60;
    const SendPlan p7 = plan_send({pl("Abcdefgh", 1, 1), pl(std::string(24, 'L'), 2, 2), pl("S", 3, 3)}, {}, t2);
    CHECK(p7.items[0].cls == SendClass::New && p7.items[1].cls == SendClass::NoRoom && p7.items[2].cls == SendClass::NoRoom);
}

void versions()
{
    Place p = pl("Hill", 45.5, 6.5);
    p.has_ele = true;
    p.ele = 1234.6;
    p.has_time = true;
    p.time = 1700000123;
    p.sym = "Summit";
    const SendPlan v2 = plan_send({p}, {}, info(true));
    CHECK(v2.wp2);
    const Waypoint &w = v2.items[0].wp;
    CHECK_EQ(w.alt, 1235);
    CHECK_EQ(w.time, 1700000123u);
    CHECK_EQ(w.symbol, 8);
    CHECK(w.has_time_field);
    /* firmware 0.10: v1 messages, no time at all */
    const SendPlan v1 = plan_send({p}, {}, info(false));
    CHECK(!v1.wp2);
    CHECK_EQ(v1.items[0].wp.time, 0u);
    CHECK_EQ(v1.items[0].wp.alt, 1235);
    CHECK_EQ(v1.items[0].wp.symbol, 8);
    /* the unknown cases */
    Place q = pl("Plain", 1, 1);
    q.sym = "Landmark";
    const SendPlan pq = plan_send({q}, {}, info());
    const Waypoint &wq = pq.items[0].wp;
    CHECK_EQ(wq.alt, kAltUnknown);
    CHECK_EQ(wq.time, 0u);
    CHECK_EQ(wq.symbol, 0);

    /* firmware and features */
    Hello h;
    h.features = 0x35F;
    h.fw = "0.11.0";
    CHECK(!firmware_too_old(h));
    h.fw = "0.10.0";
    h.features = 0x5F;
    CHECK(!firmware_too_old(h));
    CHECK(!device_info(h).wp2);
    h.fw = "0.9.2";
    CHECK(firmware_too_old(h));
    h.fw = "test";
    CHECK(!firmware_too_old(h));
    h.fw = "1.0.0";
    CHECK(!firmware_too_old(h));
    h.fw = "0.11.0";
    h.features = 0x5E;   /* no waypoints feature */
    CHECK(firmware_too_old(h));
    /* max_frame: the device's, at most 240, and never a useless small number */
    h.features = 0x35F;
    h.max_frame = 120;
    CHECK_EQ(device_info(h).max_frame, 120u);
    h.max_frame = 0;
    CHECK_EQ(device_info(h).max_frame, 240u);
    h.max_frame = 4000;
    CHECK_EQ(device_info(h).max_frame, 240u);
    h.max_frame = 8;
    CHECK_EQ(device_info(h).max_frame, 240u);
}

void ids_and_confirm()
{
    /* the id avoids every id the device lists: put a device waypoint on the base id of a new place */
    const Place p = pl("Cafe", 48.85, 2.35);
    const std::uint32_t base = base_id("Cafe", 48.85, 2.35);
    const SendPlan plan = plan_send({p}, {dev_wp(base, "Other", 10, 10)}, info());
    CHECK_EQ(plan.items[0].wp.id, base + 1 == 0x80000000u ? 1u : base + 1);
    const SendPlan plan2 = plan_send({p}, {dev_wp(base, "Other", 10, 10), dev_wp(base + 1, "Other 2", 11, 11)}, info());
    CHECK_EQ(plan2.items[0].wp.id, base + 2);
    /* two places of one plan with the same base id (same cut name and cell, 20 m... in the same 1e-5 cell they would be skipped; so force it
     * with two places whose names differ after the cut but not before: they differ in the hash input, so use identical cut names far apart
     * is impossible too: ids differ). The in-plan collision is covered by free_id with taken ids, which the plan feeds with its own ids. */
    std::vector<Place> sel;
    for (int i = 0; i < 40; ++i) sel.push_back(pl("P" + std::to_string(i), 10 + i * 0.01, 10));
    const SendPlan big = plan_send(sel, {}, info());
    std::set<std::uint32_t> ids;
    for (const SendItem &it : big.items) ids.insert(it.wp.id);
    CHECK_EQ(ids.size(), sel.size());
    /* deterministic: the same input, the same ids */
    const SendPlan big2 = plan_send(sel, {}, info());
    for (std::size_t i = 0; i < sel.size(); ++i) CHECK_EQ(big.items[i].wp.id, big2.items[i].wp.id);

    /* confirm: the waypoints, in order; refused for an incomplete listing, a bad id, a repeated id, an invalid record */
    const auto c = confirm(big);
    CHECK(c.has_value());
    CHECK_EQ(c->waypoints().size(), 40u);
    CHECK(c->wp2());
    CHECK_EQ(c->max_frame(), 240u);
    for (std::size_t i = 0; i < 40; ++i) CHECK_EQ(c->waypoints()[i].name, "P" + std::to_string(i));
    SendPlan inc = big;
    inc.list_complete = false;
    CHECK(!confirm(inc).has_value());
    SendPlan zero = big;
    zero.items[3].wp.id = 0;
    CHECK(!confirm(zero).has_value());
    SendPlan hi = big;
    hi.items[3].wp.id = 0x80000007u;
    CHECK(!confirm(hi).has_value());
    SendPlan rep = big;
    rep.items[5].wp.id = rep.items[4].wp.id;
    CHECK(!confirm(rep).has_value());
    SendPlan inv = big;
    inv.items[2].wp.lat = 999999999;
    CHECK(!confirm(inv).has_value());
    /* plan_send with an incomplete listing passes the flag on */
    CHECK(!plan_send(sel, {}, info(), false).list_complete);
    CHECK(!confirm(plan_send(sel, {}, info(), false)).has_value());

    /* a retry after a partial send: the places that went are "already there", the others keep their ids */
    const SendPlan first = plan_send(sel, {}, info());
    std::vector<Waypoint> dev;
    for (std::size_t i = 0; i < 15; ++i) dev.push_back(first.items[i].wp);   /* the first 15 arrived */
    const SendPlan again = plan_send(sel, dev, info());
    CHECK_EQ(again.n_there, 15);
    CHECK_EQ(again.to_send(), 25);
    for (std::size_t i = 15; i < 40; ++i) CHECK_EQ(again.items[i].wp.id, first.items[i].wp.id);
    /* and when the request that was lost had in fact arrived: the same ids, nothing duplicated */
    dev.push_back(first.items[15].wp);
    const SendPlan third = plan_send(sel, dev, info());
    CHECK_EQ(third.n_there, 16);
    CHECK_EQ(third.to_send(), 24);

    /* device marks (bit 31) are never touched: no id of a plan has bit 31 */
    for (const SendItem &it : again.items) CHECK((it.wp.id & 0x80000000u) == 0);
}

void receive()
{
    std::vector<Place> mine = {pl("Cafe", 48.85, 2.35), pl("Home", 48.86, 2.36)};
    std::vector<Waypoint> dev;
    dev.push_back(dev_wp(0x21, "Lookout", 48.70, 2.10));
    dev.back().symbol = 9;
    dev.back().alt = 312;
    dev.push_back(dev_wp(0x22, "Water point", 48.71, 2.11));
    for (int i = 3; i <= 5; ++i) {
        dev.push_back(dev_wp(0x80000000u | static_cast<std::uint32_t>(i), "Mark " + std::to_string(i), 48.60 + i * 0.001, 2.20));
        dev.back().time = 1764944400u + static_cast<std::uint32_t>(i) * 100;
        dev.back().has_time_field = true;
    }
    dev.push_back(dev_wp(0x23, "Cafe", 48.85, 2.35));
    dev.push_back(dev_wp(0x24, "Home", 48.86, 2.36));
    Waypoint nopos = dev_wp(0x80000002u, "Mark 2", 0, 0);
    dev.push_back(nopos);
    const RecvPlan plan = plan_receive(dev, mine, true);
    CHECK_EQ(plan.total, 8);
    CHECK_EQ(plan.n_new, 2);
    CHECK_EQ(plan.n_mark, 3);
    CHECK_EQ(plan.n_here, 2);
    CHECK_EQ(plan.n_nopos, 1);
    CHECK_EQ(plan.ticked(), 5);
    CHECK_EQ(plan.room, 1998);
    CHECK(!plan.over_room());
    CHECK(!plan.no_time);
    CHECK_EQ(plan.items.size(), 8u);
    CHECK(plan.items[0].cls == RecvClass::New && plan.items[0].ticked);
    CHECK(plan.items[2].cls == RecvClass::Mark && plan.items[2].ticked);
    CHECK(plan.items[5].cls == RecvClass::Here && !plan.items[5].ticked);
    CHECK(plan.items[7].cls == RecvClass::NoPosition && !plan.items[7].ticked);
    /* what would be added: names as the device gave them (marks keep "Mark n" and their time), symbol text, elevation */
    const std::vector<Place> add = places_to_add(plan);
    CHECK_EQ(add.size(), 5u);
    CHECK_EQ(add[0].name, "Lookout");
    CHECK_EQ(add[0].sym, "Viewpoint");
    CHECK(add[0].has_ele && add[0].ele == 312);
    CHECK(!add[0].has_time);
    CHECK_NEAR(add[0].lat, 48.70, 1e-9);
    CHECK_EQ(add[2].name, "Mark 3");
    CHECK(add[2].has_time);
    CHECK_EQ(add[2].time, 1764944700);
    CHECK_EQ(add[4].name, "Mark 5");
    CHECK(!add[1].has_ele);
    CHECK_EQ(add[1].sym, "");
    CHECK_EQ(add[1].id, 0u);
    /* unticking an item takes it out */
    RecvPlan p2 = plan;
    p2.items[0].ticked = false;
    CHECK_EQ(p2.ticked(), 4);
    CHECK_EQ(places_to_add(p2).size(), 4u);
    CHECK_EQ(places_to_add(p2)[0].name, "Water point");
    /* a device without time (0.10): marks come without a date, whatever the records say */
    const RecvPlan old = plan_receive(dev, mine, false);
    CHECK(old.no_time);
    for (const Place &q : places_to_add(old)) CHECK(!q.has_time);
    /* the wp2 time 0 is "unknown" */
    std::vector<Waypoint> z = {dev_wp(0x80000009u, "Mark 9", 10, 10)};
    z[0].has_time_field = true;
    z[0].time = 0;
    CHECK(!places_to_add(plan_receive(z, {}, true))[0].has_time);

    /* the same waypoint twice in the list counts once; a place with a long name is "already here" for the cut one */
    const std::string longname = "Car park behind the old railway station";
    std::vector<Place> mine2 = {pl(longname, 10, 10)};
    std::vector<Waypoint> d2 = {dev_wp(1, t114_name(longname), 10, 10), dev_wp(2, "Twice", 20, 20), dev_wp(3, "Twice", 20, 20)};
    const RecvPlan p3 = plan_receive(d2, mine2, true);
    CHECK_EQ(p3.n_here, 2);
    CHECK_EQ(p3.n_new, 1);
    /* 5 m rule on the receive side */
    CHECK_EQ(plan_receive({dev_wp(1, "Cafe", 48.85 + 4 * kM, 2.35)}, {pl("Cafe", 48.85, 2.35)}, true).n_here, 1);
    CHECK_EQ(plan_receive({dev_wp(1, "Cafe", 48.85 + 7 * kM, 2.35)}, {pl("Cafe", 48.85, 2.35)}, true).n_new, 1);
    /* positions out of range count as "no position" (and never reach Places) */
    CHECK_EQ(plan_receive({dev_wp(1, "Bad", 91, 0)}, {}, true).n_nopos, 1);
    Waypoint far = dev_wp(2, "Far", 0, 0);
    far.lon = 1900000000;
    CHECK_EQ(plan_receive({far}, {}, true).n_nopos, 1);
    CHECK_EQ(plan_receive({dev_wp(3, "Gulf", 0.0, 0.0001)}, {}, true).n_new, 1);   /* near, not at, 0,0 */
    /* an empty list */
    const RecvPlan e = plan_receive({}, mine, true);
    CHECK_EQ(e.total, 0);
    CHECK_EQ(e.ticked(), 0);
    CHECK(places_to_add(e).empty());
    /* a name with control characters is cleaned; an empty name gets "Place n" after the highest one Places has */
    std::vector<Place> have = {pl("Place 7", 1, 1)};
    std::vector<Waypoint> d3 = {dev_wp(1, "A\tB", 5, 5), dev_wp(2, "\t", 6, 6), dev_wp(3, "\t ", 7, 7)};
    const std::vector<Place> a3 = places_to_add(plan_receive(d3, have, true));
    CHECK_EQ(a3.size(), 3u);
    CHECK_EQ(a3[0].name, "A B");
    CHECK_EQ(a3[1].name, "Place 8");
    CHECK_EQ(a3[2].name, "Place 9");
    /* room: Places holds 1999, one more fits; five ticked is over */
    std::vector<Place> full1999;
    for (int i = 0; i < 1999; ++i) full1999.push_back(pl("F" + std::to_string(i), 1, 1 + i * 0.001));
    const RecvPlan over = plan_receive(dev, full1999, true);
    CHECK_EQ(over.room, 1);
    CHECK(over.over_room());
    const RecvPlan none_room = plan_receive(dev, [&] { auto f = full1999; f.push_back(pl("Last", 2, 2)); return f; }(), true);
    CHECK_EQ(none_room.room, 0);
    /* a hidden device waypoint (flag bit 0) is received like any other */
    Waypoint hidden = dev_wp(9, "Hidden", 30, 30);
    hidden.flags = 1;
    CHECK_EQ(plan_receive({hidden}, {}, true).n_new, 1);
}

} // namespace

void test_navlink_plan()
{
    mapping();
    id_rule();
    send_counts();
    same_place_rule();
    limits();
    versions();
    ids_and_confirm();
    receive();
}

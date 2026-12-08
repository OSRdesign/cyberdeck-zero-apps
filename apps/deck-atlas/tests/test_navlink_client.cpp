/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests: the NavLink session (src/core/navlink_client.*) against a scripted T114 (tests/fake_t114.hpp) that behaves like the
 * 0.11 firmware, like a 0.10 device (v1 messages only), and badly: busy, full, dropped, corrupted, duplicated, split and noisy
 * answers, a link that goes down before a request is stored or after it is stored but before its answer. A manual clock drives the
 * timeouts; nothing here waits.
 */
#include "check.hpp"

#include "fake_t114.hpp"
#include "navlink_client.hpp"
#include "navlink_plan.hpp"

#include <memory>
#include <optional>
#include <set>

using namespace atlas;
using namespace atlas::navlink;
using fake::FakeT114;
using fake::ManualClock;

namespace {

Place pl(const std::string &name, double lat, double lon)
{
    Place p;
    p.name = name;
    p.lat = lat;
    p.lon = lon;
    return p;
}

std::vector<Place> places(int n, const std::string &prefix = "Spot ")
{
    std::vector<Place> v;
    for (int i = 0; i < n; ++i) v.push_back(pl(prefix + std::to_string(i), 40.0 + i * 0.01, 3.0));
    return v;
}

struct Rig {
    ManualClock clk;
    FakeT114 dev;
    std::unique_ptr<Client> c;
    ClientConfig cfg;
    explicit Rig(int batch = 1)
    {
        cfg.now = clk.fn();
        cfg.send_batch = batch;
        c = std::make_unique<Client>(dev, cfg);
    }
    /* runs the clock in 50 ms steps until done() or max_ms passed; deferred replies are delivered each step */
    template <class F> bool until(F done, int max_ms = 120000)
    {
        for (int t = 0; t < max_ms && !done(); t += 50) {
            dev.pump();
            clk.t += 50;
            c->tick();
        }
        return done();
    }
    std::optional<HelloResult> hello()
    {
        std::optional<HelloResult> r;
        c->hello([&](const HelloResult &x) { r = x; });
        until([&] { return r.has_value(); });
        return r;
    }
    std::optional<ListResult> list(ProgressFn pf = nullptr)
    {
        std::optional<ListResult> r;
        c->list_all(pf, [&](const ListResult &x) { r = x; });
        until([&] { return r.has_value(); });
        return r;
    }
    std::optional<SendResult> send(const ConfirmedSend &p, ProgressFn pf = nullptr)
    {
        std::optional<SendResult> r;
        c->send(p, pf, [&](const SendResult &x) { r = x; });
        until([&] { return r.has_value(); });
        return r;
    }
    /* hello, list, plan, confirm, send: what a page does */
    std::optional<ConfirmedSend> plan(const std::vector<Place> &sel)
    {
        const HelloResult &h = c->hello_info();
        return confirm(plan_send(sel, dev.store, h.info));
    }
};

bool only_allowed_types(const FakeT114 &d)
{
    for (const std::uint8_t t : d.types)
        if (!request_allowed(t)) return false;
    return true;
}

void hello_cases()
{
    {
        Rig r;
        const auto h = r.hello();
        CHECK(h.has_value());
        CHECK(h->outcome == Outcome::Ok);
        CHECK(h->wp2);
        CHECK(h->hello.has_wp2() && h->hello.has_waypoints());
        CHECK_EQ(h->hello.fw, "0.11.0");
        CHECK_EQ(h->info.max_wp, 128);
        CHECK(r.c->has_hello());
        CHECK(!r.c->busy());
        CHECK_EQ(r.c->requests_written(kHello), 1u);
        CHECK(r.dev.types == std::vector<std::uint8_t>{kHello});
    }
    {   /* a 0.10 device: features 0x5F, no wp2 */
        Rig r;
        r.dev.v11 = false;
        r.dev.fw = "0.10.0";
        const auto h = r.hello();
        CHECK(h && h->outcome == Outcome::Ok && !h->wp2);
        CHECK_EQ(h->hello.features, 0x5Fu);
    }
    {   /* too old: firmware before 0.10.0 */
        Rig r;
        r.dev.v11 = false;
        r.dev.fw = "0.9.2";
        const auto h = r.hello();
        CHECK(h && h->outcome == Outcome::FirmwareOld);
        CHECK_EQ(h->hello.fw, "0.9.2");   /* the page says "This T114 has firmware 0.9.2" */
        CHECK(!r.c->has_hello());
        CHECK(!r.c->list_all(nullptr, nullptr));   /* no list, no send without a good HELLO */
    }
    {   /* no waypoint feature */
        Rig r;
        r.dev.features_override = 0x5E;
        const auto h = r.hello();
        CHECK(h && h->outcome == Outcome::FirmwareOld);
    }
    {   /* another protocol version */
        Rig r;
        r.dev.proto_ver = 2;
        const auto h = r.hello();
        CHECK(h && h->outcome == Outcome::Unsupported);
        CHECK(!r.c->has_hello());
    }
    {   /* the link is down at once: the callback runs inside the call */
        Rig r;
        r.dev.link = false;
        std::optional<HelloResult> h;
        CHECK(r.c->hello([&](const HelloResult &x) { h = x; }));
        CHECK(h && h->outcome == Outcome::LinkLost);
        CHECK(!r.c->busy());
    }
    {   /* a lost answer: the same request again, the third try answers */
        Rig r;
        r.dev.drop_replies = 2;
        const auto h = r.hello();
        CHECK(h && h->outcome == Outcome::Ok);
        CHECK_EQ(r.c->requests_written(kHello), 3u);
        CHECK_EQ(r.dev.count_type(kHello), 3);
        CHECK(r.clk.t >= 1000 + 4000);   /* two timeouts of 2 s passed */
    }
    {   /* three lost answers: no answer, after 6 s */
        Rig r;
        r.dev.drop_replies = 3;
        const auto h = r.hello();
        CHECK(h && h->outcome == Outcome::NoAnswer);
        CHECK_EQ(r.c->requests_written(kHello), 3u);
        CHECK(r.clk.t >= 1000 + 6000 && r.clk.t < 1000 + 6200);
        CHECK(!r.c->busy());
    }
    {   /* a corrupted answer is dropped and the retry is read */
        Rig r;
        r.dev.corrupt_replies = 1;
        const auto h = r.hello();
        CHECK(h && h->outcome == Outcome::Ok);
        CHECK_EQ(r.c->requests_written(kHello), 2u);
    }
    {   /* noise before the answer, a duplicated answer, answers in pieces of 1 and 7 bytes, deferred answers */
        for (const int piece : {0, 1, 7}) {
            for (const bool deferred : {false, true}) {
                Rig r;
                r.dev.fragment = piece;
                r.dev.deferred = deferred;
                r.dev.noise_before_reply = 5;
                r.dev.duplicate_replies = true;
                const auto h = r.hello();
                CHECK(h && h->outcome == Outcome::Ok);
                CHECK_EQ(r.c->requests_written(kHello), 1u);
            }
        }
    }
    {   /* an answer with the right type and seq but a body that does not parse */
        Rig r;
        r.dev.raw_next_reply = encode_frame(0x81, 1, Bytes{0, 1, 2, 3});
        const auto h = r.hello();
        CHECK(h && h->outcome == Outcome::Malformed);
    }
    {   /* answers of another type or another seq are ignored: the request is sent again and its own answer is read */
        for (const Bytes &wrong : {encode_frame(0x92, 1, Bytes{0, 1, 2, 3}), encode_frame(0x81, 9, Bytes{0, 1, 2, 3})}) {
            Rig q;
            q.dev.raw_next_reply = wrong;
            const auto a = q.hello();
            CHECK(a && a->outcome == Outcome::Ok);
            CHECK_EQ(q.c->requests_written(kHello), 2u);
        }
    }
    {   /* status: not permitted (not authenticated) */
        Rig r;
        r.dev.raw_next_reply = encode_frame(0x81, 1, Bytes{8});
        const auto h = r.hello();
        CHECK(h && h->outcome == Outcome::NotPermitted && h->status == 8);
    }
    {   /* an event frame in the middle is ignored */
        Rig r;
        r.dev.deferred = true;
        std::optional<HelloResult> h;
        r.c->hello([&](const HelloResult &x) { h = x; });
        r.dev.inject(encode_frame(0x41, 77, Bytes{1, 0, 0, 0, 0, 0, 0, 0, 0}));
        r.dev.inject(encode_frame(0x40, 78, Bytes(40, 0)));
        CHECK(!h.has_value());
        r.until([&] { return h.has_value(); });
        CHECK(h && h->outcome == Outcome::Ok);
    }
    {   /* one operation at a time */
        Rig r;
        r.dev.deferred = true;
        bool first = false;
        CHECK(r.c->hello([&](const HelloResult &) { first = true; }));
        CHECK(r.c->busy());
        CHECK(!r.c->hello(nullptr));
        CHECK(!r.c->list_all(nullptr, nullptr));
        r.until([&] { return first; });
        CHECK(first);
    }
    {   /* a client taken away stops listening: the transport can still talk */
        FakeT114 dev;
        {
            ManualClock clk;
            ClientConfig cfg;
            cfg.now = clk.fn();
            Client c(dev, cfg);
            c.hello(nullptr);
        }
        dev.inject(encode_frame(0x81, 1, Bytes{0}));
        CHECK(true);
    }
}

void list_cases()
{
    for (const bool v11 : {true, false}) {
        Rig r;
        r.dev.v11 = v11;
        r.dev.fw = v11 ? "0.11.0" : "0.10.0";
        for (int i = 0; i < 61; ++i) {
            Waypoint w;
            w.id = static_cast<std::uint32_t>(i + 1);
            w.lat = 400000000 + i * 1000;
            w.lon = 30000000;
            w.name = "Waypoint " + std::to_string(i);
            w.time = v11 ? 1700000000u + static_cast<std::uint32_t>(i) : 0;
            w.has_time_field = true;
            r.dev.store.push_back(w);
        }
        CHECK(r.hello()->outcome == Outcome::Ok);
        std::size_t last = 0, calls = 0;
        bool monotonic = true;
        const auto l = r.list([&](const Progress &p) {
            ++calls;
            if (p.done < last) monotonic = false;
            if (p.total != 61) monotonic = false;
            last = p.done;
        });
        CHECK(l && l->outcome == Outcome::Ok);
        CHECK(l->complete());
        CHECK_EQ(l->total, 61);
        CHECK_EQ(l->items.size(), 61u);
        CHECK(monotonic);
        CHECK_EQ(last, 61u);
        CHECK(calls >= 15);   /* pages of 4 (v2) or 4 asked of 5 that fit */
        CHECK_EQ(l->items[60].name, "Waypoint 60");
        CHECK_EQ(l->items[60].has_time_field, v11);
        CHECK_EQ(l->items[10].time, v11 ? 1700000010u : 0u);
        /* only read messages went out: HELLO and the list kind of this device */
        for (const std::uint8_t t : r.dev.types) CHECK(t == kHello || t == (v11 ? kWpList2 : kWpList));
        CHECK_EQ(r.dev.count_type(kWpPut) + r.dev.count_type(kWpPut2), 0);
    }
    {   /* an empty device */
        Rig r;
        r.hello();
        const auto l = r.list();
        CHECK(l && l->complete() && l->items.empty() && l->total == 0);
    }
    {   /* answers in pieces, deferred, duplicated, with noise */
        Rig r;
        for (int i = 0; i < 20; ++i) r.dev.store.push_back([&] { Waypoint w; w.id = static_cast<std::uint32_t>(i + 1); w.lat = 1; w.lon = 1; w.name = "W" + std::to_string(i); return w; }());
        r.hello();
        r.dev.fragment = 3;
        r.dev.deferred = true;
        r.dev.duplicate_replies = true;
        r.dev.noise_before_reply = 3;
        const auto l = r.list();
        CHECK(l && l->complete());
        CHECK_EQ(l->items.size(), 20u);
    }
    {   /* a list that changes while it is read: read again once and then ok */
        Rig r;
        for (int i = 0; i < 30; ++i) r.dev.store.push_back([&] { Waypoint w; w.id = static_cast<std::uint32_t>(i + 1); w.lat = 1; w.lon = 1; w.name = "W" + std::to_string(i); return w; }());
        r.hello();
        r.dev.list_lie_after = 0;
        r.dev.list_lie_times = 1;
        r.dev.list_total_lie = 1;
        const auto l = r.list();
        CHECK(l && l->outcome == Outcome::Ok && l->complete());
        CHECK_EQ(l->items.size(), 30u);
        CHECK(r.dev.count_type(kWpList2) > 8);   /* it read from the start again */
    }
    {   /* a list that never settles */
        Rig r;
        for (int i = 0; i < 30; ++i) r.dev.store.push_back([&] { Waypoint w; w.id = static_cast<std::uint32_t>(i + 1); w.lat = 1; w.lon = 1; w.name = "W" + std::to_string(i); return w; }());
        r.hello();
        r.dev.list_drift = true;
        const auto l = r.list();
        CHECK(l && l->outcome == Outcome::Changed);
        CHECK(!l->complete());
    }
    {   /* more promised than sent: no progress is an error, not a loop */
        Rig r;
        r.dev.store.push_back([&] { Waypoint w; w.id = 1; w.lat = 1; w.lon = 1; w.name = "W"; return w; }());
        r.hello();
        r.dev.list_empty_pages = true;
        const auto l = r.list();
        CHECK(l && l->outcome == Outcome::Malformed);
    }
    {   /* statuses */
        Rig r;
        r.hello();
        r.dev.force_list_status = 8;
        const auto a = r.list();
        CHECK(a && a->outcome == Outcome::NotPermitted && a->status == 8);
        r.dev.force_list_status = 7;   /* busy for good: three waits, then Busy */
        const auto b = r.list();
        CHECK(b && b->outcome == Outcome::Busy);
        CHECK_EQ(r.dev.count_type(kWpList2), 5);
        r.dev.force_list_status = 11;
        const auto c = r.list();
        CHECK(c && c->outcome == Outcome::DeviceError && c->status == 11);
        r.dev.force_list_status = 1;
        const auto d = r.list();
        CHECK(d && d->outcome == Outcome::Unsupported);
    }
    {   /* cancel between pages */
        Rig r;
        for (int i = 0; i < 40; ++i) r.dev.store.push_back([&] { Waypoint w; w.id = static_cast<std::uint32_t>(i + 1); w.lat = 1; w.lon = 1; w.name = "W" + std::to_string(i); return w; }());
        r.hello();
        const auto l = r.list([&](const Progress &p) {
            if (p.done >= 12) r.c->cancel();
        });
        CHECK(l && l->outcome == Outcome::Cancelled);
        CHECK(!l->complete());
        CHECK_EQ(l->items.size(), 12u);
        CHECK(!r.c->busy());
    }
    {   /* link lost while reading */
        Rig r;
        for (int i = 0; i < 40; ++i) r.dev.store.push_back([&] { Waypoint w; w.id = static_cast<std::uint32_t>(i + 1); w.lat = 1; w.lon = 1; w.name = "W" + std::to_string(i); return w; }());
        r.hello();
        r.dev.deferred = true;
        std::optional<ListResult> l;
        r.c->list_all(nullptr, [&](const ListResult &x) { l = x; });
        r.dev.link = false;
        r.until([&] { return l.has_value(); });
        CHECK(l && l->outcome == Outcome::LinkLost && !l->complete());
    }
}

void send_cases()
{
    /* the happy path, batch of 1: one waypoint per request, the count goes up when the device answers */
    {
        Rig r(1);
        r.hello();
        const auto plan = r.plan(places(12));
        CHECK(plan.has_value());
        std::vector<Progress> prog;
        const auto s = r.send(*plan, [&](const Progress &p) { prog.push_back(p); });
        CHECK(s && s->outcome == Outcome::Ok);
        CHECK_EQ(s->stored, 12u);
        CHECK_EQ(s->total, 12u);
        CHECK_EQ(s->unconfirmed, 0u);
        CHECK_EQ(r.dev.store.size(), 12u);
        CHECK_EQ(r.dev.count_type(kWpPut2), 12);
        CHECK_EQ(r.dev.count_type(kWpPut), 0);
        CHECK(only_allowed_types(r.dev));
        CHECK_EQ(prog.size(), 12u);
        for (std::size_t i = 0; i < prog.size(); ++i) {
            CHECK_EQ(prog[i].done, i + 1);
            CHECK_EQ(prog[i].total, 12u);
            CHECK_EQ(prog[i].current, "Spot " + std::to_string(i));
        }
        CHECK(!r.c->busy());
        /* the records as the plan made them */
        for (std::size_t i = 0; i < 12; ++i) {
            CHECK_EQ(r.dev.store[i].name, plan->waypoints()[i].name);
            CHECK_EQ(r.dev.store[i].id, plan->waypoints()[i].id);
            CHECK_EQ(r.dev.store[i].lat, plan->waypoints()[i].lat);
        }
        CHECK(r.dev.max_write <= kMaxFrame);
    }
    /* batches of 4: the frame limit allows 4 records of the longest names; 12 places, 3 requests */
    {
        Rig r(4);
        r.hello();
        std::vector<Place> sel;
        for (int i = 0; i < 12; ++i) sel.push_back(pl(std::string(24, static_cast<char>('a' + i)), 10 + i * 0.01, 10));
        const auto plan = r.plan(sel);
        const auto s = r.send(*plan);
        CHECK(s && s->outcome == Outcome::Ok && s->stored == 12);
        CHECK_EQ(r.dev.count_type(kWpPut2), 3);
        CHECK(r.dev.max_write <= kMaxFrame);
    }
    /* a batch bigger than the frame limit is cut to what fits (never an oversize frame) */
    {
        Rig r(200);
        r.hello();
        std::vector<Place> sel;
        for (int i = 0; i < 20; ++i) sel.push_back(pl(std::string(24, static_cast<char>('a' + i)), 10 + i * 0.01, 10));
        const auto s = r.send(*r.plan(sel));
        CHECK(s && s->outcome == Outcome::Ok && s->stored == 20);
        CHECK_EQ(r.dev.count_type(kWpPut2), 5);   /* 20 places, 4 per request */
        CHECK(r.dev.max_write <= kMaxFrame);
    }
    /* a device with a small frame: fewer per request, nothing oversize */
    {
        Rig r(4);
        r.dev.max_frame = 100;
        r.hello();
        std::vector<Place> sel;
        for (int i = 0; i < 6; ++i) sel.push_back(pl(std::string(24, static_cast<char>('a' + i)), 10 + i * 0.01, 10));
        const auto s = r.send(*r.plan(sel));
        CHECK(s && s->outcome == Outcome::Ok && s->stored == 6);
        CHECK(r.dev.count_type(kWpPut2) >= 3);
        CHECK(r.dev.max_write <= 100 + 4);
    }
    /* a 0.10 device: WP_PUT, no time stored, ids the same */
    {
        Rig r(2);
        r.dev.v11 = false;
        r.dev.fw = "0.10.0";
        r.hello();
        std::vector<Place> sel = places(5);
        for (Place &p : sel) {
            p.has_time = true;
            p.time = 1700000000;
        }
        const auto plan = r.plan(sel);
        CHECK(plan && !plan->wp2());
        const auto s = r.send(*plan);
        CHECK(s && s->outcome == Outcome::Ok && s->stored == 5);
        CHECK_EQ(r.dev.count_type(kWpPut), 3);
        CHECK_EQ(r.dev.count_type(kWpPut2), 0);
        for (const Waypoint &w : r.dev.store) CHECK_EQ(w.time, 0u);
    }
    /* time travels with wp2 */
    {
        Rig r(1);
        r.hello();
        std::vector<Place> sel = places(3);
        sel[1].has_time = true;
        sel[1].time = 1764944700;
        const auto s = r.send(*r.plan(sel));
        CHECK(s && s->outcome == Outcome::Ok);
        CHECK_EQ(r.dev.store[0].time, 0u);
        CHECK_EQ(r.dev.store[1].time, 1764944700u);
    }
    /* a plan made for wp2, a device that turns out to speak v1: no wp2 record is ever sent to it */
    {
        Rig r(1);
        r.dev.v11 = false;
        r.hello();
        std::vector<Place> sel = places(3);
        sel[0].has_time = true;
        sel[0].time = 1700000000;
        DeviceInfo wrong = r.c->hello_info().info;
        wrong.wp2 = true;
        const auto plan = confirm(plan_send(sel, {}, wrong));
        CHECK(plan && plan->wp2());
        const auto s = r.send(*plan);
        CHECK(s && s->outcome == Outcome::Ok);
        CHECK_EQ(r.dev.count_type(kWpPut2), 0);
        CHECK_EQ(r.dev.count_type(kWpPut), 3);
    }
    /* answers in pieces, deferred, duplicated, with noise: the same result */
    {
        Rig r(2);
        r.hello();
        r.dev.fragment = 5;
        r.dev.deferred = true;
        r.dev.duplicate_replies = true;
        r.dev.noise_before_reply = 4;
        const auto s = r.send(*r.plan(places(9)));
        CHECK(s && s->outcome == Outcome::Ok && s->stored == 9);
        CHECK_EQ(r.dev.store.size(), 9u);
        CHECK_EQ(r.dev.count_type(kWpPut2), 5);
    }
    /* cancel between batches: the request in flight is waited for, then the send stops; nothing after it is sent */
    {
        Rig r(1);
        r.hello();
        const auto plan = r.plan(places(10));
        const auto s = r.send(*plan, [&](const Progress &p) {
            if (p.done == 3) r.c->cancel();
        });
        CHECK(s && s->outcome == Outcome::Cancelled);
        CHECK_EQ(s->stored, 3u);
        CHECK_EQ(s->unconfirmed, 0u);
        CHECK_EQ(s->total, 10u);
        CHECK_EQ(r.dev.store.size(), 3u);
        CHECK_EQ(r.dev.count_type(kWpPut2), 3);
        CHECK(!r.c->busy());
    }
    {   /* cancel pressed while the first request is in flight: that one is counted, then it stops (cancel acts between requests only) */
        Rig r(1);
        r.hello();
        r.dev.deferred = true;
        std::optional<SendResult> s;
        r.c->send(*r.plan(places(6)), nullptr, [&](const SendResult &x) { s = x; });
        r.c->cancel();
        CHECK(!s.has_value());
        r.until([&] { return s.has_value(); });
        CHECK(s && s->outcome == Outcome::Cancelled && s->stored == 1);
        CHECK_EQ(r.dev.store.size(), 1u);
    }
    {   /* a cancel with nothing running does nothing */
        Rig r(1);
        r.hello();
        r.c->cancel();
        const auto s = r.send(*r.plan(places(2)));
        CHECK(s && s->outcome == Outcome::Ok && s->stored == 2);
    }
    /* the link is lost: the request that was never stored */
    {
        Rig r(1);
        r.hello();
        r.dev.lose_request_at = 8;
        const auto s = r.send(*r.plan(places(12)));
        CHECK(s && s->outcome == Outcome::LinkLost);
        CHECK_EQ(s->stored, 7u);
        CHECK_EQ(s->unconfirmed, 1u);   /* it may or may not have arrived: not counted as sent */
        CHECK_EQ(r.dev.store.size(), 7u);
        CHECK(!r.c->busy());
    }
    /* the link is lost after the device stored a request but before its answer: stored on the device, unconfirmed here */
    {
        Rig r(1);
        r.hello();
        const auto plan = r.plan(places(12));
        r.dev.store_then_drop_at = 5;
        const auto s = r.send(*plan);
        CHECK(s && s->outcome == Outcome::LinkLost);
        CHECK_EQ(s->stored, 4u);
        CHECK_EQ(s->unconfirmed, 1u);
        CHECK_EQ(r.dev.store.size(), 5u);   /* the fifth did arrive */
        /* sending again is safe: reconnect, read, plan again: the fifth is "already there", the rest goes, nothing is doubled */
        r.dev.link = true;
        r.dev.store_then_drop_at = -1;
        CHECK(r.hello()->outcome == Outcome::Ok);
        const auto l = r.list();
        CHECK(l && l->complete() && l->items.size() == 5);
        const SendPlan again = plan_send(places(12), l->items, r.c->hello_info().info, l->complete());
        CHECK_EQ(again.n_there, 5);
        CHECK_EQ(again.to_send(), 7);
        for (std::size_t i = 5; i < 12; ++i) CHECK_EQ(again.items[i].wp.id, plan->waypoints()[i].id);   /* the same ids as the first plan */
        const auto s2 = r.send(*confirm(again));
        CHECK(s2 && s2->outcome == Outcome::Ok && s2->stored == 7);
        CHECK_EQ(r.dev.store.size(), 12u);
        std::set<std::uint32_t> ids;
        for (const Waypoint &w : r.dev.store) ids.insert(w.id);
        CHECK_EQ(ids.size(), 12u);
        /* and a third time sends nothing */
        const auto l3 = r.list();
        CHECK(!confirm(plan_send(places(12), l3->items, r.c->hello_info().info)).has_value());
    }
    /* the link goes down right after an answer: the next write fails, nothing went out */
    {
        Rig r(1);
        r.hello();
        r.dev.down_after_puts = 3;
        const auto s = r.send(*r.plan(places(8)));
        CHECK(s && s->outcome == Outcome::LinkLost);
        CHECK_EQ(s->stored, 3u);
        CHECK_EQ(s->unconfirmed, 0u);
    }
    /* answers lost: the same request is sent again and the device stores it once (idempotent) */
    {
        Rig r(1);
        r.hello();
        r.dev.drop_replies = 2;
        const auto s = r.send(*r.plan(places(4)));
        CHECK(s && s->outcome == Outcome::Ok && s->stored == 4);
        CHECK_EQ(r.dev.count_type(kWpPut2), 6);
        CHECK_EQ(r.dev.store.size(), 4u);   /* no duplicate */
    }
    {   /* a request nobody answers: no answer, the waypoint may be there */
        Rig r(1);
        r.hello();
        r.dev.drop_replies = 3;
        const auto s = r.send(*r.plan(places(4)));
        CHECK(s && s->outcome == Outcome::NoAnswer);
        CHECK_EQ(s->stored, 0u);
        CHECK_EQ(s->unconfirmed, 1u);
        CHECK_EQ(r.dev.store.size(), 1u);
    }
    /* busy: wait and try again; for good: Busy, nothing stored */
    {
        Rig r(1);
        r.hello();
        r.dev.busy_puts = 2;
        const std::int64_t t0 = r.clk.t;
        const auto s = r.send(*r.plan(places(3)));
        CHECK(s && s->outcome == Outcome::Ok && s->stored == 3);
        CHECK(r.clk.t - t0 >= 1000);   /* two waits of 500 ms */
    }
    {
        Rig r(1);
        r.hello();
        r.dev.busy_puts = 100;
        const auto s = r.send(*r.plan(places(3)));
        CHECK(s && s->outcome == Outcome::Busy && s->stored == 0 && s->unconfirmed == 0);
        CHECK(r.dev.store.empty());
        CHECK_EQ(r.dev.count_type(kWpPut2), 4);   /* the first try and three more after the waits */
    }
    /* full: the plan thought there was room (the device filled up meanwhile) */
    {
        Rig r(1);
        r.hello();
        const auto plan = r.plan(places(10));
        r.dev.max_wp = 4;
        const auto s = r.send(*plan);
        CHECK(s && s->outcome == Outcome::Full);
        CHECK_EQ(s->stored, 4u);
        CHECK_EQ(s->unconfirmed, 0u);
        CHECK_EQ(r.dev.store.size(), 4u);
    }
    /* other statuses end the send at once */
    {
        for (const int st : {2, 3, 8, 11, 1}) {
            Rig r(1);
            r.hello();
            const auto plan = r.plan(places(5));
            r.dev.force_put_status = st;
            const auto s = r.send(*plan);
            CHECK(s.has_value());
            if (!s) continue;
            CHECK_EQ(s->stored, 0u);
            CHECK_EQ(s->status, st);
            CHECK(s->outcome == (st == 8 ? Outcome::NotPermitted : st == 1 ? Outcome::Unsupported : Outcome::DeviceError));
            CHECK_EQ(r.dev.count_type(kWpPut2), 1);
        }
    }
    /* the device stores fewer than asked */
    {
        Rig r(1);
        r.hello();
        const auto plan = r.plan(places(4));
        r.dev.raw_next_reply = encode_frame(0x93, 2, Bytes{0, 0});   /* the first put is seq 2: "stored 0" */
        const auto s = r.send(*plan);
        CHECK(s && s->outcome == Outcome::Short && s->stored == 0);
    }
    /* a malformed answer */
    {
        Rig r(1);
        r.hello();
        const auto plan = r.plan(places(4));
        r.dev.raw_next_reply = encode_frame(0x93, 2, Bytes{0});   /* status ok and no body */
        const auto s = r.send(*plan);
        CHECK(s && s->outcome == Outcome::Malformed);
    }
    /* refusals to start */
    {
        Rig r(1);
        CHECK(!r.c->send(*confirm(plan_send(places(2), {}, DeviceInfo())), nullptr, nullptr));   /* no HELLO yet */
        r.hello();
        r.dev.deferred = true;
        std::optional<ListResult> l;
        r.c->list_all(nullptr, [&](const ListResult &x) { l = x; });
        CHECK(!r.c->send(*confirm(plan_send(places(2), {}, DeviceInfo())), nullptr, nullptr));   /* busy */
        r.until([&] { return l.has_value(); });
        CHECK_EQ(r.dev.count_type(kWpPut2) + r.dev.count_type(kWpPut), 0);
    }
    /* a send of a whole device: 128 places, batches of 4 */
    {
        Rig r(4);
        r.hello();
        const auto plan = r.plan(places(128));
        CHECK(plan.has_value());
        const auto s = r.send(*plan);
        CHECK(s && s->outcome == Outcome::Ok && s->stored == 128);
        CHECK_EQ(r.dev.store.size(), 128u);
        CHECK_EQ(r.dev.count_type(kWpPut2), 32);
        /* 129th: no room, and the plan says so before anything is written */
        const auto l = r.list();
        CHECK(l && l->complete());
        const SendPlan full = plan_send(places(130, "Other "), l->items, r.c->hello_info().info);
        CHECK_EQ(full.to_send(), 0);
        CHECK_EQ(full.n_noroom, 130);
    }
}

/* nothing but the five messages ever goes out, and a put only inside send() */
void write_discipline()
{
    Rig r(2);
    r.hello();
    for (int i = 0; i < 7; ++i) r.dev.store.push_back([&] { Waypoint w; w.id = static_cast<std::uint32_t>(500 + i); w.lat = 1; w.lon = 1; w.name = "Old" + std::to_string(i); return w; }());
    r.list();
    CHECK_EQ(r.dev.count_type(kWpPut) + r.dev.count_type(kWpPut2), 0);   /* hello and list write nothing */
    r.send(*r.plan(places(5)));
    CHECK(only_allowed_types(r.dev));
    for (const std::uint8_t t : r.dev.types) {
        CHECK(t != 0x11);                                       /* no delete */
        CHECK(!(t >= 0x20 && t <= 0x26));                       /* no route */
        CHECK(!(t >= 0x30 && t <= 0x33));                       /* no navigation */
        CHECK(t != 0x50 && t != 0x51 && !(t >= 0x60 && t <= 0x63) && t != 0x03 && t != 0x15 && t != 0x02);   /* no config, track, stream, digest, ping */
    }
    /* the old waypoints are still there: puts only add or overwrite their own ids */
    CHECK_EQ(r.dev.store.size(), 12u);
    for (int i = 0; i < 7; ++i) CHECK_EQ(r.dev.store[static_cast<std::size_t>(i)].name, "Old" + std::to_string(i));
}

} // namespace

void test_navlink_client()
{
    hello_cases();
    list_cases();
    send_cases();
    write_discipline();
}

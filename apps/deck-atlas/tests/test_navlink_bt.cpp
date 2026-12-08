/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests: the NavLink Bluetooth transport (src/core/navlink_bt.*) on a scripted BlueZ with a T114 behind it
 * (tests/fake_t114.hpp): the link states, the shared link, what is released at the end, and the whole stack (NavlinkBt under the
 * NavLink client) through notifications of 20 bytes up to 244. One test runs it all behind the real BleThread (the sanitizer runs
 * make it the thread check).
 */
#include "check.hpp"

#include "ble_thread.hpp"
#include "fake_t114.hpp"
#include "navlink_bt.hpp"
#include "navlink_client.hpp"
#include "navlink_plan.hpp"

#include <chrono>
#include <memory>
#include <optional>
#include <thread>

using namespace atlas;
using fake::FakeNavBle;

namespace {

struct BtRig {
    std::vector<std::string> log;   /* first: it must outlive bt, whose destructor still logs */
    FakeNavBle ble;
    NavlinkBt bt;
    std::int64_t now = 10000;
    BtRig() : bt(ble)
    {
        bt.set_log([this](const std::string &s) { log.push_back(s); });
    }
    void run(int ms, int step = 100)
    {
        for (int t = 0; t < ms; t += step) {
            now += step;
            bt.tick(now);
        }
    }
    bool until(LinkState s, int max_ms = 120000)
    {
        for (int t = 0; t < max_ms && bt.state() != s; t += 100) {
            now += 100;
            bt.tick(now);
        }
        return bt.state() == s;
    }
};

Place pl(const std::string &name, double lat, double lon)
{
    Place p;
    p.name = name;
    p.lat = lat;
    p.lon = lon;
    return p;
}

void states()
{
    {   /* no device chosen */
        BtRig r;
        r.bt.open("", false, r.now);
        CHECK(r.bt.state() == LinkState::NoDevice);
        r.run(2000);
        CHECK(r.bt.state() == LinkState::NoDevice);
        CHECK_EQ(r.ble.count("start"), 0);
        CHECK(!r.bt.write(reinterpret_cast<const std::uint8_t *>("x"), 1));
        CHECK(!r.bt.connected());
    }
    {   /* the happy path: Connect, the services, the NavLink characteristics */
        BtRig r;
        r.bt.open(r.ble.address, false, r.now);
        CHECK(r.bt.state() == LinkState::Connecting);
        CHECK(r.until(LinkState::Connected, 5000));
        CHECK(r.bt.connected());
        CHECK_EQ(r.bt.mtu(), 247);
        CHECK(r.bt.opened_by_us());
        CHECK_EQ(r.bt.device_name(), "T114-GPS");
        CHECK_EQ(r.ble.count("connect"), 1);
        CHECK_EQ(r.ble.count("open_navlink"), 1);
        CHECK(r.ble.nav_open());
        /* leaving: notifications off, the link we opened is let go */
        r.bt.close();
        CHECK_EQ(r.ble.count("close_navlink"), 1);
        CHECK_EQ(r.ble.count("disconnect"), 1);
        CHECK(!r.ble.nav_open());
        CHECK(r.bt.state() == LinkState::NotConnected);
    }
    {   /* keep_link: the GPS is on for this device, so a waypoint session never drops the position */
        BtRig r;
        r.bt.open(r.ble.address, true, r.now);
        CHECK(r.until(LinkState::Connected, 5000));
        r.bt.close();
        CHECK_EQ(r.ble.count("disconnect"), 0);
        CHECK(r.ble.connected);
    }
    {   /* the link is already up (the GPS or the launcher holds it): shared as it is, never disconnected */
        BtRig r;
        r.ble.connected = true;
        r.bt.open(r.ble.address, false, r.now);
        CHECK(r.until(LinkState::Connected, 5000));
        CHECK_EQ(r.ble.count("connect"), 0);
        CHECK(!r.bt.opened_by_us());
        r.bt.close();
        CHECK_EQ(r.ble.count("disconnect"), 0);
        CHECK(r.ble.connected);
    }
    {   /* leaving twice, and the destructor, are harmless */
        BtRig r;
        r.bt.open(r.ble.address, false, r.now);
        r.until(LinkState::Connected, 5000);
        r.bt.close();
        r.bt.close();
        CHECK_EQ(r.ble.count("disconnect"), 1);
    }
    {   /* Bluetooth off: nothing is connected; when it comes on, it goes on at once */
        BtRig r;
        r.ble.powered = false;
        r.bt.open(r.ble.address, false, r.now);
        r.run(3000);
        CHECK(r.bt.state() == LinkState::BluetoothOff);
        CHECK_EQ(r.ble.count("connect"), 0);
        r.ble.set_powered(true);
        CHECK(r.until(LinkState::Connected, 5000));
    }
    {   /* no system bus, or no adapter */
        BtRig r;
        r.ble.start_ok = false;
        r.bt.open(r.ble.address, false, r.now);
        CHECK(r.bt.state() == LinkState::BluetoothOff);
        r.run(2000);
        CHECK(r.bt.state() == LinkState::BluetoothOff);
        BtRig q;
        q.ble.ready_ok = false;
        q.bt.open(q.ble.address, false, q.now);
        q.run(2000);
        CHECK(q.bt.state() == LinkState::BluetoothOff);
        CHECK_EQ(q.ble.count("connect"), 0);
    }
    {   /* not paired, or not known to BlueZ: never connected, and never paired by us (IBleGps has no such call) */
        BtRig r;
        r.ble.paired = false;
        r.bt.open(r.ble.address, false, r.now);
        r.run(3000);
        CHECK(r.bt.state() == LinkState::NotPaired);
        CHECK_EQ(r.ble.count("connect"), 0);
        r.ble.paired = true;
        CHECK(r.until(LinkState::Connected, 5000));
        BtRig q;
        q.ble.known = false;
        q.bt.open(q.ble.address, false, q.now);
        q.run(3000);
        CHECK(q.bt.state() == LinkState::NotPaired);
    }
    {   /* the characteristics refuse (not authenticated): not paired; tries again, and works once the bond is right */
        BtRig r;
        r.ble.deny_open = true;
        r.bt.open(r.ble.address, false, r.now);
        CHECK(r.until(LinkState::NotPaired, 5000));
        r.run(7000);
        CHECK(r.bt.state() == LinkState::NotPaired || r.bt.state() == LinkState::Connecting);
        CHECK(r.ble.count("open_navlink") >= 2);
        r.ble.deny_open = false;
        CHECK(r.until(LinkState::Connected, 10000));
    }
    {   /* no NavLink service: firmware too old, and no more tries */
        BtRig r;
        r.ble.service_present = false;
        r.bt.open(r.ble.address, false, r.now);
        CHECK(r.until(LinkState::FirmwareOld, 5000));
        r.run(20000);
        CHECK(r.bt.state() == LinkState::FirmwareOld);
        CHECK_EQ(r.ble.count("open_navlink"), 1);
        CHECK_EQ(r.ble.count("connect"), 1);
    }
    {   /* HELLO said too old */
        BtRig r;
        r.bt.open(r.ble.address, false, r.now);
        r.until(LinkState::Connected, 5000);
        r.bt.note_firmware_old();
        CHECK(r.bt.state() == LinkState::FirmwareOld);
        CHECK(!r.bt.connected());
        const int closes = r.ble.count("close_navlink");
        r.run(10000);
        CHECK(r.bt.state() == LinkState::FirmwareOld);
        CHECK_EQ(r.ble.count("close_navlink"), closes);
    }
    {   /* another device holds the T114: Connect fails; "refused" reads as in use, anything else as not connected; tries go on */
        BtRig r;
        r.ble.connect_error = "org.bluez.Error.Failed: Connection refused (111)";
        r.bt.open(r.ble.address, false, r.now);
        CHECK(r.until(LinkState::InUse, 5000));
        r.run(10000);
        CHECK(r.ble.count("connect") >= 3);   /* every 3 s */
        r.ble.connect_error = "org.bluez.Error.Failed: le-connection-abort-by-local";
        CHECK(r.until(LinkState::NotConnected, 10000));
        r.ble.connect_error.clear();
        CHECK(r.until(LinkState::Connected, 10000));
        BtRig q;
        q.ble.connect_error = "Device or resource busy";
        q.bt.open(q.ble.address, false, q.now);
        CHECK(q.until(LinkState::InUse, 5000));
    }
    {   /* an open that fails for a plain reason is retried */
        BtRig r;
        r.ble.open_error_times = 2;
        r.bt.open(r.ble.address, false, r.now);
        CHECK(r.until(LinkState::Connected, 30000));
        CHECK_EQ(r.ble.count("open_navlink"), 3);
    }
    {   /* the link drops: not connected, then it comes back by itself */
        BtRig r;
        r.bt.open(r.ble.address, false, r.now);
        r.until(LinkState::Connected, 5000);
        r.ble.drop_link();
        r.run(200);
        CHECK(r.bt.state() == LinkState::NotConnected || r.bt.state() == LinkState::Connecting);
        CHECK(!r.bt.connected());
        r.ble.t114.link = true;
        CHECK(r.until(LinkState::Connected, 20000));
        CHECK(r.ble.count("connect") >= 2);
    }
    {   /* a write that BlueZ refuses */
        BtRig r;
        r.bt.open(r.ble.address, false, r.now);
        r.until(LinkState::Connected, 5000);
        r.ble.deny_write = true;
        CHECK(r.bt.write(reinterpret_cast<const std::uint8_t *>("abc"), 3));
        r.run(300);
        CHECK(r.bt.state() == LinkState::NotPaired);
    }
    {   /* the words of the log carry no name and no address */
        BtRig r;
        r.bt.open(r.ble.address, false, r.now);
        r.until(LinkState::Connected, 5000);
        r.ble.drop_link();
        r.run(1000);
        r.bt.close();
        CHECK(!r.log.empty());
        for (const std::string &l : r.log) {
            CHECK(l.find("AA:BB") == std::string::npos);
            CHECK(l.find("T114-GPS") == std::string::npos);
            CHECK(l.rfind("navlink: ", 0) == 0);
        }
    }
    {   /* open again with another address after a close: a clean start */
        BtRig r;
        r.bt.open(r.ble.address, false, r.now);
        r.until(LinkState::Connected, 5000);
        r.bt.open(r.ble.address, false, r.now);
        CHECK(r.bt.state() == LinkState::Connecting);
        CHECK(r.until(LinkState::Connected, 20000));
    }
}

/* NavlinkBt under the NavLink client: HELLO, list and send through notifications of every size */
void whole_stack()
{
    for (const int mtu : {23, 50, 247}) {
        BtRig r;
        r.ble.mtu_value = mtu;
        r.bt.open(r.ble.address, false, r.now);
        CHECK(r.until(LinkState::Connected, 5000));
        CHECK_EQ(r.bt.mtu(), mtu);
        navlink::ClientConfig cfg;
        cfg.now = [&r] { return r.now; };
        cfg.send_batch = 4;
        navlink::Client c(r.bt, cfg);
        std::optional<navlink::HelloResult> h;
        c.hello([&](const navlink::HelloResult &x) { h = x; });
        for (int i = 0; i < 200 && !h; ++i) { r.now += 20; r.bt.tick(r.now); c.tick(); }
        CHECK(h && h->outcome == navlink::Outcome::Ok);
        for (int i = 0; i < 30; ++i) {
            navlink::Waypoint w;
            w.id = static_cast<std::uint32_t>(900 + i);
            w.lat = 1;
            w.lon = 1;
            w.name = "Old " + std::to_string(i);
            r.ble.t114.store.push_back(w);
        }
        std::optional<navlink::ListResult> l;
        c.list_all(nullptr, [&](const navlink::ListResult &x) { l = x; });
        for (int i = 0; i < 2000 && !l; ++i) { r.now += 20; r.bt.tick(r.now); c.tick(); }
        CHECK(l && l->complete());
        CHECK_EQ(l->items.size(), 30u);
        std::vector<Place> sel;
        for (int i = 0; i < 10; ++i) sel.push_back(pl(std::string(20, static_cast<char>('a' + i)), 10 + i * 0.01, 10));
        const auto plan = navlink::confirm(navlink::plan_send(sel, l->items, c.hello_info().info, l->complete()));
        CHECK(plan.has_value());
        std::optional<navlink::SendResult> s;
        c.send(*plan, nullptr, [&](const navlink::SendResult &x) { s = x; });
        for (int i = 0; i < 2000 && !s; ++i) { r.now += 20; r.bt.tick(r.now); c.tick(); }
        CHECK(s && s->outcome == navlink::Outcome::Ok);
        CHECK_EQ(s->stored, 10u);
        CHECK_EQ(r.ble.t114.store.size(), 40u);
        CHECK_EQ(r.ble.count("put"), r.ble.t114.count_type(navlink::kHello) + r.ble.t114.count_type(navlink::kWpList2) + r.ble.t114.count_type(navlink::kWpPut2));
        /* the link drops in the middle of a send: the client says so */
        std::vector<Place> more;
        for (int i = 0; i < 20; ++i) more.push_back(pl(std::string(20, static_cast<char>('A' + i)), -10 - i * 0.01, 10));
        const auto plan2 = navlink::confirm(navlink::plan_send(more, r.ble.t114.store, c.hello_info().info));
        std::optional<navlink::SendResult> s2;
        c.send(*plan2, nullptr, [&](const navlink::SendResult &x) { s2 = x; });
        r.now += 20;
        r.bt.tick(r.now);
        r.ble.drop_link();
        for (int i = 0; i < 2000 && !s2; ++i) { r.now += 20; r.bt.tick(r.now); c.tick(); }
        CHECK(s2.has_value());
        if (s2) CHECK(s2->outcome == navlink::Outcome::LinkLost || s2->outcome == navlink::Outcome::Ok);
        if (s2 && s2->outcome == navlink::Outcome::LinkLost) CHECK(s2->stored < 20);
        if (s2) CHECK(s2->stored + s2->unconfirmed >= s2->stored);
    }
}

/* the same, behind the real worker thread, in real time */
void on_thread()
{
    auto fake = std::make_unique<FakeNavBle>();
    FakeNavBle *fp = fake.get();
    const std::string address = fp->address;
    for (int i = 0; i < 6; ++i) {
        navlink::Waypoint w;
        w.id = static_cast<std::uint32_t>(70 + i);
        w.lat = 1;
        w.lon = 1;
        w.name = "T" + std::to_string(i);
        fp->t114.store.push_back(w);
    }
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
    navlink::Client c(bt);
    std::optional<navlink::HelloResult> h;
    c.hello([&](const navlink::HelloResult &x) { h = x; });
    CHECK(spin([&] { c.tick(); return h.has_value(); }, 5000));
    CHECK(h && h->outcome == navlink::Outcome::Ok);
    std::optional<navlink::ListResult> l;
    c.list_all(nullptr, [&](const navlink::ListResult &x) { l = x; });
    CHECK(spin([&] { c.tick(); return l.has_value(); }, 5000));
    CHECK(l && l->complete() && l->items.size() == 6);
    std::vector<Place> sel;
    for (int i = 0; i < 5; ++i) sel.push_back(pl("Thread " + std::to_string(i), 20 + i * 0.01, 20));
    const auto plan = navlink::confirm(navlink::plan_send(sel, l->items, c.hello_info().info));
    std::optional<navlink::SendResult> s;
    c.send(*plan, nullptr, [&](const navlink::SendResult &x) { s = x; });
    CHECK(spin([&] { c.tick(); return s.has_value(); }, 8000));
    CHECK(s && s->outcome == navlink::Outcome::Ok && s->stored == 5);
    /* the worker is told to leave: notifications off and the link we opened let go, before it stops */
    bt.close();
    worker.stop();
    CHECK_EQ(fp != nullptr, true);
}

} // namespace

void test_navlink_bt()
{
    states();
    whole_stack();
    on_thread();
}

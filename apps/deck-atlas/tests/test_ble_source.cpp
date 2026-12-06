/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests: the Bluetooth GPS state machine (BleGpsSource) on a scripted peer (FakeBle): connect, notify at 1 Hz,
 * silence, disconnect, address change, bond lost, adapter off, no adapter, wrong data, no Location service, a link the
 * launcher already holds, the backoff, the notices and the status the pages and the chip read; PositionManager (Auto, USB
 * wins); the same source behind the BleThread (the TSan group).
 */
#include "check.hpp"

#include "ble_source.hpp"
#include "ble_thread.hpp"
#include "fake_ble.hpp"
#include "gps_demo.hpp"
#include "lns_fixtures.hpp"
#include "position_source.hpp"

#include <chrono>
#include <memory>
#include <thread>

using namespace atlas;
using atlas::ble::FakeBle;

namespace {

const char *const kAddr = "AA:BB:CC:00:11:22";
const char *const kOther = "AA:BB:CC:00:33:44";

struct Rig {
    FakeBle fake;
    BleGpsSource src;
    std::int64_t now = 1000;
    bool feed = false;                 /* a 1 Hz position while the GATT is open */
    std::int64_t next_feed = 0;
    Rig() : src(fake) {}
    void cfg(bool on = true, const char *addr = kAddr, const char *name = "T114-GPS")
    {
        BleConfig c;
        c.on = on;
        c.address = addr;
        c.name = name;
        src.configure(c);
    }
    void run(std::int64_t ms)
    {
        const std::int64_t end = now + ms;
        while (now < end) {
            now += 100;
            if (feed && fake.gatt_open() && now >= next_feed) {
                fake.notify(lns::kCharLocationSpeed, ble::Bytes(fixtures::kStanding, fixtures::kStanding + sizeof fixtures::kStanding));
                next_feed = now + 1000;
            }
            src.tick(now);
        }
    }
    void live()
    {
        feed = true;
        run(3000);
    }
};

bool has_notice(const std::vector<Notice> &v, NoticeKind k)
{
    for (const Notice &n : v)
        if (n.kind == k) return true;
    return false;
}

} // namespace

void test_ble_source()
{
    CHECK_EQ(BleGpsSource::backoff_ms(0), 2000);
    CHECK_EQ(BleGpsSource::backoff_ms(1), 4000);
    CHECK_EQ(BleGpsSource::backoff_ms(2), 8000);
    CHECK_EQ(BleGpsSource::backoff_ms(3), 15000);
    CHECK_EQ(BleGpsSource::backoff_ms(4), 30000);
    CHECK_EQ(BleGpsSource::backoff_ms(99), 30000);
    CHECK_EQ(BleGpsSource::backoff_ms(-1), 2000);

    /* off, and on with no device chosen: nothing starts, nothing is called */
    {
        Rig r;
        r.cfg(false);
        r.run(5000);
        CHECK(r.fake.calls().empty());
        CHECK(r.src.status(r.now).kind == GpsStatus::Kind::Off);
        r.cfg(true, "");
        r.run(5000);
        CHECK(r.fake.calls().empty());
        CHECK(r.src.link() == BleLink::None);
        CHECK(r.src.status(r.now).kind == GpsStatus::Kind::NoDevice);
    }

    /* the happy path: one try after the first screen, connect, subscribe, a fix; Atlas opened the link, so it lets go */
    {
        Rig r;
        r.fake.add_device(kAddr, "T114-GPS");
        r.cfg();
        r.run(600);
        CHECK_EQ(r.fake.count("connect"), 0);        /* not before the first screen has been up */
        CHECK(r.src.link() == BleLink::Connecting);
        r.run(400);
        CHECK_EQ(r.fake.count("connect"), 1);
        r.feed = true;
        r.run(1500);
        CHECK(r.src.link() == BleLink::Live);
        CHECK_EQ(r.fake.count("open_gatt"), 1);
        CHECK(r.src.opened_by_us());
        const GpsStatus s = r.src.status(r.now);
        CHECK(s.kind == GpsStatus::Kind::Fix3D);
        CHECK(!s.stale);
        CHECK(s.source == SourceKind::Ble);
        CHECK_NEAR(s.fix.lat, 46.8, 1e-6);
        CHECK_EQ(s.ble.battery, 95);
        CHECK_EQ(r.src.firmware(), std::string("0.10.0"));
        CHECK(s.ble.name == "T114-GPS");
        CHECK(s.receiver_alive);
        const std::vector<Notice> n = r.src.take_notices();
        CHECK(has_notice(n, NoticeKind::Connected));
        CHECK(!has_notice(n, NoticeKind::BatteryLow));
        CHECK_EQ(n.empty() ? std::string() : n[0].text, std::string("Bluetooth GPS connected: T114-GPS"));
        r.run(3000);
        CHECK_NEAR(r.src.status(r.now).ble.updates_per_s, 1.0, 0.3);
        r.src.shutdown();
        CHECK_EQ(r.fake.count("disconnect"), 1);
        CHECK(!r.fake.connected(kAddr));
    }

    /* BlueZ answers late (the bus is still being asked): connecting, never "does not answer" for the time spent starting; the one try
     * comes a moment after BlueZ is ready */
    {
        Rig r;
        r.fake.add_device(kAddr, "T114-GPS");
        r.fake.hold_ready = true;
        r.cfg();
        r.run(70000);
        CHECK(r.src.link() == BleLink::Connecting);
        CHECK_EQ(r.fake.count("connect"), 0);
        CHECK(!has_notice(r.src.take_notices(), NoticeKind::NoAnswer));
        r.fake.release_ready();
        r.run(500);
        CHECK_EQ(r.fake.count("connect"), 0);
        r.feed = true;
        r.run(4000);
        CHECK(r.src.link() == BleLink::Live);
    }

    /* a link the launcher already holds is shared and left alone */
    {
        Rig r;
        r.fake.add_device(kAddr, "T114-GPS", true, true, true);
        r.cfg();
        r.live();
        CHECK(r.src.link() == BleLink::Live);
        CHECK_EQ(r.fake.count("connect"), 0);
        CHECK(!r.src.opened_by_us());
        r.src.shutdown();
        CHECK_EQ(r.fake.count("disconnect"), 0);
        CHECK(r.fake.connected(kAddr));
    }

    /* no position for 5 s: stale (hollow); for 10 s with the link up: lost, opened again; the notices say so */
    {
        Rig r;
        r.fake.add_device(kAddr, "T114-GPS");
        r.cfg();
        r.live();
        r.src.take_notices();
        r.feed = false;
        r.run(6000);
        GpsStatus s = r.src.status(r.now);
        CHECK(s.kind == GpsStatus::Kind::Fix3D);
        CHECK(s.stale);
        CHECK(r.src.link() == BleLink::Live);
        r.run(4500);                                   /* 10 s without a position with the link up: lost */
        CHECK(has_notice(r.src.take_notices(), NoticeKind::Lost));
        CHECK(r.src.link() == BleLink::Lost);
        CHECK_EQ(r.fake.count("close_gatt") >= 1, true);
        s = r.src.status(r.now);
        CHECK(s.ble.link == BleLink::Lost);
        CHECK(s.has_fix());
        CHECK(s.stale);                                /* a hollow dot at the last fix */
        r.feed = true;
        r.run(6000);                                   /* the link is still held: opened again, the position is back */
        CHECK(r.src.link() == BleLink::Live);
        const std::vector<Notice> n = r.src.take_notices();
        CHECK(has_notice(n, NoticeKind::Back));
        CHECK(!has_notice(n, NoticeKind::Connected));
    }

    /* the GPS drops the link (switched off, out of range): lost at once, reconnected after 2 s */
    {
        Rig r;
        r.fake.add_device(kAddr, "T114-GPS");
        r.cfg();
        r.live();
        r.src.take_notices();
        const int connects = r.fake.count("connect");
        r.fake.drop_link(kAddr);
        r.run(300);
        CHECK(r.src.link() == BleLink::Lost);
        CHECK(has_notice(r.src.take_notices(), NoticeKind::Lost));
        r.run(2500);
        CHECK_EQ(r.fake.count("connect"), connects + 1);
        r.run(2500);
        CHECK(r.src.link() == BleLink::Live);
        CHECK(has_notice(r.src.take_notices(), NoticeKind::Back));
    }

    /* tries that fail wait 2, 4, 8, 15, 30 s; at 60 s "does not answer" (one notice), then every 30 s; it recovers */
    {
        Rig r;
        r.fake.add_device(kAddr, "T114-GPS");
        r.fake.connect_error = "org.bluez.Error.Failed: le-connection-abort-by-local";
        r.cfg();
        std::vector<std::int64_t> at;
        int seen = 0;
        const std::int64_t t0 = r.now;
        for (int i = 0; i < 1500; ++i) {
            r.run(100);
            const int c = r.fake.count("connect");
            if (c > seen) {
                seen = c;
                at.push_back(r.now - t0);
            }
        }
        CHECK(at.size() >= 7);
        if (at.size() >= 7) {
            CHECK(at[0] >= 800 && at[0] <= 1100);
            CHECK_NEAR(static_cast<double>(at[1] - at[0]), 2200, 300);   /* the answer comes a tick later */
            CHECK_NEAR(static_cast<double>(at[2] - at[1]), 4200, 300);
            CHECK_NEAR(static_cast<double>(at[3] - at[2]), 8200, 300);
            CHECK_NEAR(static_cast<double>(at[4] - at[3]), 15200, 300);
            CHECK_NEAR(static_cast<double>(at[5] - at[4]), 30200, 300);
            CHECK_NEAR(static_cast<double>(at[6] - at[5]), 30200, 300);
        }
        CHECK(r.src.link() == BleLink::NoAnswer);
        const std::vector<Notice> n = r.src.take_notices();
        int answers = 0;
        for (const Notice &x : n) answers += x.kind == NoticeKind::NoAnswer;
        CHECK_EQ(answers, 1);
        CHECK_EQ(n.empty() ? std::string() : n[0].text, std::string("T114-GPS does not answer."));
        CHECK(r.src.status(r.now).kind == GpsStatus::Kind::NoDevice);
        r.fake.connect_error.clear();
        r.feed = true;
        r.run(35000);
        CHECK(r.src.link() == BleLink::Live);
    }

    /* the pairing is gone: Connect is refused for authentication -> Not paired, one notice, a try every 30 s */
    {
        Rig r;
        r.fake.add_device(kAddr, "T114-GPS");
        r.fake.connect_error = "org.bluez.Error.AuthenticationFailed: Authentication Failed";
        r.cfg();
        r.run(2500);
        CHECK(r.src.link() == BleLink::NotPaired);
        const std::vector<Notice> n = r.src.take_notices();
        CHECK(has_notice(n, NoticeKind::NotPaired));
        CHECK_EQ(n.empty() ? std::string() : n[0].text, std::string("T114-GPS is not paired any more."));
        CHECK(n.empty() ? false : n[0].error);
        CHECK(r.src.status(r.now).kind == GpsStatus::Kind::NoDevice);
        r.run(70000);
        CHECK(r.fake.count("connect") >= 2 && r.fake.count("connect") <= 4);
        CHECK(!has_notice(r.src.take_notices(), NoticeKind::NotPaired));   /* once */
        /* the user removes the old entry and pairs again in the launcher: the device is back and the next try works */
        r.fake.connect_error.clear();
        r.fake.remove_device(kAddr);
        r.run(1000);
        r.fake.add_device(kAddr, "T114-GPS");
        r.fake.update_device(kAddr, true);
        r.feed = true;
        r.run(8000);
        CHECK(r.src.link() == BleLink::Live);
    }

    /* BlueZ forgets the device while it is in use */
    {
        Rig r;
        r.fake.add_device(kAddr, "T114-GPS");
        r.cfg();
        r.live();
        r.src.take_notices();
        r.fake.remove_device(kAddr);
        r.run(500);
        CHECK(r.src.link() == BleLink::NotPaired);
        CHECK(has_notice(r.src.take_notices(), NoticeKind::NotPaired));
        CHECK(r.src.status(r.now).kind == GpsStatus::Kind::NoDevice);
    }

    /* the adapter goes off: Bluetooth off (one notice); back on: it reconnects at once */
    {
        Rig r;
        r.fake.add_device(kAddr, "T114-GPS");
        r.cfg();
        r.live();
        r.src.take_notices();
        r.fake.set_powered(false);
        r.run(1000);
        CHECK(r.src.link() == BleLink::BtOff);
        const std::vector<Notice> n = r.src.take_notices();
        CHECK(has_notice(n, NoticeKind::BtOff));
        int offs = 0;
        for (const Notice &x : n) offs += x.kind == NoticeKind::BtOff;
        CHECK_EQ(offs, 1);
        const int c = r.fake.count("connect");
        r.run(20000);
        CHECK_EQ(r.fake.count("connect"), c);          /* never tries while it is off, never switches it on */
        r.fake.set_powered(true);
        r.feed = true;
        r.run(4000);
        CHECK(r.src.link() == BleLink::Live);
    }

    /* no adapter, no bluetoothd, no D-Bus */
    {
        Rig r;
        r.fake.add_device(kAddr, "T114-GPS");
        r.fake.ready_ok = false;
        r.cfg();
        r.run(3000);
        CHECK(r.src.link() == BleLink::NoBt);
        CHECK(r.src.status(r.now).kind == GpsStatus::Kind::NoDevice);
        CHECK_EQ(r.fake.count("connect"), 0);
        Rig r2;
        r2.fake.start_ok = false;
        r2.cfg();
        r2.run(3000);
        CHECK(r2.src.link() == BleLink::NoBt);
        CHECK(r2.src.take_notices().empty());
    }

    /* a device that is not in BlueZ at all, or not paired: Not paired */
    {
        Rig r;
        r.cfg();
        r.run(2000);
        CHECK(r.src.link() == BleLink::NotPaired);
        Rig r2;
        r2.fake.add_device(kAddr, "T114-GPS", false);
        r2.cfg();
        r2.run(2000);
        CHECK(r2.src.link() == BleLink::NotPaired);
        CHECK_EQ(r2.fake.count("connect"), 0);
    }

    /* the address changes: the old link (ours) is let go, the fix forgotten, the new one is connected */
    {
        Rig r;
        r.fake.add_device(kAddr, "T114-GPS");
        r.fake.add_device(kOther, "GPS-Puck 7");
        r.cfg();
        r.live();
        CHECK(r.src.status(r.now).has_fix());
        r.cfg(true, kOther, "GPS-Puck 7");
        CHECK_EQ(r.fake.count("disconnect " + std::string(kAddr)), 1);
        CHECK(!r.src.status(r.now).has_fix());
        r.run(4000);
        CHECK_EQ(r.fake.count("connect " + std::string(kOther)), 1);
        CHECK(r.src.link() == BleLink::Live);
        CHECK(r.src.status(r.now).ble.name == "GPS-Puck 7");
        /* switched off: let go, back to None */
        r.cfg(false, kOther, "GPS-Puck 7");
        CHECK_EQ(r.fake.count("disconnect " + std::string(kOther)), 1);
        CHECK(r.src.status(r.now).kind == GpsStatus::Kind::Off);
    }

    /* wrong data: frames that do not decode never make a fix; the silence rule still applies */
    {
        Rig r;
        r.fake.add_device(kAddr, "T114-GPS");
        r.cfg();
        r.run(2000);
        for (int i = 0; i < 6; ++i) {
            r.fake.notify(lns::kCharLocationSpeed, ble::Bytes{0xFF});
            r.fake.notify(lns::kCharLocationSpeed, ble::Bytes{});
            r.fake.notify(0x2A99, ble::Bytes{1, 2, 3});
            r.run(1000);
        }
        CHECK(!r.src.status(r.now).has_fix());
        CHECK(r.src.tracker().decode_errors() >= 6);
        r.run(12000);
        CHECK(has_notice(r.src.take_notices(), NoticeKind::Lost));
        CHECK(!r.src.status(r.now).has_fix());
    }

    /* a device with no Location and Navigation service */
    {
        Rig r;
        r.fake.add_device(kAddr, "Some Thing");
        r.fake.lns_present = false;
        r.cfg();
        r.run(5000);
        CHECK(r.src.link() == BleLink::NoService);
        CHECK(r.src.status(r.now).kind == GpsStatus::Kind::NoDevice);
    }

    /* a position status of "no fix" and of "last known": linked, searching, no dot; 5 s after the last fix it is stale */
    {
        Rig r;
        r.fake.add_device(kAddr, "T114-GPS");
        r.cfg();
        r.run(2500);
        std::uint8_t nofix[sizeof fixtures::kStanding];
        for (std::size_t i = 0; i < sizeof nofix; ++i) nofix[i] = fixtures::kStanding[i];
        nofix[0] = 0x4D;                               /* flags 0x024d: status 0 */
        r.fake.notify(lns::kCharLocationSpeed, ble::Bytes(nofix, nofix + sizeof nofix));
        r.run(300);
        GpsStatus s = r.src.status(r.now);
        CHECK(s.kind == GpsStatus::Kind::Searching);
        CHECK(s.receiver_alive);
        CHECK(!s.has_fix());
        nofix[0] = 0xCD;
        nofix[1] = 0x03;                               /* last known */
        r.fake.notify(lns::kCharLocationSpeed, ble::Bytes(nofix, nofix + sizeof nofix));
        r.run(300);
        s = r.src.status(r.now);
        CHECK(s.kind == GpsStatus::Kind::Searching);
        r.fake.notify(lns::kCharLocationSpeed, ble::Bytes(fixtures::kStanding, fixtures::kStanding + sizeof fixtures::kStanding));
        r.run(300);
        CHECK(r.src.status(r.now).kind == GpsStatus::Kind::Fix3D);
        r.run(6000 - 600);
        const GpsStatus st = r.src.status(r.now);
        CHECK(st.kind == GpsStatus::Kind::Fix3D);
        CHECK(st.stale);
    }

    /* the battery: shown, and a low value says so once per link */
    {
        Rig r;
        r.fake.add_device(kAddr, "T114-GPS");
        r.fake.battery = 18;
        r.cfg();
        r.live();
        const std::vector<Notice> n = r.src.take_notices();
        CHECK(has_notice(n, NoticeKind::BatteryLow));
        std::string text;
        for (const Notice &x : n)
            if (x.kind == NoticeKind::BatteryLow) text = x.text;
        CHECK_EQ(text, std::string("T114-GPS battery low: 18 %."));
        CHECK_EQ(r.src.status(r.now).ble.battery, 18);
        r.run(5000);
        CHECK(!has_notice(r.src.take_notices(), NoticeKind::BatteryLow));
        r.fake.drop_link(kAddr);                       /* a new link: one more */
        r.run(8000);
        CHECK(has_notice(r.src.take_notices(), NoticeKind::BatteryLow));
        Rig r2;
        r2.fake.add_device(kAddr, "T114-GPS");
        r2.fake.battery = -1;                          /* a device with no battery: no row, no notice */
        r2.cfg();
        r2.live();
        CHECK_EQ(r2.src.status(r2.now).ble.battery, -1);
        CHECK(!has_notice(r2.src.take_notices(), NoticeKind::BatteryLow));
    }

    /* the choose page can read the paired devices without a device chosen; a device that sends no position is not listed */
    {
        Rig r;
        r.fake.add_device(kAddr, "T114-GPS");
        r.fake.add_device(kOther, "Headset", true, false);
        r.fake.add_device("AA:BB:CC:00:55:66", "New thing", false, true);
        r.src.ensure_started();
        r.run(300);
        r.src.tick(r.now);
        const ble::BleSnapshot snap = r.src.snapshot();
        int listed = 0;
        for (const ble::BleDevice &d : snap.devices) listed += ble::is_position_device(d);
        CHECK_EQ(listed, 1);
        CHECK_EQ(r.fake.count("connect"), 0);
    }

    /* PositionManager: Auto, a USB receiver wins, the Bluetooth GPS is "also found"; the notices of a change */
    {
        const std::string feed = test_app_dir() + "/tests/gps-feeds/fix3d.nmea";
        atlas::DemoGpsPorts ports(feed);
        GpsLink usb(ports);
        FakeBle fake;
        BleGpsSource ble(fake);
        PositionManager pm(usb, ble);
        fake.add_device(kAddr, "T114-GPS");
        Settings s;
        s.gps = true;
        s.gps_ble = kAddr;
        s.gps_ble_name = "T114-GPS";
        pm.configure(s);
        CHECK(pm.active() == SourceKind::Ble);
        std::int64_t now = 1000;
        auto go = [&](std::int64_t ms) {
            const std::int64_t end = now + ms;
            while (now < end) {
                now += 100;
                if (fake.gatt_open() && now % 1000 == 0)
                    fake.notify(lns::kCharLocationSpeed, ble::Bytes(fixtures::kStanding, fixtures::kStanding + sizeof fixtures::kStanding));
                pm.tick(now);
            }
        };
        go(1000);
        CHECK(ble.link() != BleLink::None);
        go(15000);
        const GpsStatus st = pm.status(now);
        CHECK(st.source == SourceKind::Usb || st.source == SourceKind::Ble);
        if (usb.state() == GpsLinkState::Locked) {
            CHECK(pm.active() == SourceKind::Usb);
            CHECK(st.source == SourceKind::Usb);
            CHECK(st.via_auto);
            CHECK_EQ(st.also_found, std::string(ble.link() == BleLink::Live ? "T114-GPS" : ""));
            CHECK(pm.source_tag().compare(0, 4, "usb:") == 0 || pm.source_tag().compare(0, 7, "serial:") == 0);
            CHECK(has_notice(pm.take_notices(), NoticeKind::UsingUsb));
        }
        /* USB GPS: Bluetooth never started */
        FakeBle fake2;
        BleGpsSource ble2(fake2);
        atlas::DemoGpsPorts ports2(feed);
        GpsLink usb2(ports2);
        PositionManager pm2(usb2, ble2);
        fake2.add_device(kAddr, "T114-GPS");
        Settings u = s;
        u.gps_source = GpsSourceMode::Usb;
        pm2.configure(u);
        for (int i = 0; i < 100; ++i) pm2.tick(1000 + i * 100);
        CHECK(fake2.calls().empty());
        CHECK(pm2.active() == SourceKind::Usb);
        /* Bluetooth GPS: no serial port is ever opened */
        FakeBle fake3;
        BleGpsSource ble3(fake3);
        atlas::DemoGpsPorts ports3(feed);
        GpsLink usb3(ports3);
        PositionManager pm3(usb3, ble3);
        fake3.add_device(kAddr, "T114-GPS");
        Settings b = s;
        b.gps_source = GpsSourceMode::Ble;
        pm3.configure(b);
        for (int i = 0; i < 100; ++i) pm3.tick(1000 + i * 100);
        CHECK(usb3.state() == GpsLinkState::Off);
        CHECK(pm3.active() == SourceKind::Ble);
        CHECK_EQ(pm3.source_tag(), std::string("ble"));
        /* GPS off: nothing at all */
        b.gps = false;
        pm3.configure(b);
        CHECK(pm3.status(5000).kind == GpsStatus::Kind::Off);
    }

    /* the same source behind the worker thread (what the app runs): real time, short */
    {
        auto inner = std::make_unique<FakeBle>();
        FakeBle *fake = inner.get();
        fake->add_device(kAddr, "T114-GPS");
        ble::BleThread th(std::move(inner));
        BleTiming tm;
        tm.first_try_ms = 50;
        BleGpsSource src(th, tm);
        BleConfig c;
        c.on = true;
        c.address = kAddr;
        c.name = "T114-GPS";
        src.configure(c);
        const auto t0 = std::chrono::steady_clock::now();
        auto ms = [&] { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count() + 100; };
        std::int64_t next_notify = 0;
        for (int i = 0; i < 80; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            const std::int64_t now = ms();
            if (fake->gatt_open() && now >= next_notify) {
                fake->notify(lns::kCharLocationSpeed, ble::Bytes(fixtures::kStanding, fixtures::kStanding + sizeof fixtures::kStanding));
                next_notify = now + 300;
            }
            src.tick(now);
            if (i == 20) src.snapshot();
        }
        CHECK(src.link() == BleLink::Live);
        CHECK(src.status(ms()).kind == GpsStatus::Kind::Fix3D);
        src.shutdown();
        CHECK_EQ(fake->count("disconnect"), 1);
    }
}
